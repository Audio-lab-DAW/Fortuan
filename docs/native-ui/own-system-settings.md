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
- Speed: 50 = as it is, 0 = a quarter, 100 = four times. The acceleration is worked out from the finger's real speed (mm a second),
  evened out over 15 ms; the curves are in `fnAccel` (input_shared.h), and Settings draws the same function. They are our own, the Mac
  one too: made by feel, not measured. "Linux" is libinput's own. While Live is on another kind can be used (Two speeds).
- Three fingers grab is libinput's own three-finger drag. X's driver (1.5.0) has no switch for it, one reason for fortuan-input.so. The
  key TOUCH_GRAB says it to the desktops: they slide with four fingers then, with three when it is off (os-desktops).
- The trackpad rests only while a text field has the keys: otherwise the keys play notes, and nothing may be blocked.
- Glide after a flick (`platform/linux/glide.h`): X says nothing about lifted fingers, so 40 ms without movement count as lifted. It is
  given on as momentum scrolling, which dials and faders leave alone as on the Mac.

## Double letters
A worn or dirty butterfly key opens and closes twice. Two signs: the same key again within 40 ms of its last press (the rule of
Unshaky, MIT; its idea, not its code), or within 20 ms of being let go. Such a press and its release never reach X. Off by default;
counted also while off, so that Settings can say which keys do it. A key with 20 counted gets half as long again. A letter that never
arrives cannot be brought back.

## Fans
Only the lowest speed is ever raised: the Mac's own chip still turns them up when it gets hot. Normal = the chip alone, High = never
below 60 %. Live raises them beforehand (Quiet 20 %, Normal 35 %); `fortuan-fans.path` watches what Fortuan says to fortuan-pace
(`/run/fortuan/pace.d/say`). Quiet also writes PACE=quiet, a cooler processor. The percentages are guesses until the MacBook is measured.

## Checks
`test/input_test.sh` (a pretended libinput), `test/settings_test.sh` (pretended folders), `fortuan_native_os_test` (the page, what X and
the tool hear, the glide), `start_test.py --only start` (the real X in a virtual machine).
