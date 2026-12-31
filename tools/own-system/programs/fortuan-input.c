// Fortuan OS: Settings > System for trackpads, mice and keyboards. Loaded into X (LD_PRELOAD, fortuan-session.service), where it
// stands between X's driver and libinput, so everything follows it: Fortuan, the browser, a card. No program of its own, no
// wake-ups, no delay: it works on the events that come anyway. Without its file (native/app/os/input_shared.h) it changes nothing.
//   Pointer      own speed and acceleration for trackpads and for mice, from the finger's real speed
//   Scrolling    speed, direction and macOS's acceleration; says when the fingers are lifted and how fast they were (the glide)
//   Three fingers grab   libinput's own three-finger drag, which X's driver has no switch for
//   Double letters       the same key again sooner than a finger can (worn or dirty butterfly keys) is dropped
// Test: test/input_test.c (pretends to be libinput).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../../native/app/os/input_shared.h"

// libinput.h as far as it is needed here: its numbers never change (it keeps its interface)
typedef struct li li; typedef struct dev dev; typedef struct ev ev; typedef struct pev pev; typedef struct kev kev;
enum { KEY = 300, MOTION = 400, WHEEL = 404, FINGER = 405, SWIPE = 800, PINCH = 803, HOLD = 806, ADDED = 1, REMOVED = 2 };
enum { CAP_KEYBOARD = 0, CAP_POINTER = 1, CAP_GESTURE = 5 };

#define REAL(ret, name, ...) static ret (*name##_)(__VA_ARGS__)
REAL(ev*, libinput_get_event, li*);
REAL(void, libinput_event_destroy, ev*);
REAL(int, libinput_event_get_type, ev*);
REAL(dev*, libinput_event_get_device, ev*);
REAL(pev*, libinput_event_get_pointer_event, ev*);
REAL(kev*, libinput_event_get_keyboard_event, ev*);
REAL(uint32_t, libinput_event_keyboard_get_key, kev*);
REAL(int, libinput_event_keyboard_get_key_state, kev*);
REAL(uint64_t, libinput_event_keyboard_get_time_usec, kev*);
REAL(uint64_t, libinput_event_pointer_get_time_usec, pev*);
REAL(double, libinput_event_pointer_get_dx, pev*);
REAL(double, libinput_event_pointer_get_dy, pev*);
REAL(double, libinput_event_pointer_get_dx_unaccelerated, pev*);
REAL(double, libinput_event_pointer_get_dy_unaccelerated, pev*);
REAL(double, libinput_event_pointer_get_scroll_value, pev*, int);
REAL(double, libinput_event_pointer_get_scroll_value_v120, pev*, int);
REAL(int, libinput_event_pointer_has_axis, pev*, int);
REAL(int, libinput_device_config_send_events_set_mode, dev*, uint32_t);
REAL(void*, libinput_device_ref, dev*);
REAL(void*, libinput_device_unref, dev*);
REAL(int, libinput_device_has_capability, dev*, int);
REAL(int, libinput_device_config_tap_get_finger_count, dev*);
REAL(int, libinput_device_config_tap_set_enabled, dev*, int);
REAL(int, libinput_device_config_scroll_has_natural_scroll, dev*);
REAL(int, libinput_device_config_scroll_set_natural_scroll_enabled, dev*, int);
REAL(int, libinput_device_config_dwt_is_available, dev*);
REAL(int, libinput_device_config_dwt_set_enabled, dev*, int);
REAL(int, libinput_device_config_3fg_drag_get_finger_count, dev*);
REAL(int, libinput_device_config_3fg_drag_set_enabled, dev*, int);

static FnInput* set;
static int ready;   // 1 = everything is there, -1 = stay out of the way

