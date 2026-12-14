# VLC media player 3.0 – Windows fixes

Fixes for annoying problems of **VLC media player 3.0 on Windows
(64-bit)**, installed into the VLC you already have with one small
installer.

### [⬇ Download the patch installer (latest release)](https://github.com/AzzureSkyy/vlc/releases/latest)

Get `vlc-3.0-patch-fixes-win64.exe` from the release page, close VLC and
run it.

## What it fixes

- **Blu-ray / DVD:** the picture no longer freezes or goes black after
  seeking or skipping chapters while the audio keeps playing.
- **High DPI screens (4K, 150–300 % scaling):** readable interface and
  playlist text, and a working playlist zoom.
- **Playlist folders refresh:** files added to a folder of the playlist
  show up by themselves.
- **Devices › Discs:** clicking a DVD or Blu-ray plays it, instead of
  opening its folders.

## Good to know

- Works with **any VLC 3.0.x (64-bit)**, installed or portable. Tested on
  3.0.11, 3.0.20 and 3.0.24. VLC 4 and 32-bit VLC aren't supported.
- Each fix is checked after installing; one your VLC can't load is left
  out and your own plugin kept.
- Your settings aren't touched. Your original plugins are backed up and
  put back when you uninstall (Settings › Apps › "VLC patch fixes for VLC
  media player").
- After updating or reinstalling VLC, run the installer again. To get
  newer fixes, run a newer release over the old one.
- The installer isn't code-signed, so SmartScreen or an antivirus may
  warn. Compare it with the `.sha256` file of the release.

## More

- [README-FIXES.md](https://github.com/AzzureSkyy/vlc/blob/3.0.24-fixes/README-FIXES.md): every fix explained, how it was
  built and tested, silent install options.
- The fixes are the commits of this branch (`3.0.24-fixes`) on top of
  VLC 3.0.24, one commit per fix. They are also attached to each release
  as `git format-patch` files for VideoLAN.
- Each push is built by [GitHub Actions](https://github.com/AzzureSkyy/vlc/actions)
  with VideoLAN's own build image.

This is an unofficial build, not made by VideoLAN. VLC is free software
(GPL v2 or later). The official VLC is at <https://www.videolan.org/vlc/>,
its source at <https://code.videolan.org/videolan/vlc>. VLC's own README is
[README](https://github.com/AzzureSkyy/vlc/blob/3.0.24-fixes/README).
