# The MacBook driver pack of the Fortuan system

`drivers.tar.zst` is what `tools/own-system/drivers/make.sh` (branch own-system, later main) made for the 2017 15-inch
MacBook Pro (MacBookPro14,3) and Ubuntu's kernel 7.0.0-44-realtime. The workflow "Own system" takes it from here and
checks it against `DRIVERS_SHA` in `tools/own-system/versions.env`; it compiles no outside code itself.

| Part | Source, at exactly this commit | Licence |
| --- | --- | --- |
| `snd-hda-codec-cs8409.ko`, the MacBook's own speakers and microphone | https://github.com/davidjo/snd_hda_macbookpro at 1931615d723899f64b352e9e7ed2368c21c49728, with the kernel's own sound sources (linux 7.0.0-44.44, Ubuntu) | GPL-2.0 |
| `appletbdrm.ko`, `t1_cfgsel.ko`, `t1-touchbar`, `t1-touchbar-hw`, the Touch Bar | https://github.com/standardagents/t1bridge at 81cbdf81026a16e02f0bea74735c6b029a8ffae2 | MIT; its kernel modules GPL-2.0 |

No firmware of Apple or Broadcom is in it. This branch is never merged into main.

`drivers-2.tar.zst` (27 Dec 2026) is the same with the trackpad's driver beside it (applespi-tap.ko: taps and pressure,
`tools/own-system/drivers/trackpad.patch`). Which file a version takes is `DRIVERS_FILE` in its `versions.env`; the older
file stays for the versions that ask for it.

`drivers-3.tar.zst` (31 Dec 2026) is the same with the Touch Bar service changed (fingers and pictures on threads of their
own, `tools/own-system/drivers/touchbar.patch`).

`drivers-4.tar.zst` (31 Dec 2026) is the same with `snd-usb-audio.ko` beside it: the kernel's own USB sound driver from the
sources of linux 7.0.0-44.44 (Ubuntu, GPL-2.0-only), with a limit on the sound that waits at the USB controller
(`tools/own-system/drivers/usb-queue.patch`).
