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
echo '#define FN_ICON_ID "0123456789abcdef"' > work/fn_version.h
clang++ -std=c++20 -Iwork -Inative/app -o work/tell tools/native-app/icon-lab/tell.cpp native/app/frame/{icon_refresh,store,json}.cpp -framework CoreServices || exit 1
ditto -x -k "$OLD" /Applications; xattr -cr "$APP"
defaults write com.apple.dock persistent-apps -array "<dict><key>tile-data</key><dict><key>file-data</key><dict><key>_CFURLString</key><string>$APP</string><key>_CFURLStringType</key><integer>0</integer></dict></dict></dict>"
defaults write com.apple.dock tilesize -int 100; defaults write com.apple.dock show-recents -bool false; killall Dock; sleep 8
open "$APP"; sleep 6; shot 0-old-open
quit
ditto -x -k "$NEW" work/new; xattr -cr work/new
PAY="$PWD/work/new/Fortuan Native.app"
FN_UPDATE_NO_START=1 "$PAY/$P" --update-finish 999999 "$PAY" "$APP" "$PWD/work/r.json" x; cat work/r.json; echo
R="$APP/Contents/Resources"
say() { echo "PROBE $1: $(work/probe "$APP")"; }
restart() { killall Dock; sleep 5; shot "$1"; }
shot 1-swapped-nothing-done; ls -la "$(getconf DARWIN_USER_CACHE_DIR)" | grep dock
mkdir -p work/set; time work/tell "$APP" "$PWD/work/set"; open "$APP"; sleep 3; shot 2-told-and-open-3s; sleep 5; shot 3-open-8s
work/tell "$APP" "$PWD/work/set"
quit; shot 4-closed; open "$APP"; sleep 6; shot 5-open-again
echo other > work/set/icon-shown; work/tell "$APP" "$PWD/work/set"; sleep 4; shot 6-told-while-open
