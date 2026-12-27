// fortuan-power: the menu of the power button. The picture on the screen dims and a small Fortuan window stands on it, one
// coloured row for each choice; one click or one key chooses. It only asks: it writes the chosen word to its output, and fortuan-system/menu does what was chosen.
// A tile whose word is "-" is shown grey and can't be chosen.
//   fortuan-power [--title T] [--text T] [--status S] [--tile word|icon|Title|Line below|key]... [--small word|Label]... [--esc word]
// Drawn once and again only when another tile lights up: nothing moves, so it costs Fortuan nothing while a song plays.
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { kMost = 12 };
typedef struct { char *word, *icon, *title, *line, *key; int small; double x, y, w, h; } Thing;
static Thing thing[kMost];
static int things, tiles, lit = -1;
static const char *title = "Fortuan OS", *text = "", *status = "", *esc = "";
static double K = 1, W, H;

static int off(int i) { return !strcmp(thing[i].word, "-"); }
static char* cut(char** rest) { char* s = strsep(rest, "|"); return s ? s : (char*)""; }

static void rounded(cairo_t* c, double x, double y, double w, double h, double r) {
  cairo_new_sub_path(c);
  cairo_arc(c, x + w - r, y + r, r, -M_PI / 2, 0); cairo_arc(c, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc(c, x + r, y + h - r, r, M_PI / 2, M_PI); cairo_arc(c, x + r, y + r, r, M_PI, M_PI * 1.5);
  cairo_close_path(c);
}
static double wide(cairo_t* c, const char* s, double size, int bold) {
  cairo_select_font_face(c, "Inter", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
  cairo_set_font_size(c, size * K);
  cairo_text_extents_t e; cairo_text_extents(c, s, &e);
  return e.x_advance;
}
// Line drawings in a field of 24 x 24, like the ones in the installers
static void icon(cairo_t* c, const char* k, double x, double y, double size) {
  cairo_save(c);
  cairo_translate(c, x, y); cairo_scale(c, size / 24, size / 24);
  cairo_set_line_width(c, 2); cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND); cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
  #define M(a, b) cairo_move_to(c, a, b)
  #define L(a, b) cairo_line_to(c, a, b)
  #define ARC(a, b, r, from, to) cairo_new_sub_path(c), cairo_arc(c, a, b, r, (from) * M_PI / 180, (to) * M_PI / 180)
  if (!strcmp(k, "restart")) { ARC(12, 12, 7, 0, 313); M(19.5, 3.5); L(19.5, 7.7); L(15.3, 7.7); }
  else if (!strcmp(k, "mac")) { rounded(c, 5, 5, 14, 10, 1.5); M(2.5, 18.5); L(21.5, 18.5); }
  else if (!strcmp(k, "off")) { M(12, 3.5); L(12, 11.5); ARC(12, 12.5, 7.5, -48, 228); }
  else if (!strcmp(k, "open")) { rounded(c, 3.5, 5, 17, 14, 2); M(10, 9); L(15, 12); L(10, 15); cairo_close_path(c); }
  else if (!strcmp(k, "wifi")) { ARC(12, 18, 12, 225, 315); ARC(12, 18, 8, 225, 315); ARC(12, 18, 4, 225, 315); M(12, 18); L(12, 18); }
  else if (!strcmp(k, "lock")) { rounded(c, 5, 11, 14, 9.5, 2); M(8, 11); L(8, 8); ARC(12, 8, 4, 180, 360); L(16, 11); }
  else if (!strcmp(k, "part")) { rounded(c, 3.5, 7, 17, 10, 2); M(13, 7); L(13, 17); }
  else if (!strcmp(k, "down")) { M(12, 4); L(12, 15); M(7.5, 10.5); L(12, 15); L(16.5, 10.5); M(5, 19.5); L(19, 19.5); }
  else if (!strcmp(k, "disk")) { rounded(c, 6, 3.5, 12, 17, 2.5); M(10, 17); L(14, 17); }
  else if (!strcmp(k, "check")) { ARC(12, 14, 8.5, 180, 360); M(12, 14); L(16, 9.5); M(3.5, 17.5); L(20.5, 17.5); }
  else if (!strcmp(k, "quiet")) { M(3.5, 9.5); L(7, 9.5); L(11.5, 5.5); L(11.5, 18.5); L(7, 14.5); L(3.5, 14.5); cairo_close_path(c); M(15.5, 9.5); L(20.5, 14.5); M(20.5, 9.5); L(15.5, 14.5); }
  else if (!strcmp(k, "sound")) { M(3.5, 9.5); L(7, 9.5); L(11.5, 5.5); L(11.5, 18.5); L(7, 14.5); L(3.5, 14.5); cairo_close_path(c); ARC(12, 12, 4, -45, 45); ARC(12, 12, 8, -45, 45); }
  else if (!strcmp(k, "about")) { ARC(12, 12, 8.5, 0, 360); M(12, 11); L(12, 16); M(12, 8); L(12, 8); }
  cairo_stroke(c); cairo_restore(c);
}

// The rows in the colour of what they do. Ilja's pick PM5: a small window in the app's own look (docs/native-ui/design-language.md)
static const struct { const char* icon; double r, g, b; } kColour[] = {
  {"restart", .184, .482, 1}, {"mac", .604, .361, .961}, {"off", .941, .290, .243}, {"open", .118, .651, .447}, {"wifi", .063, .620, .753},
  {"part", .184, .482, 1}, {"lock", .478, .514, .580}, {"disk", .886, .522, .118}, {"check", .118, .651, .447}, {"down", .604, .361, .961}, {"about", .478, .514, .580},
  {"quiet", .886, .522, .118}, {"sound", .118, .651, .447}};
static struct { double x, y, w, h; } win;
static cairo_surface_t* logo;

static void place(cairo_t* c) {   // where everything stands; every width is measured, so no text can meet another
  double w = 350 * K, small = 0; int below = 0;
  for (int i = 0; i < things; ++i) {
    Thing* t = &thing[i];
    if (t->small) { t->w = wide(c, t->title, 13, 0) + 28 * K; small += t->w + 6 * K; continue; }
    below |= *t->line != 0;
    const double a = wide(c, t->title, 14, 0), b = wide(c, t->line, 12, 0), need = 32 * K + 55 * K + (a > b ? a : b) + 44 * K;
    if (need > w) w = need;
  }
  if (small + 40 * K > w) w = small + 40 * K;
  if (w > 520 * K) w = 520 * K;
  if (w > W - 24 * K) w = W - 24 * K;
  int lines = 0;
  if (*text) { lines = 1; for (const char* t = text; *t; ++t) lines += *t == '\n'; }
  const double row = (below ? 56 : 50) * K, head = 46 * K + (lines * 20 + (lines ? 8 : 0)) * K + (*status ? 22 * K : 0);
  const double high = 16 * K + head + tiles * row + (tiles - 1) * 4 * K + 14 * K + 28 * K + 16 * K;
  win.w = round(w); win.h = round(high); win.x = round((W - w) / 2); win.y = round((H - high) / 2);
  double y = win.y + 16 * K + head, x = win.x + win.w - 16 * K; int left = 0;
  for (int i = 0; i < things; ++i)
    if (!thing[i].small) { thing[i].x = win.x + 16 * K; thing[i].w = win.w - 32 * K; thing[i].y = round(y); thing[i].h = row; y += row + 4 * K; }
  y += 10 * K;
  for (int i = things - 1; i >= 0; --i)   // the last small one (Cancel) stands on the right, the others on the left
    if (thing[i].small && !left++) { thing[i].x = round(x - thing[i].w); thing[i].y = round(y); thing[i].h = 28 * K; }
  x = win.x + 16 * K;
  for (int i = 0, n = 0; i < things; ++i)
    if (thing[i].small && ++n < left) { thing[i].x = round(x); thing[i].y = round(y); thing[i].h = 28 * K; x += thing[i].w + 6 * K; }
}
static void write_(cairo_t* c, const char* full, double x, double base, double size, int bold, double room) {
  char s[300]; snprintf(s, sizeof s, "%s", full);
  for (size_t n = strlen(s); room > 0 && n > 1 && wide(c, s, size, bold) > room;) {   // too long: ends in three dots
    do --n; while (n && ((unsigned char)s[n] & 0xC0) == 0x80);
    snprintf(s + n, sizeof s - n, "\xe2\x80\xa6");
  }
  wide(c, s, size, bold); cairo_move_to(c, x, base); cairo_show_text(c, s);
}
static void face(cairo_t* c, const Thing* t, double r) { rounded(c, t->x + 0.5, t->y + 0.5, t->w - 1, t->h - 1, r); }
static void draw(Display* d, Window w, cairo_surface_t* ground) {
  cairo_surface_t* out = cairo_xlib_surface_create(d, w, DefaultVisual(d, DefaultScreen(d)), (int)W, (int)H);
  cairo_surface_t* s = cairo_surface_create_similar(out, CAIRO_CONTENT_COLOR, (int)W, (int)H);   // whole, then shown at once
  cairo_t* c = cairo_create(s);
  cairo_set_source_surface(c, ground, 0, 0); cairo_paint(c);
  cairo_set_line_width(c, 1);
  for (int i = 16; i > 0; --i) {   // the window's shadow on the song
    rounded(c, win.x - i * 2 * K, win.y - i * 2 * K + 10 * K, win.w + i * 4 * K, win.h + i * 4 * K, (4 + i * 2) * K);
    cairo_set_source_rgba(c, 0, 0, 0, 0.035); cairo_fill(c);
  }
  rounded(c, win.x + 0.5, win.y + 0.5, win.w - 1, win.h - 1, 4 * K);
  cairo_set_source_rgb(c, 0.141, 0.149, 0.153); cairo_fill_preserve(c);
  cairo_set_source_rgb(c, 0.259, 0.263, 0.271); cairo_stroke(c);
  double y = win.y + 16 * K, x = win.x + 16 * K;
  if (logo) {
    const double size = 30 * K;
    cairo_save(c); rounded(c, x, y, size, size, 6 * K); cairo_clip(c);
    cairo_translate(c, x, y); cairo_scale(c, size / cairo_image_surface_get_width(logo), size / cairo_image_surface_get_height(logo));
    cairo_set_source_surface(c, logo, 0, 0); cairo_pattern_set_filter(cairo_get_source(c), CAIRO_FILTER_BEST); cairo_paint(c); cairo_restore(c);
  }
  cairo_set_source_rgb(c, 0.894, 0.894, 0.902);
  write_(c, title, x + (logo ? 40 * K : 0), y + 20.5 * K, 16, 1, win.w - 80 * K);
  y += 46 * K;
  char copy[600]; snprintf(copy, sizeof copy, "%s", text);
  char *rest = copy, *one;
  while (*text && (one = strsep(&rest, "\n"))) { write_(c, one, x, y + 10 * K, 13, 0, win.w - 32 * K); y += 20 * K; }
  if (*text) y += 8 * K;
  if (*status) { cairo_set_source_rgb(c, 0.62, 0.62, 0.64); write_(c, status, x, y + 6 * K, 11.5, 0, win.w - 32 * K); }
  for (int i = 0; i < things; ++i) {
    const Thing* t = &thing[i];
    if (t->small) {
      face(c, t, 2 * K); const double g = i == lit ? 0.29 : 0.19;
      cairo_set_source_rgb(c, g, g, g + 0.01); cairo_fill_preserve(c); cairo_set_source_rgb(c, 0.29, 0.294, 0.302); cairo_stroke(c);
      cairo_set_source_rgb(c, 0.894, 0.894, 0.902); write_(c, t->title, t->x + 14 * K, t->y + t->h / 2 + 4.6 * K, 13, 0, 0);
      continue;
    }
    double r = 0.5, g = 0.5, b = 0.5;
    for (size_t k = 0; k < sizeof kColour / sizeof *kColour; ++k) if (!strcmp(kColour[k].icon, t->icon)) { r = kColour[k].r; g = kColour[k].g; b = kColour[k].b; }
    if (off(i)) { r = g = b = 0.42; cairo_push_group(c); }
    face(c, t, 3 * K);
    if (i == lit) cairo_set_source_rgb(c, r * .82, g * .82, b * .82);
    else cairo_set_source_rgb(c, r * .17 + .106 * .83, g * .17 + .11 * .83, b * .17 + .118 * .83);
    cairo_fill_preserve(c);
    if (i == lit) cairo_set_source_rgb(c, r, g, b); else cairo_set_source_rgba(c, 1, 1, 1, 0.08);
    cairo_stroke(c);
    const double mark = 34 * K, my = t->y + (t->h - mark) / 2;
    rounded(c, t->x + 8 * K, my, mark, mark, 3 * K); cairo_set_source_rgb(c, r, g, b); cairo_fill(c);
    cairo_set_source_rgb(c, 1, 1, 1); icon(c, t->icon, t->x + 14.5 * K, my + 6.5 * K, 21 * K);
    const double tx = t->x + 55 * K, room = t->w - 55 * K - (*t->key ? 38 : 12) * K, mid = t->y + t->h / 2;
    write_(c, t->title, tx, mid + (*t->line ? -3.5 : 5) * K, 14, 0, room);
    if (*t->line) { cairo_set_source_rgba(c, 1, 1, 1, i == lit ? 0.9 : 0.62); write_(c, t->line, tx, mid + 14 * K, 12, 0, room); }
    if (*t->key) {
      const char big[2] = {(char)(t->key[0] - ('a' <= t->key[0] && t->key[0] <= 'z' ? 32 : 0)), 0};
      cairo_set_source_rgba(c, 1, 1, 1, 0.8); write_(c, big, t->x + t->w - 14 * K - wide(c, big, 12, 0), mid + 4.5 * K, 12, 0, 0);
    }
    if (off(i)) { cairo_pop_group_to_source(c); cairo_paint_with_alpha(c, 0.5); }
  }
  cairo_destroy(c);
  c = cairo_create(out); cairo_set_source_surface(c, s, 0, 0); cairo_paint(c); cairo_destroy(c);
  cairo_surface_destroy(s); cairo_surface_destroy(out); XFlush(d);
}
static int at(double x, double y) {
  for (int i = 0; i < things; ++i) if (x >= thing[i].x && x < thing[i].x + thing[i].w && y >= thing[i].y && y < thing[i].y + thing[i].h) return off(i) ? -1 : i;
  return -1;
}
static int answer(const char* word) { puts(word); return 0; }

int main(int argc, char** argv) {
  for (int pass = 0; pass < 2; ++pass)   // the rows first, then the small ones
    for (int i = 1; i + 1 < argc; i += 2) {
      char* v = argv[i + 1];
      if (!strcmp(argv[i], "--text")) text = v;
      else if (!strcmp(argv[i], "--title")) title = v;
      else if (!strcmp(argv[i], "--status")) status = v;
      else if (!strcmp(argv[i], "--esc")) esc = v;
      else if (things < kMost && !strcmp(argv[i], pass ? "--small" : "--tile")) {
        Thing* t = &thing[things++]; t->small = pass; t->word = cut(&v);
        if (!pass) { t->icon = cut(&v); ++tiles; }
        t->title = cut(&v); t->line = cut(&v); t->key = cut(&v);
      }
    }
  Display* d = XOpenDisplay(NULL);
  if (!d || !tiles) return 1;
  int able = 0; for (int i = 0; i < things; ++i) able += !off(i);
  if (!able) return 1;
  const int scr = DefaultScreen(d);
  W = DisplayWidth(d, scr); H = DisplayHeight(d, scr);
  const char* dpi = XGetDefault(d, "Xft", "dpi");
  if (dpi && atof(dpi) >= 48) K = atof(dpi) / 96;

  // what is on the screen now, dimmed, is the ground
  cairo_surface_t* ground = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)W, (int)H);
  cairo_t* c = cairo_create(ground);
  XImage* now = XGetImage(d, RootWindow(d, scr), 0, 0, (unsigned)W, (unsigned)H, AllPlanes, ZPixmap);
  if (now && now->bits_per_pixel == 32) {
    cairo_surface_t* s = cairo_image_surface_create_for_data((unsigned char*)now->data, CAIRO_FORMAT_RGB24, (int)W, (int)H, now->bytes_per_line);
    cairo_set_source_surface(c, s, 0, 0); cairo_paint(c); cairo_surface_destroy(s);
  }
  if (now) XDestroyImage(now);
  cairo_set_source_rgba(c, 0, 0, 0, 0.55); cairo_paint(c);
  logo = cairo_image_surface_create_from_png(getenv("FORTUAN_LOGO") ? getenv("FORTUAN_LOGO") : "/usr/lib/fortuan-system/logo.png");
  if (cairo_surface_status(logo) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(logo); logo = NULL; }
  place(c);
  cairo_destroy(c);

  XSetWindowAttributes a = {.override_redirect = True, .background_pixmap = None, .cursor = XCreateFontCursor(d, XC_left_ptr),
                            .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask};
  Window w = XCreateWindow(d, RootWindow(d, scr), 0, 0, (unsigned)W, (unsigned)H, 0, CopyFromParent, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixmap | CWCursor | CWEventMask, &a);
  XStoreName(d, w, "Fortuan power menu");
  XMapRaised(d, w); draw(d, w, ground);
  // keys and pointer belong to the menu while it is up. A program that is being dragged in may hold them for a moment.
  int keys = 0, mouse = 0;
  for (int i = 0; i < 40 && !(keys && mouse); ++i) {
    if (!keys) keys = XGrabKeyboard(d, w, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess;
    if (!mouse) mouse = XGrabPointer(d, w, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, a.cursor, CurrentTime) == GrabSuccess;
    if (!(keys && mouse)) usleep(50000);
  }
  for (int down = -1;;) {
    XEvent e; XNextEvent(d, &e);
    int was = lit;
    if (e.type == Expose && e.xexpose.count == 0) was = -2;
    else if (e.type == MotionNotify) { while (XCheckTypedEvent(d, MotionNotify, &e)) {} lit = at(e.xmotion.x_root, e.xmotion.y_root); }
    else if (e.type == ButtonPress) { if (e.xbutton.button == 1) down = lit = at(e.xbutton.x_root, e.xbutton.y_root); }
    else if (e.type == ButtonRelease && e.xbutton.button == 1) {
      const int up = at(e.xbutton.x_root, e.xbutton.y_root);
      if (up >= 0 && up == down) return answer(thing[up].word);
      down = -1;
    } else if (e.type == KeyPress) {
      const KeySym k = XLookupKeysym(&e.xkey, 0);
      if (k == XK_Escape) return answer(esc);
      if ((k == XK_Return || k == XK_KP_Enter) && lit >= 0) return answer(thing[lit].word);
      if (k == XK_Right || k == XK_Tab || k == XK_Down) do lit = (lit + 1) % things; while (off(lit));
      if (k == XK_Left || k == XK_Up) do lit = lit < 1 ? things - 1 : lit - 1; while (off(lit));
      for (int i = 0; i < things; ++i) if (!off(i) && !thing[i].small && *thing[i].key && k == (KeySym)thing[i].key[0]) return answer(thing[i].word);
    }
    if (lit != was) draw(d, w, ground);
  }
}
