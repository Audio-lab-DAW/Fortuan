#!/bin/bash
# The checks of `screens` with a pretended xrandr and pretended plugs: no second screen needed, one second.
set -u
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; bad=0
check() { if [ "$1" = "$2" ]; then echo "ok    $3"; else echo "FAIL  $3 ($1, not $2)"; bad=1; fi; }
mkdir -p "$W"/{bin,tools,run} "$W"/sys/class/drm/card1-{eDP-1,DP-1,DP-2}
cp "$H/../system/usr/lib/fortuan-system/screens" "$W/tools/"
plug() { echo "$2" > "$W/sys/class/drm/card1-$1/status"; }
plug eDP-1 connected; plug DP-1 connected; plug DP-2 disconnected
printf '#!/bin/bash\n[ $# = 0 ] && exec cat "%s/x"\necho "$*" >> "%s/told"; [ ! -e "%s/no" ]\n' "$W" "$W" "$W" > "$W/bin/xrandr"
printf '#!/bin/bash\necho "$*" > "%s/stage"\n' "$W" > "$W/tools/fortuan-stage"; printf '#!/bin/bash\nexit 0\n' > "$W/bin/pkill"; chmod +x "$W"/bin/* "$W/tools/fortuan-stage"
export PATH=$W/bin:$PATH FORTUAN_RUN=$W/run FORTUAN_SYS=$W/sys
S=$W/tools/screens; told() { cat "$W/told" 2>/dev/null; rm -f "$W/told"; }
x() { printf 'Screen 0: minimum 320 x 200\neDP-1 connected primary 2880x1800+0+0 (normal left) 331mm x 207mm\n   2880x1800 60.00*+\nDP-1 %s (normal left)\n   1920x1080 60.00 +\nDP-2 disconnected (normal left)\n' "$1" > "$W/x"; }
$S note; check "$(cat "$W/run/screens/list")" DP-1 "only the outside screen that is plugged in is noted"
x connected
$S same; check "$(told)" "--output eDP-1 --primary --output DP-2 --off --output DP-1 --auto --same-as eDP-1 --scale-from 2880x1800" "the same picture, as large as the inside one"
$S stage; sleep .3; check "$(told) $(cat "$W/stage")" "--output eDP-1 --primary --output DP-2 --off --output DP-1 --auto --scale 1x1 --right-of eDP-1 DP-1" "the stage page beside it"
$S off; check "$(told)" "--output eDP-1 --primary --output DP-1 --off --output DP-2 --off" "dark again, the inside one stays"
touch "$W/no"; check "$($S same) $?" "This screen did not come on 1" "a screen that does not come on: said"; rm "$W/no" "$W/told"
x disconnected; plug DP-1 disconnected; $S note; check "$(cat "$W/run/screens/list")" "" "pulled out"
check "$($S same) $? $(told)" "No other screen 1 " "nothing there: nothing is changed"
[ $bad = 0 ] && echo "all good"; exit $bad
