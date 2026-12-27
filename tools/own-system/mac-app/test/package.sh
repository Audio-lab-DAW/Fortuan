#!/bin/bash
# Makes the package, installs it, looks who owns it, and prints a small picture of every page into the log (base64 JPEG).
set -uo pipefail
cd "$(dirname "$0")/.."
O=$(mktemp -d); FAILS=0; ok() { echo "ok    $1"; }; no() { echo "FAIL  $1"; FAILS=$((FAILS + 1)); }
./make_app.sh "$O" 1.0 || no "the package is made"
sudo installer -pkg "$O/Fortuan-OS-MacBook.pkg" -target / && ok "installed" || no "installed"
A="/Applications/Fortuan OS.app"; D="/Library/Application Support/Fortuan OS"; T="$D/fortuan-os-disk"
[ "$(stat -f '%Su %Lp' "$T")" = "root 755" ] && ok "the disk program is root's own" || no "the disk program is root's own: $(stat -f '%Su %Lp' "$T")"
[ "$(stat -f %Su "$D")" = root ] && [ -z "$(find "$A" "$D" ! -user root -o -perm -0002 -o -path "$D*" -perm -0020)" ] && ok "nothing in the app can be exchanged" || no "nothing in the app can be exchanged"
lipo -archs "$T"; "$T" look >/dev/null && ok "it reads the disks" || no "it reads the disks"
N=$(cat "$T" "$A/Contents/MacOS/FortuanOSSetup" | LC_ALL=C grep -ac "TRIAL_DISK\|TRIAL_AS\|SHOTS")
[ "$N" = 0 ] && ok "no trial code in it" || no "no trial code in it"
open "$A"; sleep 5; pgrep -x FortuanOSSetup >/dev/null && ok "it opens" || no "it opens"; pkill -x FortuanOSSetup
TRIAL=1 ./make_app.sh "$O" 1.0 >/dev/null && mkdir "$O/s" && SHOTS="$O/s" "$O/Fortuan OS trial.app/Contents/MacOS/FortuanOSSetup"
for f in "$O"/s/*.png; do
  sips -Z 900 -s format jpeg -s formatOptions 60 "$f" --out "${f%.png}.jpg" >/dev/null
  echo "PICTURE $(basename "$f" .png)"; base64 -b 180 -i "${f%.png}.jpg"; echo "END"
done
[ "$(ls "$O"/s/*.png | wc -l)" -eq 13 ] && ok "thirteen pages" || no "thirteen pages"
echo "$FAILS failed"; [ $FAILS = 0 ]