static void* real(const char* name) {
  static void* lib;
  void* p;
  if (!lib) lib = dlopen(getenv("FORTUAN_INPUT_LIB") ? getenv("FORTUAN_INPUT_LIB") : "libinput.so.10", RTLD_LAZY | RTLD_NOLOAD);
  p = lib ? dlsym(lib, name) : NULL;
  return p ? p : dlsym(RTLD_NEXT, name);
}
static void start(void) {
  if (ready) return;
  ready = 1;
  // The ones that are handed on have to be there in any case; the rest only if this is to do anything
#define NEED(name) if (!(*(void**)&name##_ = real(#name))) ready = -1
  NEED(libinput_get_event); NEED(libinput_event_destroy); NEED(libinput_event_get_type); NEED(libinput_event_get_device);
  NEED(libinput_event_get_pointer_event); NEED(libinput_event_get_keyboard_event); NEED(libinput_event_keyboard_get_key);
  NEED(libinput_event_keyboard_get_key_state); NEED(libinput_event_keyboard_get_time_usec); NEED(libinput_event_pointer_get_time_usec);
  NEED(libinput_event_pointer_get_dx); NEED(libinput_event_pointer_get_dy);
  NEED(libinput_event_pointer_get_dx_unaccelerated); NEED(libinput_event_pointer_get_dy_unaccelerated);
  NEED(libinput_event_pointer_get_scroll_value); NEED(libinput_event_pointer_get_scroll_value_v120);
  NEED(libinput_event_pointer_has_axis);
  NEED(libinput_device_config_send_events_set_mode); NEED(libinput_device_ref); NEED(libinput_device_unref); NEED(libinput_device_has_capability);
  NEED(libinput_device_config_tap_get_finger_count); NEED(libinput_device_config_tap_set_enabled);
  NEED(libinput_device_config_scroll_has_natural_scroll); NEED(libinput_device_config_scroll_set_natural_scroll_enabled);
  NEED(libinput_device_config_dwt_is_available); NEED(libinput_device_config_dwt_set_enabled);
  *(void**)&libinput_device_config_3fg_drag_get_finger_count_ = real("libinput_device_config_3fg_drag_get_finger_count");
  *(void**)&libinput_device_config_3fg_drag_set_enabled_ = real("libinput_device_config_3fg_drag_set_enabled");
  if (ready < 0) return;
  const char* file = getenv("FORTUAN_INPUT_FILE");
  const int f = open(file ? file : FN_INPUT_FILE, O_RDWR | O_CLOEXEC);
  struct stat st;
  void* p = MAP_FAILED;
  if (f >= 0 && !fstat(f, &st) && st.st_size == (off_t)sizeof(FnInput)) p = mmap(NULL, sizeof(FnInput), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
  if (f >= 0) close(f);
  if (p == MAP_FAILED) { ready = -1; return; }
  set = p;
  if (set->magic != FN_INPUT_MAGIC) { munmap(p, sizeof(FnInput)); set = NULL; ready = -1; }
}

// ---- the devices
typedef struct { dev* d; int pad; uint32_t turn; int tuned; uint64_t last; double v; struct Scrolled* s; } One;
#define MOST 64
static One ones[MOST];

// two fingers, for each direction the last reports: macOS takes the mean of nine
#define LAST 9
typedef struct Scrolled { struct { double counts[LAST], ms[LAST]; int n; } to[2]; uint64_t at[2], moved; double v[2]; int on; } Scrolled;

static One* one(dev* d) {
  int i, empty = -1;
  for (i = 0; i < MOST; ++i) { if (ones[i].d == d) return &ones[i]; if (!ones[i].d && empty < 0) empty = i; }
  if (!d || empty < 0) return NULL;
  libinput_device_ref_(d);
  ones[empty] = (One){.d = d, .pad = libinput_device_config_tap_get_finger_count_(d) > 0};
  if (ones[empty].pad) ones[empty].s = calloc(1, sizeof(Scrolled));
  return &ones[empty];
}
static void tune(One* o) {
  const FnPointer* t = &set->to[o->pad ? FN_PAD : FN_MOUSE];
  o->turn = set->turn;
  o->tuned = 1;
  if (!libinput_device_has_capability_(o->d, CAP_POINTER)) return;
  if (libinput_device_config_scroll_has_natural_scroll_(o->d)) libinput_device_config_scroll_set_natural_scroll_enabled_(o->d, !!t->natural);
  if (!o->pad) return;
  libinput_device_config_tap_set_enabled_(o->d, !!set->tap);
  if (libinput_device_config_dwt_is_available_(o->d)) libinput_device_config_dwt_set_enabled_(o->d, !!set->resting);
  if (libinput_device_config_3fg_drag_get_finger_count_ && libinput_device_config_3fg_drag_set_enabled_ &&
      libinput_device_config_3fg_drag_get_finger_count_(o->d) >= 3) libinput_device_config_3fg_drag_set_enabled_(o->d, !!set->grab);
}
// X's driver gives a device all of its own settings with this one among them: ours come again after it
int libinput_device_config_send_events_set_mode(dev* d, uint32_t mode) {
  start();
  if (set) { One* o = one(d); if (o) o->tuned = 0; }
  return libinput_device_config_send_events_set_mode_ ? libinput_device_config_send_events_set_mode_(d, mode) : 0;
}

// ---- the pointer
static pev* now;             // the movement X is asking about
static double nowX, nowY;
#define PAD_PER_MM (1000 / 25.4 * 0.9 * 0.2968)   // what libinput calls "unaccelerated" on a trackpad
#define MOUSE_PER_MM (1000 / 25.4)                // a mouse of 1000 dots an inch
static void moved(One* o, pev* p) {
  const FnPointer* t = &set->to[o->pad ? FN_PAD : FN_MOUSE];
  const double x = libinput_event_pointer_get_dx_unaccelerated_(p), y = libinput_event_pointer_get_dy_unaccelerated_(p);
  const uint64_t at = libinput_event_pointer_get_time_usec_(p);
  double ms = (at - o->last) / 1000.0, speed = t->speed, gain;
  const int again = !o->last || at < o->last || ms > 100;   // the first movement after a pause
  if (!(speed >= 0.02 && speed <= 10)) speed = 1;
  if (again) ms = 10;
  if (ms < 1) ms = 1;
  // 1 = 100 mm a second; evened out over about 15 ms, so that one uneven report does not make the pointer jump
  const double v = __builtin_sqrt(x * x + y * y) / (o->pad ? PAD_PER_MM : MOUSE_PER_MM) / ms * 10, part = again ? 1 : ms / (ms + 15);
  o->v += ((o->pad ? v : v * 4 * speed) - o->v) * part;   // a mouse of many dots an inch only seems quick: the slider evens that out too
  o->last = at;
  now = p;
  if (t->accel == FN_ACCEL_MAC) {   // report by report, without evening out: so does macOS. A mouse's reports count as they come
    const double k = o->pad ? FN_COUNTS_PER_MM / PAD_PER_MM : 1, late = o->pad && ms > 1000 / 120.0 ? 1000 / 120.0 / ms : 1;
    const double scale = set->scale >= 0.5f && set->scale <= 5 ? set->scale : 1.75;
    const double g = fnMacGain(o->pad ? FN_CURVE_PAD : FN_CURVE_MOUSE, t->track, __builtin_sqrt(x * x + y * y) * k * late + 1e-9) * k * scale * speed;
    nowX = x * g;
    nowY = y * g;
    return;
  }
  if (t->accel == FN_ACCEL_LINUX) { nowX = libinput_event_pointer_get_dx_(p) * speed; nowY = libinput_event_pointer_get_dy_(p) * speed; return; }
  gain = fnAccel(t->accel, set->own, o->v);
  if (!(gain >= 0.05 && gain <= 10)) gain = 1;
  nowX = x * gain * speed;
  nowY = y * gain * speed;
}
double libinput_event_pointer_get_dx(pev* p) { start(); return set && p == now ? nowX : libinput_event_pointer_get_dx_ ? libinput_event_pointer_get_dx_(p) : 0; }
double libinput_event_pointer_get_dy(pev* p) { start(); return set && p == now ? nowY : libinput_event_pointer_get_dy_ ? libinput_event_pointer_get_dy_(p) : 0; }

static double scrolling = 1;   // of the event X is asking about
static pev* pulled;            // the two fingers' movement X is asking about
static double pull[2];         // libinput's directions: 0 = down, 1 = across
#define SCROLL_PER_POINT (15 / 48.0)   // X's driver makes a notch of 15, and a notch is 48 points in Fortuan (main_linux.cpp)
static void fingers(One* o, pev* p) {
  const FnPointer* t = &set->to[FN_PAD];
  const double most = t->scroll >= 0.1f && t->scroll <= 10 ? t->scroll : 1;
  const uint64_t at = libinput_event_pointer_get_time_usec_(p);
  Scrolled* s = o->s;
  int a, i, any = 0;
  pulled = p;
  for (a = 0; a < 2; ++a) {
    pull[a] = 0;
    if (!libinput_event_pointer_has_axis_(p, a)) continue;
    const double counts = libinput_event_pointer_get_scroll_value_(p, a) / PAD_PER_MM * FN_COUNTS_PER_MM;
    if (counts == 0) continue;   // lifted
    any = 1;
    double ms = s->at[a] && at > s->at[a] ? (at - s->at[a]) / 1000.0 : 10, sum = 0, time = 0;
    s->at[a] = at;
    const int back = s->to[a].n && (s->to[a].counts[0] > 0) != (counts > 0);
    if (back || ms > 500) s->to[a].n = 0;
    if (ms > 500) ms = 10;   // the first after a pause
    if (s->to[a].n < LAST) ++s->to[a].n;
    for (i = s->to[a].n - 1; i > 0; --i) { s->to[a].counts[i] = s->to[a].counts[i - 1]; s->to[a].ms[i] = s->to[a].ms[i - 1]; }
    s->to[a].counts[0] = counts;
    s->to[a].ms[0] = ms;
    for (i = 0; i < s->to[a].n;) {
      const double was = s->to[a].ms[i];
      sum += __builtin_fabs(s->to[a].counts[i++]);
      time += was > 150 ? 150 : was;
      if (was > 150 || time >= 500) break;
    }
    time /= i;
    pull[a] = counts * fnScrollGain(set->scrollTrack, sum / i, time < 1 ? 1 : time) * SCROLL_PER_POINT * most;
  }
  if (any) {
    // how fast, evened out over 25 ms: what the glide starts with
    const double ms = s->on && at > s->moved ? (at - s->moved) / 1000.0 : 0, part = ms > 0 ? ms / (ms + 25) : 0;
    if (!s->on || ms > 100) s->v[0] = s->v[1] = 0;
    for (a = 0; a < 2 && ms > 0 && ms <= 100; ++a) s->v[a] += ((s->at[a] == at ? s->to[a].counts[0] : 0) / (ms / 1000) - s->v[a]) * part;
    s->on = 1;
    s->moved = at;
  } else if (s->on) {
    const int still = at > s->moved + 50000;   // they lay still before they were lifted: it was put there, not thrown
    set->flick[0] = still ? 0 : (float)s->v[1];
    set->flick[1] = still ? 0 : (float)s->v[0];
    __atomic_add_fetch(&set->lifted, 1, __ATOMIC_RELEASE);
    s->on = 0;
    s->to[0].n = s->to[1].n = 0;
    s->at[0] = s->at[1] = 0;
  }
}
double libinput_event_pointer_get_scroll_value(pev* p, int axis) {
  start();
  if (set && p == pulled && (axis == 0 || axis == 1)) return pull[axis];
  return libinput_event_pointer_get_scroll_value_ ? libinput_event_pointer_get_scroll_value_(p, axis) * scrolling : 0;
}
double libinput_event_pointer_get_scroll_value_v120(pev* p, int axis) {
  start();
  return libinput_event_pointer_get_scroll_value_v120_ ? libinput_event_pointer_get_scroll_value_v120_(p, axis) * scrolling : 0;
}

// ---- the keys
// A worn or dirty contact opens and closes again. Two signs: the key comes again sooner after its last press than a finger
// can (Unshaky's rule), or almost at once after it was let go (it bounced while the finger was leaving).
static uint64_t pressed[256], released[256];
static uint8_t swallowed[256];
static int doubled(kev* k) {   // 1 = X never hears of it
  const uint32_t key = libinput_event_keyboard_get_key_(k);
  const uint64_t at = libinput_event_keyboard_get_time_usec_(k);
  if (key >= 256) return 0;
  if (!libinput_event_keyboard_get_key_state_(k)) {
    if (swallowed[key]) { swallowed[key] = 0; return 1; }   // when it was let go for real is known already
    released[key] = at;
    return 0;
  }
  uint32_t ms = set->keyMs[key] ? set->keyMs[key] : set->fixMs;
  if (ms < 5 || ms > 120) ms = 40;
  const uint32_t gap = ms / 2 < 20 ? ms / 2 : 20;
  const int soon = pressed[key] && at >= pressed[key] && (at - pressed[key] < ms * 1000u || (released[key] >= pressed[key] && at >= released[key] && at - released[key] < gap * 1000u));
  if (soon) {
    ++set->doubled[key];
    if (set->fix) { swallowed[key] = 1; return 1; }
  }
  pressed[key] = at;
  return 0;
}

ev* libinput_get_event(li* l) {
  start();
  if (!libinput_get_event_) return NULL;
  if (!set) return libinput_get_event_(l);
  int i;
  for (i = 0; i < MOST; ++i) if (ones[i].d && (!ones[i].tuned || ones[i].turn != set->turn)) tune(&ones[i]);
  for (;;) {
    ev* e = libinput_get_event_(l);
    now = pulled = NULL;
    scrolling = 1;
    if (!e) return NULL;
    const int type = libinput_event_get_type_(e);
    dev* d = libinput_event_get_device_(e);
    if (type == REMOVED) {
      for (i = 0; i < MOST; ++i) if (ones[i].d == d) { ones[i].d = NULL; free(ones[i].s); ones[i].s = NULL; libinput_device_unref_(d); break; }
      return e;
    }
    One* o = one(d);
    if (!o) return e;
    if (!o->tuned) tune(o);
    if (type == KEY && doubled(libinput_event_get_keyboard_event_(e))) { libinput_event_destroy_(e); continue; }
    if (type == MOTION) moved(o, libinput_event_get_pointer_event_(e));
    if (o->pad && (type == MOTION || type == SWIPE || type == PINCH || type == HOLD || (type == FINGER && o->s && !o->s->on))) ++set->touched;   // a glide stops
    if (type == FINGER && o->s) fingers(o, libinput_event_get_pointer_event_(e));
    else if (type == WHEEL || type == FINGER) {
      const float s = set->to[o->pad ? FN_PAD : FN_MOUSE].scroll;
      if (s >= 0.1f && s <= 10) scrolling = s;
    }
    return e;
  }
}
