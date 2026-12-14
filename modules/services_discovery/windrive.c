/**
 * @file win_disc.c
 * @brief List of disc drives for VLC media player for Windows
 */
/*****************************************************************************
 * Copyright © 2010 Rémi Denis-Courmont
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

#include <vlc_common.h>
#include <vlc_services_discovery.h>
#include <vlc_plugin.h>
#include <vlc_charset.h>
#include <vlc_url.h>

static int Open (vlc_object_t *);
static void Close (vlc_object_t *);

VLC_SD_PROBE_HELPER("disc", N_("Discs"), SD_CAT_DEVICES)

/*
 * Module descriptor
 */
vlc_module_begin ()
	add_submodule ()
	set_shortname (N_("Discs"))
	set_description (N_("Discs"))
	set_category (CAT_PLAYLIST)
	set_subcategory (SUBCAT_PLAYLIST_SD)
	set_capability ("services_discovery", 0)
	set_callbacks (Open, Close)
	add_shortcut ("disc")

	VLC_SD_PROBE_SUBMODULE

vlc_module_end ()

/* How often the drives are checked for inserted/ejected discs */
#define DRIVE_POLL_INTERVAL (CLOCK_FREQ * 2)

enum disc_kind
{
	DISC_NONE, /* empty (or not ready) drive */
	DISC_DATA, /* anything else: browsed as a folder */
	DISC_DVD,
	DISC_BLURAY,
	DISC_CDDA,
};

struct drive_state
{
	input_item_t *item;
	bool media;
	DWORD serial;
	wchar_t label[MAX_PATH + 1];
};

struct services_discovery_sys_t
{
	vlc_thread_t thread;
	struct drive_state drives[26];
};

