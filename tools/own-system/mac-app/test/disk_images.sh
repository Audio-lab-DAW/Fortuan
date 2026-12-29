#!/bin/bash
# Tries fortuan-os-disk on disk images: a stand-in for the MacBook's own disk and a stand-in for a stick. Never a real disk:
# the trial build refuses those. Needs a Mac and sudo; made for GitHub's Macs.
#   [ONLY=beside|given|later|blank|more|cut|room|back|stick] [CUTS="0 0.7 2 5"] test/disk_images.sh [Fortuan-OS-MacBook.img.xz]      without a file a made-up image is used
set -uo pipefail
cd "$(dirname "$0")/.."
W=$(mktemp -d); FAILS=0; HELD=()
ok() { echo "ok    $1"; }
no() { echo "FAIL  $1"; FAILS=$((FAILS + 1)); }
is() { if [ "$2" = "$3" ]; then ok "$1"; else no "$1: '$2', not '$3'"; fi; }
has() { if grep -q -- "$3" <<<"$2"; then ok "$1"; else no "$1: no '$3' in: $2"; fi; }
stop_image() { local s; s=$(hdiutil info | awk -v d="/dev/$1" '/^process ID/{p=$NF} $1==d{print p; exit}'); [ -z "$s" ] || sudo kill -9 "$s"; }
drop() {  # until it is gone: a disk that stays would come back under its old number
  local n
  for n in $(seq 40); do
    [ -e "/dev/$1" ] || return 0
    WHY=$(hdiutil detach "$1" -force 2>&1); [ -e "/dev/$1" ] || return 0
    [ "$n" -lt 10 ] || diskutil unmountDisk force "$1" >/dev/null 2>&1
    [ "$n" != 30 ] || { echo "      $1 is held: $WHY"; stop_image "$1"; }  # macOS holds on to it: stop the process that serves it
    sleep 1
  done
  no "$1 stays"
}
trap 'for d in ${HELD[@]+"${HELD[@]}"}; do drop "$d"; done; rm -rf "$W"' EXIT

