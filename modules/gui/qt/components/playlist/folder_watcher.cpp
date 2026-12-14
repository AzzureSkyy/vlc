/*****************************************************************************
 * folder_watcher.cpp : keep folders added to the playlist up to date
 ****************************************************************************
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "components/playlist/folder_watcher.hpp"

#include <vlc_playlist.h>
#include <vlc_url.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTimerEvent>

/* A scan that takes longer than this is abandoned (e.g. the preparser was
 * deactivated or is stuck on a slow device) so that the others still run. */
#define SCAN_WATCHDOG_MS 60000

namespace {

QEvent::Type appendEventType()
{
	static const QEvent::Type type = (QEvent::Type)QEvent::registerEventType();
	return type;
}

QEvent::Type doneEventType()
{
	static const QEvent::Type type = (QEvent::Type)QEvent::registerEventType();
	return type;
}

/* The directory access builds the URIs of the entries from the folder path,
 * so compare everything in that same form (and without trailing slash). */
QString canonicalKey( const char *uri )
{
	if( uri == NULL || strncasecmp( uri, "file:", 5 ) )
		return QString();

	char *path = vlc_uri2path( uri );
	if( path == NULL )
		return QString();
	char *canon = vlc_path2uri( path, "file" );
	free( path );
	if( canon == NULL )
		return QString();

	QString key = qfu( canon );
	free( canon );
	while( key.length() > 8 && key.endsWith( '/' ) )
		key.chop( 1 );
#ifdef _WIN32
	key = key.toLower(); /* case-insensitive file system */
#endif
	return key;
}

QString parentKey( const QString &key )
{
	int pos = key.lastIndexOf( '/' );
	return pos > 8 ? key.left( pos ) : QString();
}

void addAncestors( QSet<QString> &set, const QString &key )
{
	for( QString parent = parentKey( key );
		 !parent.isEmpty() && !set.contains( parent );
		 parent = parentKey( parent ) )
		set.insert( parent );
}

bool isLocalDir( const QString &uri )
{
	char *path = vlc_uri2path( qtu( uri ) );
	bool dir = path != NULL && QFileInfo( qfu( path ) ).isDir();
	free( path );
	return dir;
}

/* "Movie.mkv" rather than "Movies": not worth a stat() at startup */
bool hasFileExtension( const QString &uri )
{
	const int slash = uri.lastIndexOf( '/' );
	const int dot = uri.lastIndexOf( '.' );
	if( dot <= slash || uri.length() - dot - 1 > 5 || dot == uri.length() - 1 )
		return false;
	for( int i = dot + 1; i < uri.length(); i++ )
		if( !uri.at( i ).isLetterOrNumber() )
			return false;
	return true;
}

int indexOfChild( playlist_item_t *parent, playlist_item_t *child )
{
	for( int i = 0; i < parent->i_children; i++ )
		if( parent->pp_children[i] == child )
			return i;
	return -1;
}

} // namespace

class PlaylistFolderWatcher::AppendEvent : public QEvent
{
public:
	AppendEvent( const QString &uri_, int type_, int root_ )
		: QEvent( appendEventType() ), uri( uri_ ), type( type_ ), root( root_ ) {}
	QString uri;
	int type;
	int root;
};

class PlaylistFolderWatcher::DoneEvent : public QEvent
{
public:
	DoneEvent( unsigned serial_, int status_ )
		: QEvent( doneEventType() ), serial( serial_ ), status( status_ ) {}
	unsigned serial;
	int status;
};

struct PlaylistFolderWatcher::Job
{
	PlaylistFolderWatcher *owner;
	unsigned serial;
	QString key;
	input_item_t *item;
	QMutex lock;
	QVector<input_item_t *> children;
	QElapsedTimer started;
};

PlaylistFolderWatcher::PlaylistFolderWatcher( intf_thread_t *_p_intf,
											  int interval_s )
	: QObject( NULL ), p_intf( _p_intf ), job( NULL ), jobSerial( 0 ),
	  indexDirty( 1 )
{
	timerId = startTimer( qBound( 1, interval_s, 86400 ) * 1000 );

	var_AddCallback( THEPL, "playlist-item-append", ItemAppended, this );
	var_AddCallback( THEPL, "playlist-item-deleted", ItemDeleted, this );

	watchExisting();
}

/* The command line items and the media library are loaded before the
 * interface starts, so their "playlist-item-append" was missed. */
