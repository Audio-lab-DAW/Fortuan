#!/bin/bash
# Makes the package, installs it, looks who owns it, and prints a small picture of every page into the log (base64 JPEG).
set -uo pipefail
cd "$(dirname "$0")/.."
O=$(mktemp -d); FAILS=0; ok() { echo "ok    $1"; }; no() { echo "FAIL  $1"; FAILS=$((FAILS + 1)); }
./make_app.sh "$O" 1.0 || no "the package is made"
# another disk, as the part FORTUAN is one: Apple's installer must not offer it
hdiutil create -quiet -size 100m -fs MS-DOS -volname OTHERPART "$O/other.dmg" && hdiutil attach -quiet "$O/other.dmg"
[ -d /Volumes/OTHERPART ] || no "the other part is there"
installer -volinfo -pkg "$O/Fortuan-OS-MacBook.pkg"; V=$(installer -volinfo -pkg "$O/Fortuan-OS-MacBook.pkg")
[ -n "$V" ] && ! grep -q OTHERPART <<<"$V" && ok "only macOS's own disk is offered" || no "only macOS's own disk is offered"
sudo installer -pkg "$O/Fortuan-OS-MacBook.pkg" -target /Volumes/OTHERPART; [ -z "$(ls /Volumes/OTHERPART)" ] && ok "nothing goes onto another part" || no "nothing goes onto another part: $(ls /Volumes/OTHERPART)"
hdiutil detach -quiet /Volumes/OTHERPART
pkgutil --expand "$O/Fortuan-OS-MacBook.pkg" "$O/open"; [ -f "$O/open/Resources/welcome.html" ] && [ -f "$O/open/Resources/conclusion.html" ] && ok "its two pages are in it" || no "its two pages are in it"
sudo installer -pkg "$O/Fortuan-OS-MacBook.pkg" -target / && ok "installed" || no "installed"
A="/Applications/Fortuan OS.app"; D="/Library/Application Support/Fortuan OS"; T="$D/fortuan-os-disk"
[ "$(stat -f '%Su %Lp' "$T")" = "root 755" ] && ok "the disk program is root's own" || no "the disk program is root's own: $(stat -f '%Su %Lp' "$T")"
[ "$(stat -f %Su "$D")" = root ] && [ -z "$(find "$A" "$D" ! -user root -o -perm -0002 -o -path "$D*" -perm -0020)" ] && ok "nothing in the app can be exchanged" || no "nothing in the app can be exchanged"
lipo -archs "$T"; "$T" look >/dev/null && ok "it reads the disks" || no "it reads the disks"
N=$(cat "$T" "$A/Contents/MacOS/FortuanOSSetup" | LC_ALL=C grep -ac "TRIAL_DISK\|TRIAL_AS\|SHOTS")
[ "$N" = 0 ] && ok "no trial code in it" || no "no trial code in it"
pgrep -x FortuanOSSetup >/dev/null && no "an install without a window opens nothing"
sudo env -u COMMAND_LINE_INSTALL "$O/open/app.pkg/Scripts/postinstall"; sleep 5; pgrep -x FortuanOSSetup >/dev/null && ok "it opens by itself" || no "it opens"; pkill -x FortuanOSSetup
TRIAL=1 ./make_app.sh "$O" 1.0 >/dev/null && mkdir "$O/s" && SHOTS="$O/s" "$O/Fortuan OS trial.app/Contents/MacOS/FortuanOSSetup"
for f in "$O"/s/*.png; do
  sips -Z 900 -s format jpeg -s formatOptions 60 "$f" --out "${f%.png}.jpg" >/dev/null
  echo "PICTURE $(basename "$f" .png)"; base64 -b 180 -i "${f%.png}.jpg"; echo "END"
done
[ "$(ls "$O"/s/*.png | wc -l)" -eq 15 ] && ok "fifteen pages" || no "fifteen pages"
echo "$FAILS failed"; [ $FAILS = 0 ]
