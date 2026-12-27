#!/bin/bash
# Runs as the first program in trackpad_test.sh's virtual machine; every line "GOOD" or "BAD" is one check.
export PATH=/usr/bin:/usr/sbin:/bin:/sbin
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev; mount -t tmpfs t /run
exec > /dev/ttyS0 2>&1
D=/run/fortuan/disk/data; mkdir -p $D /etc/fortuan-system; : > $D/settings.env
T=/usr/lib/fortuan-system/trackpad
ok() { if [ "$2" = "$3" ]; then echo "GOOD $1"; else echo "BAD $1: '$2' instead of '$3'"; fi; }
told() { sleep "${1:-0.5}"; cat /proc/pretend; }
which_() { basename "$(readlink -f /sys/bus/spi/devices/*/driver)"; }
names() { cat /sys/class/input/event*/device/name | grep SPI | sort | paste -sd, -; }
start() { rm -f /run/ready; $T start & S=$!; for _ in $(seq 150); do [ -e /run/ready ] && break; sleep 0.1; done; [ -e /run/ready ] || echo "BAD it never said ready"; }
end() { kill $S 2>/dev/null; echo "touch 1 9 0" > /proc/pretend; echo "touch 0 0 0" > /proc/pretend; wait $S 2>/dev/null; }
state() { [ -e $D/trackpad.trying ] && echo trying || echo clear; }
back() { modprobe -r applespi-tap; modprobe -r applespi; lsmod | grep -q applespi && echo "BAD a driver stayed: $(lsmod | grep applespi)"; modprobe applespi; sleep 1; : > $D/settings.env; rm -f $D/trackpad.trying; cat /proc/pretend > /dev/null; }
P=/sys/module/pretend/parameters
insmod /pretend.ko; modprobe applespi; sleep 1
ok "the kernel's own driver comes up" "$(which_) $(names)" "applespi Apple SPI Keyboard,Apple SPI Touchpad"
cat /proc/pretend > /dev/null

start; ok "ours takes over" "$(which_) $(names)" "applespi-tap Apple SPI Keyboard,Apple SPI Touchpad"
ok "it says so" "$(cat /run/fortuan/trackpad)" taps
ok "not trusted yet" "$(state)" trying
ok "the motor is found and taken over" "$(told | grep -c 'mode 1')" 1
echo "key 4" > /proc/pretend; echo up > /proc/pretend; sleep 0.5
ok "a key alone is not enough" "$(state)" trying
/touch read > /run/read & R=$!; sleep 0.3
echo "touch 2 70 0" > /proc/pretend; sleep 0.6
ok "the first touch: trusted" "$(state)" clear
wait $S; ok "and nothing waits any more" "$?" 0
echo "touch 2 140 1" > /proc/pretend; sleep 0.3; ok "a press: a click" "$(told)" "tap click 150 32"
echo "touch 0 0 0" > /proc/pretend; sleep 0.3; ok "let go: a tick" "$(told)" "tap tick 150 32"
ok "every finger with its pressure" "$(sed -n 1,3p /run/read | paste -sd/ -)" \
  "2 fingers, clicked 0, motor 1 | 0: 0 0 pressure 70 | 1: 6552 0 pressure 71/2 fingers, clicked 1, motor 1 | 0: 0 0 pressure 140 | 1: 6552 0 pressure 141/0 fingers, clicked 0, motor 1"
/touch tap 1 200 10; ok "a tap a program orders" "$(told)" "tap click 200 10"
/touch tap 0 60 90; ok "a light one" "$(told)" "tap tick 60 90"
/touch tap 7 1 1 2> /dev/null; ok "nonsense is refused" "$?$(told 0.2)" 1
/touch quiet > /dev/null & Q=$!; sleep 0.3
echo "touch 1 140 1" > /proc/pretend; echo "touch 0 0 0" > /proc/pretend; ok "own clicks rest while a program asks" "$(told)" ""
kill -9 $Q; wait $Q 2>/dev/null
echo "touch 1 140 1" > /proc/pretend; ok "they are back when it dies" "$(told)" "tap click 150 32"
echo "touch 0 0 0" > /proc/pretend; told > /dev/null
echo 1 > $P/resting; /touch tap 1 90 9; ok "a motor that rests is woken, the tap comes" "$(told | paste -sd/ -)" "refused click 90 9/mode 1/tap click 90 9"
for i in $(seq 300); do echo "touch 1 $i 0" > /proc/pretend; [ $((i % 10)) = 0 ] && /touch tap 0 $((i % 255)) 5; done
ok "300 reports, 30 taps, nothing broken" "$(told 1 | grep -c BROKEN)" 0
ok "and the fingers still come" "$(tail -1 /run/read | grep -c 'pressure 300')" 1
/touch caps "$(grep -l "Apple SPI Keyboard" /sys/class/input/event*/device/name | sed "s,/device.*,,; s,.*/,/dev/input/,")"; ok "caps lock light" "$(told | grep -c 'told 1 0151')" 1
modprobe -r applespi-tap 2>/dev/null; ok "it cannot be pulled away under a program" "$(which_)" applespi-tap
kill $R; sleep 0.3

back; echo 1 > $P/deaf; start; ok "it does not come up: the normal driver is back" "$(which_) $(names)" "applespi Apple SPI Keyboard,Apple SPI Touchpad"
ok "and stays from now on" "$(grep TAPS $D/settings.env) $(state)" "TRACKPAD_TAPS=off clear"; end
echo 0 > $P/deaf; start; ok "switched off is kept" "$(which_) $(cat /run/fortuan/trackpad)" "applespi normal: switched off"; end
back; start; end; ok "the power button was held" "$(state)" trying
modprobe -r applespi-tap; modprobe applespi; sleep 1; start
ok "next start: the normal driver, no second try" "$(which_) $(grep TAPS $D/settings.env) $(state)" "applespi TRACKPAD_TAPS=off clear"; end
back; start; $T stop; ok "switched off in good order" "$(state)" clear; end
back; echo 0 > $P/motor; start; told > /dev/null; ok "a trackpad without a motor" "$(which_) $(names)" "applespi-tap Apple SPI Keyboard,Apple SPI Touchpad"
/touch tap 1 200 10 2> /dev/null; ok "a tap says that there is none" "$?" 1; echo "touch 1 140 1" > /proc/pretend; ok "nothing is sent to it" "$(told)" ""; end
echo 1 > $P/motor; back
for i in 1 2 3 4 5 6 7 8; do start; end; back; done; ok "to and fro eight times" "$(which_)" applespi
ok "the kernel has nothing to complain about" "$(dmesg | grep -v 'report a bug' | grep -ciE 'BUG|WARNING|Oops|Call Trace|corrupted|timed out')" 0
dmesg | grep -v 'report a bug' | grep -iE 'BUG|WARNING|Oops|Call Trace|corrupted|timed out' | head -20
[ -n "${SHOW:-}" ] && dmesg | tail -80
echo "END"; sync; echo o > /proc/sysrq-trigger; sleep 10
