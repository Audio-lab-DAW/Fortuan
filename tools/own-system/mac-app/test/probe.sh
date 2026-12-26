#!/bin/bash
# Temporary: why macOS does not mount the part FORTUAN, and whether a private mount point works.
set -x
W=$(mktemp -d); hdiutil create -size 80g -type SPARSE -layout NONE "$W/a" >/dev/null
D=$(hdiutil attach -nomount "$W/a.sparseimage" | awk 'NR==1{print $1}'); D=${D#/dev/}
diskutil partitionDisk "$D" GPT APFS "Macintosh HD" R | tail -1
time sudo diskutil apfs resizeContainer "${D}s2" 52689600512b FAT32 FORTUANMAC 1999998976b FAT32 FORTUAN 22999998464b ExFAT FORTUANSWAP 0b
diskutil list "$D"; mount | grep "$D"
P="/Library/Application Support/x y"; sudo mkdir -p "$P/private"; sudo chmod 700 "$P/private"
for s in 3 4 5; do
  echo "== s$s"; diskutil info "${D}s$s" | grep -i "name\|mount\|personality\|uuid\|size"
  sudo fsck_msdos -n "/dev/r${D}s$s" | tail -5
  sudo dd if="/dev/r${D}s$s" bs=512 count=1 2>/dev/null | xxd | head -8
  sudo diskutil unmount "${D}s$s"; sudo diskutil mount "${D}s$s"; mount | grep "${D}s$s"
  sudo diskutil unmount "${D}s$s"; sudo mkdir -p "$P/private/a$s"
  sudo diskutil mount -mountPoint "$P/private/a$s" "${D}s$s"; mount | grep "${D}s$s"
  sudo diskutil unmount "${D}s$s"
  sudo mkdir -p "$P/open$s"; sudo diskutil mount -mountPoint "$P/open$s" "${D}s$s"; mount | grep "${D}s$s"
  sudo diskutil unmount "${D}s$s"
  sudo mount -t msdos -o nobrowse "/dev/${D}s$s" "$P/private/a$s"; mount | grep "${D}s$s"; sudo ls -la "$P/private/a$s"; sudo umount "$P/private/a$s"
done
log show --last 6m --predicate 'process CONTAINS "diskarbitrationd" OR process CONTAINS "msdos" OR process CONTAINS "fskit" OR eventMessage CONTAINS "msdosfs"' 2>/dev/null | grep -i "s4\|fail\|error" | tail -40 | cut -c1-300
