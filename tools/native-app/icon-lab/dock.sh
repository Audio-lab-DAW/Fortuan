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
clang -fobjc-arc -framework AppKit -o work/probe tools/native-app/icon-lab/probe.m
ditto -x -k "$OLD" /Applications; xattr -cr "$APP"
defaults write com.apple.dock persistent-apps -array "<dict><key>tile-data</key><dict><key>file-data</key><dict><key>_CFURLString</key><string>$APP</string><key>_CFURLStringType</key><integer>0</integer></dict></dict></dict>"
defaults write com.apple.dock tilesize -int 100; defaults write com.apple.dock show-recents -bool false; killall Dock; sleep 8
open "$APP"; sleep 6; echo "PROBE 0 old: $(work/probe "$APP")"
quit
ditto -x -k "$NEW" work/new; xattr -cr work/new
PAY="$PWD/work/new/Fortuan Native.app"
FN_UPDATE_NO_START=1 "$PAY/$P" --update-finish 999999 "$PAY" "$APP" "$PWD/work/r.json" x; cat work/r.json; echo
R="$APP/Contents/Resources"
say() { echo "PROBE $1: $(work/probe "$APP")"; }
restart() { killall Dock; sleep 5; shot "$1"; }
say "a swapped"; restart 3a-swapped
"$LS" -f "$APP"; sleep 1; say "b lsregister"; sleep 15; say "b2 15 s later"
cp -R "$APP" "/Applications/F2.app"; echo "PROBE c copy elsewhere: $(work/probe /Applications/F2.app)"; rm -rf /Applications/F2.app
touch "$R/icon.icns" "$R" "$APP/Contents" "$APP"; "$LS" -f "$APP"; sleep 1; say "d all touched"
"$LS" -u "$APP"; sleep 1; "$LS" -f "$APP"; sleep 1; say "e unregistered, registered"
mv "$APP" /Applications/away.app; sleep 2; mv /Applications/away.app "$APP"; "$LS" -f "$APP"; sleep 1; say "f moved away and back"
C=$(getconf DARWIN_USER_CACHE_DIR); ls -d "$C"*icon* /Library/Caches/*icon*
rm -rf "$C"com.apple.iconservices* ; killall iconservicesagent; sleep 2; say "g user cache gone, agent"; restart 4g-dock
mv "$R/icon.icns" "$R/icon-2.icns"; plutil -replace CFBundleIconFile -string icon-2.icns "$APP/Contents/Info.plist"; codesign --force --deep -s - "$APP" 2>/dev/null; "$LS" -f "$APP"; sleep 1; say "h renamed icon file"; restart 5h-dock
sudo rm -rf /Library/Caches/com.apple.iconservices.store; sudo killall iconservicesd iconservicesagent; sleep 3; say "i system cache gone"; restart 6i-dock
