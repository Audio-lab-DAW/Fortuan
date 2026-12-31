# Fortuan on Fortuan OS: Settings > System

Fortuan OS has no desktop, so what a computer's own settings are elsewhere is a page of Fortuan's. Ilja's pick of 27 Dec 2026
(PT3 AC3 AL2 SC2 PM2 TG2 PS2 KB2 LI1 QP2 ST3 WF2 BT3 SO3 HE3 BA2 SS2 LO2 TV3 FS3). The tab is in the schema only where
`FORTUAN_SYSTEM` is set (`frame/settings_schema.cpp`, ids `sys.`).

## Who does what
- `native/app/os/input.*`: the prefs are the truth. What a finger should feel at once goes into `/run/fortuan/input`, a small
  file in memory (`os/input_shared.h`, shared with C); a slider is felt while it moves. A second later `settings keep` copies it
  to `data/input`, and `prepare` puts it back at the next start, before X.
- `tools/own-system/programs/fortuan-input.c`: loaded into X (`LD_PRELOAD` in fortuan-session.service). It stands between X's
  driver and libinput and works on the events that come anyway: no program, no wake-ups, no delay. So the browser and every card
  follow it too. Without its file it changes nothing.
- `fortuan-system/settings` (root, through sudo): `put KEY VALUE` checks and writes one line of `data/settings.env` and does it at
  once. Another key: add it to the list there, to `etc/fortuan-system/settings.env` and to test/settings_test.sh.
- `fortuan-system/fans`: see Fans.

## Pointer
- "Mac" (the usual kind) is macOS's own: Apple's published rule (IOHIDFamily, IOHIDParametricAcceleration; written anew, their licence
  is not ours) with the curves macOS 13.7.8 gives for Ilja's MacBook Pro 14,3 and the mouse on it (`hidutil dump services`, 30 Dec 2026), report by
  report: `fnMacGain` in input_shared.h. Speed 50 is what a Mac comes with (tracking 0.6875), 100 its quickest (3). A mouse's 20 is macOS's
  slowest, which Ilja uses there; below it there is more. A Mac's point is one of Fortuan's points (`scale`).
- The other kinds: 50 = as it is, 0 = a quarter, 100 = four times, worked out from the finger's real speed (mm a second), evened out over
  15 ms (`fnAccel`, made by feel). Settings draws the same functions. "Linux" is libinput's own.
- Scrolling with two fingers has macOS's acceleration too (`fnScrollGain`, tracking 0.3125 at 50), so the browser has it as well. A mouse's
  wheel is not Apple's: a notch is 48 points. While Live is on another kind can be used (Two speeds).
- Three fingers grab is libinput's own three-finger drag. X's driver (1.5.0) has no switch for it, one reason for fortuan-input.so. The
  key TOUCH_GRAB says it to the desktops: they slide with four fingers then, with three when it is off (os-desktops).
