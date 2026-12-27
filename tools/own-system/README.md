# Fortuan as its own system

A small Linux that starts straight into Fortuan: no desktop, no sleep, sound straight to the card. Ilja's pick of 26 December
2026: his 2017 15-inch MacBook Pro (MacBookPro14,3), Fortuan in its own part of the inside disk beside macOS, the Touch Bar
showing the song. Set-up it is made for: Ableton Push 1 and a Zoom AMS-24 over USB.

**State:** starts in a virtual machine, with Fortuan's Linux package in it; the installer was run there on a disk laid out
as a Mac's. **Never started on a real MacBook.** Nothing here writes to a disk by itself: the installer is started by the
person in front of the computer, from the stick, after two questions.

```
sudo tools/own-system/drivers/make.sh out                                    # the MacBook's sound and Touch Bar (2 min)
sudo DRIVERS=out/drivers.tar.zst tools/own-system/build.sh out [fortuan.deb] # out/fortuan-system.img (3 min)
tools/own-system/test/start_test.py out/fortuan-system.img shots --drivers   # starts it in QEMU, pictures in shots/
```

The workflow "Own system" does the same at GitHub and keeps the image with Fortuan in it as `Fortuan-OS-MacBook`
(`Fortuan-OS-MacBook.img.xz`). It takes the driver pack from the branch `own-system-drivers` (checksum in `versions.env`)
and compiles no outside code.

## Onto the MacBook

1. Back up the Mac (Time Machine).
2. In macOS: Disk Utility, View > Show All Devices, the inside disk, Partition, +, Add Partition. Name `FORTUAN`, format
   MS-DOS (FAT), 40 GB or more. macOS shrinks itself for it; nothing of Fortuan runs yet.
3. Write `Fortuan-OS-MacBook.img.xz` to a USB stick of 4 GB or more (balenaEtcher takes the file as it is).
4. Start from the stick: hold Option while switching on, choose "EFI Boot". Everything runs from the stick now and nothing
   on the Mac is changed. Try it: sound, Push, Zoom, Touch Bar. Songs made now are kept on the stick.
5. Power button > More > Install on this MacBook.

