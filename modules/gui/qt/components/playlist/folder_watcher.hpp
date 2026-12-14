/*****************************************************************************
 * folder_watcher.hpp : keep folders added to the playlist up to date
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

#ifndef VLC_QT_FOLDER_WATCHER_HPP_
#define VLC_QT_FOLDER_WATCHER_HPP_

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "qt.hpp"

#include <vlc_events.h>
#include <vlc_input_item.h>

#include <QObject>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QAtomicInt>

/**
 * Periodically re-lists the local folders that were added to the playlist
 * (or the media library) and appends the files that appeared since, next
 * to their siblings. Files the user removed from the playlist are not added
 * back, and nothing is ever removed.
 */
class PlaylistFolderWatcher : public QObject
{
public:
	PlaylistFolderWatcher( intf_thread_t *, int interval_s );
	virtual ~PlaylistFolderWatcher();

protected:
	bool event( QEvent * ) override;
	void timerEvent( QTimerEvent * ) override;

private:
	struct Folder
	{
		QString uri;            /* as added to the playlist */
		int root;               /* 0: playlist, 1: media library */
		bool hasBaseline;
		bool hadContent;
		bool rootHadContent;
		QSet<QString> baseline; /* listing of the previous scan */
	};
	struct Job;
	class AppendEvent;
	class DoneEvent;

	static int ItemAppended( vlc_object_t *, const char *,
							 vlc_value_t, vlc_value_t, void * );
	static int ItemDeleted( vlc_object_t *, const char *,
							vlc_value_t, vlc_value_t, void * );
	static void SubItemTreeAdded( const vlc_event_t *, void * );
	static void PreparseEnded( const vlc_event_t *, void * );

	void watchExisting();
	void itemAppended( const QString &uri, int type, int root );
	void watch( const QString &key, const QString &uri, int root );
	void startNextScan();
	void stopJob();
	void scanDone( const QString &key, int status,
				   const QVector<input_item_t *> &children );
	void rebuildIndex();
	playlist_item_t *rootNode( int root ) const;

	intf_thread_t *p_intf;
	QHash<QString, Folder> folders;
	QStringList pending;
	Job *job;
	unsigned jobSerial;
	int timerId;

	/* playlist URIs (canonical) -> item id, and every folder holding them */
	QHash<QString, int> index[2];
	QSet<QString> ancestors[2];
	QAtomicInt indexDirty;
};

#endif
