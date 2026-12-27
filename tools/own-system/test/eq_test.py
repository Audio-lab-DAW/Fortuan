#!/usr/bin/env python3
"""The outputs' equalizer (programs/fortuan-eq.c), measured with tones: the filters by themselves, and as a part of ALSA.
  eq_test.py        needs gcc, libasound2-dev and alsa-utils; no sound card"""
import array, math, os, subprocess, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__)); P = HERE + '/../programs'; bad = 0
def check(ok, what, got=''):
    global bad; bad += not ok; print('ok  ' if ok else 'BAD ', what, f'({got})' if got != '' else '')
T = tempfile.mkdtemp()
C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "fortuan-eq.h"
#define R 44100.0
static eq_state e;
static void use(const char *t, int split) { eq_set s; if (!eq_parse(t, &s)) { puts("0"); exit(1); } eq_init(&e, R); eq_use(&e, &s, split, 1); }
static double db(double f, int a, int b, double size) {   // loudness of a tone in one channel, or in two added together
  double re = 0, im = 0; const int n = 44100;
  for (int i = 0; i < 2 * n; i++) { double w = 2 * EQ_PI * f * i / R, in[2] = {size * sin(w), size * sin(w)}, o[4]; eq_frame(&e, in, o);
    if (i >= n) { double v = o[a] + (b < 0 ? 0 : o[b]); re += v * cos(w); im += v * sin(w); } }
  return 20 * log10(2 * sqrt(re * re + im * im) / n / size + 1e-12);
}
int main(void) {
  use("band b 1000 -6 1\nend\n", 0); printf("bell %.2f %.2f\n", db(1000, 0, -1, .1), db(60, 0, -1, .1));
  use("band l 100 6 0.7\nband h 8000 -4 0.7\nend\n", 0); printf("shelves %.2f %.2f\n", db(25, 0, -1, .1), db(18000, 0, -1, .1));
  use("split 2500\nend\n", 1); double worst = 0, f;
  for (f = 40; f < 18000; f *= 1.3) worst = fmax(worst, fabs(db(floor(f), 0, 2, .1)));
  printf("split %.2f %.2f %.2f %.2f %.3f\n", db(100, 0, -1, .1), db(100, 2, -1, .1), db(10000, 0, -1, .1), db(10000, 2, -1, .1), worst);
  use("split 2500\nend\n", 0); printf("whole %.2f %.2f\n", db(100, 0, -1, .1), db(100, 2, -1, .1));
  // everything lifted as far as it goes, full scale in, new settings all the time: never over
  double most = 0, step = 0, last = 0; srand(1); use("band b 60 18 1\nband b 1000 18 1\nband h 5000 18 0.7\nsplit 2500\nend\n", 1);
  for (int i = 0; i < 400000; i++) {
    if (i % 9000 == 0) { eq_set s; char t[99]; snprintf(t, 99, "band b %d 18 %d\nband b 900 18 1\nend\n", 30 + rand() % 9000, 1 + rand() % 5); eq_parse(t, &s); eq_use(&e, &s, i % 2, 0); }
    double in[2] = {rand() % 2 ? 1 : -1, sin(i * .01)}, o[4]; eq_frame(&e, in, o); for (int k = 0; k < 4; k++) most = fmax(most, isfinite(o[k]) ? fabs(o[k]) : 99);
  }
  // a low tone while the settings change: no step bigger than the tone itself makes
  use("end\n", 0); for (int i = 0; i < 44100; i++) { double in[2], o[4]; in[0] = in[1] = .3 * sin(2 * EQ_PI * 50 * i / R);
    if (i == 20011) { eq_set s; eq_parse("band l 200 -12 0.7\nend\n", &s); eq_use(&e, &s, 0, 0); } eq_frame(&e, in, o); if (i) step = fmax(step, fabs(o[0] - last)); last = o[0]; }
  printf("limit %.4f %.5f\n", most, step);
  // dim and mono
  { eq_mon m; use("end\n", 0); double at[2] = {.5, .5}, o[4]; int down = 0, up = 0; eq_parse_mon("dim -20\nend\n", &m); eq_use_mon(&e, &m, 0);
    for (int i = 0; i < 4410; i++) { eq_frame(&e, at, o); if (!down && o[0] < .0501) down = i; } double there = o[0], half = 0;
    eq_parse_mon("end\n", &m); eq_use_mon(&e, &m, 0); for (int i = 0; i < 88200; i++) { eq_frame(&e, at, o); if (i == 33075) half = 20 * log10(o[0] / .5); if (!up && o[0] > .4999) up = i; }
    printf("dim %.3f %.1f %.2f %.1f %d %d\n", 20 * log10(there / .5), down / 44.1, half, up / 44.1, eq_idle(&e), eq_parse_mon("dim -20\n", &m));
    eq_parse_mon("mono\nend\n", &m); eq_use_mon(&e, &m, 0); double lr[2] = {.6, -.2}; for (int i = 0; i < 4410; i++) eq_frame(&e, lr, o); printf("mono %.4f %.4f\n", o[0], o[1]); }
  eq_set s; printf("parse %d %d %d\n", eq_parse("band b 100 3 1\n", &s), eq_parse("band x 1 1 1\nend\n", &s), eq_parse("band b nan 3 1\nend\n", &s));
  char t[2000] = ""; for (int i = 0; i < 20; i++) sprintf(t + strlen(t), "band b %d 2 1\n", 40 << (i / 3)); strcat(t, "split 2500\nend\n"); use(t, 1);
  clock_t c = clock(); double in[2] = {.1, .1}, o[4]; for (int i = 0; i < 441000; i++) { in[0] = -in[0]; eq_frame(&e, in, o); }
  printf("cost %.3f\n", (double)(clock() - c) / CLOCKS_PER_SEC / 10 * 100);
}'''
open(T + '/t.c', 'w').write(C)
subprocess.run(['gcc', '-O2', '-Wall', '-I', P, '-o', T + '/t', T + '/t.c', '-lm'], check=True)
r = {l.split()[0]: [float(x) for x in l.split()[1:]] for l in subprocess.run([T + '/t'], capture_output=True, text=True, check=True).stdout.splitlines()}
near = lambda a, b, d=0.1: abs(a - b) < d
check(near(r['bell'][0], -6) and near(r['bell'][1], 0), 'a bell of -6 dB is -6 dB there and nothing far away', r['bell'])
check(near(r['shelves'][0], 6, .3) and near(r['shelves'][1], -4, .3), 'both shelves', r['shelves'])
s = r['split']; check(s[0] < -90 and near(s[1], 0), 'split: bass goes to the woofers, not to the tweeters', s[:2])
check(near(s[2], 0) and s[3] < -45, 'split: highs go to the tweeters', s[2:4]); check(s[4] < 0.05, 'split: both together are flat', s[4])
check(near(r['whole'][0], 0, .01) and near(r['whole'][1], 0, .01), 'headphones in: everything on every channel', r['whole'])
check(r['limit'][0] <= 0.9801, 'never over full scale, however far it is lifted', r['limit'][0])
check(r['limit'][1] < 0.3 * 2 * math.pi * 50 / 44100 * 1.6, 'new settings make no click', r['limit'][1])
d = r['dim']; check(near(d[0], -20, .01) and d[1] < 12, 'dim: 20 dB down within 12 ms', d[:2]); check(near(d[2], -10, .5) and 1400 < d[3] < 1600 and d[4] == 1, 'dim off: comes back slowly, then not a sample is touched', d[2:5]); check(d[5] == 0, 'half a dim file changes nothing')
check(near(r['mono'][0], .2, .001) and near(r['mono'][1], .2, .001), 'mono: the same on both sides', r['mono'])
check(r['parse'] == [0, 0, 0], 'half a file or a wrong one changes nothing'); check(r['cost'][0] < 5, 'twenty bands and the split cost little', f"{r['cost'][0]} % of one core")

subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Wno-missing-field-initializers', '-Werror', '-shared', '-fPIC', '-DPIC', '-o', T + '/plug.so', P + '/fortuan-eq.c', '-lasound', '-lm', '-lpthread'], check=True)
def tone(seconds=1, rate=48000, f=1000, size=0.25): return array.array('h', [round(size * 32767 * math.sin(2 * math.pi * f * i / rate)) for i in range(int(seconds * rate)) for _ in 'lr']).tobytes()
def play(speakers, settings=None, data=None, later=None):
    n = 4 if speakers else 2; out = T + '/out.raw'
    if os.path.exists(out): os.remove(out)
    if os.path.exists(T + '/eq'): os.remove(T + '/eq')
    if settings: open(T + '/eq', 'w').write(settings)
    open(T + '/conf', 'w').write(f'pcm_type.fortuan {{ lib "{T}/plug.so" }}\npcm.x {{ type plug slave.pcm {{ type fortuan slave.pcm {{ type file file "{out}" format raw slave.pcm {{ type null }} }} file "{T}/eq" card none speakers {"yes" if speakers else "no"} }} }}\n')
    p = subprocess.Popen(['aplay', '-q', '-D', 'x', '-t', 'raw', '-f', 'S16_LE', '-c', '2', '-r', '48000'], stdin=subprocess.PIPE, stderr=subprocess.PIPE, env={**os.environ, 'ALSA_CONFIG_PATH': '/usr/share/alsa/alsa.conf:' + T + '/conf'})
    data = data or tone(); p.stdin.write(data); p.stdin.flush()
    if later:
        time.sleep(.3); open(T + '/eq.new', 'w').write(later); os.rename(T + '/eq.new', T + '/eq'); time.sleep(.4); p.stdin.write(data)
    err = p.communicate()[1].decode(); a = array.array('i', open(out, 'rb').read() if os.path.exists(out) else b'')
    return [a[k::n] for k in range(n)], err, p.returncode
level = lambda c: 20 * math.log10(max(max(c[len(c) * 3 // 4:]), 1) / 2 ** 31 / 0.25)
c, err, code = play(False); src = array.array('h', tone())
check(code == 0 and not err, 'ALSA opens it and plays', err.strip()); n = len(src) // 2
check(list(c[0][:n]) == [v << 16 for v in src[0::2]] and not any(c[0][n:]), 'no settings: exactly what came in', n)
c, err, code = play(False, 'band b 1000 -6 1\nend\n'); check(code == 0 and near(level(c[0]), -6) and near(level(c[1]), -6), 'settings are there from the start', f'{level(c[0]):.2f} dB {err.strip()}')
c, err, code = play(False, None, None, 'band b 1000 -12 1\nend\n'); check(code == 0 and near(level(c[0]), -12), 'new settings are heard while it plays', f'{level(c[0]):.2f} dB')
c, err, code = play(True, 'split 2500\nend\n'); check(code == 0 and len(c) == 4 and list(c[0]) == list(c[2]) and near(level(c[0]), 0), 'four channels; a card that says nothing about its headphones is not split', [round(level(x), 2) for x in c])
# a film of the screen (film-sound.h): the song as it is before the equalizer goes into the ring, also while its settings change
import struct
ring = T + '/fortuan.film'; open(ring, 'wb').write(struct.pack('<I', 0x31464e46) + bytes(20 + 8 * 2 ** 18)); os.environ['XDG_RUNTIME_DIR'] = T
c, err, code = play(False, 'band b 1000 -6 1\nend\n', None, 'band b 1000 -12 1\nend\n'); r = open(ring, 'rb').read(); _, rate, owner, at = struct.unpack('<IIQQ', r[:24])
got = array.array('i', r[24:]); want = [v << 16 for v in src[0::2]]; at0 = max(0, at - n)
film = any(all(got[2 * ((at0 - back + i) % 2 ** 18)] == want[i] for i in range(n)) for back in range(0, 24000) if back <= at0)   # aplay fills its last block with silence
check(code == 0 and rate == 48000 and owner == 0 and at >= n and film, 'a film gets the song itself, sample for sample', f'{at} frames at {rate}')
os.remove(ring)
# the Outputs window (out-ring.h): what leaves the output, and dim while it plays
def window(settings, later=None):
    f = T + '/fortuan.out-none'; open(f, 'wb').write(struct.pack('<I', 0x314f4e46) + bytes(20 + 8 * 2 ** 15 + 8))
    c, err, code = play(False, settings, None, later); r = open(f, 'rb').read(); os.remove(f); _, rate, owner, at = struct.unpack('<IIQQ', r[:24])
    got = array.array('i', r[24:24 + 8 * 2 ** 15]); left = [got[2 * ((at - 8000 + i) % 2 ** 15)] for i in range(8000)]
    return c, left, struct.unpack('<I', r[24 + 8 * 2 ** 15:28 + 8 * 2 ** 15])[0], code == 0 and rate == 48000 and owner == 0
c, left, held, ok = window('band b 1000 -6 1\nend\n'); m = max(left) / 2 ** 31
check(ok and near(20 * math.log10(m / .25), -6) and held == 0, 'the window hears what leaves the output', round(20 * math.log10(m / .25), 2))
c, left, held, ok = window('band b 1000 18 1\nend\n'); check(ok and held > 500, 'and how far the limiter holds back', f'{held / 100} dB')
c, left, held, ok = window(None); check(ok and max(left) >> 16 == max(src), 'also with nothing set')
def monitor(t): open(T + '/m.new', 'w').write(t); os.rename(T + '/m.new', T + '/fortuan.monitor')
monitor('dim -20\nend\n'); c, err, code = play(False); check(code == 0 and near(level(c[0]), -20), 'dim is there when an output opens', round(level(c[0]), 2))
os.remove(T + '/fortuan.monitor'); c, err, code = play(False); check(near(level(c[0]), 0), 'and gone with its file')
sys.exit(bad > 0)
