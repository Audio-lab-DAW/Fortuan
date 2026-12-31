#!/bin/bash
# Runs inside the build system: makes the drivers and the Touch Bar programs in /src into /out.
set -euo pipefail
KVER=$1; KDIR=/lib/modules/$KVER/build; BASE=${KVER%%-*}
MODS=/out/usr/lib/modules/$KVER/updates
mkdir -p "$MODS" /out/usr/lib/t1bridge
J=-j$(nproc)

echo "== MacBook sound (CS8409)"
# As in its own install script, without the parts that ask the running computer: the kernel's sound/hda with Apple's part added
cd /src/sound
rm -rf build; mkdir build
tar --strip-components=2 -xjf "/usr/src/linux-source-$BASE.tar.bz2" -C build "linux-source-$BASE/sound/hda"
cp makefiles/Makefile build/hda/Makefile
cp makefiles/Makefile_common build/hda/common/Makefile
cp makefiles/Makefile_codecs build/hda/codecs/Makefile
cp makefiles/Makefile_cirrus build/hda/codecs/cirrus/Makefile
for h in cirrus_apple patch_cirrus_boot84 patch_cirrus_new84 patch_cirrus_real84 patch_cirrus_hda_generic_copy patch_cirrus_real84_i2c; do
  cp patch_cirrus/$h.h build/hda/codecs/cirrus/
done
# The ceiling. This driver sets the four speaker amplifiers and the headphones to full loudness and has no volume; macOS's
# filters for the tweeters and its limits are missing on Linux. So full is 15 dB less here, whichever way a program opens
# the card (amplifiers and headphones: half a dB, 0.375, half and one dB a step). The volume above it is in fortuan-system/sound.
q=build/hda/codecs/cirrus/patch_cirrus_real84
sed -i -E 's/^( +cs_8409_setup_amp_max\(codec, 0x[67][24], )0x01,/\10x1f,/; s/^( +cs_8409_setup_amp_ssm3\(codec, 0x2[8ace], )0x48,/\10x70,/; s/^( +cs_8409_setup_amp_tas576\(codec, 0xd[8ace], )0xcf,/\10xb1,/' $q.h
sed -i -E 's/^( +cs_8409_vendor_i2cWrite\(codec, 0x90, 0x230[13], )0x0000,/\10x000f,/' ${q}_i2c.h
[ "$(grep -cE '^ +cs_8409_setup_amp_max\(codec, 0x(64|62|74|72), 0x1f,' $q.h)" = 4 ] && [ "$(grep -cE '^ +cs_8409_setup_amp_.*(0x01, 0x0|0x48,|0xcf,)' $q.h)" = 0 ] && [ "$(grep -cE '^ +cs_8409_vendor_i2cWrite\(codec, 0x90, 0x230[13], 0x000f,' ${q}_i2c.h)" = 2 ] || { echo "The ceiling did not go in"; exit 1; }
(cd build/hda && patch -s -p1 < ../../patch_cs8409.c.diff && patch -s -p1 < ../../patch_cs8409.h.diff)
make -s "$J" KERNELRELEASE="$KVER"
cp build/hda/codecs/cirrus/snd-hda-codec-cs8409.ko "$MODS/"

echo "== T1 chip (Touch Bar)"   # without its camera and fingerprint parts: Fortuan needs neither
cd /src/t1bridge
# fingers and pictures on threads of their own, no finger report lost (Ilja, 30 Dec 2026: "it cannot lag ever")
patch -s -p1 < touchbar.patch
for m in t1-cfgsel appletbdrm-t1; do make -s "$J" -C kernel/$m KDIR="$KDIR"; done
cp kernel/t1-cfgsel/t1_cfgsel.ko kernel/appletbdrm-t1/appletbdrm.ko "$MODS/"
cargo build -q --locked --offline --release -p t1-touchbar-hw --bin t1-touchbar-hw --features service
cargo build -q --locked --offline --release -p t1-touchbar --bin t1-touchbar
install -s target/release/t1-touchbar-hw target/release/t1-touchbar /out/usr/lib/t1bridge/

echo "== Trackpad and keyboard, with taps and pressure"   # beside the kernel's own, under its own name: fortuan-system/trackpad
cd /src/trackpad
patch -s -p1 < trackpad.patch
printf 'obj-m := applespi-tap.o\napplespi-tap-y := applespi.o\nccflags-y += -I$(src)\n' > Kbuild
make -s "$J" -C "$KDIR" M="$PWD" modules
cp applespi-tap.ko "$MODS/"

echo "== USB sound cards, with a short queue"
# The kernel's own driver hands up to twelve pieces of sound to the USB controller ahead of time, on top of the program's
# buffer, and a key waits behind them. usb-queue.patch adds a limit in time (etc/modprobe.d/fortuan.conf sets it)
mkdir -p /src/usb; tar --strip-components=3 -xjf "/usr/src/linux-source-$BASE.tar.bz2" -C /src/usb "linux-source-$BASE/sound/usb"
cd /src/usb
patch -s -p1 < ../usb-queue.patch
sed -i '/^obj-/d' Makefile; echo 'obj-m := snd-usb-audio.o' >> Makefile
make -s "$J" -C "$KDIR" M="$PWD" modules
cp snd-usb-audio.ko "$MODS/"

for m in "$MODS"/*.ko; do
  strip --strip-debug "$m"
  v=$(modinfo -F vermagic "$m"); [ "${v%% *}" = "$KVER" ] || { echo "$m is made for $v"; exit 1; }
done
ls -la "$MODS" /out/usr/lib/t1bridge
