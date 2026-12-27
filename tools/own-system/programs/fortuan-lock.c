// fortuan-lock: the screen is locked with a password, or with numbers. The song, controllers and the Control + Option + M silence go on.
//   fortuan-lock            locks, if a password was chosen (exit 2 if not); ends when it was typed
//   fortuan-lock set words  asks for a new password twice. "set numbers": the same with a number pad for the mouse
//   fortuan-lock forget     asks for the old one, then there is none
// It never locks by itself and not at the start: whoever forgets the password switches the computer off and on.
// Kept in ~/.fortuan-lock: "w" or "n" and crypt()'s own text, never the password. It is only ever typed in here, so what was
// chosen can always be typed again. Drawn when something changes, no timer.
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <crypt.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static double K = 1, W, H;
static int numbers, over = -1;
static char typed[256], first[256], hash[CRYPT_OUTPUT_SIZE], file[4096];
static const char *head = "Locked", *say = "";
static const char* const pad[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "\xe2\x8c\xab", "0", "OK"};

static void font(cairo_t* c, double size, int bold) {
  cairo_select_font_face(c, "Inter", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
  cairo_set_font_size(c, size * K);
}
static void middle(cairo_t* c, const char* s, double x, double y, double size, int bold) {
  cairo_text_extents_t e;
  font(c, size, bold); cairo_text_extents(c, s, &e);
  cairo_move_to(c, x - e.x_advance / 2, y); cairo_show_text(c, s);
}
static void rounded(cairo_t* c, double x, double y, double w, double h, double r) {
  cairo_new_sub_path(c);
  cairo_arc(c, x + w - r, y + r, r, -M_PI / 2, 0); cairo_arc(c, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc(c, x + r, y + h - r, r, M_PI / 2, M_PI); cairo_arc(c, x + r, y + r, r, M_PI, M_PI * 1.5);
  cairo_close_path(c);
}
static void key(int i, double* x, double* y) { *x = W / 2 + (i % 3 - 1) * 74 * K; *y = H / 2 + (70 + i / 3 * 62) * K; }
static int at(double x, double y) {
  for (int i = 0; numbers && i < 12; ++i) { double a, b; key(i, &a, &b); if (hypot(x - a, y - b) < 28 * K) return i; }
  return -1;
}
static int letters(void) { int n = 0; for (const char* s = typed; *s; ++s) n += (*s & 0xC0) != 0x80; return n; }
static void draw(Display* d, Window w) {
  cairo_surface_t* out = cairo_xlib_surface_create(d, w, DefaultVisual(d, DefaultScreen(d)), (int)W, (int)H);
  cairo_surface_t* s = cairo_surface_create_similar(out, CAIRO_CONTENT_COLOR, (int)W, (int)H);
  cairo_t* c = cairo_create(s);
  const double x = W / 2, y = H / 2 - (numbers ? 90 : 0) * K;
  cairo_set_source_rgb(c, 0.043, 0.047, 0.063); cairo_paint(c);
  cairo_set_line_width(c, 2.4 * K); cairo_set_source_rgb(c, 0.894, 0.894, 0.902);   // a padlock
  cairo_new_sub_path(c); cairo_arc(c, x, y - 92 * K, 11 * K, M_PI, 0); cairo_rel_line_to(c, 0, 10 * K); cairo_move_to(c, x - 11 * K, y - 92 * K); cairo_rel_line_to(c, 0, 10 * K); cairo_stroke(c);
  rounded(c, x - 17 * K, y - 82 * K, 34 * K, 26 * K, 4 * K); cairo_fill(c);
  middle(c, head, x, y - 26 * K, 18, 1);
  rounded(c, x - 130 * K, y, 260 * K, 40 * K, 4 * K);
  cairo_set_source_rgb(c, 0.106, 0.11, 0.118); cairo_fill_preserve(c); cairo_set_line_width(c, 1); cairo_set_source_rgb(c, 0.29, 0.294, 0.302); cairo_stroke(c);
  const int n = letters(), shown = n > 16 ? 16 : n;
  cairo_set_source_rgb(c, 0.894, 0.894, 0.902);
  for (int i = 0; i < shown; ++i) { cairo_new_sub_path(c); cairo_arc(c, x + (i - (shown - 1) / 2.0) * 14 * K, y + 20 * K, 4 * K, 0, 2 * M_PI); cairo_fill(c); }
  cairo_set_source_rgb(c, 0.62, 0.62, 0.64);
  middle(c, say, x, y + 62 * K, 13, 0);
  for (int i = 0; numbers && i < 12; ++i) {
    double a, b; key(i, &a, &b);
    const double g = i == over ? 0.29 : 0.17;
    cairo_new_sub_path(c); cairo_arc(c, a, b, 27 * K, 0, 2 * M_PI); cairo_set_source_rgb(c, g, g, g + 0.01); cairo_fill(c);
    cairo_set_source_rgb(c, 0.894, 0.894, 0.902); middle(c, i == 9 ? "\xe2\x86\x90" : pad[i], a, b + 6.5 * K, i > 8 && i != 10 ? 15 : 18, 0);
  }
  cairo_destroy(c);
  c = cairo_create(out); cairo_set_source_surface(c, s, 0, 0); cairo_paint(c); cairo_destroy(c);
  cairo_surface_destroy(s); cairo_surface_destroy(out); XFlush(d);
}
static int same(const char* a, const char* b) { unsigned char r = strlen(a) != strlen(b); for (size_t i = 0; a[i] && b[i]; ++i) r |= a[i] ^ b[i]; return !r; }
static int right(void) { struct crypt_data cd = {0}; const char* h = crypt_r(typed, hash, &cd); return h && *h != '*' && same(h, hash); }
static int keep(void) {
  struct crypt_data cd = {0}; char salt[CRYPT_GENSALT_OUTPUT_SIZE], tmp[4200];
  if (!crypt_gensalt_rn("$y$", 0, NULL, 0, salt, sizeof salt)) return 0;
  const char* h = crypt_r(typed, salt, &cd);
  if (!h || *h == '*') return 0;
  snprintf(tmp, sizeof tmp, "%s.new", file);
  const int f = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (f < 0) return 0;
  const int ok = dprintf(f, "%c%s\n", numbers ? 'n' : 'w', h) > 0 && !fsync(f);
  close(f);
  return ok && !rename(tmp, file);
}
static void wipe(char* s) { explicit_bzero(s, 256); }

int main(int argc, char** argv) {
  const char* what = argc > 1 ? argv[1] : "";
  const int set = !strcmp(what, "set"), forget = !strcmp(what, "forget");
  if (*what && !set && !forget) return 1;
  snprintf(file, sizeof file, "%s/.fortuan-lock", getenv("HOME") ? getenv("HOME") : ".");
  if (set) numbers = argc > 2 && !strcmp(argv[2], "numbers");
  else {
    char l[CRYPT_OUTPUT_SIZE] = "";
    FILE* f = fopen(file, "re");
    if (f) { if (!fgets(l, sizeof l, f)) *l = 0; fclose(f); }
    l[strcspn(l, "\n")] = 0;
    if (strlen(l) < 8) return 2;
    numbers = *l == 'n';
    snprintf(hash, sizeof hash, "%s", l + 1);
  }
  head = set ? (numbers ? "New Number" : "New Password") : forget ? "Your Password Until Now" : "Locked";
  const char* usual = set ? (numbers ? "At least 4 numbers. Escape: leave it" : "At least 4 letters. Escape: leave it") : forget ? "Then Fortuan has none. Escape: leave it" : "";
  say = usual;
  Display* d = XOpenDisplay(NULL);
  if (!d) return 1;
  const int scr = DefaultScreen(d);
  W = DisplayWidth(d, scr); H = DisplayHeight(d, scr);
  const char* dpi = XGetDefault(d, "Xft", "dpi");
  if (dpi && atof(dpi) >= 48) K = atof(dpi) / 96;
  XSetWindowAttributes a = {.override_redirect = True, .background_pixel = 0x0b0c10, .cursor = XCreateFontCursor(d, XC_left_ptr),
                            .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | PointerMotionMask | VisibilityChangeMask};
  Window w = XCreateWindow(d, RootWindow(d, scr), 0, 0, (unsigned)W, (unsigned)H, 0, CopyFromParent, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixel | CWCursor | CWEventMask, &a);
  XStoreName(d, w, "Fortuan lock");
  XMapRaised(d, w);
  for (int keys = 0, mouse = 0; !(keys && mouse);) {   // a lock without the keyboard is none: it waits until both are its own
    if (!keys) keys = XGrabKeyboard(d, w, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess;
    if (!mouse) mouse = XGrabPointer(d, w, False, ButtonPressMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, w, a.cursor, CurrentTime) == GrabSuccess;
    if (!(keys && mouse)) usleep(50000);
  }
  int wrong = 0;
  for (draw(d, w);;) {
    XEvent e;
    XNextEvent(d, &e);
    char add[16] = "";
    int back = 0, done = 0;
    if (e.type == VisibilityNotify) { if (e.xvisibility.state != VisibilityUnobscured) XRaiseWindow(d, w); continue; }
    if (e.type == Expose) { if (!e.xexpose.count) draw(d, w); continue; }
    if (e.type == MotionNotify) { const int o = at(e.xmotion.x, e.xmotion.y); if (o != over) { over = o; draw(d, w); } continue; }
    if (e.type == ButtonPress) {
      const int k = at(e.xbutton.x, e.xbutton.y);
      if (k < 0) continue;
      back = k == 9; done = k == 11;
      if (!back && !done) strcpy(add, pad[k]);
    } else if (e.type == KeyPress) {
      char l[8] = ""; KeySym k = 0;
      const int n = XLookupString(&e.xkey, l, sizeof l - 1, &k, NULL);
      if (k == XK_Escape) { if (set || forget) return 3; wipe(typed); }
      else if (k == XK_Return || k == XK_KP_Enter) done = 1;
      else if (k == XK_BackSpace) back = 1;
      else if (n == 1 && (unsigned char)*l >= 0x20 && (unsigned char)*l != 0x7f && !(e.xkey.state & ControlMask)) {
        const unsigned char u = (unsigned char)*l;   // X says it in Latin-1
        if (numbers && (u < '0' || u > '9')) continue;
        if (u < 0x80) add[0] = (char)u; else { add[0] = (char)(0xC0 | u >> 6); add[1] = (char)(0x80 | (u & 0x3F)); }
      } else continue;
    } else continue;
    if (*add && strlen(typed) + strlen(add) < 200) { strcat(typed, add); say = usual; }
    if (back) { size_t n = strlen(typed); while (n && ((unsigned char)typed[--n] & 0xC0) == 0x80) {} typed[n] = 0; }
    if (done && *typed) {
      if (!set) {
        say = "One moment"; draw(d, w);
        if (right()) { wipe(typed); return forget && unlink(file) ? 1 : 0; }
        wipe(typed);
        sleep(++wrong % 5 ? 1 : 5);
        while (XCheckTypedEvent(d, KeyPress, &e)) {}   // what was typed meanwhile does not count as the next try
        say = forget ? "Not right" : "Not right. Forgot it? Switch off and on";
      } else if (!*first) {
        if (letters() < 4) say = "Too short";
        else { strcpy(first, typed); wipe(typed); head = "Once More"; say = ""; usual = ""; }
      } else if (same(first, typed)) {
        const int ok = keep();
        wipe(typed); wipe(first);
        return ok ? 0 : 1;
      } else { wipe(typed); wipe(first); head = numbers ? "New Number" : "New Password"; say = "They were not the same. Again"; }
    }
    draw(d, w);
  }
}
