// The checks of programs/fortuan-input.c: a pretended libinput hands out events, and this program asks for them as X's driver
// does. test/input_test.sh builds and runs it; no screen, no trackpad, one second.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include "../../../native/app/os/input_shared.h"

typedef struct { int fingers, natural, tap, dwt, grab, refs; } Dev;
typedef struct { int type; Dev* d; uint32_t key; int down; uint64_t at; double x, y; } Ev;

#ifdef PRETENDED_LIBINPUT
Ev* queue[4096]; int put, got, thrown;
Ev* libinput_get_event(void* l) { (void)l; return got < put ? queue[got++] : NULL; }
void libinput_event_destroy(Ev* e) { (void)e; ++thrown; }
int libinput_event_get_type(Ev* e) { return e->type; }
Dev* libinput_event_get_device(Ev* e) { return e->d; }
Ev* libinput_event_get_pointer_event(Ev* e) { return e; }
Ev* libinput_event_get_keyboard_event(Ev* e) { return e; }
uint32_t libinput_event_keyboard_get_key(Ev* e) { return e->key; }
int libinput_event_keyboard_get_key_state(Ev* e) { return e->down; }
uint64_t libinput_event_keyboard_get_time_usec(Ev* e) { return e->at; }
uint64_t libinput_event_pointer_get_time_usec(Ev* e) { return e->at; }
double libinput_event_pointer_get_dx(Ev* e) { return e->x * 7; }   // "libinput's own acceleration"
double libinput_event_pointer_get_dy(Ev* e) { return e->y * 7; }
double libinput_event_pointer_get_dx_unaccelerated(Ev* e) { return e->x; }
double libinput_event_pointer_get_dy_unaccelerated(Ev* e) { return e->y; }
double libinput_event_pointer_get_scroll_value(Ev* e, int a) { return a ? e->x : e->y; }
double libinput_event_pointer_get_scroll_value_v120(Ev* e, int a) { return a ? e->x : e->y; }
int libinput_device_config_send_events_set_mode(Dev* d, uint32_t m) { (void)m; d->natural = d->tap = d->dwt = d->grab = 9; return 0; }
void* libinput_device_ref(Dev* d) { ++d->refs; return d; }
void* libinput_device_unref(Dev* d) { --d->refs; return d; }
int libinput_device_has_capability(Dev* d, int c) { (void)d; return c == 1; }
int libinput_device_config_tap_get_finger_count(Dev* d) { return d->fingers; }
int libinput_device_config_tap_set_enabled(Dev* d, int v) { d->tap = v; return 0; }
int libinput_device_config_scroll_has_natural_scroll(Dev* d) { (void)d; return 1; }
int libinput_device_config_scroll_set_natural_scroll_enabled(Dev* d, int v) { d->natural = v; return 0; }
int libinput_device_config_dwt_is_available(Dev* d) { return d->fingers > 0; }
int libinput_device_config_dwt_set_enabled(Dev* d, int v) { d->dwt = v; return 0; }
int libinput_device_config_3fg_drag_get_finger_count(Dev* d) { return d->fingers; }
int libinput_device_config_3fg_drag_set_enabled(Dev* d, int v) { d->grab = v; return 0; }
#else
extern Ev* queue[]; extern int put, thrown;
Ev* libinput_get_event(void*);
double libinput_event_pointer_get_dx(Ev*), libinput_event_pointer_get_dy(Ev*), libinput_event_pointer_get_scroll_value(Ev*, int);
int libinput_device_config_send_events_set_mode(Dev*, uint32_t);

