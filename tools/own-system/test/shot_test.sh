#!/bin/bash
# fortuan-shot on a pretended screen, with a pretended output playing 440 Hz: pictures, a dragged part, the clipboard, a film.
# Needs xvfb, libxtst-dev, libx264-dev, imagemagick, ffmpeg (to look into the film), xclip.
set -u
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); O=${1:-$W}; mkdir -p "$O" "$W/run/pace.d" "$W/home"; bad=0
check() { if [ "$1" = "$2" ]; then echo "ok    $3"; else echo "FAIL  $3 ($1, not $2)"; bad=1; fi; }
between() { if awk -v a="$1" -v b="$2" -v c="$3" 'BEGIN { exit !(a >= b && a <= c) }'; then echo "ok    $4 ($1)"; else echo "FAIL  $4 ($1, not $2 to $3)"; bad=1; fi; }
gcc -O2 -Wall -Wextra -o "$W/shot" "$H/../programs/fortuan-shot.c" -I/usr/include/cairo -lX11 -lXext -lXfixes -lcairo -l:libx264.a -lm -lpthread -ldl || exit 1
cat > "$W/play.c" <<'C'
#include "film-sound.h"
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
int main(void) {   // an output at 44.1 kHz that plays from a second after the film began
  char n[256]; film_file(n, sizeof n, getenv("XDG_RUNTIME_DIR"));
  int f; while ((f = open(n, O_RDWR)) < 0) usleep(20000);
  usleep(50000); film_ring* m = mmap(0, sizeof *m, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
  m->owner = 1; m->rate = 44100; usleep(2400000);
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); unsigned long k = 0;
  while (!access(n, F_OK)) {
    clock_gettime(CLOCK_MONOTONIC, &b); const unsigned long to = (unsigned long)(((b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9) * 44100);
    for (; k < to; ++k) { const int v = (int)(sin(k * 2 * M_PI * 440 / 44100) * 1e9); m->s[m->at % FILM_FRAMES][0] = v; m->s[m->at % FILM_FRAMES][1] = v; m->at++; }
    usleep(3000);
  }
  return 0;
}
C
cat > "$W/mouse.c" <<'C'
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int n, char** a) {
  Display* d = XOpenDisplay(NULL); const Window r = DefaultRootWindow(d);
  if (*a[1] == 'g') {   // the ground: a root picture, orange on blue
    Pixmap p = XCreatePixmap(d, r, 1280, 800, (unsigned)DefaultDepth(d, 0)); GC g = XCreateGC(d, p, 0, NULL);
    XSetForeground(d, g, 0x204060); XFillRectangle(d, p, g, 0, 0, 1280, 800); XSetForeground(d, g, 0xe08020); XFillRectangle(d, p, g, 200, 100, 400, 300);
    XSetWindowBackgroundPixmap(d, r, p); XClearWindow(d, r); XSync(d, False); pause();
  }
  XTestFakeMotionEvent(d, 0, atoi(a[2]), atoi(a[3]), 0); if (n > 3 && *a[1] != 'm') XTestFakeButtonEvent(d, 1, *a[1] == 'd', 0); XSync(d, False); return 0; }
C
gcc -o "$W/play" "$W/play.c" -I"$H/../programs" -lm && gcc -o "$W/mouse" "$W/mouse.c" -lX11 -lXtst || exit 1
Xvfb :89 -screen 0 1280x800x24 > /dev/null 2>&1 & X=$!; trap 'kill $G $X; rm -rf "$W"' EXIT; G=; sleep 1
export DISPLAY=:89 HOME=$W/home XDG_RUNTIME_DIR=$W/run FORTUAN_OS_STATE=$W/run; P=$HOME/Pictures
"$W/mouse" ground & G=$!; sleep .5
echo "busy live" > "$W/run/pace.d/say"; "$W/shot" picture; "$W/shot" film; check "$(ls "$P" 2>/dev/null | wc -l)" 0 "nothing while Live is on"
echo "" > "$W/run/pace.d/say"
"$W/shot" picture & sleep 1.5; import -window root "$O/shot-sign.png"; wait $!
f=$(ls "$P"/*.png); check "$(identify -format '%wx%h' "$f") $(convert "$f" -format '%[hex:p{300,200}]' info:)" "1280x800 E08020" "a picture of the whole screen"
if command -v xclip > /dev/null; then xclip -selection clipboard -t image/png -o | cmp - "$f"; check $? 0 "and it can be pasted"; fi
rm "$P"/*; "$W/shot" area & sleep .5; "$W/mouse" d 200 100; "$W/mouse" m 400 300; sleep .2; import -window root "$O/shot-area.png"; "$W/mouse" m 600 400; "$W/mouse" u 600 400; wait $!
f=$(ls "$P"/*.png); check "$(identify -format '%wx%h' "$f") $(convert "$f" -format '%k' info:)" "400x300 1" "a dragged part, exactly"
rm "$P"/*; "$W/play" & "$W/shot" film & S=$!; sleep 7; "$W/shot" film; sleep 1; import -window root "$O/shot-film.png"; wait $S
f=$(ls "$P"/*.mov); check "$(ls "$P" | wc -l)" 1 "one film, nothing half made beside it"
ffprobe -v error -show_entries stream=codec_name,width,height,sample_rate,duration -of default=nw=1 "$f" > "$W/probe"; cat "$W/probe" | paste -sd' ' -
check "$(sed -n 's/codec_name=//p' "$W/probe" | paste -sd' ' -)" "h264 pcm_s16le" "H.264 and plain sound"
v=$(sed -n 's/^duration=//p' "$W/probe" | sed -n 1p) a=$(sed -n 's/^duration=//p' "$W/probe" | sed -n 2p); between "$v" 5 6.2 "as long as it took"; between "$(awk "BEGIN { print $v - $a }")" -0.25 0.25 "sound and picture are equally long"
between "$(ffprobe -v error -count_frames -show_entries stream=nb_read_frames -select_streams v -of csv=p=0 "$f" | tr -d ,)" 120 190 "about 30 pictures a second"
ffmpeg -v error -i "$f" -f null - 2> "$W/err"; check "$(wc -c < "$W/err")" 0 "every picture can be read"
ffmpeg -v error -ss 3 -i "$f" -frames:v 1 "$W/one.png"; c=$(convert "$W/one.png" -format '%[fx:int(255*p{300,200}.r+.5)]' info:); between "$c" 221 227 "colours stay"
q=$(ffmpeg -v info -i "$f" -af silencedetect=n=-50dB:d=0.3 -f null - 2>&1 | sed -n 's/.*silence_end: \([0-9.]*\).*/\1/p' | head -1); between "$q" 0.8 1.3 "sound begins where it began"
t=$(ffmpeg -v error -ss 2 -t 3 -i "$f" -ac 1 -f s16le - | python3 -c 'import sys,array; a=array.array("h",sys.stdin.buffer.read()); n=sum(1 for i in range(1,len(a)) if a[i-1]<0<=a[i]); j=max(abs(a[i]-a[i-1]) for i in range(1,len(a))); print(n/3, j<1500)'); check "${t#* }" True "without clicks"; between "${t% *}" 438 442 "the right pitch"
[ $bad = 0 ] && echo "all good"; exit $bad
