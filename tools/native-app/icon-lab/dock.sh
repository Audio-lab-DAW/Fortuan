#!/bin/bash
# lab: does the Dock show the new icon after the updater's own swap? dock.sh <old.zip> <new.zip> <variant> <out>
set -u
OLD=$1 NEW=$2 V=$3 OUT=$4; mkdir -p "$OUT" work/new
APP="/Applications/Fortuan Native.app"; P="Contents/MacOS/Fortuan Native"
LS=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
shot() { screencapture -x "$OUT/full.png" && H=$(sips -g pixelHeight "$OUT/full.png" | awk '/Height/{print $2}') && W=$(sips -g pixelWidth "$OUT/full.png" | awk '/Width/{print $2}') \
  && sips --cropToHeightWidth 260 "$W" --cropOffset $((H-260)) 0 "$OUT/full.png" --out "$OUT/$1.png" >/dev/null
  sips -s format jpeg -s formatOptions 60 --resampleWidth 900 "$OUT/$1.png" --out "$OUT/s.jpg" >/dev/null; echo "SHOT $1 $(base64 -i "$OUT/s.jpg" | tr -d "\n")"; rm -f "$OUT/full.png"; }
quit() { pkill -x "Fortuan Native"; for i in $(seq 20); do pgrep -x "Fortuan Native" >/dev/null || break; sleep .5; done; sleep 4; }
sw_vers
ditto -x -k "$OLD" /Applications; xattr -cr "$APP"
defaults write com.apple.dock persistent-apps -array "<dict><key>tile-data</key><dict><key>file-data</key><dict><key>_CFURLString</key><string>$APP</string><key>_CFURLStringType</key><integer>0</integer></dict></dict></dict>"
defaults write com.apple.dock tilesize -int 100; defaults write com.apple.dock show-recents -bool false; killall Dock; sleep 8
open "$APP"; sleep 15; shot 1-old-open
quit; shot 2-old-closed
ditto -x -k "$NEW" work/new; xattr -cr work/new
PAY="$PWD/work/new/Fortuan Native.app"
if [ "$V" = plain ]; then "$PAY/$P" --update-finish 999999 "$PAY" "$APP" "$PWD/work/r.json" x
else
  FN_UPDATE_NO_START=1 "$PAY/$P" --update-finish 999999 "$PAY" "$APP" "$PWD/work/r.json" x
  touch "$APP"; "$LS" -f "$APP"; open "$APP"
fi
cat work/r.json; sleep 3; shot 3-new-open-3s; sleep 15; shot 4-new-open-18s
defaults read "$APP/Contents/Info" CFBundleShortVersionString
quit; shot 5-new-closed
open "$APP"; sleep 12; shot 6-new-open-again
