# VLC 3.0.24 – Windows fixes (AzzureSkyy/vlc, branch `3.0.24-fixes`)

This branch is VLC **3.0.24** with a few Windows fixes and features on top.
Every change is its own commit, so each one can be reviewed, reverted or
sent upstream separately. The last commit only adds this README, the
GitHub Actions build and the patch installer. It isn't meant for upstream.

**Download:** `vlc-3.0-patch-fixes-win64.exe` from the
[Releases](https://github.com/AzzureSkyy/vlc/releases) page installs the
fixes into an existing VLC 3.0.x (64-bit), see
[Patch installer](#patch-installer). The release also has the patches
(`git format-patch`) and this README.

**Where to find what.** The fork's main page opens on this branch
(`3.0.24-fixes`, the default branch) and shows a short overview
(`.github/README.md`). `master` and the other branches are VideoLAN's code
and unrelated work; nothing of the fixes is there:

| What | Where |
|------|-------|
| Installer, patches, this README | [Latest release](https://github.com/AzzureSkyy/vlc/releases/latest) |
| Source of the fixes, the installer and the CI | Branch [`3.0.24-fixes`](https://github.com/AzzureSkyy/vlc/tree/3.0.24-fixes) |
| This README | [`README-FIXES.md`](https://github.com/AzzureSkyy/vlc/blob/3.0.24-fixes/README-FIXES.md) on that branch |
| Builds of every push | [Actions](https://github.com/AzzureSkyy/vlc/actions) (artifacts `vlc-3.0.24-patched-plugins-win64` and `vlc-3.0-patch-fixes-win64`) |

The installer isn't code-signed, so SmartScreen or an antivirus may warn
about it. Compare its SHA-256 with the `.sha256` file of the release. It
works with any VLC 3.0.x (64-bit), not only 3.0.24.

| # | Commit | Area | Plugin(s) rebuilt |
|---|--------|------|-------------------|
| 1 | avcodec: directx_va: size the internal pool for the pictures held by the vout | Blu-ray/DVD seek freeze | `codec\libd3d11va_plugin.dll`, `codec\libdxva2_plugin.dll` |
| 2 | avcodec: video: recover from hardware surface exhaustion | Blu-ray/DVD seek freeze | `codec\libavcodec_plugin.dll` |
| 3 | avcodec: video: don't probe hardware formats with avcodec-hw=none | Blu-ray playlist changes | `codec\libavcodec_plugin.dll` |
| 4 | qt: win32: use the user's message font as the application font | High DPI text | `gui\libqt_plugin.dll` |
| 5 | qt: playlist: follow application font changes and fix the zoom | High DPI text, playlist zoom | `gui\libqt_plugin.dll` |
| 6 | qt: playlist: pick up the files added to the folders of the playlist | Playlist folder auto-refresh | `gui\libqt_plugin.dll` |
| 7 | windrive: open video and audio discs directly, follow disc changes | Devices > Discs | `services_discovery\libwindrive_plugin.dll` |

---

## 1–3. Picture freezes or goes black after seeking (audio keeps playing)

**Symptom:** a 4K HEVC Blu-ray with hardware decoding (D3D11VA/DXVA2, on
NVIDIA for example) stops updating the picture after 4 or 5 seeks with the
slider. You get the last frame or a black screen while audio keeps playing.
The BD-J menu background video can die the same way, leaving the menu
graphics on a black plane. Refs upstream #26095 and #27727.

**Root cause:** when the decoder can't use the vout picture pool (always
the case on NVIDIA, see `CanUseVoutPool`), `directx_va` sizes its own
surface pool for the decoder alone. The video output holds more pictures
than that (its display queue plus held pictures). Then:

1. `va_pool_Get()` times out.
2. libavcodec returns `ENOMEM`.
3. The decoder switches to `VLCDEC_ECRITICAL` and stays there until the
   input restarts.

**Fixes:**
- **directx_va** sizes the internal pool for the surfaces the vout can
  hold as well.
- **avcodec/video.c** recovers from surface exhaustion (flush and continue,
  with a bounded number of retries) instead of failing permanently.
- **avcodec/video.c** no longer probes hardware formats when
  `avcodec-hw=none`. Before, it recreated the vout three times on every
  Blu-ray playlist change.

**Tested:**
- 15/15 random seeks with D3D11VA on an RTX 5090 Laptop GPU, with no pool
  exhaustion.
- 4/4 seeks with software decoding, with only one vout created.

## 4–5. Tiny, unreadable text on high DPI screens

**Symptom:** at 3840×2160 with 250% scaling, the menus and sidebar look
right. The playlist, media library, sub-panels and preferences use a font
of about 3 pt.

**Root cause:** Qt 5.6 builds the default application font from
`DEFAULT_GUI_FONT`. That's a fixed 8 pt @ 96 DPI font that's never scaled,
and Qt converts it with the screen DPI.

**Fixes:**
- The application font becomes the user's Windows message font.
  - It's read DPI-independently through `SystemParametersInfoForDpi(…, 96)`
	when that's available, with a fallback for older Windows versions.
  - It includes the Windows "Text size" accessibility setting.
  - It's re-applied automatically on `WM_SETTINGCHANGE`,
	`WM_DISPLAYCHANGE` and `WM_DPICHANGED`. Changing the scaling, the
	monitor or the text size adjusts the whole app without a restart.
- The playlist view's font follows application font changes. It used to
  copy the font once.
- **Ctrl + mouse wheel** zoom in the playlist works and persists now. It
  never accumulated or saved because `PLModel::data()` returns nothing for
  the root index.

## 6. Playlist folders refresh automatically

**Before:** when you drag a folder (or use *Open Folder* or the command
line) into the playlist, VLC lists its content once. Files copied into the
folder later never appear, so you had to add them by hand.

**Now:** VLC remembers every local folder added to the playlist (or the
media library), subfolders included, and lists each one again
periodically.

How the refresh works:
- New files appear in the playlist **next to their siblings, in folder
  order**.
- Listings run one folder at a time through the preparser. They use the
  same ignored extensions, hidden-file setting and sorting as the original
  listing. Subtitles next to a new video are attached to it.
- A newly created subfolder is added and expanded, then watched too.
- Anything you **removed from the playlist is not added back**.
- Nothing is ever removed, even when files are deleted on disk.
- A folder stops being watched once its content leaves the playlist, for
  example when you clear the playlist.

**Setting:** *Tools › Preferences › All (Show settings) › Interface › Main
interfaces › Qt › "Refresh added folders (seconds)"*, i.e. option
`qt-folder-refresh`. The default is 30 seconds; `0` turns the feature off.
From the command line: `vlc --qt-folder-refresh=10`.

**Limitations:**
- Only local `file://` folders are watched.
- Watching lasts for the session. Folders already in the playlist when
  VLC starts (command line, Explorer's *Play with VLC*, media library) are
  picked up as long as they are still listed as a folder. A saved playlist
  only keeps the files of an expanded folder, so re-add the folder to watch
  it again.

## 7. Devices › Discs plays DVDs and Blu-rays directly

**Before:** the *Discs* entry in the playlist sidebar listed every optical
drive once, at startup, as `file:///D:/`. Activating a Blu-ray showed the
disc's **folder structure** instead of playing it, because the bluray
module only probes image files and block devices for `file://`.
Inserting or ejecting a disc wasn't reflected either.

**Now:**
- A background thread checks the drives every 2 seconds, which is cheap.
  It only reads the volume label and serial number, and reads the disc
  only when it changes.
- Each disc is identified and given the same MRL the *Open Disc* dialog
  uses:

  | Disc | Detected by | Opens as | Listed as |
  |------|-------------|----------|-----------|
  | Blu-ray / UHD Blu-ray / AVCHD | `BDMV\index.bdmv` | `bluray:///D:/` (menus, AACS via KEYDB) | `Blu-ray: LABEL (D:)` |
  | DVD-Video | `VIDEO_TS\VIDEO_TS.IFO` | `dvd:///D:/` (menus) | `DVD: LABEL (D:)` |
  | Audio CD | `Track01.cda` | `cdda:///D:/` (track list) | `Audio CD (D:)` |
  | Data disc (documents, files) | anything else | `file:///D:/` (folder view, as before) | `LABEL (D:)` |
  | Empty drive | — | — | `D: (No disc)` |

- Inserting, ejecting or swapping a disc updates the list within about
  2 seconds.
- Windows "There is no disc in the drive" pop-ups are suppressed for the
  polling thread.

---

## Known limitation (libbluray, not VLC)

Some BD-J menus show their graphics over a **black background**. libbluray
(1.4.1 and master) doesn't implement
`HStillImageBackgroundConfiguration.displayImage()`, so a BD-J still-image
backdrop is never drawn. To confirm it, set:
- `BD_DEBUG_MASK=0x2800`
- `BD_DEBUG_FILE=<path>`

Then look for
`UNIMPLEMENTED: HStillImageBackgroundConfiguration.displayImage()` in the
log.

## Other changes made along the way (configuration, not code)

These were made on the test machine (Windows 11, RTX 5090 Laptop + Intel
Arc iGPU, 3840×2160 at 250%) while diagnosing the issues above. They live
in the user profile or the registry, not in this branch.

### High DPI: removed the old blurry workaround

- Removed the user environment variables `QT_SCREEN_SCALE_FACTORS=1.0` and
  `QT_AUTO_SCREEN_SCALE_FACTOR=0`. Without them, Qt runs per-monitor DPI
  aware.
- Removed the compatibility layer `~ GDIDPISCALING DPIUNAWARE` on
  `vlc.exe`
  (`HKCU\Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers`).
  It made Windows bitmap-stretch VLC: the size was right but the text was
  blurry.
- With those gone, the menus and sidebar were crisp, but the list/panel
  contents and the preferences were tiny. Fixes 4–5 handle that properly.
- Investigated and rejected:
  - Qt 5.6.3 ignores `QT_FONT_DPI` and `QT_SCALE_FACTOR_ROUNDING_POLICY`.
  - `QT_SCALE_FACTOR` scales everything, so the menus become oversized.

### Blu-ray seek freeze: decoder setting

- `avcodec-hw=none` (*Preferences › Input / Codecs › Hardware-accelerated
  decoding: Disable*). Before the code fix, this was the workaround: with
  software decoding the picture never froze. After fixes 1–3 it remains
  the most robust choice for UHD Blu-ray. Fix 3 makes it cheaper, since no
  hardware probing happens and only one vout is created. D3D11VA
  (`avcodec-hw=d3d11va`) also works with fixes 1–2.
- Original `vlcrc` backed up before the change.

### Blu-ray / UHD Blu-ray decryption and menus

- AACS keys: `%APPDATA%\aacs\KEYDB.cfg`, read by libaacs.
- MakeMKV 2.1.0 upgraded with its licence kept. Its `libmmbd64.dll`
  (LibreDrive/libmmbd backend) was copied next to `vlc.exe` for UHD
  discs. Verified: "Disc is using AACS → successfully opened".
- BD-J (Java) menus: VLC's `libbluray-j2se-1.4.1.jar` with a 64-bit Java 8
  runtime (found through the registry). The `bluray-menu` option is on
  (default).
- `bluray-region=A` and `disc-caching=2000` (ms).

### Interface and playback preferences (`%APPDATA%\vlc\vlcrc`)

| Setting | Value | Purpose |
|---------|-------|---------|
| `qt-dark-palette` | `1` | Dark mode (VLC orange accents kept) |
| `vout` | `direct3d11` | Direct3D 11 video output (HDR capable) |
| `d3d11-upscale-mode` | `linear` | Upscaling filter |
| `avcodec-hw` | `none` | See above |
| `avcodec-skiploopfilter` | `0` | Never skip the deblocking filter (quality) |
| `audio-filter` / `equalizer-*` | equalizer, preamp 10 dB, bands `-12 -6 0 -1 0 0 1.5 1.5 0 0` | Home-theater style tuning |
| `qt-max-volume` | `100` | No over-amplification |
| `qt-continue` | `1` | Ask to resume where playback stopped |
| `qt-video-autoresize` | `0` | Don't resize the window to the video |
| `one-instance` | `1` | Open files in the running VLC |
| `metadata-network-access` | `0` | No online metadata lookups |
| `file-caching` / `disc-caching` | `300` / `2000` ms | |
| `repeat` | `0` | |
| `qt-updates-notif` / `qt-updates-days` | `0` / `0` | No VLC update check: VLC stays on 3.0.24, fixes are installed with the patch installer |

### Graphics driver settings that affect VLC

- NVIDIA driver 621.47 installed without the NVIDIA App.
- VLC set to the high-performance GPU (Windows graphics settings).
- G-SYNC Compatible on for windowed and full screen; Windows VRR on.
- HDR monitor: SDR content brightness 240 nits.

### Patched plugins installed locally

- Installed with the patch installer into
  `C:\Program Files\VideoLAN\VLC\`. It shows as "VLC patch fixes for VLC
  media player" in Settings › Apps, and the official plugins are kept in
  `C:\Program Files\VideoLAN\VLC\patch-fixes\original\`.
- A VLC update (or reinstall) overwrites the fixed plugins. Run the
  installer again afterwards.

## Building

`.github/workflows/win64-plugins.yml` builds the branch with the official
VideoLAN Docker image and prebuilt contribs
(`registry.videolan.org/vlc-debian-win64-3.0`,
`extras/package/win32/build.sh -r -l -p -i none -a x86_64`). It publishes
the rebuilt plugins as the artifact `vlc-3.0.24-patched-plugins-win64`,
with a `SHA256SUMS` and `COMMITS` file. A second job turns them into the
patch installer (artifact `vlc-3.0-patch-fixes-win64`), with
`extras/package/win32/patch-installer/build-installer.sh` and NSIS. The
same script builds it locally (Linux or WSL, `makensis` installed):

```sh
sh extras/package/win32/patch-installer/build-installer.sh <artifact dir> <output dir> [build number]
```

Every DLL under `<artifact dir>/plugins/` goes into the installer, so the
list of fixed plugins only lives in the workflow.

## Patch installer

`vlc-3.0-patch-fixes-win64.exe` fixes an existing VLC; it doesn't install
VLC itself. It isn't tied to one VLC release:

- **Any VLC 3.0.x, 64-bit.** The plugins are built from 3.0.24, but all
  3.0 releases share the same plugin interface. Tested on 3.0.11, 3.0.20
  and 3.0.24. VLC 4 (different plugin interface) and 32-bit VLC are
  refused.
- **Checked after installing.** The installer rebuilds the plugin cache
  with `vlc-cache-gen`, which only lists the plugins VLC could load. A
  fixed plugin that doesn't load with that VLC (for example a missing
  libvlccore function in an old release) is replaced by the user's plugin
  again, and the installer says which fixes were left out.
- **Your plugins are backed up, not bundled.** Before replacing a plugin,
  the installer copies the one in place to `<VLC>\patch-fixes\original\`.
  Uninstalling (Settings › Apps › "VLC patch fixes for VLC media player",
  or `<VLC>\patch-fixes\uninstall.exe`) copies them back and rebuilds the
  cache. If VLC was updated in between, its plugins are already its own
  and nothing is copied back.
- **Installed or portable VLC.** The installed VLC is found in the
  registry. Choose another folder on the folder page, or run
  `vlc-3.0-patch-fixes-win64.exe /S /D=C:\path\to\vlc` for a portable
  VLC (`/D=` must come last). A portable VLC isn't listed in Settings ›
  Apps; uninstall it with its `patch-fixes\uninstall.exe`.
- **VLC must be closed.** The installer and the uninstaller wait for it
  (silent mode: they exit with code 2).
- `/S` installs or uninstalls silently. Running a newer installer over an
  older one keeps the original backup.

The installer isn't code-signed, so SmartScreen or an antivirus may warn
about it. Its SHA-256 is next to it on the release page.

### Updates

VLC's own update check is turned off (see the vlcrc table above), so VLC
stays on the version the fixes were installed into. New fixes are published
as a new release with a higher build number (Settings › Apps shows the
installed one as `3.0.24-fixes.<build>`): run the new installer over the
old one. After updating or reinstalling VLC itself, run the installer
again.

To publish a release, download the installer artifact of a successful run
and attach it, with the patches, to a GitHub release:
`gh release create patch-fixes-<build> vlc-3.0-patch-fixes-win64.exe* patches.zip README-FIXES.md --target 3.0.24-fixes`.

### Without the installer

1. Close VLC.
2. Back up the DLLs listed in the table at the top.
3. Copy the artifact's `plugins\…` files over `<VLC>\plugins\…`.
4. Refresh the plugin cache:
   `"<VLC>\vlc-cache-gen.exe" "<VLC>\plugins"`

To roll back, copy the backed up DLLs back and run `vlc-cache-gen` again.

## Sending upstream

Commits 1–7 apply on the VideoLAN `3.0.x` branch. Generate them with
`git format-patch 3.0.24..HEAD~1`, then open a merge request on
<https://code.videolan.org/videolan/vlc> targeting `3.0.x`. Commits 6 and 7
are features, so they may be redirected to `master` (VLC 4).
