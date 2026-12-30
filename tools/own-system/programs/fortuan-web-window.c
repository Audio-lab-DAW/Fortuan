/* The web's windows on Fortuan OS (fortuan-system/web). Firefox's windows have the class "fortuan-web".
     fortuan-web-window run      while the web runs: cuts the round corners, and writes how it stands into the state file
     fortuan-web-window toggle   the Web button: brings the window to the front, or puts it away when it is there
     fortuan-web-window show | hide | close
   Leaves with 3 when there is no web window. State file: $XDG_RUNTIME_DIR/fortuan-web/state, one word for the window (open,
   away, none) and "small" while the small video floats; written beside and renamed, so a reader never sees half of it.
   Round corners are cut with the X shape extension: there is no compositor, so there is no soft edge and no shadow.
   The small video keeps the shape of its picture when somebody pulls its edge, so no black bars show beside it. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CLASS "fortuan-web"
#define MOST 32

static Display *d;
static Window root;
static Atom a_list, a_state, a_hidden, a_below, a_above, a_maxh, a_maxv, a_full, a_active, a_close, a_type, a_utility, a_normal;

static Atom atom(const char *n) { return XInternAtom(d, n, False); }
static int quiet(Display *x, XErrorEvent *e) { (void)x; (void)e; return 0; } /* a window may be gone before we ask about it */

/* a property that is a list of 32-bit values; n = how many. XFree it */
static unsigned long *values(Window w, Atom p, unsigned long *n) {
  Atom t; int f; unsigned long left; unsigned char *v = NULL;
  *n = 0;
  if (XGetWindowProperty(d, w, p, 0, 4096, False, AnyPropertyType, &t, &f, n, &left, &v) != Success || f != 32) { if (v) XFree(v); *n = 0; return NULL; }
  return (unsigned long *)v;
}
static int has(Window w, Atom p, Atom what) {
  unsigned long n, *v = values(w, p, &n); int yes = 0;
  for (unsigned long i = 0; i < n; i++) yes |= v[i] == what;
  if (v) XFree(v);
  return yes;
}
static int ours(Window w) {
  XClassHint h = {0}; int yes;
  if (!XGetClassHint(d, w, &h)) return 0;
  yes = h.res_class && !strcmp(h.res_class, CLASS);
  if (h.res_name) XFree(h.res_name);
  if (h.res_class) XFree(h.res_class);
  return yes;
}
static int is_small(Window w) { return has(w, a_type, a_utility); } /* Firefox makes its small video a utility window */

/* the web's windows in the order they stand, the lowest first */
static int find(Window *out) {
  unsigned long n, *v = values(root, a_list, &n); int k = 0;
  for (unsigned long i = 0; i < n && k < MOST; i++) if (ours(v[i])) out[k++] = v[i];
  if (v) XFree(v);
  return k;
}
static Window main_window(void) {
  Window w[MOST]; int n = find(w);
  while (n--) if (!is_small(w[n]) && has(w[n], a_type, a_normal)) return w[n];
  return 0;
}
static void ask(Window w, Atom what, long a, long b, long c) {
  XEvent e = {0};
  e.xclient.type = ClientMessage; e.xclient.window = w; e.xclient.message_type = what; e.xclient.format = 32;
  e.xclient.data.l[0] = a; e.xclient.data.l[1] = b; e.xclient.data.l[2] = c;
  XSendEvent(d, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &e);
}

/* ---- corners */
static double points(void) { /* pixels in a point */
  char *s = XResourceManagerString(d), *t; double dpi = 96; XrmValue v;
  if (s) {
    XrmDatabase b = XrmGetStringDatabase(s);
    if (XrmGetResource(b, "Xft.dpi", "Xft.Dpi", &t, &v) && v.addr) dpi = atof(v.addr);
    XrmDestroyDatabase(b);
  }
  return (dpi < 48 ? 96 : dpi) / 96;
}
/* A window's corner runs round its outermost button: the frame's 5 (gtk.css), 7 + 4 of space and half of 13 (userChrome.css) is
   the button's middle, and the middle of the corner's circle too (Ilja, 29 Dec 2026). The small video has no such buttons: 12, as Fortuan's own */