void PlaylistFolderWatcher::watchExisting()
{
	struct Candidate { QString uri; int type; int root; };
	QVector<Candidate> candidates;

	playlist_t *pl = THEPL;
	playlist_Lock( pl );
	for( int r = 0; r < 2; r++ )
	{
		playlist_item_t *node = rootNode( r );
		if( node == NULL )
			continue;

		for( int i = 0; i < node->i_children; i++ )
		{
			input_item_t *input = node->pp_children[i]->p_input;
			if( input == NULL )
				continue;

			vlc_mutex_lock( &input->lock );
			int type = input->i_type;
			QString uri;
			if( input->psz_uri != NULL
			 && !strncasecmp( input->psz_uri, "file:", 5 ) )
				uri = qfu( input->psz_uri );
			vlc_mutex_unlock( &input->lock );

			if( uri.isEmpty() )
				continue;
			if( type == ITEM_TYPE_DIRECTORY
			 || ( type == ITEM_TYPE_FILE && !hasFileExtension( uri ) ) )
				candidates.append( { uri, type, r } );
		}
	}
	playlist_Unlock( pl );

	for( const Candidate &c : candidates )
		itemAppended( c.uri, c.type, c.root );
}

PlaylistFolderWatcher::~PlaylistFolderWatcher()
{
	var_DelCallback( THEPL, "playlist-item-deleted", ItemDeleted, this );
	var_DelCallback( THEPL, "playlist-item-append", ItemAppended, this );
	stopJob();
}

/* Called with the playlist locked */
int PlaylistFolderWatcher::ItemAppended( vlc_object_t *obj, const char *,
										 vlc_value_t, vlc_value_t cur,
										 void *data )
{
	PlaylistFolderWatcher *self = static_cast<PlaylistFolderWatcher *>( data );
	playlist_t *pl = (playlist_t *)obj;
	playlist_item_t *item = static_cast<playlist_item_t *>( cur.p_address );

	self->indexDirty.storeRelease( 1 );

	/* Only what the user put in the playlist or in the media library */
	playlist_item_t *top = item;
	while( top->p_parent != NULL && top->p_parent != &pl->root )
		top = top->p_parent;
	int root;
	if( top == pl->p_playing )
		root = 0;
	else if( pl->p_media_library != NULL && top == pl->p_media_library )
		root = 1;
	else
		return VLC_SUCCESS;

	input_item_t *input = item->p_input;
	if( input == NULL )
		return VLC_SUCCESS;

	vlc_mutex_lock( &input->lock );
	int type = input->i_type;
	QString uri;
	if( input->psz_uri != NULL && !strncasecmp( input->psz_uri, "file:", 5 ) )
		uri = qfu( input->psz_uri );
	vlc_mutex_unlock( &input->lock );

	if( !uri.isEmpty()
	 && ( type == ITEM_TYPE_FILE || type == ITEM_TYPE_DIRECTORY ) )
		QCoreApplication::postEvent( self, new AppendEvent( uri, type, root ) );
	return VLC_SUCCESS;
}

/* Called with the playlist locked */
int PlaylistFolderWatcher::ItemDeleted( vlc_object_t *, const char *,
										vlc_value_t, vlc_value_t, void *data )
{
	static_cast<PlaylistFolderWatcher *>( data )->indexDirty.storeRelease( 1 );
	return VLC_SUCCESS;
}

/* Called from the preparser thread */
void PlaylistFolderWatcher::SubItemTreeAdded( const vlc_event_t *ev,
											  void *data )
{
	Job *j = static_cast<Job *>( data );
	input_item_node_t *node = ev->u.input_item_subitem_tree_added.p_root;

	QMutexLocker locker( &j->lock );
	for( int i = 0; i < node->i_children; i++ )
	{
		input_item_t *child = node->pp_children[i]->p_item;
		if( child != NULL )
			j->children.append( input_item_Hold( child ) );
	}
}

/* Called from the preparser (or art fetcher) thread */
void PlaylistFolderWatcher::PreparseEnded( const vlc_event_t *ev, void *data )
{
	Job *j = static_cast<Job *>( data );
	QCoreApplication::postEvent( j->owner, new DoneEvent( j->serial,
								 ev->u.input_item_preparse_ended.new_status ) );
}

bool PlaylistFolderWatcher::event( QEvent *e )
{
	if( e->type() == appendEventType() )
	{
		AppendEvent *ev = static_cast<AppendEvent *>( e );
		itemAppended( ev->uri, ev->type, ev->root );
		return true;
	}

	if( e->type() == doneEventType() )
	{
		DoneEvent *ev = static_cast<DoneEvent *>( e );
		if( job == NULL || job->serial != ev->serial )
			return true; /* abandoned scan */

		const QString key = job->key;
		QVector<input_item_t *> children;
		{
			QMutexLocker locker( &job->lock );
			children.swap( job->children );
		}
		stopJob();

		scanDone( key, ev->status, children );

		for( input_item_t *child : children )
			input_item_Release( child );
		startNextScan();
		return true;
	}

	return QObject::event( e );
}

