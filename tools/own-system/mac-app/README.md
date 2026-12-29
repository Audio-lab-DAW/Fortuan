# Fortuan OS, the Mac app

Runs in macOS and finds a place for Fortuan OS: beside macOS, on an outside USB disk, or on a USB stick. `make_app.sh`
makes `Fortuan-OS-MacBook.pkg` from it. Apple's installer (`pkg/`) only puts the app on the Mac: it asks for no disk, says that this
is step 1 of 2, and opens the app, where the person chooses the place.

| Part | What it does |
| --- | --- |
| `Sources/DiskPlan` | Reads what macOS says about the disks and decides what may be touched. Changes nothing. Runs on Linux too. |
| `Sources/fortuan-os-disk` | The only program that changes a disk. Runs as administrator, from a folder only root can change. |
| `Sources/FortuanOSSetup` | The window: checks, place, room, download. Starts `fortuan-os-disk`. |

## Rules

1. What macOS does not say counts as no. Every refusal is in `Places.swift` and has a test.
2. The MacBook's own disk is changed only by Apple's `diskutil`. To make room, `apfs resizeContainer`: macOS gets smaller, new parts
   appear behind it: `FORTUANMAC` (2 GB, the files of `Fortuan-OS-MacBook.zip`), `FORTUAN` (where Fortuan OS moves in at its
   first start) and, from 32 GB on, `FORTUANSWAP` (8 GB, files for both systems). No raw writing there, not the Mac's own
   start part (EFI), no start-up settings. macOS keeps 25 GB free. `fortuan/first.txt` is written last: without it nothing
   moves in. If it stops after the parts are made, the window offers "Room for Fortuan", which only puts the files in again.
   A part `FORTUAN` of 15 GB or more that somebody made by hand in Disk Utility is taken too, in
   the formats MS-DOS (FAT), ExFAT and Mac OS Extended. The window warns once that everything in it is deleted. Then `diskutil
   eraseVolume` empties that one part and `diskutil splitPartition` divides it into the same three. Nobody has to empty it, and
   macOS's own hidden files (`.Trashes`, which macOS lets no program read) do not matter. A part that is in use stops it. macOS's part is not resized then.
3. Raw writing goes only to a whole outside USB disk. Time Machine disks, disks with macOS on them, Mac disks of the older
   format, Thunderbolt disks and sets of disks are refused.
4. The disk program gets a plan number made from what the person saw. It makes the number again from the disks at that
   moment, with the number the kernel gave the disk when it was plugged in. One difference and nothing is changed.
5. "Remove Fortuan OS" takes away only parts whose kind and name both say that they are Fortuan's, one by one, found by their own
   numbers, and never by force. Then macOS's part takes the room. One other part beside macOS, and it is not offered.
6. A stick gets its first megabyte last, after everything else was read back. A half-written stick does not look finished.

## Checks

- `swift test`: the rules, on made-up disks.
- `test/package.sh`: makes and installs the package, looks who owns it, puts a picture of every page into the log.
- `test/disk_images.sh [image]`: the disk program on disk images, also stopped or pulled halfway. It uses a trial build
  (`-DTRIAL`) that refuses every real disk; the shipped build refuses disk images.

What only a real MacBook shows: making room beside a running macOS, macOS's question about outside disks, and starting
from the stick.
