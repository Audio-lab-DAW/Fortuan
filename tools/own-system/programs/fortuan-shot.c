// fortuan-shot: pictures and films of the screen, as on a Mac (keys: openbox.xml). They go to ~/Pictures; a picture is also copied.
//   fortuan-shot picture    the whole screen
//   fortuan-shot area       drag over a part of it; Escape leaves it
//   fortuan-shot film       starts a film with the song's sound; the second time it ends it
// While Live is on nothing happens. A film: H.264 (x264) and plain 16-bit sound in a .mov, 30 pictures a second at the lowest
// priority, large screens at half their size. The sound comes from film-sound.h.
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#include <x264.h>
#include "film-sound.h"

static Display* d;
static Window root;
static int W, H;
static double K = 1;
static volatile sig_atomic_t stop;
static void onstop(int s) { (void)s; stop = 1; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static const char* rundir(void) { const char* r = getenv("XDG_RUNTIME_DIR"); return r ? r : "/run/user/1000"; }

static int live(void) {
  const char* s = getenv("FORTUAN_OS_STATE"); char p[512], b[64] = "";
  snprintf(p, sizeof p, "%s/pace.d/say", s ? s : "/run/fortuan");
  FILE* f = fopen(p, "r"); if (!f) return 0;
  if (!fgets(b, sizeof b, f)) *b = 0;
  fclose(f);
  return strstr(b, "live") != NULL;
}
static void name(char* out, size_t n, const char* what, const char* end) {
  char t[64], dir[400]; time_t c = time(NULL); struct stat s;
  strftime(t, sizeof t, "%Y-%m-%d %H.%M.%S", localtime(&c));
  snprintf(dir, sizeof dir, "%s/Pictures", getenv("HOME") ? getenv("HOME") : ".");
  mkdir(dir, 0755);
  snprintf(out, n, "%s/%s %s.%s", dir, what, t, end);
  for (int i = 2; !stat(out, &s) && i < 99; ++i) snprintf(out, n, "%s/%s %s %d.%s", dir, what, t, i, end);
}

// a small window in the lower right corner; it takes neither keys nor clicks
static void sign(const char* text, cairo_surface_t* pic, double most) {
  const double w = 250 * K, ph = pic ? round(w * cairo_image_surface_get_height(pic) / cairo_image_surface_get_width(pic)) : 0, img = fmin(ph, 200 * K), h = img + 38 * K;
  XSetWindowAttributes a = {.override_redirect = True, .background_pixel = 0x26272a, .event_mask = ExposureMask};
  Window v = XCreateWindow(d, root, W - (int)w - (int)(18 * K), H - (int)h - (int)(18 * K), (unsigned)w, (unsigned)h, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWBackPixel | CWEventMask, &a);
  XserverRegion none = XFixesCreateRegion(d, NULL, 0);
  XFixesSetWindowShapeRegion(d, v, 2 /* ShapeInput */, 0, 0, none);
  XStoreName(d, v, "Fortuan picture");
  XMapRaised(d, v);
  for (const double end = now() + most; now() < end && !stop;) {
    while (XPending(d)) {
      XEvent e; XNextEvent(d, &e);
      if (e.type != Expose || e.xexpose.window != v) continue;
      cairo_surface_t* s = cairo_xlib_surface_create(d, v, DefaultVisual(d, DefaultScreen(d)), (int)w, (int)h);
      cairo_t* c = cairo_create(s);
      cairo_set_source_rgb(c, 0.149, 0.153, 0.165); cairo_paint(c);
      if (pic) {
        const double z = fmin(w / cairo_image_surface_get_width(pic), img / cairo_image_surface_get_height(pic));
        cairo_save(c); cairo_translate(c, (w - z * cairo_image_surface_get_width(pic)) / 2, 0); cairo_scale(c, z, z); cairo_set_source_surface(c, pic, 0, 0); cairo_paint(c); cairo_restore(c);
      }
      cairo_select_font_face(c, "Inter", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size(c, 13 * K);
      cairo_set_source_rgb(c, 0.894, 0.894, 0.902); cairo_move_to(c, 14 * K, h - 14 * K); cairo_show_text(c, text);
      cairo_destroy(c); cairo_surface_destroy(s); XFlush(d);
    }
    struct pollfd p = {ConnectionNumber(d), POLLIN, 0};
    poll(&p, 1, (int)fmax(1, (end - now()) * 1000));
  }
  XDestroyWindow(d, v); XSync(d, False);
}

static cairo_surface_t* screen(void) {
  cairo_surface_t* s = cairo_xlib_surface_create(d, root, DefaultVisual(d, DefaultScreen(d)), W, H);
  cairo_surface_t* o = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
  cairo_t* c = cairo_create(o); XGrabServer(d); cairo_set_source_surface(c, s, 0, 0); cairo_paint(c); XUngrabServer(d);
  cairo_destroy(c); cairo_surface_destroy(s);
  return o;
}

// the dragged part of a still picture; NULL = left
static cairo_surface_t* area(cairo_surface_t* all) {
  XSetWindowAttributes a = {.override_redirect = True, .cursor = XCreateFontCursor(d, XC_crosshair), .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask};
  Window v = XCreateWindow(d, root, 0, 0, (unsigned)W, (unsigned)H, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWCursor | CWEventMask, &a);
  Pixmap back = XCreatePixmap(d, root, (unsigned)W, (unsigned)H, (unsigned)DefaultDepth(d, DefaultScreen(d)));
  cairo_surface_t* b = cairo_xlib_surface_create(d, back, DefaultVisual(d, DefaultScreen(d)), W, H);
  cairo_t* bc = cairo_create(b); cairo_set_source_surface(bc, all, 0, 0); cairo_paint(bc); cairo_destroy(bc);   // the picture lies in the X server once
  XMapRaised(d, v);
  int got = 0;
  for (int i = 0; i < 40 && got != 2; ++i) {
    got = (XGrabKeyboard(d, v, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess) + (XGrabPointer(d, v, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, v, a.cursor, CurrentTime) == GrabSuccess);
    if (got != 2) usleep(25000);
  }
  cairo_surface_t* s = cairo_xlib_surface_create(d, v, DefaultVisual(d, DefaultScreen(d)), W, H);
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0, drag = 0, end = got != 2;
  while (!end && !stop) {
    XEvent e; XNextEvent(d, &e);
    int draw = 0;
    if (e.type == Expose) draw = !e.xexpose.count;
    else if (e.type == KeyPress) { if (XLookupKeysym(&e.xkey, 0) == XK_Escape) { drag = 0; end = 1; x1 = x0; } }
    else if (e.type == ButtonPress) { if (e.xbutton.button != 1) { x1 = x0; end = 1; } else { x0 = x1 = e.xbutton.x; y0 = y1 = e.xbutton.y; drag = 1; } }
    else if (e.type == MotionNotify && drag) { while (XCheckTypedEvent(d, MotionNotify, &e)) {} x1 = e.xmotion.x; y1 = e.xmotion.y; draw = 1; }
    else if (e.type == ButtonRelease && drag) { x1 = e.xbutton.x; y1 = e.xbutton.y; end = 1; }
    if (!draw) continue;
    cairo_t* c = cairo_create(s); cairo_push_group(c);
    cairo_set_source_surface(c, b, 0, 0); cairo_paint(c);
    cairo_set_fill_rule(c, CAIRO_FILL_RULE_EVEN_ODD); cairo_rectangle(c, 0, 0, W, H);
    if (drag) cairo_rectangle(c, fmin(x0, x1), fmin(y0, y1), abs(x1 - x0), abs(y1 - y0));
    cairo_set_source_rgba(c, 0, 0, 0, 0.35); cairo_fill(c);
    if (drag) { cairo_rectangle(c, fmin(x0, x1) + .5, fmin(y0, y1) + .5, abs(x1 - x0), abs(y1 - y0)); cairo_set_source_rgb(c, 1, 1, 1); cairo_set_line_width(c, 1); cairo_stroke(c); }
    cairo_pop_group_to_source(c); cairo_paint(c); cairo_destroy(c); XFlush(d);
  }
  XUngrabKeyboard(d, CurrentTime); XUngrabPointer(d, CurrentTime);
  cairo_surface_destroy(s); cairo_surface_destroy(b); XFreePixmap(d, back); XDestroyWindow(d, v); XSync(d, False);
  const int w = abs(x1 - x0), h = abs(y1 - y0);
  if (w < 4 || h < 4) return NULL;
  cairo_surface_t* o = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
  cairo_t* c = cairo_create(o); cairo_set_source_surface(c, all, -fmin(x0, x1), -fmin(y0, y1)); cairo_paint(c); cairo_destroy(c);
  return o;
}

// the clipboard: X keeps nothing itself, so this stays until something else is copied
static void offer(const char* file) {
  if (fork()) return;
  setsid();
  Display* e = XOpenDisplay(NULL); if (!e) _exit(1);
  FILE* f = fopen(file, "r"); struct stat s;
  if (!f || fstat(fileno(f), &s) || s.st_size > (XExtendedMaxRequestSize(e) ? XExtendedMaxRequestSize(e) : XMaxRequestSize(e)) * 4 - 100) _exit(1);
  unsigned char* b = malloc((size_t)s.st_size); if (!b || fread(b, 1, (size_t)s.st_size, f) != (size_t)s.st_size) _exit(1);
  Window w = XCreateSimpleWindow(e, DefaultRootWindow(e), 0, 0, 1, 1, 0, 0, 0);
  const Atom clip = XInternAtom(e, "CLIPBOARD", False), png = XInternAtom(e, "image/png", False), targets = XInternAtom(e, "TARGETS", False);
  XSetSelectionOwner(e, clip, w, CurrentTime);
  for (XEvent v; !XNextEvent(e, &v);) {
    if (v.type == SelectionClear) break;
    if (v.type != SelectionRequest) continue;
    const XSelectionRequestEvent* q = &v.xselectionrequest;
    const Atom to = q->property ? q->property : q->target, list[2] = {targets, png};
    XSelectionEvent a = {.type = SelectionNotify, .display = e, .requestor = q->requestor, .selection = q->selection, .target = q->target, .property = to, .time = q->time};
    if (q->target == targets) XChangeProperty(e, q->requestor, to, XA_ATOM, 32, PropModeReplace, (const unsigned char*)list, 2);
    else if (q->target == png) XChangeProperty(e, q->requestor, to, png, 8, PropModeReplace, b, (int)s.st_size);
    else a.property = None;
    XSendEvent(e, q->requestor, False, 0, (XEvent*)&a); XFlush(e);
  }
  _exit(0);
}

// ---- the film: a .mov by hand. Its table (moov) comes last; chunks: one picture, one stretch of sound
typedef struct { uint8_t* b; size_t n, room; } buf;
static void put(buf* o, const void* p, size_t n) { if (o->n + n > o->room) { o->room = (o->n + n) * 2; o->b = realloc(o->b, o->room); if (!o->b) exit(1); } memcpy(o->b + o->n, p, n); o->n += n; }
static void u8(buf* o, unsigned v) { uint8_t b = (uint8_t)v; put(o, &b, 1); }
static void u16(buf* o, unsigned v) { u8(o, v >> 8); u8(o, v); }
static void u32(buf* o, uint32_t v) { u16(o, v >> 16); u16(o, v & 0xffff); }
static void u64(buf* o, uint64_t v) { u32(o, (uint32_t)(v >> 32)); u32(o, (uint32_t)v); }
static size_t box(buf* o, const char* t) { u32(o, 0); put(o, t, 4); return o->n - 8; }
static size_t full(buf* o, const char* t, uint32_t flags) { const size_t a = box(o, t); u32(o, flags); return a; }
static void shut(buf* o, size_t at) { const uint32_t n = (uint32_t)(o->n - at); for (int i = 0; i < 4; ++i) o->b[at + (size_t)i] = (uint8_t)(n >> (24 - 8 * i)); }
static void matrix(buf* o) { static const uint32_t m[9] = {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000}; for (int i = 0; i < 9; ++i) u32(o, m[i]); }
enum { SCALE = 90000 };
typedef struct { uint64_t at; uint32_t size; uint32_t time; int key; } pic_t;     // time: 1/90000 s since the start
typedef struct { uint64_t at; uint32_t frames; } snd_t;
static pic_t* pics; static size_t npics; static snd_t* snds; static size_t nsnds;

static void track(buf* o, int id, int w, int h, uint64_t length, uint32_t rate, uint64_t frames, const uint8_t* sps, int nsps, const uint8_t* pps, int npps) {
  const int video = sps != NULL;
  size_t trak = box(o, "trak"), a = full(o, "tkhd", 3), mdia, minf, stbl, e, x;
  u32(o, 0); u32(o, 0); u32(o, (uint32_t)id); u32(o, 0); u32(o, (uint32_t)length); u64(o, 0); u16(o, 0); u16(o, 0); u16(o, video ? 0 : 0x100); u16(o, 0); matrix(o); u32(o, (uint32_t)w << 16); u32(o, (uint32_t)h << 16); shut(o, a);
  mdia = box(o, "mdia"); a = full(o, "mdhd", 0); u32(o, 0); u32(o, 0); u32(o, video ? SCALE : rate); u32(o, (uint32_t)(video ? length : frames)); u16(o, 0x55c4); u16(o, 0); shut(o, a);
  a = full(o, "hdlr", 0); put(o, "mhlr", 4); put(o, video ? "vide" : "soun", 4); u32(o, 0); u32(o, 0); u32(o, 0); u8(o, 0); shut(o, a);
  minf = box(o, "minf");
  if (video) { a = full(o, "vmhd", 1); u64(o, 0); } else { a = full(o, "smhd", 0); u32(o, 0); }
  shut(o, a);
  a = full(o, "hdlr", 0); put(o, "dhlrurl ", 8); u32(o, 0); u32(o, 0); u32(o, 0); u8(o, 0); shut(o, a);
  a = box(o, "dinf"); e = full(o, "dref", 0); u32(o, 1); x = full(o, "url ", 1); shut(o, x); shut(o, e); shut(o, a);
  stbl = box(o, "stbl"); a = full(o, "stsd", 0); u32(o, 1);
  if (video) {
    e = box(o, "avc1"); u32(o, 0); u16(o, 0); u16(o, 1); u32(o, 0); u32(o, 0); u32(o, 0); u32(o, 0); u16(o, (unsigned)w); u16(o, (unsigned)h); u32(o, 0x480000); u32(o, 0x480000); u32(o, 0); u16(o, 1);
    for (int i = 0; i < 32; ++i) u8(o, 0);
    u16(o, 24); u16(o, 0xffff);
    x = box(o, "avcC"); u8(o, 1); put(o, sps + 1, 3); u8(o, 0xff); u8(o, 0xe1); u16(o, (unsigned)nsps); put(o, sps, (size_t)nsps); u8(o, 1); u16(o, (unsigned)npps); put(o, pps, (size_t)npps); shut(o, x);
    x = box(o, "colr"); put(o, "nclc", 4); u16(o, 1); u16(o, 1); u16(o, 1); shut(o, x);
  } else { e = box(o, "sowt"); u32(o, 0); u16(o, 0); u16(o, 1); u64(o, 0); u16(o, 2); u16(o, 16); u32(o, 0); u32(o, rate << 16); }
  shut(o, e); shut(o, a);
  a = full(o, "stts", 0);
  if (video) { u32(o, (uint32_t)npics); for (size_t i = 0; i < npics; ++i) { u32(o, 1); u32(o, (i + 1 < npics ? pics[i + 1].time : (uint32_t)length) - pics[i].time); } }
  else { u32(o, 1); u32(o, (uint32_t)frames); u32(o, 1); }
  shut(o, a);
  if (video) { uint32_t n = 0; for (size_t i = 0; i < npics; ++i) n += pics[i].key != 0; a = full(o, "stss", 0); u32(o, n); for (size_t i = 0; i < npics; ++i) if (pics[i].key) u32(o, (uint32_t)i + 1); shut(o, a); }
  a = full(o, "stsc", 0);
  if (video) { u32(o, 1); u32(o, 1); u32(o, 1); u32(o, 1); } else { u32(o, (uint32_t)nsnds); for (size_t i = 0; i < nsnds; ++i) { u32(o, (uint32_t)i + 1); u32(o, snds[i].frames); u32(o, 1); } }
  shut(o, a);
  a = full(o, "stsz", 0);
  if (video) { u32(o, 0); u32(o, (uint32_t)npics); for (size_t i = 0; i < npics; ++i) u32(o, pics[i].size); } else { u32(o, 4); u32(o, (uint32_t)frames); }
  shut(o, a);
  a = full(o, "co64", 0); u32(o, (uint32_t)(video ? npics : nsnds)); for (size_t i = 0; i < (video ? npics : nsnds); ++i) u64(o, video ? pics[i].at : snds[i].at); shut(o, a);
  shut(o, stbl); shut(o, minf); shut(o, mdia); shut(o, trak);
}

// the screen's picture (32 bit, blue first) as Y, U, V of BT.709; z = 2: four points become one
static void convert(const uint8_t* p, int line, int z, int w, int h, x264_image_t* o) {
  for (int y = 0; y < h; y += 2) {
    uint8_t *Y[2] = {o->plane[0] + y * o->i_stride[0], o->plane[0] + (y + 1) * o->i_stride[0]}, *U = o->plane[1] + y / 2 * o->i_stride[1], *V = o->plane[2] + y / 2 * o->i_stride[2];
    for (int x = 0; x < w; x += 2) {
      int R = 0, G = 0, B = 0;
      for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
        const uint8_t* q = p + (size_t)((y + j) * z) * (size_t)line + (size_t)((x + i) * z) * 4;
        int b = q[0], g = q[1], r = q[2];
        if (z == 2) { const uint8_t* n = q + line; b = (b + q[4] + n[0] + n[4] + 2) >> 2; g = (g + q[5] + n[1] + n[5] + 2) >> 2; r = (r + q[6] + n[2] + n[6] + 2) >> 2; }
        Y[j][x + i] = (uint8_t)((11966 * r + 40254 * g + 4064 * b + (16 << 16) + 32768) >> 16);
        R += r; G += g; B += b;
      }
      U[x / 2] = (uint8_t)((-6596 * R - 22189 * G + 28784 * B + (128 << 18) + 131072) >> 18);
      V[x / 2] = (uint8_t)((28784 * R - 26145 * G - 2640 * B + (128 << 18) + 131072) >> 18);
    }
  }
}
static void pointer(XImage* m) {
  XFixesCursorImage* c = XFixesGetCursorImage(d); if (!c) return;
  for (int y = 0; y < c->height; ++y) for (int x = 0; x < c->width; ++x) {
    const int sx = c->x - c->xhot + x, sy = c->y - c->yhot + y; const uint32_t v = (uint32_t)c->pixels[y * c->width + x], a = v >> 24;
    if (!a || sx < 0 || sy < 0 || sx >= W || sy >= H) continue;
    uint8_t* q = (uint8_t*)m->data + sy * m->bytes_per_line + sx * 4;
    for (int i = 0; i < 3; ++i) { const uint32_t n = ((v >> (8 * i)) & 255) + q[i] * (255 - a) / 255; q[i] = (uint8_t)(n > 255 ? 255 : n); }
  }
  XFree(c);
}

static int film(void) {
  char lock[512], ringf[256], file[600], part[620], pid[16] = "";
  snprintf(lock, sizeof lock, "%s/fortuan.filming", rundir());
  const int l = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (l < 0) return 1;
  if (flock(l, LOCK_EX | LOCK_NB)) {   // one is being made: it ends now
    if (read(l, pid, sizeof pid - 1) > 0 && atoi(pid) > 1) kill(atoi(pid), SIGTERM);
    return 0;
  }
  if (live()) return 0;
  signal(SIGTERM, onstop); signal(SIGINT, onstop);
  if (ftruncate(l, 0) || dprintf(l, "%d\n", getpid()) < 0) return 1;
  film_ring* ring = NULL;
  film_file(ringf, sizeof ringf, rundir()); unlink(ringf);
  const int rf = open(ringf, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (rf >= 0 && !ftruncate(rf, sizeof *ring) && (ring = mmap(NULL, sizeof *ring, PROT_READ | PROT_WRITE, MAP_SHARED, rf, 0)) != MAP_FAILED) ring->magic = FILM_MAGIC; else ring = NULL;
  sign("Filming. ⌘ Shift 5 ends it", NULL, 1.4);   // gone before the first picture; the outputs have found the ring meanwhile
  if (stop) { unlink(ringf); return 0; }
  if (nice(10) == -1) {}

  const int z = W > 2000 ? 2 : 1, w = W / z & ~1, h = H / z & ~1;
  XShmSegmentInfo seg;
  XImage* m = XShmCreateImage(d, DefaultVisual(d, DefaultScreen(d)), (unsigned)DefaultDepth(d, DefaultScreen(d)), ZPixmap, NULL, &seg, (unsigned)W, (unsigned)H);
  if (!m || m->bits_per_pixel != 32) return 1;
  seg.shmid = shmget(IPC_PRIVATE, (size_t)m->bytes_per_line * (size_t)H, IPC_CREAT | 0600);
  seg.shmaddr = m->data = shmat(seg.shmid, NULL, 0); seg.readOnly = False;
  XShmAttach(d, &seg); XSync(d, False); shmctl(seg.shmid, IPC_RMID, NULL);

  x264_param_t q; x264_param_default_preset(&q, "superfast", NULL);
  q.i_width = w; q.i_height = h; q.i_csp = X264_CSP_I420; q.b_vfr_input = 1; q.i_timebase_num = 1; q.i_timebase_den = SCALE; q.i_fps_num = 30; q.i_fps_den = 1;
  q.i_bframe = 0; q.i_keyint_max = 90; q.b_repeat_headers = 0; q.b_annexb = 0; q.rc.i_rc_method = X264_RC_CRF; q.rc.f_rf_constant = 21; q.i_threads = 2; q.i_log_level = X264_LOG_ERROR;
  q.rc.i_lookahead = 0; q.i_sync_lookahead = 0; q.rc.b_mb_tree = 0; q.vui.i_colorprim = q.vui.i_transfer = q.vui.i_colmatrix = 1;
  x264_param_apply_profile(&q, "high");
  x264_t* enc = x264_encoder_open(&q);
  x264_picture_t in, out; x264_nal_t* nal; int nnal;
  if (!enc || x264_picture_alloc(&in, X264_CSP_I420, w, h) < 0) return 1;
  uint8_t sps[256], pps[256]; int nsps = 0, npps = 0;
  x264_encoder_headers(enc, &nal, &nnal);
  for (int i = 0; i < nnal; ++i) {
    const int n = nal[i].i_payload - 4;
    if (n > 0 && n <= 256 && nal[i].i_type == NAL_SPS) memcpy(sps, nal[i].p_payload + 4, (size_t)(nsps = n));
    if (n > 0 && n <= 256 && nal[i].i_type == NAL_PPS) memcpy(pps, nal[i].p_payload + 4, (size_t)(npps = n));
  }
  name(file, sizeof file, "Film", "mov"); snprintf(part, sizeof part, "%s.part", file);
  FILE* f = fopen(part, "w+"); if (!f || !nsps || !npps) return 1;
  buf o = {0};
  size_t a = box(&o, "ftyp"); put(&o, "qt  \0\0\0\0qt  ", 12); shut(&o, a);
  const uint64_t mdat = o.n; u32(&o, 1); put(&o, "mdat", 4); u64(&o, 0);
  fwrite(o.b, 1, o.n, f); uint64_t at = o.n; o.n = 0;

  const uint32_t rate = ring && atomic_load(&ring->rate) ? atomic_load(&ring->rate) : 48000;
  uint64_t heard = ring ? atomic_load(&ring->at) : 0, frames = 0; double step = 0;   // frames: of the film's sound, at `rate`
  const double t0 = now();
  static int16_t s[FILM_FRAMES * 2][2];
  cairo_surface_t* first = NULL;
  int bad = 0;
  for (uint64_t tick = 0; !stop && !bad;) {
    const double t = now() - t0;
    XShmGetImage(d, root, m, 0, 0, AllPlanes);
    pointer(m);
    if (!first) { first = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); for (int y = 0; y < H; ++y) memcpy(cairo_image_surface_get_data(first) + y * cairo_image_surface_get_stride(first), m->data + y * m->bytes_per_line, (size_t)W * 4); cairo_surface_mark_dirty(first); }
    convert((uint8_t*)m->data, m->bytes_per_line, z, w, h, &in.img);
    in.i_pts = (int64_t)(t * SCALE); in.i_type = X264_TYPE_AUTO;
    const int n = x264_encoder_encode(enc, &nal, &nnal, &in, &out);
    if (n > 0) {
      if (!(npics & 1023)) { pics = realloc(pics, (npics + 1024) * sizeof *pics); if (!pics) return 1; }
      pics[npics++] = (pic_t){at, (uint32_t)n, (uint32_t)out.i_pts, out.b_keyframe};
      bad |= fwrite(nal[0].p_payload, 1, (size_t)n, f) != (size_t)n; at += (uint64_t)n;
    }
    // the sound since the last picture; where nothing plays, silence keeps it in step with the pictures
    size_t k = 0;
    if (ring) {
      const uint64_t end = atomic_load_explicit(&ring->at, memory_order_acquire); const uint32_t their = atomic_load(&ring->rate);
      if (end - heard > FILM_FRAMES * 3 / 4) heard = end;
      const double by = their ? (double)their / rate : 1;   // another output with another rate came: drawn out in straight lines
      while (heard + 1 < end && k < FILM_FRAMES) {
        const int32_t *p0 = ring->s[heard % FILM_FRAMES], *p1 = ring->s[(heard + 1) % FILM_FRAMES];
        for (int i = 0; i < 2; ++i) s[k][i] = (int16_t)lrint(fmax(-32768, fmin(32767, (p0[i] + (p1[i] - (double)p0[i]) * step) / 65536)));
        ++k; step += by; heard += (uint64_t)step; step -= floor(step);
      }
    }
    if (frames + k + rate / 5 < (uint64_t)(t * rate)) {
      const size_t want = (size_t)fmin((double)((uint64_t)(t * rate) - frames - k), FILM_FRAMES - 1);
      memmove(s + want, s, k * sizeof *s); memset(s, 0, want * sizeof *s); k += want;
    }
    if (k) {
      if (!(nsnds & 1023)) { snds = realloc(snds, (nsnds + 1024) * sizeof *snds); if (!snds) return 1; }
      snds[nsnds++] = (snd_t){at, (uint32_t)k}; bad |= fwrite(s, sizeof *s, k, f) != k; at += k * sizeof *s; frames += k;
    }
    if (tick % 150 == 149) { struct statvfs v; if (live() || (!fstatvfs(fileno(f), &v) && (uint64_t)v.f_bavail * v.f_frsize < 1000000000ull) || t > 4 * 3600) stop = 1; }
    const uint64_t next = (uint64_t)((now() - t0) * 30) + 1; tick = tick + 1 > next ? tick + 1 : next;
    const double wait = tick / 30.0 - (now() - t0);
    if (wait > 0) usleep((unsigned)(wait * 1e6));
  }
  const double length = now() - t0;
  unlink(ringf);
  if (npics) {
    a = box(&o, "moov");
    size_t b = full(&o, "mvhd", 0); u32(&o, 0); u32(&o, 0); u32(&o, SCALE); u32(&o, (uint32_t)(length * SCALE)); u32(&o, 0x10000); u16(&o, 0x100); u16(&o, 0); u64(&o, 0); matrix(&o); for (int i = 0; i < 6; ++i) u32(&o, 0); u32(&o, 3); shut(&o, b);
    track(&o, 1, w, h, (uint64_t)(length * SCALE), 0, 0, sps, nsps, pps, npps);
    if (frames) track(&o, 2, 0, 0, (uint64_t)((double)frames / rate * SCALE), rate, frames, NULL, 0, NULL, 0);
    shut(&o, a); bad |= fwrite(o.b, 1, o.n, f) != o.n; o.n = 0;
    u64(&o, at - mdat); fseeko(f, (off_t)mdat + 8, SEEK_SET); bad |= fwrite(o.b, 1, 8, f) != 8;
  }
  bad |= fflush(f) || fsync(fileno(f)); fclose(f);
  x264_encoder_close(enc); stop = 0;
  if (npics && !rename(part, file)) sign(bad ? "Disk is full, film ends early" : "Film kept in Pictures", first, 3);
  return bad;
}

int main(int argc, char** argv) {
  const char* what = argc > 1 ? argv[1] : "";
  if (strcmp(what, "picture") && strcmp(what, "area") && strcmp(what, "film")) { fprintf(stderr, "fortuan-shot picture | area | film\n"); return 1; }
  if (!(d = XOpenDisplay(NULL))) return 1;
  root = DefaultRootWindow(d); W = DisplayWidth(d, DefaultScreen(d)); H = DisplayHeight(d, DefaultScreen(d));
  const char* dpi = XGetDefault(d, "Xft", "dpi"); if (dpi && atof(dpi) >= 48) K = atof(dpi) / 96;
  if (!strcmp(what, "film")) return film();
  if (live()) return 0;
  cairo_surface_t* p = screen();
  if (!strcmp(what, "area") && !(p = area(p))) return 0;
  char file[600]; name(file, sizeof file, "Picture", "png");
  if (cairo_surface_write_to_png(p, file)) { sign("Picture could not be kept", NULL, 3); return 1; }
  offer(file);
  sign("Copied, kept in Pictures", p, 2.5);
  return 0;
}