#define CORNER 22.5
#define CORNER_SMALL 12
static void cut(Window w, int width, int height, double r) {
  int k = (int)ceil(r), n = 0; XRectangle *q;
  if (r <= 0 || width < 4 * k || height < 4 * k) { XShapeCombineMask(d, w, ShapeBounding, 0, 0, None, ShapeSet); return; }
  q = calloc((size_t)(2 * k + 1), sizeof *q);
  for (int y = 0; y < k; y++) {
    const double up = r - (y + 0.5); const int in = (int)lround(r - sqrt(r * r - up * up));
    q[n++] = (XRectangle){(short)in, (short)y, (unsigned short)(width - 2 * in), 1};
    q[n++] = (XRectangle){(short)in, (short)(height - 1 - y), (unsigned short)(width - 2 * in), 1};
  }
  q[n++] = (XRectangle){0, (short)k, (unsigned short)width, (unsigned short)(height - 2 * k)};
  XShapeCombineRectangles(d, w, ShapeBounding, 0, 0, q, n, ShapeSet, Unsorted);
  free(q);
}

/* ---- the small video's shape. While a button is held openbox is told the shape, and holds to it as an edge is pulled. Not
   longer: Firefox sets another size itself when a video of another shape begins. */
static int held(void) {
  Window a, b; int i; unsigned m = 0;
  XQueryPointer(d, root, &a, &b, &i, &i, &i, &i, &m);
  return (m & Button1Mask) != 0;
}
static void tell_shape(Window w, int x, int y) { /* 0 = none */
  XSizeHints h; long given;
  if (!XGetWMNormalHints(d, w, &h, &given) || !(h.flags & PAspect) == !x) return;
  h.flags = x ? h.flags | PAspect : h.flags & ~PAspect;
  h.min_aspect.x = h.max_aspect.x = x; h.min_aspect.y = h.max_aspect.y = y;
  if (x && (h.flags & PMinSize)) { h.flags |= PBaseSize; h.base_width = h.base_height = 0; } /* else openbox takes the least size off before it measures */
  XSetWMNormalHints(d, w, &h);
}

/* ---- while the web runs */
static struct { Window w; int width, height, square, x, y, told; } seen[MOST];
static int seen_n;

static void write_state(const char *dir, const char *word, int small) {
  static char last[32]; char now[32], a[512], b[512]; FILE *f;
  snprintf(now, sizeof now, "%s%s", word, small ? " small" : "");
  if (!strcmp(now, last)) return;
  if (strstr(last, "small") && !small && !strcmp(word, "away")) { /* its X: what Fortuan paused must not start again by itself */
    snprintf(a, sizeof a, "%s/paused", dir); unlink(a);
  }
  strcpy(last, now);
  snprintf(a, sizeof a, "%s/state.new", dir); snprintf(b, sizeof b, "%s/state", dir);
  if ((f = fopen(a, "w"))) { fprintf(f, "%s\n", now); fclose(f); rename(a, b); }
}
static int look(const char *dir, double r) { /* r: points(); 1 = an edge of the small video is being pulled: look again soon */
  Window w[MOST]; const int n = find(w); const char *word = "none"; int small = 0, k = 0, pulled = 0;
  for (int i = 0; i < n; i++) {
    XWindowAttributes at; int j, square;
    if (!XGetWindowAttributes(d, w[i], &at)) continue;
    if (is_small(w[i])) small |= at.map_state == IsViewable;
    else if (has(w[i], a_type, a_normal)) { const int away = has(w[i], a_state, a_hidden) || has(w[i], a_state, a_below); if (!away) word = "open"; else if (!strcmp(word, "none")) word = "away"; }
    square = has(w[i], a_state, a_full) || (has(w[i], a_state, a_maxh) && has(w[i], a_state, a_maxv));
    for (j = 0; j < seen_n && seen[j].w != w[i]; j++) {}
    if (j == seen_n) {
      if (seen_n == MOST) continue;
      XSelectInput(d, w[i], StructureNotifyMask | PropertyChangeMask);
      seen[seen_n].w = w[i]; seen[seen_n].width = 0; seen[seen_n].x = seen[seen_n].told = 0; seen_n++;
    }
    if (at.width != seen[j].width || at.height != seen[j].height || square != seen[j].square) {
      seen[j].width = at.width; seen[j].height = at.height; seen[j].square = square;
      cut(w[i], at.width, at.height, square ? 0 : r * (is_small(w[i]) ? CORNER_SMALL : CORNER));
    }
    if (is_small(w[i]) && !square) {
      if (!seen[j].x || !held()) {
        /* two pixels are only rounding: the shape must not drift with every pull */
        const int off = abs(at.width * seen[j].y - at.height * seen[j].x) > 2 * (seen[j].x > seen[j].y ? seen[j].x : seen[j].y);
        if (off && seen[j].told) XResizeWindow(d, w[i], (unsigned)at.width, (unsigned)(at.width * seen[j].y / seen[j].x)); /* let go before openbox knew */
        if (seen[j].told) tell_shape(w[i], 0, 0);
        else if (off || !seen[j].x) { seen[j].x = at.width; seen[j].y = at.height; }
        seen[j].told = 0;
      } else if (seen[j].told || at.width * seen[j].y != at.height * seen[j].x) {
        seen[j].told = pulled = 1; tell_shape(w[i], seen[j].x, seen[j].y);
      }
    }
  }
  for (int j = 0; j < seen_n; j++) for (int i = 0; i < n; i++) if (seen[j].w == w[i]) { seen[k++] = seen[j]; break; }
  seen_n = k;
  write_state(dir, word, small);
  XFlush(d);
  return pulled;
}

