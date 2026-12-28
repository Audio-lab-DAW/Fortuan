# Fortuan Native on Fortuan OS: files, drives and plug-ins

Fortuan OS (tools/own-system) has no desktop, so Fortuan is its own file manager there. Picked on 26 Dec 2026 (FL2 FT1 SV2 FM3
FU2 FS1 FD2 SH2 FB2 VK2 PG3 PM2 PC2 PS2). The app's part is `native/app/os/` (Linux only, library `fn_os`), switched on by
`FORTUAN_SYSTEM`; the system's part is `tools/own-system/system/usr/lib/fortuan-system/` (drives, share, phone-page, plugins).

## Folders
`~/Songs`, `Samples`, `Recordings`, `Exports`, `Plug-ins`: made at every start if they are missing. `~/.vst3`, `~/.clap` and `~/.lv2` are
links to Plug-ins, so the plug-in scanner needs no setting. Everything lies in the system's data folder and survives updates.

## Drives
- udev starts `fortuan-drive@<part>`; `drives add` decides, mounts at `/media/<name>` and writes `/run/fortuan/drives/<part>.json`.
  `os::Drives` sleeps on that folder (inotify, one thread).
- Opened: parts of outside drives, and `FORTUANSWAP` inside. Never: macOS, Recovery, start parts, any other inside part.
- Written: exFAT, FAT. Read only: Mac OS Extended, NTFS, ext4, discs, and APFS as a test (`programs/fortuan-apfs.c` on
  libfsapfs, without root rights; no encrypted ones).
- `drives eject` runs as root through sudo and closes the whole drive.
- The card is a notice with buttons (`System::card`). In Live or while recording it waits.

## Files window (os/files_window.*, os/file_list.*)
This system at the left, a drive or the shared part at the right. Folders are read on a thread. A plug-in copied here always goes
to Plug-ins. Copying (`os::Copier`): one thread, `name.part` beside its place, fsync, then renamed. A taken name gets a number.
A song on the shared part is copied to Songs before it opens: two systems never work on one file.

## Opening and saving (os/ask.*)
Every file window of the app goes through `Host::openFileDialog`, `openFolderDialog` and `saveFileDialog`; on Fortuan OS those are
`os::askPlace`. A mix starts in Exports, a song in Songs.

## Second copy
Setting `os.second` = the drive's id. After four quiet seconds in Songs, or when the drive comes, changed songs go to
`Fortuan second copy/Songs` on it. Nothing is deleted there. Never in Live or while recording.

## Another Mac, a phone (os/share.cpp)
A network cable is used only once sharing or the shelf asks for a network (`share net`), like Wi-Fi; the line to the Mac's T1 chip is never touched.
`share on` starts Samba (SMB3, one user, a password kept for this computer) with Avahi, and `phone-page` on port 8080: an address
with six random letters that takes files and shows nothing. Both see only the five folders, at the lowest priority. Off at every
start, and Live switches it off.

## Plug-ins
- `plugins add`: .vst3, .clap and .lv2, also out of .zip, .tar.* and .deb; the file itself says which computer it is for.
- `plugins get`: the shelf (list in the tool). The newest release is asked from its maker's page on GitHub, and the file must have
  the checksum published there.
- `plugins windows on`: Wine 9.0 (Ubuntu 24.04's packages) and yabridge 5.1.1, each with a pinned checksum, into `~/.local/share/fortuan-windows`. A test: yellow in the lists.
- Kept apart, and recordings that stand in: [plugins.md](plugins.md).

## Taken along from another computer (Ilja's pick TL3 TF2 TW2 TG2, 27 Dec 2026)
- On Mac, Windows and other Linux: `plugins.take`, the window Take to Fortuan OS (`rest/take_window.cpp`), all plug-ins or only the
  song's. How each one comes along is in `plugins/os_ways.txt` (compiled in, `plugins/os_ways.h`). "Get" opens the maker's page;
  the window itself never goes online.
- What goes along lies in `For Fortuan OS` on any place both systems open (`plugins/os_bag.*`): `Plug-ins`, `Songs`, `free.json`.
  On a Mac the shared part `/Volumes/FORTUANSWAP` is suggested.
- Fortuan OS looks there at its start and when a drive comes (`os/bag.cpp`) and shows a card: Bring in, Not now, Don't ask again.
  Never in Live or while recording.
- Free plug-ins on the list are offered only once "Offer free ones from my Mac" is on in Free plug-ins (`os.freeFromMac`, off by
  default), and it asks before it gets them.
- Not built yet: Windows installers (.exe), playable copies, sound prints, a second Mac over a cable.

## Checks
`fortuan_native_os_test` (the windows, with pretend drives), `tools/own-system/test/start_test.py --only files` (the real system in
a virtual machine, with a second computer beside it), `fortuan_native_play_test --plugins-apart`.
