#!/bin/sh
# fortuan.disk=<partition id>: exactly the disk this start came from, never another one with the same name
# fortuan.first=1: the first start after the Mac app: the system lies on the start part itself, the part systemd-boot names
fdisk_id=$(getarg fortuan.disk=)
if getargbool 0 fortuan.first; then
  fdisk_id=$(tail -c +5 /sys/firmware/efi/efivars/LoaderDevicePartUUID-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f 2>/dev/null | tr -d '\000' | tr A-F a-f)
fi
if [ -n "$fdisk_id" ]; then
  root="fortuan"; rootok=1
  wait_for_dev -n "/dev/disk/by-partuuid/$fdisk_id"
fi