void PlaylistFolderWatcher::timerEvent( QTimerEvent *e )
{
	if( e->timerId() != timerId )
	{
		QObject::timerEvent( e );
		return;
	}

	if( job != NULL )
	{
		if( job->started.elapsed() > SCAN_WATCHDOG_MS )
		{
			msg_Warn( p_intf, "folder scan of %s timed out",
					  qtu( folders.value( job->key ).uri ) );
			stopJob();
			startNextScan();
		}
		return;
	}

	if( pending.isEmpty() )
		pending = folders.keys();
	startNextScan();
}

void PlaylistFolderWatcher::itemAppended( const QString &uri, int type,
										  int root )
{
	const QString key = canonicalKey( qtu( uri ) );
	if( key.isEmpty() || folders.contains( key ) )
		return;

	if( type != ITEM_TYPE_DIRECTORY )
	{
		/* Entries listed from a watched folder: subfolders are reported as
		 * directories, so there is no need to stat these. */
		if( folders.contains( parentKey( key ) ) )
			return;
		/* A folder added by the user (drag and drop, Open Folder...) */
		if( !isLocalDir( uri ) )
			return;
	}

	watch( key, uri, root );
}

void PlaylistFolderWatcher::watch( const QString &key, const QString &uri,
								   int root )
{
	Folder folder;
	folder.uri = uri;
	folder.root = root;
	folder.hasBaseline = false;
	folder.hadContent = false;
	folder.rootHadContent = false;
	folders.insert( key, folder );

	msg_Dbg( p_intf, "watching folder %s for new files", qtu( uri ) );

	/* Take the reference listing right away, close to the time the playlist
	 * itself listed the folder. */
	pending.append( key );
	startNextScan();
}

void PlaylistFolderWatcher::startNextScan()
{
	while( job == NULL && !pending.isEmpty() )
	{
		const QString key = pending.takeFirst();
		QHash<QString, Folder>::const_iterator it = folders.constFind( key );
		if( it == folders.constEnd() )
			continue;

		input_item_t *item = input_item_NewDirectory( qtu( it->uri ), NULL,
													  ITEM_LOCAL );
		if( item == NULL )
			continue;

		Job *j = new Job;
		j->owner = this;
		j->serial = ++jobSerial;
		j->key = key;
		j->item = item;
		j->started.start();

		vlc_event_manager_t *em = &item->event_manager;
		if( vlc_event_attach( em, vlc_InputItemSubItemTreeAdded,
							  SubItemTreeAdded, j ) )
		{
			input_item_Release( item );
			delete j;
			continue;
		}
		if( vlc_event_attach( em, vlc_InputItemPreparseEnded,
							  PreparseEnded, j ) )
		{
			vlc_event_detach( em, vlc_InputItemSubItemTreeAdded,
							  SubItemTreeAdded, j );
			input_item_Release( item );
			delete j;
			continue;
		}

		job = j;
		if( libvlc_MetadataRequest( p_intf->obj.libvlc, item,
									META_REQUEST_OPTION_SCOPE_LOCAL, -1, j )
				!= VLC_SUCCESS )
			stopJob();
	}
}

void PlaylistFolderWatcher::stopJob()
{
	if( job == NULL )
		return;

	Job *j = job;
	job = NULL;

	/* Waits for the scan if it is running; then no more callbacks can come */
	libvlc_MetadataCancel( p_intf->obj.libvlc, j );
	vlc_event_manager_t *em = &j->item->event_manager;
	vlc_event_detach( em, vlc_InputItemPreparseEnded, PreparseEnded, j );
	vlc_event_detach( em, vlc_InputItemSubItemTreeAdded, SubItemTreeAdded, j );
	input_item_Release( j->item );

	for( input_item_t *child : j->children )
		input_item_Release( child );
	delete j;
}

playlist_item_t *PlaylistFolderWatcher::rootNode( int root ) const
{
	return root == 0 ? THEPL->p_playing : THEPL->p_media_library;
}

/* Called with the playlist locked */
void PlaylistFolderWatcher::rebuildIndex()
{
	indexDirty.storeRelease( 0 );

	for( int r = 0; r < 2; r++ )
	{
		index[r].clear();
		ancestors[r].clear();

		playlist_item_t *node = rootNode( r );
		if( node == NULL )
			continue;

		QVector<playlist_item_t *> stack;
		for( int i = node->i_children - 1; i >= 0; i-- )
			stack.append( node->pp_children[i] );

		while( !stack.isEmpty() )
		{
			playlist_item_t *item = stack.takeLast();

			if( item->p_input != NULL )
			{
				char *uri = input_item_GetURI( item->p_input );
				const QString key = canonicalKey( uri );
				free( uri );
				if( !key.isEmpty() )
				{
					if( !index[r].contains( key ) )
						index[r].insert( key, item->i_id );
					addAncestors( ancestors[r], key );
				}
			}

			for( int i = item->i_children - 1; i >= 0; i-- )
				stack.append( item->pp_children[i] );
		}
	}
}

