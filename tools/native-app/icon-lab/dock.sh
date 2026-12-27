#!/bin/bash
# lab: does the Dock show the new icon after the updater's own swap? dock.sh <old.zip> <new.zip> <variant> <out>
set -u
OLD=$1 NEW=$2 V=$3 OUT=$4; mkdir -p "$OUT" work/new
APP="/Applications/Fortuan Native.app"; P="Contents/MacOS/Fortuan Native"
LS=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
shot() { screencapture -x "$OUT/full.png" && H=$(sips -g pixelHeight "$OUT/full.png" | awk '/Height/{print $2}') && W=$(sips -g pixelWidth "$OUT/full.png" | awk '/Width/{print $2}') \
  && sips --cropToHeightWidth 180 500 --cropOffset $((H-180)) $((W/2-250)) "$OUT/full.png" --out "$OUT/$1.png" >/dev/null
  sips -s format jpeg -s formatOptions 60 "$OUT/$1.png" --out "$OUT/s.jpg" >/dev/null; echo "SHOT $1 $(base64 -i "$OUT/s.jpg" | tr -d "\n")"; rm -f "$OUT/full.png"; }
quit() { pkill -x "Fortuan Native"; for i in $(seq 20); do pgrep -x "Fortuan Native" >/dev/null || break; sleep .5; done; sleep 4; }
sw_vers
ditto -x -k "$OLD" /Applications; xattr -cr "$APP"
defaults write com.apple.dock persistent-apps -array "<dict><key>tile-data</key><dict><key>file-data</key><dict><key>_CFURLString</key><string>$APP</string><key>_CFURLStringType</key><integer>0</integer></dict></dict></dict>"
defaults write com.apple.dock tilesize -int 100; defaults write com.apple.dock show-recents -bool false; killall Dock; sleep 8
ver() { echo "PROBE $1: $(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$APP/Contents/Info.plist") running: $(pgrep -x "Fortuan Native" | tr '\n' ' ')"; }
SET="$HOME/Library/Application Support/Fortuan Native"
open "$APP"; sleep 8; shot 0-old-open; ver before; ls "$SET"; ls "$SET/icon-shown"
mkdir -p "$SET/updates"; ditto -x -k "$NEW" "$SET/updates/new"; xattr -cr "$SET/updates/new"
PAY="$SET/updates/new/Fortuan Native.app"; OLDPID=$(pgrep -x "Fortuan Native" | head -1)
"$PAY/$P" --update-finish "$OLDPID" "$PAY" "$APP" "$SET/updates/result.json" 1.866 & F=$!
sleep 1; kill "$OLDPID"; wait $F; echo "PROBE finish exit $?"; cat "$SET/updates/result.json"; echo
sleep 4; shot 1-updated-open; ver after; echo "PROBE note $(cat "$SET/icon-shown")"
quit; shot 2-closed; open "$APP"; sleep 8; shot 3-open-again; ver again
