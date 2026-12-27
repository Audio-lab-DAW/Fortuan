// fortuan-stage <output>: the page for a screen on the stage: the song, what comes next, how long you have been playing, the clock.
// It reads what Fortuan writes (os/screens.cpp), $XDG_RUNTIME_DIR/fortuan.stage: "song ...", "next ...", "live <seconds since 1970>",
// "set <minutes>". It sleeps until that file or the minute is a new one. While Live is off the song and the clock stand there.
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>
#include <cairo/cairo-xlib.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <time.h>
#include <unistd.h>

static char song[256], next[256]; static long live, set;
static void ask(const char* file) {
  char l[400]; FILE* f = fopen(file, "r"); *song = *next = 0; live = set = 0;
  if (!f) return;
  while (fgets(l, sizeof l, f)) {
    l[strcspn(l, "\n")] = 0;
    if (!strncmp(l, "song ", 5)) snprintf(song, sizeof song, "%.255s", l + 5);
    else if (!strncmp(l, "next ", 5)) snprintf(next, sizeof next, "%.255s", l + 5);
    else if (!strncmp(l, "live ", 5)) live = atol(l + 5);
    else if (!strncmp(l, "set ", 4)) set = atol(l + 4);
  }
  fclose(f);
}
// as large as `size`, smaller where it would be wider than w
static void line(cairo_t* c, const char* s, double x, double y, double size, double w, double g, int bold, int right) {
  cairo_text_extents_t e;
  cairo_select_font_face(c, "Inter", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
  cairo_set_font_size(c, size); cairo_text_extents(c, s, &e);
  if (e.x_advance > w) { cairo_set_font_size(c, size * w / e.x_advance); cairo_text_extents(c, s, &e); }
  cairo_set_source_rgb(c, g, g, g); cairo_move_to(c, right ? x - e.x_advance : x, y); cairo_show_text(c, s);
}
static void draw(Display* d, Window v, int W, int H) {
  cairo_surface_t* o = cairo_xlib_surface_create(d, v, DefaultVisual(d, DefaultScreen(d)), W, H);
  cairo_t* c = cairo_create(o); cairo_push_group(c);
  const double u = fmin(W / 16.0, H / 9.0), m = u * .8; char t[80]; const time_t now = time(NULL);
  cairo_set_source_rgb(c, 0, 0, 0); cairo_paint(c);
  strftime(t, sizeof t, "%H:%M", localtime(&now)); line(c, t, W - m, m + u * .9, u * 1.1, W / 3.0, .62, 0, 1);
  line(c, song, m, H * .5, u * 2.4, W - 2 * m, 1, 1, 0);
  if (*next) { snprintf(t, sizeof t, "Next"); line(c, t, m, H * .5 + u * 1.3, u * .6, W, .5, 0, 0); line(c, next, m + u * 1.9, H * .5 + u * 1.3, u * .9, W - 2 * m - u * 1.9, .75, 0, 0); }
  if (live) {
    const long at = (now - live) / 60 < 0 ? 0 : (now - live) / 60;
    if (!set) snprintf(t, sizeof t, "%ld min", at); else if (at <= set) snprintf(t, sizeof t, "%ld min left", set - at); else snprintf(t, sizeof t, "%ld min over", at - set);
    line(c, t, m, H - m - u * .35, u * 1.1, W - 2 * m, at > set - 5 && set ? 1 : .75, at > set - 5 && set, 0);
    if (set) {
      cairo_set_source_rgb(c, .2, .2, .2); cairo_rectangle(c, m, H - m, W - 2 * m, u * .12); cairo_fill(c);
      cairo_set_source_rgb(c, .85, .85, .85); cairo_rectangle(c, m, H - m, (W - 2 * m) * fmin(1, (double)at / set), u * .12); cairo_fill(c);
    }
  }
  cairo_pop_group_to_source(c); cairo_paint(c); cairo_destroy(c); cairo_surface_destroy(o); XFlush(d);
}
int main(int argc, char** argv) {
  Display* d = XOpenDisplay(NULL); const char* run = getenv("XDG_RUNTIME_DIR"); char file[512];
  if (!d) return 1;
  if (!run) run = "/run/user/1000";
  snprintf(file, sizeof file, "%s/fortuan.stage", run);
  const Window root = DefaultRootWindow(d); int x = 0, y = 0, W = DisplayWidth(d, DefaultScreen(d)), H = DisplayHeight(d, DefaultScreen(d)), n = 0;
  XRRMonitorInfo* mon = XRRGetMonitors(d, root, True, &n);
  for (int i = 0; i < n; ++i) {
    char* name = XGetAtomName(d, mon[i].name);
    if (argc > 1 && name && !strcmp(name, argv[1])) { x = mon[i].x; y = mon[i].y; W = mon[i].width; H = mon[i].height; }
    if (name) XFree(name);
  }
  XSetWindowAttributes a = {.override_redirect = True, .background_pixel = 0, .event_mask = ExposureMask};
  Window v = XCreateWindow(d, root, x, y, (unsigned)W, (unsigned)H, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWBackPixel | CWEventMask, &a);
  XStoreName(d, v, "Fortuan stage"); XMapRaised(d, v); XFlush(d);
  const int in = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); inotify_add_watch(in, run, IN_MOVED_TO);
  ask(file);
  for (;;) {
    int drawn = 0;
    while (XPending(d)) { XEvent e; XNextEvent(d, &e); drawn |= e.type == Expose; }
    if (drawn) draw(d, v, W, H);
    struct pollfd p[2] = {{ConnectionNumber(d), POLLIN, 0}, {in, POLLIN, 0}};
    const int got = poll(p, 2, (int)(60 - time(NULL) % 60) * 1000 + 50);
    if (!got) draw(d, v, W, H);
    if (p[0].revents & (POLLERR | POLLHUP)) return 0;
    if (p[1].revents) {
      char b[4096] __attribute__((aligned(8))); int mine = 0; ssize_t k;
      while ((k = read(in, b, sizeof b)) > 0) for (char* q = b; q < b + k; q += sizeof(struct inotify_event) + ((struct inotify_event*)q)->len) mine |= !strcmp(((struct inotify_event*)q)->name, "fortuan.stage");
      if (mine) { ask(file); draw(d, v, W, H); }
    }
  }
}