int main(int c, char **v) {
  const char *run = getenv("XDG_RUNTIME_DIR"), *what = c > 1 ? v[1] : ""; char dir[400]; Window w;
  if (!(d = XOpenDisplay(NULL))) { fprintf(stderr, "no screen\n"); return 1; }
  XSetErrorHandler(quiet); XrmInitialize();
  root = DefaultRootWindow(d);
  a_list = atom("_NET_CLIENT_LIST_STACKING"); a_state = atom("_NET_WM_STATE"); a_hidden = atom("_NET_WM_STATE_HIDDEN"); a_below = atom("_NET_WM_STATE_BELOW");
  a_above = atom("_NET_WM_STATE_ABOVE"); a_maxh = atom("_NET_WM_STATE_MAXIMIZED_HORZ"); a_maxv = atom("_NET_WM_STATE_MAXIMIZED_VERT"); a_full = atom("_NET_WM_STATE_FULLSCREEN");
  a_active = atom("_NET_ACTIVE_WINDOW"); a_close = atom("_NET_CLOSE_WINDOW"); a_type = atom("_NET_WM_WINDOW_TYPE"); a_utility = atom("_NET_WM_WINDOW_TYPE_UTILITY"); a_normal = atom("_NET_WM_WINDOW_TYPE_NORMAL");
  if (!strcmp(what, "run")) {
    const double r = points();
    snprintf(dir, sizeof dir, "%s/fortuan-web", run ? run : "/tmp");
    XSelectInput(d, root, PropertyChangeMask);
    for (;;) { /* sleeps until a window changes */
      XEvent e;
      if (look(dir, r) && !XPending(d)) usleep(100000); else XNextEvent(d, &e);
      while (XPending(d)) XNextEvent(d, &e);
    }
  }
  if (!strcmp(what, "close")) { /* every window of it, and Firefox ends as if its red button was pressed */
    Window all[MOST]; const int n = find(all);
    for (int i = 0; i < n; i++) if (!is_small(all[i])) ask(all[i], a_close, CurrentTime, 2, 0);
    XSync(d, False);
    return n ? 0 : 3;
  }
  if (!(w = main_window())) return 3;
  if (!strcmp(what, "toggle")) what = has(w, a_state, a_hidden) || has(w, a_state, a_below) ? "show" : "hide";
  if (!strcmp(what, "hide")) XIconifyWindow(d, w, DefaultScreen(d));
  else if (!strcmp(what, "show")) {
    ask(w, a_state, 0, (long)a_below, 0); /* the desktops lay it behind Fortuan when its desktop is left */
    ask(w, a_state, 1, (long)a_above, 0);
    ask(w, a_active, 2, CurrentTime, 0);
  } else { fprintf(stderr, "fortuan-web-window run | toggle | show | hide | close\n"); return 2; }
  XSync(d, False);
  return 0;
}
