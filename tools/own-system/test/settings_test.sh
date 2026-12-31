#!/bin/bash
# The checks of `settings` and `fans` on pretended folders: no root, no Mac, one second.
set -u
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; bad=0
check() { if [ "$1" = "$2" ]; then echo "ok    $3"; else echo "FAIL  $3 ($1, not $2)"; bad=1; fi; }
mkdir -p "$W"/{data,run/pace.d,etc,tools,sys/devices/platform/applesmc.768}
cp "$H"/../system/usr/lib/fortuan-system/{settings,fans} "$W/tools/"; cp "$H/../system/etc/fortuan-system/settings.env" "$W/data/"
printf '#include <stdio.h>\n#include "input_shared.h"\nint main(void) { FnInput s; fnInputUsual(&s); return fwrite(&s, sizeof s, 1, stdout) != 1; }\n' | gcc -I"$H/../../../native/app/os" -x c -o "$W/tools/fortuan-input-usual" - -lm || exit 1
export FORTUAN_DATA=$W/data FORTUAN_RUN=$W/run FORTUAN_ETC=$W/etc FORTUAN_SYS=$W/sys
S=$W/tools/settings; line() { sed -n "s/^$1=//p" "$W/data/settings.env" | paste -sd, -; }
F=$W/sys/devices/platform/applesmc.768; for i in 1 2; do echo 2000 > $F/fan${i}_min; echo 6000 > $F/fan${i}_max; done
$S start; check "$(head -c4 "$W/run/input")" FNI2 "a first start writes the usual input settings"
check "$(readlink "$W/etc/localtime")" /usr/share/zoneinfo/Europe/Brussels "and sets the time zone"
printf X | dd of="$W/run/input" bs=1 seek=20 conv=notrunc status=none; $S keep; rm "$W/run/input"; $S start
check "$(dd if="$W/run/input" bs=1 skip=20 count=1 status=none)" X "what was kept is there at the next start"
echo damaged > "$W/data/input"; $S start; check "$(head -c4 "$W/run/input")" FNI2 "a damaged file starts new"
$S put TIMEZONE America/New_York; check "$(line TIMEZONE) $(readlink "$W/etc/localtime")" "America/New_York /usr/share/zoneinfo/America/New_York" "another place"
printf '#!/bin/sh\necho "$1" >> "$0.told"; [ -e "$0.no" ] || exit 0; echo "This battery does not take a limit"; exit 1\n' > "$W/tools/fortuan-battery"; chmod +x "$W/tools/fortuan-battery"
$S put BATTERY_CARE on; check "$(line BATTERY_CARE) $(cat "$W/tools/fortuan-battery.told")" "on on" "battery care: the chip is told"
$S put BATTERY_CARE off; touch "$W/tools/fortuan-battery.no"; check "$($S put BATTERY_CARE on 2>&1) $? $(line BATTERY_CARE)" "This battery does not take a limit 1 off" "a battery that can't: said, and it stays off"
mkdir -p "$W/sys/module/applespi_tap/parameters"; h=$W/sys/module/applespi_tap/parameters/haptic; echo 1 > "$h"
$S put TRACKPAD_TAPS off; check "$(line TRACKPAD_TAPS) $(cat "$h")" "off 0" "the trackpad's taps: off at once"
$S put TRACKPAD_TAPS on; check "$(line TRACKPAD_TAPS) $(cat "$h")" "on 1" "and on"
p=${h%/*}; for f in strength softness click_pressure; do echo 1 > "$p/haptic_$f"; done; tuned() { echo $(cat "$p"/haptic_{click_pressure,strength,softness}); }
$S feel; check "$(tuned)" "0 70 64" "a click as it comes: medium"
$S put TRACKPAD_PRESS soft; $S put TRACKPAD_FEEL hard; check "$(tuned)" "90 150 32" "a light press, a hard tap"
$S put KEYBOARD ch:fr_mac; check "$(line KEYBOARD) $(line KEYBOARD_VARIANT)" "ch fr_mac" "a keyboard with a variant"
$S put KEYBOARD be; check "$(line KEYBOARD)|$(line KEYBOARD_VARIANT)" "be|" "and one without"
for x in 'KEYBOARD us;reboot' 'TIMEZONE ../../etc/shadow' 'DPI 5' 'FANS off' 'TOUCH_GRAB $(id)'; do $S put ${x%% *} "${x#* }" 2>/dev/null; check $? 1 "refused: $x"; done
$S put FANS high; check "$(cat $F/fan1_min) $(cat $F/fan2_min)" "4400 4400" "high: never below 60 %"
$S put FANS normal; check "$(cat $F/fan1_min)" 2000 "normal: the chip's own again"
printf 'busy live' > "$W/run/pace.d/say"; "$W/tools/fans"; check "$(cat $F/fan1_min)" 3400 "Live turns them up"
printf 'test 1' > "$W/run/pace.d/say"; $S put FANS high; check "$(cat $F/fan1_min)" 2000 "the heat test has the chip's own"
: > "$W/run/pace.d/say"; $S put FANS quiet; check "$(cat $F/fan1_min) $(line PACE)" "2000 quiet" "quiet: a cooler processor"
$S put FANS normal; check "$(line PACE)" "" "and back"
check "$(grep -c . "$W/data/settings.env")" "$(($(grep -c . "$H/../system/etc/fortuan-system/settings.env") + 1))" "no line is there twice"
mkdir -p "$W"/data/{wifi,bluetooth/AA,home} "$W/etc/fortuan-system"; cp "$H/../system/etc/fortuan-system/settings.env" "$W/etc/fortuan-system/"; echo x | tee "$W"/data/wifi/n "$W"/data/bluetooth/AA/i > "$W/data/home/song.421"
$S fresh; $S put TIMEZONE Asia/Tokyo; $S start
check "$(cmp "$W/data/settings.env" "$W/etc/fortuan-system/settings.env" && ls "$W"/data/wifi "$W"/data/bluetooth | grep -vc ':$\|^$') $(ls "$W/data/home") $(ls "$W/data/fresh" 2>/dev/null)" "0 song.421 " "start fresh: as it came at the next start, songs stay"
$S put TIMEZONE Asia/Tokyo; $S start; check "$(line TIMEZONE)" Asia/Tokyo "and only once"
[ $bad = 0 ] && echo "all good"; exit $bad
