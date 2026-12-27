#!/bin/bash
# The trackpad's driver and the way back from it, in a small virtual machine with a pretended MacBook trackpad:
#   sudo test/trackpad_test.sh <folder> <drivers.tar.zst or applespi-tap.ko>
# The folder gets a small system with the kernel, its headers and a compiler (about a minute, once). Without /dev/kvm the
# checks take about a minute. Run it after every change of drivers/trackpad.patch or `trackpad`, and for every new kernel. No part of the real MacBook is in it: how it feels, only that can tell.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); . "$HERE/../versions.env"; K=$KVER; KO=$(realpath "$2")
if [ ! -e "$1/boot/vmlinuz-$K" ]; then
  for s in "$SUITE" "$SUITE-updates" "$SUITE-security"; do echo "deb [signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg check-valid-until=no] https://snapshot.ubuntu.com/ubuntu/$SNAPSHOT $s main restricted universe"; done |
    mmdebstrap --mode=root --variant=apt --aptopt='APT::Install-Recommends "false"' --include="gcc,make,libc6-dev,kmod,acpica-tools,busybox-static,linux-headers-$K,linux-image-$K,linux-modules-$K" "$SUITE" "$1" - 2>&1 | tail -1
fi
R=$(realpath "$1")
W=$(mktemp -d); case "$KO" in *.zst) zstd -dc "$KO" | tar -C "$W" -xf - "usr/lib/modules/$K/updates/applespi-tap.ko"; KO=$W/usr/lib/modules/$K/updates/applespi-tap.ko ;; esac
mkdir -p "$R/t"; trap 'rm -rf "$W" "$R/t"' EXIT
cp "$HERE"/trackpad/* "$R/t/"; echo 'obj-m := pretend.o' > "$R/t/Kbuild"
mountpoint -q "$R/proc" || { mount -t proc proc "$R/proc"; trap 'umount "$R/proc"; rm -rf "$W" "$R/t"' EXIT; }
chroot "$R" sh -c "cd /t && make -s -C /lib/modules/$K/build M=/t modules && iasl -p pretend pretend.asl && gcc -Wall -O2 -static -o touch touch.c" > "$W/log" 2>&1 || { cat "$W/log"; exit 1; }
I=$W/in; mkdir -p "$I"/{proc,sys,dev,run,etc,tmp,usr/bin,usr/lib/fortuan-system,usr/lib/modules}
for d in bin sbin lib lib64; do [ -L "$R/$d" ] && ln -s "$(readlink "$R/$d")" "$I/$d"; done; mkdir -p "$I/usr/sbin" "$I/usr/lib64"; ln -sfn "$(readlink "$R/usr/sbin" || echo bin)" "$I/usr/sbin" 2>/dev/null || true
(cd "$R"; for p in usr/bin/bash usr/bin/kmod; do mkdir -p "$I/${p%/*}"; cp -L "$p" "$I/$p"; for l in $(chroot "$R" ldd "/$p" | grep -oE '/[^ ]+'); do mkdir -p "$I/$(dirname "$(realpath -s --relative-to=/ "$l")")"; cp -L ".$l" "$I$l"; done; done)
B=$(ls "$R"/usr/bin/busybox "$R"/bin/busybox 2>/dev/null | head -1); cp "$B" "$I/usr/bin/busybox"
for a in $("$B" --list); do [ -e "$I/usr/bin/$a" ] || ln -s busybox "$I/usr/bin/$a"; done
for a in modprobe insmod rmmod depmod; do ln -sfn kmod "$I/usr/bin/$a"; done
# what of systemd the script calls
printf '#!/bin/bash\n: > /run/ready\n' > "$I/usr/bin/systemd-notify"; printf '#!/bin/bash\nexit 0\n' > "$I/usr/bin/udevadm"; chmod +x "$I"/usr/bin/{systemd-notify,udevadm}
cp "$HERE"/../system/usr/lib/fortuan-system/{trackpad,settings} "$I/usr/lib/fortuan-system/"
M=usr/lib/modules/$K; mkdir -p "$I/$M/updates"; cp "$R/$M"/modules.{order,builtin,builtin.modinfo} "$I/$M/"
for m in applespi $(chroot "$R" modinfo -k "$K" -F depends applespi | tr , ' '); do f=$(cd "$R/$M" && find . -name "$(echo "$m" | sed 's,_,[_-],g').ko*" | head -1); [ -z "$f" ] || { mkdir -p "$I/$M/$(dirname "$f")"; cp "$R/$M/$f" "$I/$M/$f"; }; done
cp "$KO" "$I/$M/updates/"; depmod -b "$I/usr" "$K" 2>/dev/null || depmod -b "$I" "$K"
cp "$R/t/pretend.ko" "$R/t/touch" "$I/"; cp "$HERE/trackpad/inside.sh" "$I/init"; chmod +x "$I/init"
(cd "$I" && find . | "$B" cpio -o -H newc 2>/dev/null | gzip -1) > "$W/initrd"
A=; [ -w /dev/kvm ] && A="-enable-kvm -cpu host"
timeout 150 qemu-system-x86_64 ${A:--cpu max} -m 768 -smp 2 -display none -no-reboot -nic none -serial stdio -acpitable "file=$R/t/pretend.aml" \
  -kernel "$R/boot/vmlinuz-$K" -initrd "$W/initrd" -append "console=ttyS0 quiet loglevel=3 panic=-1 ${SHOW:+SHOW=1}" < /dev/null | tr -d '\r' | tee "$W/said" | grep -aE '^(GOOD|BAD)|BUG|WARN|Oops|rror|warn|Trace|^\[' || true
good=$(grep -ac '^GOOD' "$W/said" || true); bad=$(grep -ac '^BAD' "$W/said" || true)
grep -aq '^END' "$W/said" || { echo "It did not come to its end"; tail -40 "$W/said"; exit 1; }
echo "$good checks good, $bad bad"; [ "$bad" = 0 ]