static int bad;
static void check(int ok, const char* what, double a, double b) { printf("%s%s  (%.3f, %.3f)\n", ok ? "ok    " : "FAIL  ", what, a, b); bad += !ok; }
static Dev pad = {.fingers = 5}, mouse = {0}, keys = {0};
static Ev store[4096]; static int used;
static void give(Ev e) { store[used] = e; queue[put++] = &store[used++]; }
static uint64_t t = 1000000;
// presses and releases as "ms after the start, 1 or 0"; says what X hears: the number of presses
static int hears(const int (*k)[2], int n, uint32_t key) {
  int presses = 0, down = 0;
  t += 5000000;
  for (int i = 0; i < n; ++i) give((Ev){300, &keys, key, k[i][1], t + k[i][0] * 1000u, 0, 0});
  for (Ev* e; (e = libinput_get_event(NULL));) { if (e->down == down) check(0, "press and release take turns", e->at / 1000.0, 0); down = e->down; presses += e->down; }
  if (down) check(0, "no key stays down", 1, 0);
  return presses;
}
// a finger at `mm` a second for 40 reports, 8 ms apart: how far the pointer goes for one mm of finger
static double goes(Dev* d, double mm) {
  const double unit = d == &pad ? 1000 / 25.4 * 0.9 * 0.2968 : 1000 / 25.4;
  double sum = 0;
  t += 5000000;
  for (int i = 0; i < 40; ++i) give((Ev){400, d, 0, 0, t += 8000, mm * 0.008 * unit, 0});
  for (Ev* e; (e = libinput_get_event(NULL));) { sum += libinput_event_pointer_get_dx(e); if (libinput_event_pointer_get_dy(e) != 0) check(0, "straight stays straight", 0, 0); }
  return sum / (mm * 0.008 * 40 * unit);
}
#define PRESSES(...) hears((const int[][2]){__VA_ARGS__}, sizeof((const int[][2]){__VA_ARGS__}) / sizeof(int[2]), 18)
int main(void) {
  const char* file = getenv("FORTUAN_INPUT_FILE");
  const int f = file ? open(file, O_RDWR | O_CREAT | O_TRUNC, 0600) : -1;
  if (f < 0 || ftruncate(f, sizeof(FnInput))) return 2;
  FnInput* s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
  fnInputUsual(s);
  give((Ev){1, &pad, 0, 0, 0, 0, 0}); give((Ev){1, &mouse, 0, 0, 0, 0, 0}); give((Ev){1, &keys, 0, 0, 0, 0, 0});
  int n = 0;
  while (libinput_get_event(NULL)) ++n;
  check(n == 3 && pad.natural == 1 && pad.tap == 1 && pad.grab == 0 && mouse.natural == 0, "devices get our settings when they come", pad.natural, mouse.natural);
  libinput_device_config_send_events_set_mode(&pad, 0);
  libinput_get_event(NULL);
  check(pad.natural == 1 && pad.tap == 1 && pad.dwt == 0 && pad.grab == 0, "and again after X's driver gave its own", pad.natural, pad.tap);
  s->grab = 1; s->resting = 1; s->to[FN_MOUSE].natural = 1; ++s->turn;
  libinput_get_event(NULL);
  check(pad.grab == 1 && pad.dwt == 1 && mouse.natural == 1, "a switch works at once", pad.grab, mouse.natural);

  double slow = goes(&pad, 10), fast = goes(&pad, 300);
  check(fabs(slow - 0.66) < 0.02 && fabs(fast - 2.45) < 0.02, "Mac: slow is fine, fast goes far", slow, fast);
  s->to[FN_PAD].speed = 0.5f;
  check(fabs(goes(&pad, 10) - slow / 2) < 0.01 && fabs(goes(&mouse, 10) - slow / 4) < 0.01, "the trackpad's speed is the trackpad's alone", goes(&pad, 10), goes(&mouse, 10));
  check(fabs(goes(&mouse, 300) - fast / 4) < 0.02, "a mouse goes further when it is quick", goes(&mouse, 300), fast);
  s->to[FN_MOUSE].speed = 0.05f;   // the slider's lowest end, for a mouse of 5000 dots an inch: slow stays slow
  check(fabs(goes(&mouse, 50) - 0.05 * 0.66) < 0.002, "many dots an inch do not count as quick", goes(&mouse, 50), 0.05 * 0.66);
  s->to[FN_MOUSE].speed = 0.25f;
  s->to[FN_PAD].accel = FN_ACCEL_OFF;
  check(fabs(goes(&pad, 10) - 0.5) < 1e-6 && fabs(goes(&pad, 300) - 0.5) < 1e-6, "acceleration off: the same at every speed", goes(&pad, 10), goes(&pad, 300));
  s->to[FN_PAD].speed = 1; s->to[FN_PAD].accel = FN_ACCEL_LINUX;
  check(fabs(goes(&pad, 50) - 7) < 1e-6, "Linux: libinput's own", goes(&pad, 50), 7);
  s->to[FN_PAD].accel = FN_ACCEL_OWN;
  check(fabs(goes(&pad, 75) - 0.7) < 0.01 && fabs(goes(&pad, 400) - 2.1) < 0.01, "the own curve goes through its points", goes(&pad, 75), goes(&pad, 400));
  s->to[FN_PAD].speed = NAN; s->own[0] = s->own[1] = s->own[2] = s->own[3] = 1e30f;
  check(fabs(goes(&pad, 75) - 1) < 1e-6, "a damaged file does no harm", goes(&pad, 75), 1);
  s->to[FN_PAD].scroll = 2;
  give((Ev){405, &pad, 0, 0, t, 0, 3}); give((Ev){404, &mouse, 0, 0, t, 0, 3});
  double a = libinput_event_pointer_get_scroll_value(libinput_get_event(NULL), 0), b = libinput_event_pointer_get_scroll_value(libinput_get_event(NULL), 0);
  check(a == 6 && b == 3, "scrolling: twice as far on the trackpad alone", a, b);

  // the keys, with the fix off, then on
#define TWICE {0, 1}, {12, 0}, {25, 1}, {90, 0}                    /* one press that came as two */
#define LEAVING {0, 1}, {120, 0}, {128, 1}, {134, 0}               /* bounced while the finger was leaving */
#define LL {0, 1}, {60, 0}, {110, 1}, {170, 0}                     /* a real double letter, typed fast */
  int off = PRESSES(TWICE);
  check(off == 2 && s->doubled[18] == 1, "off: nothing is dropped, but it is counted", off, s->doubled[18]);
  s->fix = 1;
  int before = thrown, one = PRESSES(TWICE);
  check(one == 1 && thrown - before == 2, "on: one letter", one, thrown - before);
  one = PRESSES(LEAVING);
  check(one == 1, "on: a bounce at the end", one, 1);
  one = PRESSES(LL);
  check(one == 2, "on: a real double letter stays", one, 2);
  s->keyMs[18] = 120;
  one = PRESSES(LL);
  check(one == 1, "a key's own time", one, 1);
  check(hears((const int[][2]){LL}, 4, 38) == 2, "is that key's alone", 2, 2);
  give((Ev){300, &keys, 30, 1, t += 1000, 0, 0}); give((Ev){300, &keys, 48, 1, t += 1000, 0, 0});
  n = 0; while (libinput_get_event(NULL)) ++n;
  check(n == 2, "two different keys at the same moment both count", n, 2);
  give((Ev){2, &pad, 0, 0, 0, 0, 0}); libinput_get_event(NULL);
  check(pad.refs == 0 && mouse.refs == 1, "a device that went is let go", pad.refs, mouse.refs);
  printf(bad ? "%d failed\n" : "all good\n", bad);
  return !!bad;
}
#endif