static bool FileExists (const wchar_t *root, const wchar_t *path)
{
	wchar_t buf[MAX_PATH];

	if (wcslen (root) + wcslen (path) >= ARRAY_SIZE(buf))
		return false;
	wcscpy (buf, root);
	wcscat (buf, path);

	DWORD attrs = GetFileAttributesW (buf);
	return attrs != INVALID_FILE_ATTRIBUTES
		&& !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

/**
 * Finds out what kind of disc is in a ready drive, so that playable video
 * and audio discs are opened with the matching access (and their menus)
 * instead of being browsed like a folder.
 */
static enum disc_kind ProbeDisc (const wchar_t *root)
{
	if (FileExists (root, L"BDMV\\index.bdmv")
	 || FileExists (root, L"BDMV\\INDEX.BDM"))
		return DISC_BLURAY;
	if (FileExists (root, L"VIDEO_TS\\VIDEO_TS.IFO"))
		return DISC_DVD;
	if (FileExists (root, L"Track01.cda"))
		return DISC_CDDA;
	return DISC_DATA;
}

static input_item_t *CreateItem (char letter, enum disc_kind kind,
								 const wchar_t *wlabel)
{
	static const char *const schemes[] = {
		[DISC_NONE] = "file", [DISC_DATA] = "file", [DISC_DVD] = "dvd",
		[DISC_BLURAY] = "bluray", [DISC_CDDA] = "cdda",
	};
	char path[] = "A:\\", drive[] = "A:";
	path[0] = drive[0] = letter;

	char *mrl = vlc_path2uri (path, schemes[kind]);
	if (unlikely(mrl == NULL))
		return NULL;

	char *label = (wlabel[0] != L'\0') ? FromWide (wlabel) : NULL;
	const char *type = NULL;
	char *name;
	int ret;

	switch (kind)
	{
		case DISC_DVD:    type = _("DVD");     break;
		case DISC_BLURAY: type = _("Blu-ray"); break;
		case DISC_CDDA:   type = _("Audio CD");
						  free (label); /* usually just "Audio CD" */
						  label = NULL;
						  break;
		default:                               break;
	}

	if (kind == DISC_NONE)
		ret = asprintf (&name, "%s (%s)", drive, _("No disc"));
	else if (type != NULL && label != NULL)
		ret = asprintf (&name, "%s: %s (%s)", type, label, drive);
	else if (type != NULL)
		ret = asprintf (&name, "%s (%s)", type, drive);
	else if (label != NULL)
		ret = asprintf (&name, "%s (%s)", label, drive);
	else
		ret = asprintf (&name, "%s", drive);
	free (label);

	input_item_t *item = NULL;
	if (ret >= 0)
	{
		item = input_item_NewDisc (mrl, name, -1);
		free (name);
	}
	free (mrl);
	return item;
}

static void RemoveDrive (services_discovery_t *sd, struct drive_state *st)
{
	services_discovery_RemoveItem (sd, st->item);
	input_item_Release (st->item);
	st->item = NULL;
}

static void Scan (services_discovery_t *sd)
{
	services_discovery_sys_t *sys = sd->p_sys;
	DWORD drives = GetLogicalDrives ();

	for (unsigned d = 0; d < ARRAY_SIZE(sys->drives); d++)
	{
		struct drive_state *st = &sys->drives[d];
		wchar_t root[] = L"A:\\";
		root[0] += d;

		/* Does this drive exist, and is it a disc drive? */
		if (!(drives & (1u << d)) || GetDriveTypeW (root) != DRIVE_CDROM)
		{
			if (st->item != NULL)
				RemoveDrive (sd, st);
			continue;
		}

		wchar_t label[MAX_PATH + 1] = L"";
		DWORD serial = 0;
		bool media = GetVolumeInformationW (root, label, ARRAY_SIZE(label),
											&serial, NULL, NULL, NULL, 0);
		if (!media)
		{
			label[0] = L'\0';
			serial = 0;
		}

		if (st->item != NULL && st->media == media && st->serial == serial
		 && wcscmp (st->label, label) == 0)
			continue; /* unchanged */

		enum disc_kind kind = media ? ProbeDisc (root) : DISC_NONE;
		input_item_t *item = CreateItem ('A' + d, kind, label);
		if (item == NULL)
			continue; /* try again next time */

		if (st->item != NULL)
			RemoveDrive (sd, st);

		st->item = item;
		st->media = media;
		st->serial = serial;
		wcscpy (st->label, label);

		msg_Dbg (sd, "adding %s (%s)", item->psz_uri, item->psz_name);
		services_discovery_AddItem (sd, item);
	}
}

static void *Run (void *data)
{
	services_discovery_t *sd = data;

	/* Do not pop up "There is no disc in the drive" dialogs. */
	BOOL (WINAPI *SetThreadErrorModeFn)(DWORD, DWORD *) =
		(BOOL (WINAPI *)(DWORD, DWORD *))(void (*)(void))
			GetProcAddress (GetModuleHandleW (L"kernel32.dll"),
							"SetThreadErrorMode");
	if (SetThreadErrorModeFn != NULL)
		SetThreadErrorModeFn (SEM_FAILCRITICALERRORS, NULL);

	for (;;)
	{
		int canc = vlc_savecancel ();
		Scan (sd);
		vlc_restorecancel (canc);

		msleep (DRIVE_POLL_INTERVAL);
	}
	vlc_assert_unreachable ();
}

/**
 * Probes and initializes.
 */
static int Open (vlc_object_t *obj)
{
	services_discovery_t *sd = (services_discovery_t *)obj;
	services_discovery_sys_t *sys = calloc (1, sizeof (*sys));
	if (unlikely(sys == NULL))
		return VLC_ENOMEM;

	sd->description = _("Discs");
	sd->p_sys = sys;

	if (vlc_clone (&sys->thread, Run, sd, VLC_THREAD_PRIORITY_LOW))
	{
		free (sys);
		return VLC_EGENERIC;
	}
	return VLC_SUCCESS;
}

static void Close (vlc_object_t *obj)
{
	services_discovery_t *sd = (services_discovery_t *)obj;
	services_discovery_sys_t *sys = sd->p_sys;

	vlc_cancel (sys->thread);
	vlc_join (sys->thread, NULL);

	for (unsigned d = 0; d < ARRAY_SIZE(sys->drives); d++)
		if (sys->drives[d].item != NULL)
			input_item_Release (sys->drives[d].item);
	free (sys);
}
