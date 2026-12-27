#!/bin/sh
# /run/fortuan/disk    Fortuan's part of the disk (ext4): system/a.squashfs, system/b.squashfs, data/
# /run/fortuan/system  the locked system
# /run/fortuan/top     what programs change in it; gone after switching off
# Kept for good: data/ only (songs, settings, Wi-Fi, logs).
first=; getargbool 0 fortuan.first && first=1
id=$(getarg fortuan.disk=); [ -n "$id$first" ] || return 0
slot=$(getarg fortuan.system=); case "$slot" in a|b) ;; *) slot=a ;; esac
F=/run/fortuan; D=$F/disk; dev=/dev/disk/by-partuuid/$id
stop() {   # die would halt the computer; a new version on trial has to start again by itself, until its tries are used up
  if [ "$(getarg rd.emergency=)" = reboot ]; then warn "$1: starting again"; sync; systemctl --force --force reboot; sleep 5; echo b > /proc/sysrq-trigger; fi
  die "$1"
}
mkdir -p $D $F/system $F/top
if [ -n "$first" ]; then   # nothing is kept yet: data/ is in memory, the start part is only read
  id=$(tail -c +5 /sys/firmware/efi/efivars/LoaderDevicePartUUID-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f 2>/dev/null | tr -d '\000' | tr A-F a-f)
  mkdir -p $F/from; [ -n "$id" ] && mount -t vfat -o ro,umask=077 "/dev/disk/by-partuuid/$id" $F/from || stop "The start part does not open"
  mount -t tmpfs -o mode=0755,size=25% fortuan-disk $D; mkdir -p $D/system $D/data; mount --bind $F/from/system $D/system
else
  e2fsck -p "$dev" >/dev/null 2>&1
  mount -t ext4 -o noatime "$dev" $D || stop "Fortuan's part of the disk does not open"
fi
mount -t squashfs -o loop,ro "$D/system/$slot.squashfs" $F/system || stop "The system file $slot does not open"
mount -t tmpfs -o mode=0755,size=25% fortuan-top $F/top
mkdir -p $F/top/upper $F/top/work
chmod 0755 $F/top/upper
mount -t overlay -o lowerdir=$F/system,upperdir=$F/top/upper,workdir=$F/top/work fortuan "$NEWROOT" || stop "The system does not open"
keep() {  # <name in data/> <place in the system> <mode>
  if [ ! -d "$D/data/$1" ]; then mkdir -p "$D/data/$1"; chmod "$3" "$D/data/$1"; fi
  mkdir -p "$NEWROOT$2"; mount --bind "$D/data/$1" "$NEWROOT$2"
}
say() { command -v plymouth > /dev/null && plymouth display-message --text="$1|$2" 2>/dev/null; }   # the start screen's faint lines
say system "Fortuan OS $(sed 's/ .*//' "$F/system/etc/fortuan-system/version" 2>/dev/null), kernel $(uname -r)"
say disk "checked, $(df -k "$D" | awk 'NR == 2 { printf "%.1f GB", $4 / 1048576 }') free"
keep home /home 0755
[ -d "$D/data/home/fortuan" ] || { mkdir -p "$D/data/home/fortuan"; chown 1000:1000 "$D/data/home/fortuan"; chmod 0750 "$D/data/home/fortuan"; }
keep wifi /etc/NetworkManager/system-connections 0700
keep network /var/lib/NetworkManager 0755
keep bluetooth /var/lib/bluetooth 0700
keep state /var/lib/systemd 0755
keep log /var/log/journal 0755
[ -s "$D/data/machine-id" ] || tr -d - < /proc/sys/kernel/random/uuid > "$D/data/machine-id"
cat "$D/data/machine-id" > "$NEWROOT/etc/machine-id"