`fortuan-system/install` only writes to the part named FORTUAN, and only while it is empty. It makes two parts of it (a
start part and Fortuan's own) by changing two lines of the disk's list of parts: FORTUAN's and one empty line. It refuses
when there is no such part, more than one, files in it, a Boot Camp disk, or a low battery. It never writes the Mac's own
start part (the Touch Bar chip's software lives in `EFI/APPLE/EMBEDDEDOS`), macOS, or the Mac's start settings: the system
mounts those settings read-only. It saves the list of parts first, compares all of it afterwards and puts the saved one
back if anything else came out different. It marks every part that stays before and after.

After that the Mac starts macOS as before. Fortuan starts with Option held, "EFI Boot"; with Control held while choosing,
it becomes the one that starts by itself. A stick with a newer system offers "Update" there (songs stay).
To take Fortuan away again: in macOS's Disk Utility remove its two parts with the minus button.

## On the release page

Run the workflow "Own system" by hand on `main` with `release_tag` (a tag, or `latest`): when every check has passed, it puts
`Fortuan-OS-MacBook.img.xz` on that release and writes the page's table again. A new release needs a new run. It is a test
build: Ilja chose on 26 December 2026 to publish it before its first start on a real MacBook.

It is made from Ubuntu's packages, changed, and is not Ubuntu nor approved by Canonical; it calls itself Fortuan OS.
Canonical's policy asks for more than another name (every package compiled again), which this is not: moving to Debian would settle that.

Sources and licences: Fortuan is GPL-3.0-or-later, this repository. Everything from Ubuntu is unchanged, its sources are at
snapshot.ubuntu.com at the moment in `versions.env`, and each package's licence is in the image under `/usr/share/doc`. The
drivers are davidjo/snd_hda_macbookpro (GPL-2.0) and standardagents/t1bridge (MIT, its kernel modules GPL-2.0), at the commits
in `versions.env`, built by `drivers/make.sh`. Nothing of Apple's or Broadcom's is in the image.

## What is in it

| Part | What |
|---|---|
| Base | Ubuntu 26.04 packages as they were at one fixed moment (`versions.env`), Ubuntu's own real-time kernel |
| Start | systemd-boot, the cartouche on a dark ground, then X with one window. Hold the space bar while starting for the start menu: Fortuan with the text of what happens while it starts, Fortuan with a simple picture (no graphics driver, for a screen that stays dark), and "Repair", a terminal |
| Disk | a start part (FAT) and one more part: `system/a.squashfs` (locked, never changed while running; `b` is the place for the next version) and `data/` (songs, settings, Wi-Fi, logs). Everything else a program writes is gone after switching off |
| Sound | the USB card is the default while it is plugged in, otherwise the computer's own; again whenever a card comes or goes (`sound`). The default always has a recording side too (the USB card's inputs, else the inside card's, else silence): a default that cannot be opened for recording counts as broken for many programs. Fortuan (since 1.863) follows the default by itself: pulled, it plays on the inside card within half a second, and back on the USB card when that returns. Fortuan is started only once the inside sound chip's card is there and the default is chosen. USB and sound interrupts at real-time priority 80, Fortuan's sound thread at 60 |
| No sleep | every way to sleep is masked, `nohibernate`, lid and power key do nothing by themselves |
| Forgotten | after 30 minutes without use the screen goes dark (`DARK_AFTER` in `data/settings.env`); sound and controllers go on. Playing or recording holds that back (Fortuan's `keepAwake`), a note or a knob brings the picture back. Dark and the battery at 4 %: it switches off cleanly. In use: never |
| Power button | asks: Switch off, Restart, Restart Fortuan (it saves, ends and starts again; ended hard after 10 s if it hangs), More, Go on. More: Wi-Fi, Install on this MacBook (from a stick), Stage check, About this system. The same menu stands there when Fortuan was closed |
| Notice | a small pill in the top right corner, drawn by `fortuan-awake`, that clicks go through: the charger is out (in full for 10 s, then only the percent, until the charger is back), the battery is at 15 % or less (red), a USB sound card that was there is unplugged (red), the processor was slowed down by heat in the last half minute. Nothing else is ever shown there. The power button's menu has three lines: where the sound goes, battery, heat |
| Touch Bar | Fortuan draws it (docs/native-ui/touch-bar.md): Esc, Play, Record, the page that belongs to what is open (song, volumes, parts, device, presets, stage, notes), volume and brightness; with Fn buttons for Fortuan and, one touch on, F1 to F12. Before Fortuan is there and after it ended, T1Bridge's own keys stand there (`t1-touchbar.service`) |
| Wi-Fi | off at every start until it is asked for in the menu (`WIFI=on` in `data/settings.env` keeps it on) |
| Stage check | two minutes beside the running Fortuan: how late a real-time thread wakes that wants to wake every millisecond, the hottest part, how often heat slowed the processor. In plain words, kept in `~/stage-check.txt` |
| Session log | `~/session.log`: when the system started, with which sound card, and whenever Fortuan ended |
| MacBook | sound (CS8409, davidjo), Touch Bar (T1Bridge, standardagents), Wi-Fi (`wifi-file.sh`) |

`fortuan-system/report` writes what works on a computer to `data/report.json` 20 s after every start; nothing leaves the computer.

## What Fortuan has to do itself (not there yet)

- `FORTUAN_SYSTEM=1` in the environment says that it runs here: offer Switch off, Restart and Wi-Fi (`/usr/lib/fortuan-system/menu`), leave out sleep.
- Say on its own screen what the notice in the corner says now (battery low, sound card unplugged), in its own look.

## Not known until it runs on the MacBook

Speakers, Touch Bar, Wi-Fi, trackpad and keyboard, the lid, battery level, the picture on the Radeon, heat, and how small the
sound buffer can go. The drivers load on this kernel in the virtual machine, which has none of those parts. T1Bridge calls
the MacBookPro14,3 only partly confirmed. The camera and Touch ID are left out on purpose.

The Mac's start part holds the T1 chip's own software (`EFI/APPLE/EMBEDDEDOS`). Nothing may ever format it or write to it:
without it the Touch Bar stays dark in macOS too. The check of the installer compares it byte for byte.

Also not known: whether the Mac's own start chooser shows the stick and the installed start part (a virtual machine has
other firmware), and whether Disk Utility names and formats the new part exactly as the installer expects. If it does
not, the installer says so and changes nothing.