swift build -c release -Xswiftc -DTRIAL --scratch-path "$W/trial" 2>&1 | tail -3
swift build -c release --scratch-path "$W/real" 2>&1 | tail -3
T=$W/trial/release/fortuan-os-disk; R=$W/real/release/fortuan-os-disk
[ -x "$T" ] && [ -x "$R" ] || { echo "FAIL  no program"; exit 1; }
inside() { sudo env TRIAL_DISK="$D" TRIAL_AS=inside "$T" "$@"; }
stick() { sudo env TRIAL_DISK="$D" "$T" "$@"; }
new() {  # name size-in-GB: a disk image in $D
  hdiutil create -size "$2g" -type SPARSE -layout NONE "$W/$1" >/dev/null
  D=$(hdiutil attach -nomount "$W/$1.sparseimage" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D")
}
table() { sudo gpt -r show "$1" 2>/dev/null; }
sum() { sudo dd if="/dev/r$1" bs=1m count="$2" 2>/dev/null | shasum -a 256 | cut -d' ' -f1; }

echo "== this Mac, as the real program sees it"
"$R" look
has "the real program does not offer this machine's disk" "$("$R" look)" "another one"
diskutil apfs resizeContainer "$(diskutil info -plist / | plutil -extract APFSContainerReference raw -)" limits -plist | head -40

# the files the Mac starts from, made up: a dot file, a folder in a folder, 70 MB of noise
mkdir -p "$W/z/EFI/BOOT" "$W/z/fortuan" "$W/z/loader/entries"; echo dot >"$W/z/.fortuan-stick"; echo start >"$W/z/EFI/BOOT/BOOTX64.EFI"; echo a >"$W/z/loader/entries/a.conf"
dd if=/dev/urandom of="$W/z/fortuan/system.squashfs" bs=1m count=70 2>/dev/null
ZIP=$W/files.zip; (cd "$W/z" && zip -qr "$ZIP" .); ZS=$(shasum -a 256 "$ZIP" | cut -d' ' -f1)
(cd "$W/z/EFI" && zip -qr "$W/other.zip" .); OS=$(shasum -a 256 "$W/other.zip" | cut -d' ' -f1)
open_part() {  # disk name: mounted by the kernel's driver, as the program does it, at $W/m
  local s; s=$(diskutil list "$1" | awk -v n="$2" 'NF>3 && $(NF-3)==n{print $NF}'); sudo diskutil unmount "$s" >/dev/null 2>&1; mkdir -p "$W/m"; sudo mount -t msdos -o nobrowse "/dev/$s" "$W/m"
}
shut_part() { sudo umount "$W/m"; }
filled() {  # disk: every file, and the part Fortuan OS moves into
  local at=$W/m; open_part "$1" FORTUANMAC
  is "every file is there" "$(cd "$W/z" && find . -type f | while read -r f; do cmp "$f" "$at/$f" || echo "$f"; done)" ""
  is "it names the part to move into" "$(cat "$at/fortuan/first.txt")" "$(diskutil info "$(diskutil list "$1" | awk '/FORTUAN /{print $NF}')" | awk '/Partition UUID/{print $NF}')"
  is "no files of the Mac's own kind" "$(find "$at" -name '._*' -not -path '*/.Trashes/*' 2>/dev/null | head -3)" ""
  shut_part; open_part "$1" FORTUAN; echo "in FORTUAN:"; ls -la "$at"; shut_part
}

if [ "${ONLY:-beside}" = beside ]; then
echo "== beside macOS"
new mac 80
diskutil partitionDisk "$D" GPT APFS "Macintosh HD" R >/dev/null
diskutil list "$D"
C=$(diskutil list -plist "$D" | plutil -extract AllDisksAndPartitions.0.Partitions.1.DeviceIdentifier raw -)
BOX=$(diskutil info -plist "$C" | plutil -extract APFSContainerReference raw -)
diskutil apfs addVolume "$BOX" APFS Data >/dev/null
dd if=/dev/urandom of="/Volumes/Data/song.421" bs=1m count=60 2>/dev/null; WAS=$(shasum -a 256 </Volumes/Data/song.421)
OUT=$(inside look); echo "$OUT"
SIZE=33000000000
P=$(inside plan beside "$D" $SIZE); [ ${#P} = 24 ] && ok "a plan" || no "a plan: $P"
B4=$(table "$D")
has "a wrong plan is refused" "$(inside beside "$D" $SIZE "$ZIP" "$ZS" 000000000000000000000000)" "has changed since"
has "another size than planned is refused" "$(inside beside "$D" 34000000000 "$ZIP" "$ZS" "$P")" "has changed since"
has "too much is refused" "$(P2=$(inside plan beside "$D" 79000000000); inside beside "$D" 79000000000 "$ZIP" "$ZS" "$P2")" "does not fit"
has "a damaged download is refused" "$(inside beside "$D" $SIZE "$ZIP" "${ZS//[0-9]/a}" "$P")" "damaged"
has "another zip is refused" "$(inside beside "$D" $SIZE "$W/other.zip" "$OS" "$P")" "not Fortuan OS"
has "the real program refuses the disk image" "$(sudo "$R" beside "$D" $SIZE "$ZIP" "$ZS" "$P")" "Nothing was changed\|not there any more\|another one"
is "and nothing has changed" "$(table "$D")" "$B4"
inside beside "$D" $SIZE "$ZIP" "$ZS" "$P" && ok "room is made" || no "room is made"
diskutil list "$D"; table "$D"
is "the song is still there" "$(shasum -a 256 </Volumes/Data/song.421)" "$WAS"
is "the names" "$(diskutil list -plist "$D" | plutil -convert json -o - - | python3 -c 'import json,sys;print([p.get("VolumeName","") for p in json.load(sys.stdin)["AllDisksAndPartitions"][0]["Partitions"]][2:])')" "['FORTUANMAC', 'FORTUAN', 'FORTUANSWAP']"
filled "$D"
diskutil verifyDisk "$D" >/dev/null && ok "the list of parts is sound" || no "the list of parts is sound"
diskutil verifyVolume "$BOX" | tail -2
is "the first block names one part, as the installer wants it" "$(sudo dd if="/dev/r$D" bs=512 count=1 2>/dev/null | xxd -p -s 450 -l 49 -c 49 | tr -d '\n' | sed 's/^\(..\).*/\1/')" ee
is "and no other" "$(sudo dd if="/dev/r$D" bs=512 count=1 2>/dev/null | xxd -p -s 462 -l 48 -c 48)" "$(printf '0%.0s' $(seq 96))"
has "a second time is refused" "$(inside look)" "Fortuan has its room already"
PART=$(diskutil list "$D" | awk '/FORTUAN /{print $NF}'); P=$(inside plan part "$PART" 0)
open_part "$D" FORTUANMAC; rm -rf "$W/m/fortuan" "$W/m/EFI"; shut_part
inside fill "$PART" "$ZIP" "$ZS" "$P" | tail -1; filled "$D"
open_part "$D" FORTUAN; echo song >"$W/m/song.421"; shut_part
has "files in Fortuan's part are not passed over" "$(inside fill "$PART" "$ZIP" "$ZS" "$P")" "There are files in the part"
is "and the song stays" "$(open_part "$D" FORTUAN; cat "$W/m/song.421"; shut_part)" "song"
# removing it before Fortuan OS has moved in
P=$(inside plan remove "$D" 0); WAIT=$(table "$D")
has "nor removed" "$(inside remove "$D" "$P" 2>&1)" "There are files in the part"; is "and nothing has changed" "$(table "$D")" "$WAIT"
open_part "$D" FORTUAN; rm "$W/m/song.421"; shut_part
OUT=$(inside remove "$D" "$P" 2>&1); echo "$OUT"; has "the room goes back" "$OUT" "100 DONE"
is "the room can be given back" "$(table "$D")" "$B4"
is "the song is still there" "$(shasum -a 256 </Volumes/Data/song.421)" "$WAS"
drop "$D"

echo "== beside macOS, killed on the way"
new kill 80
diskutil partitionDisk "$D" GPT APFS "Macintosh HD" R >/dev/null; sleep 1
V=$(diskutil list -plist "$D" >/dev/null; ls -d /Volumes/Macintosh\ HD* | tail -1); dd if=/dev/urandom of="$V/song.421" bs=1m count=40 2>/dev/null; WAS=$(shasum -a 256 <"$V/song.421")
P=$(inside plan beside "$D" $SIZE)
(inside beside "$D" $SIZE "$ZIP" "$ZS" "$P" >"$W/k.txt" 2>&1) &
for _ in $(seq 600); do grep -q "Making room" "$W/k.txt" && break; sleep 0.1; done; sudo pkill -TERM -f "release/fortuan-os-disk beside"; sudo pkill -HUP -f "release/fortuan-os-disk beside"; wait
for _ in $(seq 300); do grep -q "DONE\|NO:" "$W/k.txt" && break; sleep 1; done  # sudo is gone, the program is not
tail -2 "$W/k.txt"; has "stopping the program does not stop the work" "$(cat "$W/k.txt")" "100 DONE"; filled "$D"
is "the song is still there" "$(shasum -a 256 <"$V/song.421")" "$WAS"
drop "$D"

fi
if [ "${ONLY:-room}" = room ]; then
echo "== the room goes back while macOS uses its volumes"
new room 80; diskutil partitionDisk "$D" GPT APFS "Macintosh HD" R >/dev/null; B4=$(table "$D"); C=${D}s2
BOX=$(diskutil info -plist "$C" | plutil -extract APFSContainerReference raw -); diskutil apfs addVolume "$BOX" APFS Room >/dev/null
dd if=/dev/urandom of=/Volumes/Room/song.421 bs=1m count=60 2>/dev/null; WAS=$(shasum -a 256 </Volumes/Room/song.421)
sizes() { echo "      $(date +%T) part $(diskutil info -plist "$C" | plutil -extract Size raw -), container $(diskutil apfs list -plist "$BOX" | plutil -extract Containers.0.CapacityCeiling raw -), volume $(df -k /Volumes/Room | awk 'NR==2{print $2 * 1024}')"; }
for turn in 1 2 3; do  # macOS does it right only sometimes: more than once
  sudo diskutil apfs resizeContainer "$C" 50g FAT32 FORTUANMAC 2g FAT32 FORTUAN 0b | tail -1; sizes
  P=$(inside plan remove "$D" 0); OUT=$(inside remove "$D" "$P" 2>&1); grep "^[0-9]* \|^Growing\|rror\|did not" <<<"$OUT"; sizes
  has "the room goes back, turn $turn" "$OUT" "100 DONE"; is "as before" "$(table "$D")" "$B4"
done
is "the song is still there" "$(shasum -a 256 </Volumes/Room/song.421)" "$WAS"; drop "$D"
fi
attach_raw() {  # name: in blocks of 4096 bytes, as the MacBook's own disk
  D=$(hdiutil attach -nomount -blocksize 4096 -imagekey diskimage-class=CRawDiskImage "$W/$1.raw" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D")
}
block() { sudo dd if="/dev/r$1" bs=4096 count=1 2>/dev/null; }
given() {  # name format: such a disk in $D, macOS's volumes mounted with a song on them, Fortuan's part in $PART
  mkfile -n 251g "$W/$1.raw"; attach_raw "$1"; diskutil partitionDisk "$D" GPT APFS "Macintosh HD" 150600m "$2" FORTUAN R >/dev/null; sleep 1
  C=${D}s2; PART=${D}s3; BOX=$(diskutil info -plist "$C" | plutil -extract APFSContainerReference raw -)
  diskutil apfs addVolume "$BOX" APFS "Data$1" >/dev/null; V=/Volumes/Data$1
  dd if=/dev/urandom of="$V/song.421" bs=1m count=60 2>/dev/null; WAS=$(shasum -a 256 <"$V/song.421")
}
into() {  # part: mounted at $W/f by the kernel's driver, since the Finder's own gives up on such parts on GitHub's Macs
  local n; mkdir -p "$W/f"
  for n in $(seq 10); do sudo umount "$W/f" 2>/dev/null; diskutil unmount "$1" >/dev/null 2>&1; sudo mount -t msdos -o nobrowse "/dev/$1" "$W/f" && return 0; sleep 2; done
  no "the trial cannot open $1"; exit 1
}
out() { local n; for n in $(seq 10); do sudo umount "$W/f" && return 0; sleep 1; done; no "the trial cannot close $W/f"; exit 1; }
put() {  # file: with "mine" in it, and it is really on the part, or the trial would prove nothing
  sudo mkdir -p "$(dirname "$W/f/$1")"; echo mine | sudo tee "$W/f/$1" >/dev/null; sync
  if [ "$(cat "$W/f/$1")" != mine ] || [ "$(df "$W/f" | awk 'END{print $1}')" != "/dev/$PART" ]; then no "the trial cannot put $1 into $PART"; exit 1; fi
}
macs() { table "$D" | awk '$3==1||$3==2'; diskutil info "$C" | grep "Partition UUID"; diskutil info "${D}s1" | grep "Partition UUID"; diskutil apfs list "$BOX" | grep "Capacity Ceiling"; }
good() {  # every other part as before, and Fortuan's three where the one was
  is "macOS's part and the start part are the same" "$(macs)" "$MACS"
  is "the song is still there" "$(shasum -a 256 <"$V/song.421")" "$WAS"
  is "the names" "$(diskutil list -plist "$D" | plutil -convert json -o - - | python3 -c 'import json,sys;print([p.get("VolumeName","") for p in json.load(sys.stdin)["AllDisksAndPartitions"][0]["Partitions"]][2:])')" "['FORTUANMAC', 'FORTUAN', 'FORTUANSWAP']"
  diskutil verifyDisk "$D" >/dev/null && ok "the list of parts is sound" || no "the list of parts is sound"
  has "macOS's part is sound" "$(sudo diskutil verifyVolume "$BOX" 2>&1)" "appears to be OK\|exit code is 0"
  is "the first block names one part, as the installer wants it" "$(block "$D" | xxd -p -s 450 -l 1)" ee
  is "and no other" "$(block "$D" | xxd -p -s 462 -l 48 -c 48)" "$(printf '0%.0s' $(seq 96))"
  filled "$D"
}
if [ "${ONLY:-given}" = given ]; then
echo "== into a part FORTUAN that was made by hand, on a disk like Ilja's MacBook (251 GB: macOS 150.6, FORTUAN 100.1)"
block disk0 | xxd -s 446 -l 66; echo "(the first block of this Mac's own disk, read as the program reads it)"
given yours FAT32; is "its blocks are the MacBook's" "$(diskutil info -plist "$D" | plutil -extract DeviceBlockSize raw -)" 4096; MACS=$(macs); B4=$(table "$D"); diskutil list "$D"; inside look; diskutil info "$PART" | grep "Partition UUID"
P=$(inside plan part "$PART" 0); [ ${#P} = 24 ] && ok "a plan" || no "a plan: $P"
has "a wrong plan is refused" "$(inside fill "$PART" "$ZIP" "$ZS" 000000000000000000000000)" "has changed since"
has "macOS's part is refused" "$(inside fill "$C" "$ZIP" "$ZS" "$P")" "not there any more"
has "a damaged download is refused" "$(inside fill "$PART" "$ZIP" "${ZS//[0-9]/a}" "$P")" "damaged"
has "the real program refuses the disk image" "$(sudo "$R" fill "$PART" "$ZIP" "$ZS" "$P")" "Nothing was changed\|not there any more"
say_no() { has "$1" "$(inside fill "$PART" "$ZIP" "$ZS" "$P" 2>&1)" "$2"; }
into "$PART"; put open.421; exec 9<"$W/f/open.421"; say_no "a part in use is said" "is open"
is "and the file is still there" "$(cat "$W/f/open.421")" mine; exec 9<&-
into "$PART"; put .hidden; put .Trashes/501/old.421; put .PKInstallSandboxManager/x; out  # all of it is erased, as the window says
is "and nothing has changed" "$(table "$D")" "$B4"
inside fill "$PART" "$ZIP" "$ZS" "$P" && ok "it is in" || no "it is in"
diskutil info "${D}s3" | grep "Partition UUID"; echo "(the number of the old part, and of the first new one)"
diskutil list "$D"; table "$D"; good
has "a second start can put the files in again" "$(inside look)" "Room for Fortuan"
PART=$(diskutil list "$D" | awk '/FORTUAN /{print $NF}'); inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)" | tail -1; good
# and taken off again: macOS gets the part that was made by hand as well
has "it is removed again" "$(inside remove "$D" "$(inside plan remove "$D" 0)" 2>&1)" "100 DONE"; diskutil list "$D"
is "only macOS and the start part are left" "$(diskutil list -plist "$D" | plutil -extract AllDisksAndPartitions.0.Partitions raw -)" 2
is "the song is still there" "$(shasum -a 256 <"$V/song.421")" "$WAS"
has "macOS's part is sound" "$(sudo diskutil verifyVolume "$BOX" 2>&1)" "appears to be OK\|exit code is 0"
drop "$D"

fi
if [ "${ONLY:-later}" = later ] || [ "$ONLY" = blank ]; then
echo "== the power failed earlier, and somebody put files in since then"
NOTE="/Library/Application Support/Fortuan OS/dividing.txt"
note() {  # what the program writes down before it divides $PART
  diskutil list -plist "$D" | plutil -convert json -o - - | python3 -c '
import json,sys
d=json.load(sys.stdin)["AllDisksAndPartitions"][0]; own=[p for p in d["Partitions"] if p["DeviceIdentifier"]==sys.argv[1]][0]
print("disk",d["Size"],own["DiskUUID"],own["Size"])
for p in d["Partitions"]:
  if p is not own: print("part",p["DeviceIdentifier"],p["DiskUUID"],p["Size"])
print("end")' "$PART"
}
blank() { diskutil unmount "$1" >/dev/null 2>&1; sudo dd if=/dev/zero of="/dev/r$1" bs=1m count=64 2>/dev/null; sudo diskutil unmount "$1" >/dev/null 2>&1; }
mkdir -p "$W/n"
nameless() {  # part program options: a format without a name, and a song in it
  diskutil unmount "$1" >/dev/null 2>&1; sudo "${@:2}" "/dev/r$1" >/dev/null || echo "FAIL  ${*:2}"; mkdir -p "$W/n"; sudo mount -t "$KIND" "/dev/$1" "$W/n"; echo mine | sudo tee "$W/n/song.421" >/dev/null; sudo umount "$W/n"
}
again() {  # name: the disk goes and comes back, as when the Mac starts again; macOS keeps the names of parts in memory until then
  local was=$D; sync; drop "$D"; attach_raw "$1"; diskutil mountDisk "$D" >/dev/null 2>&1; sleep 20
  [ "$D" = "$was" ] || { no "the trial's disk came back as $D, not $was"; exit 1; }
  BOX=$(diskutil info -plist "$C" | plutil -extract APFSContainerReference raw -); diskutil list "$D"; inside look | grep '"name"\|"no"\|"note"'
}
song_in() { diskutil unmount "$1" >/dev/null 2>&1; sudo mount -t "$KIND" -o rdonly "/dev/$1" "$W/n"; cat "$W/n/song.421"; sudo umount "$W/n"; }
go_on() { P=$(inside look | python3 -c 'import json,sys;print(next((p["target"] for p in json.load(sys.stdin)["places"] if p["kind"]=="part" and not p["no"]),""))'); [ -n "$P" ] && inside fill "$P" "$ZIP" "$ZS" "$(inside plan part "$P" 0)" 2>&1; }  # all of it: what diskutil said comes after DONE
given later FAT32; MACS=$(macs); N=$(note); diskutil unmount "$PART" >/dev/null; sudo dd if="/dev/r$PART" of="$W/old" bs=1m count=64 2>/dev/null; diskutil mount "$PART" >/dev/null; inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)" | tail -1
has "nothing stays written down afterwards" "$(ls "$NOTE" 2>&1)" "No such file"
if [ "${ONLY:-later}" = later ]; then
blank "${D}s5"; sudo tee "$NOTE" >/dev/null <<<"$N"; again later
open_part "$D" FORTUAN; echo mine | sudo tee "$W/m/song.421" >/dev/null; shut_part
has "a song in FORTUAN stops it" "$(go_on)" "There are files in the part"
is "and it stays" "$(open_part "$D" FORTUAN; cat "$W/m/song.421"; sudo rm "$W/m/song.421"; shut_part)" mine
sudo tee "$NOTE" >/dev/null <<<"$N"; KIND=exfat; nameless "${D}s5" newfs_exfat; again later; diskutil info "${D}s5" | grep "Volume Name"; go_on
is "a song in the shared part stays" "$(song_in "${D}s5")" mine
# the beginning of the old, larger part where the first new one begins
blank "${D}s5"; blank "${D}s3"; sudo dd if="$W/old" of="/dev/r${D}s3" bs=1m 2>/dev/null; sudo tee "$NOTE" >/dev/null <<<"$N"
G=$(go_on); echo "$G"; if grep -q "100 DONE" <<<"$G"; then no "nothing is written into the beginning of the old part"; else ok "nothing is written into the beginning of the old part"; fi  # macOS may still show the new names here
sudo tee "$NOTE" >/dev/null <<<"$N"; again later; diskutil info "${D}s3" | grep "Volume Name"; diskutil unmount "${D}s3" >/dev/null 2>&1
if sudo mount -t msdos "/dev/${D}s3" "$W/n"; then
  echo "macOS opens the beginning of the old part"; echo mine | sudo tee "$W/n/song.421" >/dev/null; sudo umount "$W/n"; has "a song in it stops it" "$(go_on)" "There are files in the part"; KIND=msdos; is "a song in it stays" "$(song_in "${D}s3")" mine
  sudo mount -t msdos "/dev/${D}s3" "$W/n"; sudo rm "$W/n/song.421"; sudo umount "$W/n"
else echo "macOS does not open the beginning of the old part"; fi
sudo diskutil mount readOnly "${D}s3"; echo "(the Finder's driver on the beginning of the old part: $?)"; sudo diskutil unmount "${D}s3" >/dev/null 2>&1
has "without a file it is finished" "$(go_on)" "100 DONE"; good
fi
if [ "${ONLY:-blank}" = blank ]; then
blank "${D}s4"; blank "${D}s5"; sudo tee "$NOTE" >/dev/null <<<"$N"; again later; has "without files it is finished" "$(go_on)" "100 DONE"; good
fi
drop "$D"
if [ "${ONLY:-blank}" = blank ]; then
given old FAT32; KIND=msdos; nameless "$PART" newfs_msdos -F 32; diskutil info "$PART" | grep "Volume Name"; note | sudo tee "$NOTE" >/dev/null
# until the Mac starts again macOS still calls it FORTUAN: then it is a part like any other, and it is erased only after the window said so
has "the window says that it is erased" "$(inside look)" "gets erased"
again old; is "after a restart it is not offered" "$(inside look | grep -c "gets erased")" 0; go_on
is "an old note beside a full part without a name: the song stays" "$(song_in "$PART")" mine
sudo rm -f "$NOTE"; drop "$D"
fi

fi
if [ "${ONLY:-more}" = more ]; then
echo "== a second, older list of parts on the disk, as for Windows"
given mixed FAT32; drop "$D"
python3 -c 'import sys;f=open(sys.argv[1],"r+b");f.seek(462);f.write(bytes([0,0,0,0,0x0b,0,0,0,1,0,0,0,1,0,0,0]))' "$W/mixed.raw"; attach_raw mixed; diskutil mountDisk "$D" >/dev/null; PART=${D}s3; B4=$(table "$D")
has "it is said before anything is changed" "$(inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)")" "older list of parts"
is "and nothing has changed" "$(table "$D")" "$B4"; drop "$D"

echo "== the same with an ExFAT part"
given exfat ExFAT; MACS=$(macs); inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)" | tail -1; good; drop "$D"

echo "== the same with a Mac OS Extended part that has files in it"
given journaled JHFS+; MACS=$(macs); echo mine | sudo tee /Volumes/FORTUAN/song.421 >/dev/null; sync; inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)" | grep -v "^100\|^[0-9]* Copying" | tail -40; good; drop "$D"

echo "== the same, stopped on the way"
given stopped FAT32; MACS=$(macs); P=$(inside plan part "$PART" 0)
(inside fill "$PART" "$ZIP" "$ZS" "$P" >"$W/k.txt" 2>&1) &
for _ in $(seq 12000); do grep -q "Dividing\|NO:" "$W/k.txt" && break; sleep 0.05; done; sudo pkill -TERM -f "release/fortuan-os-disk fill"; sudo pkill -HUP -f "release/fortuan-os-disk fill"; wait
for _ in $(seq 300); do grep -q "DONE\|NO:" "$W/k.txt" && break; sleep 1; done
has "stopping the program does not stop the work" "$(cat "$W/k.txt")" "100 DONE"; good; drop "$D"

fi
if [ "${ONLY:-cut}" = cut ]; then
echo "== the same, the power fails while the part is divided"
for wait in ${CUTS:-0 0.7 2 5}; do
  given "cut${wait/./}" FAT32; MACS=$(macs); sync; sleep 2; P=$(inside plan part "$PART" 0)
  (inside fill "$PART" "$ZIP" "$ZS" "$P" >"$W/c.txt" 2>&1) &
  for _ in $(seq 12000); do grep -q "Dividing\|NO:" "$W/c.txt" && break; sleep 0.05; done; sleep "$wait"; stop_image "$D"; wait; tail -1 "$W/c.txt"; has "the cut came while it divided" "$(cat "$W/c.txt")" "Dividing"
  attach_raw "cut${wait/./}"; diskutil mountDisk "$D" >/dev/null 2>&1; sleep 20  # starting a Mac again takes longer than this
  C=${D}s2; BOX=$(diskutil info -plist "$C" | plutil -extract APFSContainerReference raw -); diskutil list "$D"
  is "after $wait s: macOS's part and the start part are the same" "$(macs)" "$MACS"
  is "the song is still there" "$(shasum -a 256 <"$V/song.421")" "$WAS"
  has "macOS's part is sound" "$(sudo diskutil verifyVolume "$BOX" 2>&1)" "appears to be OK\|exit code is 0"
  echo "what the app says then:"; cat "/Library/Application Support/Fortuan OS/dividing.txt" 2>/dev/null; inside look | grep '"name"\|"no"'
  for turn in 1 2; do  # and from there it has to go on
    PART=$(inside look | python3 -c 'import json,sys;print(next((p["target"] for p in json.load(sys.stdin)["places"] if p["kind"]=="part" and not p["no"]),""))')
    [ -n "$PART" ] || break
    inside fill "$PART" "$ZIP" "$ZS" "$(inside plan part "$PART" 0)" >"$W/c.txt" 2>&1; tail -1 "$W/c.txt"; grep "begins:\|diskutil ended\|as macOS\|rror" "$W/c.txt"; grep -q "100 DONE" "$W/c.txt" && break
  done
  if grep -q "100 DONE" "$W/c.txt" && [ -n "$PART" ]; then ok "it goes on from there"; good; else no "it goes on from there: $(tail -3 "$W/c.txt")"; fi
  drop "$D"
done
fi
if [ "${ONLY:-back}" = back ]; then
echo "== giving the room back after Fortuan OS has moved in (its parts are of the kinds EFI and Linux then)"
which sgdisk >/dev/null || brew install -q gptfdisk >/dev/null
mkfile -n 60g "$W/raw.img"; raw() { D=$(hdiutil attach -nomount -imagekey diskimage-class=CRawDiskImage "$W/raw.img" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D"); }
raw; diskutil partitionDisk "$D" GPT APFS "Macintosh HD" R >/dev/null; B4=$(table "$D")
sudo diskutil apfs resizeContainer "${D}s2" 20g FAT32 FORTUANMAC 2g FAT32 FORTUAN 23g ExFAT FORTUANSWAP 0b | tail -1; drop "$D"
sgdisk -t 3:EF00 -c 3:FORTUAN-START -t 4:8300 -c 4:Fortuan "$W/raw.img" | tail -1; raw; diskutil list "$D"
inside look; P=$(inside plan remove "$D" 0) && ok "a plan" || no "a plan: $P"
has "a wrong plan is refused" "$(inside remove "$D" 0123456789abcdef01234567 2>&1)" "has changed since"
diskutil mount "${D}s5"; X=$(diskutil info -plist "${D}s5" | plutil -extract MountPoint raw -); [ -d "$X" ] && exec 7>"$X/open.txt" || no "the shared part is open"; WAS=$(table "$D")
has "the real program refuses the disk image" "$(sudo "$R" remove "$D" "$P" 2>&1)" "NO:"
is "and nothing has changed" "$(table "$D")" "$WAS"
OUT=$(inside remove "$D" "$P" 2>&1); echo "$OUT"
has "a file that is open is not lost" "$OUT" "is open. Close it"; [ -e "$X/open.txt" ] && ok "it is still there" || no "it is still there"
exec 7>&-; inside look | grep -A9 remove
P=$(inside plan remove "$D" 0); OUT=$(inside remove "$D" "$P" 2>&1); echo "$OUT"; has "Fortuan OS is removed" "$OUT" "100 DONE"
is "the list of parts is as before Fortuan OS" "$(table "$D")" "$B4"
C=$(diskutil info -plist "${D}s2" | plutil -extract APFSContainerReference raw -); echo "macOS's container: $C"
has "macOS's part is sound" "$(sudo diskutil verifyVolume "$C" 2>&1)" "appears to be OK\|exit code is 0"
echo "== and room that was left over"
sudo diskutil apfs resizeContainer "${D}s2" 30g | tail -1
P=$(inside plan remove "$D" 0); has "it goes back too" "$(inside remove "$D" "$P" 2>&1)" "100 DONE"; is "as before" "$(table "$D")" "$B4"
echo "== and when only the part has grown, not the container in it"
END=$(sgdisk -i 2 "$W/raw.img" | awk '/^Last sector/{print $3}'); sudo diskutil apfs resizeContainer "${D}s2" 30g | tail -1; drop "$D"
at() { sgdisk -i 2 "$W/raw.img" | sed -n "s/^$1: \([^ ]*\).*/\1/p"; }; S=$(at "First sector"); K=$(at "Partition GUID code"); U=$(at "Partition unique GUID")
sgdisk -a 1 -d 2 -n "2:$S:$END" -t "2:$K" -u "2:$U" "$W/raw.img" | tail -1; raw; sleep 5; diskutil list "$D"
room() { diskutil apfs list -plist "$(diskutil info -plist "${D}s2" | plutil -extract APFSContainerReference raw -)" | plutil -extract Containers.0.CapacityCeiling raw -; }
WAS=$(room); P=$(inside plan remove "$D" 0) && ok "it is offered" || no "it is offered: $P"; OUT=$(inside remove "$D" "$P" 2>&1); grep "^[0-9]* \|^Growing\|rror\|did not" <<<"$OUT"; echo "      container: $WAS, now $(room)"
has "the container grows too" "$OUT" "100 DONE"; is "the list of parts is as before" "$(table "$D" | awk '$3==2')" "$(awk '$3==2' <<<"$B4")"
has "macOS's part is sound" "$(sudo diskutil verifyVolume "$(diskutil info -plist "${D}s2" | plutil -extract APFSContainerReference raw -)" 2>&1)" "appears to be OK\|exit code is 0"; drop "$D"
fi
if [ "${ONLY:-stick}" = stick ]; then
echo "== a stick"
IMG=${1:-}
if [ -z "$IMG" ]; then
  # 900 MB and a bit, with a list of parts of its own; packed by python, as macOS has no xz
  hdiutil create -size 900m -fs FAT32 -layout GPTSPUD -volname FORTUANSTICK "$W/src" >/dev/null; hdiutil convert "$W/src.dmg" -format UDTO -o "$W/src" >/dev/null
  dd if=/dev/urandom of="$W/noise" bs=1m count=400 2>/dev/null; cat "$W/noise" | dd of="$W/src.cdr" bs=1m seek=300 conv=notrunc 2>/dev/null
  IMG=$W/image.img.xz
  # as build.sh packs it: many blocks
  which xz || brew install -q xz; xz -T0 -2 --block-size=16MiB -c "$W/src.cdr" >"$IMG" || { echo "FAIL  no xz"; exit 1; }
fi
RAW=$W/raw.img; python3 -c "import lzma,sys,shutil;shutil.copyfileobj(lzma.open(sys.argv[1]),open(sys.argv[2],'wb'))" "$IMG" "$RAW"
BYTES=$(stat -f %z "$RAW"); SHA=$(shasum -a 256 "$IMG" | cut -d' ' -f1); echo "image $BYTES bytes"
new stick 8
diskutil partitionDisk "$D" GPT ExFAT PHOTOS R >/dev/null; echo hello >/Volumes/PHOTOS/a.txt
stick look
K=$(stick look | plutil -extract places.1.kind raw - 2>/dev/null || echo stick); P=$(stick plan "$K" "$D" 0)
B4=$(table "$D")
has "a wrong plan is refused" "$(stick write "$D" "$IMG" "$SHA" 000000000000000000000000)" "has changed since"
has "a wrong checksum is refused" "$(stick write "$D" "$IMG" "${SHA//[0-9]/a}" "$P")" "damaged"
head -c $(($(stat -f %z "$IMG") / 2)) "$IMG" >"$W/half.xz"
has "half a download is refused" "$(stick write "$D" "$W/half.xz" "$(shasum -a 256 "$W/half.xz" | cut -d' ' -f1)" "$P")" "cut off\|damaged"
has "the real program refuses the disk image" "$(sudo "$R" write "$D" "$IMG" "$SHA" "$P")" "not there any more\|has changed"
is "and nothing has changed" "$(cat /Volumes/PHOTOS/a.txt)$(table "$D")" "hello$B4"
exec 9</Volumes/PHOTOS/a.txt; has "a file in use is said" "$(stick write "$D" "$IMG" "$SHA" "$P")" "Something on this disk is open"; exec 9<&-
time stick write "$D" "$IMG" "$SHA" "$P" >"$W/w.txt" 2>&1; tail -1 "$W/w.txt"; has "written" "$(cat "$W/w.txt")" "100 DONE"
drop "$D"; D=$(hdiutil attach -nomount "$W/stick.sparseimage" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D")
if sudo cmp -n "$BYTES" "/dev/r$D" "$RAW"; then ok "every byte is the image's"; else no "every byte is the image's"; fi
drop "$D"

echo "== a stick with APFS on it, macOS holds on to those"
for turn in 1 2 3 4 5 6; do
new "apfs$turn" 8; diskutil partitionDisk "$D" GPT APFS PHOTOS R >/dev/null; P=$(stick plan "$K" "$D" 0)
has "written over APFS, turn $turn" "$(stick write "$D" "$IMG" "$SHA" "$P" 2>&1 | grep -v " Writing\| Reading")" "100 DONE"
drop "$D"
done
echo "== a stick that was exchanged"
new one 8; diskutil partitionDisk "$D" GPT ExFAT PHOTOS R >/dev/null; P=$(stick plan "$K" "$D" 0); WAS=$D; drop "$D"
D=$(hdiutil attach -nomount "$W/one.sparseimage" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D")
is "it has the same name" "$D" "$WAS"
has "plugged in again is refused" "$(stick write "$D" "$IMG" "$SHA" "$P" 2>&1)" "has changed since\|not there any more"
drop "$D"

echo "== a stick pulled halfway, and one that is too small"
new pull 8; diskutil partitionDisk "$D" GPT ExFAT PHOTOS R >/dev/null; P=$(stick plan "$K" "$D" 0)
(sudo env TRIAL_DISK="$D" TRIAL_SLOW=1 "$T" write "$D" "$IMG" "$SHA" "$P" >"$W/p.txt" 2>&1) &
for _ in $(seq 6000); do grep -q "NO:\|Erasing\|Writing Fortuan OS" "$W/p.txt" && break; sleep 0.05; done; sleep 2
# macOS does not detach an image that a program writes to, so the process that serves it is stopped: the disk is gone at once
stop_image "$D"; wait
tail -2 "$W/p.txt"
if grep -q DONE "$W/p.txt"; then no "it was done before it could be pulled"; else has "pulling it is said" "$(cat "$W/p.txt")" "NO:"
  D=$(hdiutil attach -nomount "$W/pull.sparseimage" | awk 'NR==1{print $1}'); D=${D#/dev/}; HELD+=("$D")
  is "it does not look finished" "$(sum "$D" 1)" "$(head -c 1048576 /dev/zero | shasum -a 256 | cut -d' ' -f1)"; fi
drop "$D"
new small 2; diskutil partitionDisk "$D" GPT ExFAT PHOTOS R >/dev/null
has "2 GB are too small" "$(stick look)" "Too small"

fi
echo "$FAILS failed"; [ $FAILS = 0 ]