- The trackpad rests only while a text field has the keys: otherwise the keys play notes, and nothing may be blocked.
- Glide after a flick (`platform/linux/glide.h`): X says nothing about lifted fingers, but libinput does, so fortuan-input.so counts it in
  the shared file with the fingers' speed, and counts touches, which stop a glide. It fades as WebKit has macOS's (0.975 every 8 ms, then
  through the scrolling's acceleration). It is given on as momentum scrolling, which dials and faders leave alone as on the Mac.
- Size (POINTER, in %) counts for Fortuan at once (`x11::cursorSize`) and for other programs from the next start (Xcursor.size). The
  shapes come from adwaita-icon-theme: without a theme X draws its old ones, 16 pixels on a sharp screen. Shaking: `platform/linux/shake.h`,
  four strokes of 45 points or more, each within 0.28 s; three times as big until 0.6 s after the last.
- Look, colour, edge, what is around it, finding and hiding (page "Pointer look"): pointers.md.


## Trackpad taps (`trackpad`, `drivers/trackpad.patch`)
The kernel's own driver leaves out the trackpad's motor, so a press gives no click, and the pressure. Ours is that driver with both
(applespi-haptic, changed). The keyboard runs through the same driver, hence the careful change-over: see the head of
`fortuan-system/trackpad`. TRACKPAD_TAPS=off (Settings) keeps the kernel's own from the next start on, and the taps rest at once.
- `/dev/fortuan-touch` (group input), described at the top of the patch. Read: a frame of 152 bytes for every report, up to 11 fingers
  with slot, place (0 to 65535), pressure (about 128 is a click) and size. Write 4 bytes: kind (0 tick, 1 click), strength, softness, 0;
  kind 2 with strength 0 lets the driver's own clicks rest until the file is closed, also by a crash.
- The pressure is not on the input device on purpose: libinput takes a firm finger for a palm then.
- There is one motor: every finger feels the same tap. Of two taps that come at once the stronger one is played.
- How fast the taps may follow each other on the 2017 MacBook, and how they feel, is not known yet.

## Double letters
A worn or dirty butterfly key opens and closes twice. Two signs: the same key again within 40 ms of its last press (the rule of
Unshaky, MIT; its idea, not its code), or within 20 ms of being let go. Such a press and its release never reach X. Off by default;
counted also while off, so that Settings can say which keys do it. A key with 20 counted gets half as long again. A letter that never
arrives cannot be brought back.

## Keys
A letter held in a text field offers its relatives (`os/accents.*`); it looks at keys before the app does and changes nothing where no
text is typed. The numbers go by the key's place, so they work on a French or Belgian keyboard too.

## Wi-Fi and Bluetooth (`radio`, `os/radio.*`)
nmcli and bluetoothctl behind one tool with JSON answers. A Wi-Fi password goes through a file only the user can read, never through a
command line. Wi-Fi is off at every start unless WIFI=on. Bluetooth headphones rest while Live is on unless they are in use; connected
ones are the ALSA device `bluealsa:DEV=<address>,PROFILE=a2dp` for the outputs window.

## Locked screen (`fortuan-lock`)
Only when asked (Control+Cmd+Q). It covers the screen and takes the keys; the song and controllers go on. Forgotten: switch off and on,
because it never locks at a start. It is against curious hands, not against somebody who takes the disk.

## Pictures and film (`fortuan-shot`)
Cmd+Shift+3 the screen, 4 a part, 5 film with the song's sound (again: stop). In Pictures; a picture is on the clipboard too. Not in Live.
The sound comes from `fortuan-eq`, which copies what it plays into a ring in memory only while a film runs.

## Battery care (`fortuan-battery`)
Writes the chip's own key BCLM (80 or 100). The chip remembers it, so the limit also counts in macOS and with the computer off.

## Second screen (`screens`, `fortuan-stage`, `os/screens.*`)
udev notes what is plugged in; Fortuan asks what it is for. In Live nothing is asked: it does what the last one was for, or stays dark.
The page for the stage is a small program that draws only when a line in `fortuan.stage` or the clock changes.

## First start and Start fresh (`os/first.*`)
Asked once, never in Live: four short pages (language, keyboard and place; Wi-Fi and Bluetooth; pointer and scrolling; what was found).
Everything is chosen already and counts at once. Settings > System > Computer opens it again. The keyboard comes from the Mac's own memory (`prev-lang:kbd`, for example `fr-BE:6`: a language and Apple's
number of the layout; only read). The place follows from the country, not where a country has several times. A guess never replaces
what somebody chose. Start fresh leaves a mark in `data/fresh`; the next start puts settings.env, networks and Bluetooth back as they came.

## Fans
Only the lowest speed is ever raised: the Mac's own chip still turns them up when it gets hot. Normal = the chip alone, High = never
below 60 %. Live raises them beforehand (Quiet 20 %, Normal 35 %); `fortuan-fans.path` watches what Fortuan says to fortuan-pace
(`/run/fortuan/pace.d/say`). Quiet also writes PACE=quiet, a cooler processor. The percentages are guesses until the MacBook is measured.

## Checks
`test/input_test.sh` (a pretended libinput), `test/settings_test.sh`, `radio_test.py`, `screens_test.sh`, `battery_test.c` (pretended folders and tools), `lock_test.sh`,
`shot_test.sh` (a pretended screen), `fortuan_native_os_test` (the page, what X and
the tool hear, the glide), `start_test.py --only start` (the real X in a virtual machine).