void PlaylistFolderWatcher::scanDone( const QString &key, int status,
									  const QVector<input_item_t *> &children )
{
	QHash<QString, Folder>::iterator it = folders.find( key );
	if( it == folders.end() || status != ITEM_PREPARSE_DONE )
		return;
	Folder &folder = it.value();

	QVector<QString> keys;
	QSet<QString> listing;
	keys.reserve( children.size() );
	for( input_item_t *child : children )
	{
		char *uri = input_item_GetURI( child );
		keys.append( canonicalKey( uri ) );
		free( uri );
		listing.insert( keys.last() );
	}

	/* Unplugged drive, network folder gone...: keep the previous state */
	if( children.isEmpty() && !isLocalDir( folder.uri ) )
		return;

	playlist_t *pl = THEPL;
	playlist_Lock( pl );

	playlist_item_t *root = rootNode( folder.root );
	if( root == NULL )
	{
		playlist_Unlock( pl );
		folders.erase( it );
		return;
	}

	if( indexDirty.loadAcquire() )
		rebuildIndex();
	QHash<QString, int> &idx = index[folder.root];
	QSet<QString> &anc = ancestors[folder.root];

	playlist_item_t *self = NULL;
	QHash<QString, int>::const_iterator s = idx.constFind( key );
	if( s != idx.constEnd() )
		self = playlist_ItemGetById( pl, s.value() );

	/* The playlist has not expanded the folder yet (expanding it replaces
	 * the leaf): it will list the whole folder itself when it does. */
	if( self != NULL && self->i_children == -1 )
	{
		playlist_Unlock( pl );
		return;
	}

	/* Stop watching folders whose content was removed from the playlist */
	const bool alive = self != NULL || anc.contains( key );
	if( root->i_children > 0 )
		folder.rootHadContent = true;
	if( alive )
		folder.hadContent = true;
	else if( folder.hadContent
		  || ( folder.rootHadContent && root->i_children == 0 ) )
	{
		playlist_Unlock( pl );
		msg_Dbg( p_intf, "folder %s is no longer in the playlist",
				 qtu( folder.uri ) );
		folders.erase( it );
		return;
	}

	if( !folder.hasBaseline )
	{
		folder.baseline = listing;
		folder.hasBaseline = true;
		playlist_Unlock( pl );
		return;
	}

	int added = 0;
	for( int i = 0; i < keys.size(); i++ )
	{
		const QString &k = keys[i];
		if( k.isEmpty() || folder.baseline.contains( k ) || idx.contains( k )
		 || folders.contains( k ) )
			continue;

		/* Insert it next to its siblings, in the folder order */
		playlist_item_t *parent = NULL;
		int pos = PLAYLIST_END;
		for( int j = i - 1; j >= 0 && parent == NULL; j-- )
		{
			QHash<QString, int>::const_iterator n = idx.constFind( keys[j] );
			if( n == idx.constEnd() )
				continue;
			playlist_item_t *sibling = playlist_ItemGetById( pl, n.value() );
			if( sibling == NULL || sibling->p_parent == NULL )
				continue;
			int at = indexOfChild( sibling->p_parent, sibling );
			if( at >= 0 )
			{
				parent = sibling->p_parent;
				pos = at + 1;
			}
		}
		for( int j = i + 1; j < keys.size() && parent == NULL; j++ )
		{
			QHash<QString, int>::const_iterator n = idx.constFind( keys[j] );
			if( n == idx.constEnd() )
				continue;
			playlist_item_t *sibling = playlist_ItemGetById( pl, n.value() );
			if( sibling == NULL || sibling->p_parent == NULL )
				continue;
			int at = indexOfChild( sibling->p_parent, sibling );
			if( at >= 0 )
			{
				parent = sibling->p_parent;
				pos = at;
			}
		}
		if( parent == NULL && self != NULL )
			parent = self; /* tree view: the folder node */
		if( parent == NULL )
			parent = root;

		playlist_item_t *item = playlist_NodeAddInput( pl, children[i],
													   parent, pos );
		if( item != NULL )
		{
			idx.insert( k, item->i_id );
			addAncestors( anc, k );
			added++;
		}
	}

	folder.baseline = listing;
	playlist_Unlock( pl );

	if( added > 0 )
		msg_Info( p_intf, "added %d new item(s) from %s", added,
				  qtu( folder.uri ) );
}
