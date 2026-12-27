#!/bin/bash
# fortuan-lock on a pretended screen: set, lock, a wrong try, the right one, numbers by mouse, forget. Pictures: $1 (a folder).
# Needs xvfb, libxtst-dev, imagemagick.
set -u
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); O=${1:-$W}; mkdir -p "$O"; bad=0
check() { if [ "$1" = "$2" ]; then echo "ok    $3"; else echo "FAIL  $3 ($1, not $2)"; bad=1; fi; }
gcc -O2 -Wall -Wextra -o "$W/fortuan-lock" "$H/../programs/fortuan-lock.c" -I/usr/include/cairo -lX11 -lcairo -lcrypt -lm || exit 1
cat > "$W/type.c" <<'C'
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int n, char** a) {
  Display* d = XOpenDisplay(NULL);
  if (n == 4) { XTestFakeMotionEvent(d, 0, atoi(a[2]), atoi(a[3]), 0); XTestFakeButtonEvent(d, 1, True, 0); XTestFakeButtonEvent(d, 1, False, 0); }
  else for (const char* s = a[1]; *s; ++s) {
    KeyCode k = XKeysymToKeycode(d, *s == '\n' ? XK_Return : *s == '\b' ? XK_BackSpace : *s == '\033' ? XK_Escape : (KeySym)*s);
    XTestFakeKeyEvent(d, k, True, 0); XTestFakeKeyEvent(d, k, False, 0);
  }
  XFlush(d); XSync(d, False); usleep(300000); return 0;
}
C
gcc -o "$W/type" "$W/type.c" -lX11 -lXtst || exit 1
Xvfb :87 -screen 0 1440x900x24 > /dev/null 2>&1 & X=$!; trap 'kill $X; rm -rf "$W"' EXIT; sleep 1
export DISPLAY=:87 HOME=$W; L=$W/fortuan-lock; t() { "$W/type" "$@"; }
$L; check $? 2 "no password chosen: it does not lock"
$L set words & p=$!; sleep 0.6; t $'abc\n'; t $'\b\b\bnight train\n'; t $'night trai\n'; t $'night train\n'; import -window root "$O/lock-set.png"; t $'night train\n'; wait $p; check $? 0 "a password, asked twice (too short and two different ones are not taken)"
check "$(stat -c %a "$W/.fortuan-lock") $(head -c4 "$W/.fortuan-lock") $(grep -c train "$W/.fortuan-lock")" '600 w$y$ 0' "kept without the password itself"
$L & p=$!; sleep 0.6; t $'\033'; t 'night'; import -window root "$O/lock.png"; t $'\n'; sleep 1.3; kill -0 $p 2>/dev/null; check $? 0 "neither Escape nor a wrong word opens it"
t $'night train\n'; wait $p; check $? 0 "the right one does"
$L set numbers & p=$!; sleep 0.6; t $'2580\n'; t $'2580\n'; wait $p; check $? 0 "numbers"
$L & p=$!; sleep 0.6; for y in 520 582 644 706; do t click 720 $y; done; import -window root "$O/lock-numbers.png"; t click 794 706; wait $p; check $? 0 "typed with the mouse"
$L forget & p=$!; sleep 0.6; t $'\033'; wait $p; check "$? $(ls -A "$W" | grep -c '^.fortuan-lock$')" "3 1" "Escape leaves it as it was"
$L forget & p=$!; sleep 0.6; t $'2580\n'; wait $p; check "$? $(ls -A "$W" | grep -c '^.fortuan-lock$')" "0 0" "taken away again"
[ $bad = 0 ] && echo "all good"; exit $bad
