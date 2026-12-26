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
open "$APP"; sleep 9; shot 1-old-open
quit; shot 2-old-closed
ditto -x -k "$NEW" work/new; xattr -cr work/new
PAY="$PWD/work/new/Fortuan Native.app"
if [ "$V" = rename ]; then
  mv "$PAY/Contents/Resources/icon.icns" "$PAY/Contents/Resources/icon-1863.icns"
  plutil -replace CFBundleIconFile -string icon-1863.icns "$PAY/Contents/Info.plist"; codesign --force --deep -s - "$PAY"
fi
FN_UPDATE_NO_START=1 "$PAY/$P" --update-finish 999999 "$PAY" "$APP" "$PWD/work/r.json" x; cat work/r.json; echo
if [ "$V" = plain ]; then open "$APP"; fi
if [ "$V" = rename ]; then open "$APP"; fi
if [ "$V" = note ]; then "$LS" -f "$APP"; osascript -l JavaScript -e "ObjC.import('AppKit'); \$.NSWorkspace.sharedWorkspace.noteFileSystemChanged('$APP')"; open "$APP"; fi
sleep 3; shot 3-new-open-3s; sleep 9; shot 4-new-open-12s
quit; shot 5-new-closed
if [ "$V" = plain ]; then
  killall Dock; sleep 7; shot 6-dock-restarted
  open "$APP"; sleep 8; shot 7-open-after-dock; quit
  killall iconservicesagent; killall Dock; sleep 7; shot 8-iconservices-and-dock
else open "$APP"; sleep 9; shot 6-new-open-again; fi
