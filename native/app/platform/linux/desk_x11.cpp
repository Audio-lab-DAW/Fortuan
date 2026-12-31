// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: see desk_x11.h.
#include "platform/linux/desk_x11.h"

#include <dlfcn.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkPaint.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/GrRecordingContext.h"
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"

#include <GL/gl.h>
#include <GL/glx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>

namespace fn::platform::x11 {

// ------------------------------------------------------------------------------------------------ the fingers

int swipeFingers() {
  const char* own = std::getenv("FORTUAN_OS_SETTINGS");
  std::ifstream f(own && *own ? own : "/run/fortuan/disk/data/settings.env");
  int n = 3;
  for (std::string l; std::getline(f, l);)
    if (l.rfind("TOUCH_GRAB=", 0) == 0) n = l.find("on", 11) != std::string::npos ? 4 : 3;
  return n;
}

struct SwipeReader::In {
  std::function<void(const Swipe&)> got;
  Display* d = nullptr;
  int op = 0, stop[2] = {-1, -1};
  bool mine = false, gone = false;  // gone: the X server ended
  std::thread th;

  void grab() {
    const Window root = DefaultRootWindow(d);
    for (const KeySym k : {XK_Left, XK_Right, XK_Up})
      for (const unsigned lock : {0u, (unsigned)LockMask, (unsigned)Mod2Mask, (unsigned)(LockMask | Mod2Mask)})
        XGrabKey(d, XKeysymToKeycode(d, k), Mod4Mask | lock, root, False, GrabModeAsync, GrabModeAsync);
#ifdef XI_GestureSwipeBegin
    int ev = 0, err = 0, major = 2, minor = 4;
    // looked up while it runs: an older libXi has no gestures, and the app has to start there too
    using Grab = int (*)(Display*, int, Window, int, int, Bool, XIEventMask*, int, XIGrabModifiers*);
    void* lib = dlopen("libXi.so.6", RTLD_LAZY);
    const Grab f = lib ? (Grab)dlsym(lib, "XIGrabSwipeGestureBegin") : nullptr;
    const auto version = lib ? (int (*)(Display*, int*, int*))dlsym(lib, "XIQueryVersion") : nullptr;
    if (!f || !version || !XQueryExtension(d, "XInputExtension", &op, &ev, &err) || version(d, &major, &minor) != Success || major * 10 + minor < 24) { op = 0; return; }
    unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {0};
    XIEventMask m{XIAllMasterDevices, sizeof bits, bits};
    for (const int e : {XI_GestureSwipeBegin, XI_GestureSwipeUpdate, XI_GestureSwipeEnd}) XISetMask(bits, e);
    XIGrabModifiers any{(int)XIAnyModifier, 0};
    f(d, XIAllMasterDevices, root, XIGrabModeAsync, XIGrabModeAsync, False, &m, 1, &any);
#endif
  }
  void read() {
    Swipe s{Swipe::Move};
    bool moved = false;  // several moves that wait already are one
    const auto flush = [&] { if (moved) got(s); moved = false; s = {Swipe::Move}; };
    while (!gone && XPending(d)) {
      XEvent e;
      XNextEvent(d, &e);
      if (e.type == MappingNotify) { XRefreshKeyboardMapping(&e.xmapping); continue; }
      if (e.type == KeyPress) {
        const KeySym k = XLookupKeysym(&e.xkey, 0);
        flush();
        if (k == XK_Left || k == XK_Right || k == XK_Up) got({k == XK_Left ? Swipe::Left : k == XK_Right ? Swipe::Right : Swipe::Up, 0, 0, e.xkey.time / 1000.0});
        continue;
      }
#ifdef XI_GestureSwipeBegin
      if (e.type != GenericEvent || !op || e.xcookie.extension != op || !XGetEventData(d, &e.xcookie)) continue;
      const int kind = e.xcookie.evtype;
      if (kind == XI_GestureSwipeBegin || kind == XI_GestureSwipeUpdate || kind == XI_GestureSwipeEnd) {
        const auto& g = *static_cast<const XIGestureSwipeEvent*>(e.xcookie.data);
        // libinput gives counts of a 1000 dpi mouse, slowed by its two constants for trackpads (src/filter-touchpad.c)
        constexpr double kPerMm = 1000 / 25.4 * 0.9 * 0.2968;
        const double t = g.time / 1000.0;
        if (kind == XI_GestureSwipeBegin) { flush(); mine = g.detail == swipeFingers(); if (mine) got({Swipe::Begin, 0, 0, t}); }
        if (mine && kind != XI_GestureSwipeEnd) {
          s.dx += float(g.delta_unaccel_x / kPerMm);
          s.dy += float(g.delta_unaccel_y / kPerMm);
          s.t = t;
          moved = true;
        }
        if (mine && kind == XI_GestureSwipeEnd) { flush(); mine = false; got({g.flags & XIGestureSwipeEventCancelled ? Swipe::Cancelled : Swipe::End, 0, 0, t}); }
      }
      XFreeEventData(d, &e.xcookie);
#endif
    }
    flush();
  }
  void run() {
    // the end of the X server is for the main thread to see: Xlib's own answer would end the app from in here
    XSetIOErrorExitHandler(d, [](Display*, void* u) { *static_cast<bool*>(u) = true; }, &gone);
    grab();
    XFlush(d);
    for (;;) {
      read();
      if (gone) return;
      pollfd p[2] = {{ConnectionNumber(d), POLLIN, 0}, {stop[0], POLLIN, 0}};
      if (poll(p, 2, -1) < 0) continue;
      if (p[1].revents || (p[0].revents & (POLLERR | POLLHUP))) return;
    }
  }
};

SwipeReader::SwipeReader(std::function<void(const Swipe&)> got) : f(std::make_unique<In>()) {
  f->got = std::move(got);
  f->d = XOpenDisplay(nullptr);
  if (!f->d || pipe(f->stop)) return;
  f->th = std::thread([this] { f->run(); });
}
SwipeReader::~SwipeReader() {
  if (f->th.joinable()) {
    [[maybe_unused]] const auto n = write(f->stop[1], "x", 1);
    f->th.join();
  }
  for (const int k : f->stop) if (k >= 0) close(k);
  if (f->d) XCloseDisplay(f->d);
}

// ------------------------------------------------------------------------------------------------ the programs

namespace {

struct Composite {  // looked up while it runs: only Fortuan OS has to have it
  int (*query)(Display*, int*, int*) = nullptr;
  void (*redirect)(Display*, Window, int) = nullptr, (*unredirect)(Display*, Window, int) = nullptr;
  void (*redirectKids)(Display*, Window, int) = nullptr, (*unredirectKids)(Display*, Window, int) = nullptr;
  Pixmap (*name)(Display*, Window) = nullptr;
  bool ok = false;
  explicit Composite(Display* d) {
    void* lib = dlopen("libXcomposite.so.1", RTLD_LAZY);
    if (!lib) return;
    const auto get = [&](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, n)); return f != nullptr; };
    int a = 0, b = 0;
    ok = get(query, "XCompositeQueryExtension") && get(redirect, "XCompositeRedirectWindow") && get(unredirect, "XCompositeUnredirectWindow") &&
         get(redirectKids, "XCompositeRedirectSubwindows") && get(unredirectKids, "XCompositeUnredirectSubwindows") && get(name, "XCompositeNameWindowPixmap") && query(d, &a, &b);
  }
};
constexpr int kAutomatic = 0, kManual = 1;

class Desks final : public DeskSystem {
 public:
  Desks(Display* gl, Window own, std::function<void(std::function<void()>)> later) : fD(XOpenDisplay(nullptr)), fGl(gl), fOwn(own), fLater(std::move(later)), fC(fD) {
    // a program may close at any moment, and then a question about its window is an error, not the end of Fortuan
    XSetErrorHandler([](Display*, XErrorEvent*) { return 0; });
    fRoot = DefaultRootWindow(fD);
    const auto a = [&](const char* n) { return XInternAtom(fD, n, False); };
    fList = a("_NET_CLIENT_LIST"); fStack = a("_NET_CLIENT_LIST_STACKING"); fActive = a("_NET_ACTIVE_WINDOW");
    fType = a("_NET_WM_WINDOW_TYPE"); fNormal = a("_NET_WM_WINDOW_TYPE_NORMAL"); fState = a("_NET_WM_STATE"); fHidden = a("_NET_WM_STATE_HIDDEN");
    fSticky = a("_NET_WM_STATE_STICKY"); fAbove = a("_NET_WM_STATE_ABOVE"); fBelow = a("_NET_WM_STATE_BELOW");
  }
  ~Desks() override {
    for (auto& [w, p] : fPics) drop(p);  // what is redirected comes back by itself when the connection goes
    XCloseDisplay(fD);
  }

  std::vector<uint64_t> programs() override {
    std::vector<uint64_t> out;
    if (!fC.ok) return out;
    for (const Window w : words(fRoot, fList, XA_WINDOW)) if (w != fOwn && fills(w)) out.push_back(w);
    return out;
  }
  uint64_t front() override {
    for (const Window w : words(fRoot, fList, XA_WINDOW)) {  // a dialog of Fortuan's own
      XWindowAttributes a{};
      Window of = 0;
      if (w != fOwn && XGetTransientForHint(fD, w, &of) && of == fOwn && XGetWindowAttributes(fD, w, &a) && a.map_state == IsViewable) return ~uint64_t(0);
    }
    const std::vector<uint64_t> p = programs();
    const std::vector<Window> s = words(fRoot, fStack, XA_WINDOW);
    for (size_t i = s.size(); i-- > 0;) {
      if (s[i] == fOwn) return 0;
      if (std::find(p.begin(), p.end(), s[i]) != p.end()) return s[i];
    }
    return 0;
  }
  std::vector<DeskPanel> begin(uint64_t front, uint64_t desk) override {
    fSliding = true;
    const std::vector<uint64_t> now = programs();
    std::map<Window, Window> frames;  // the frame around each: what is drawn, whatever a program has inside it
    for (const uint64_t w : now) if (const Window f = frameOf(w)) frames[w] = f;
    fFrames = std::move(frames);
    for (auto it = fPics.begin(); it != fPics.end();) {
      if (it->second.small || std::any_of(fFrames.begin(), fFrames.end(), [&](const auto& f) { return f.second == it->first; })) { ++it; continue; }
      drop(it->second);
      it = fPics.erase(it);
    }
    for (const auto& [w, f] : fFrames) {
      keep(f);
      // one that stands above all others (the web) would stay over the slide
      if (const std::vector<Window> s = words(w, fState, XA_ATOM); std::find(s.begin(), s.end(), fAbove) != s.end()) { fWasAbove.insert(w); state(w, false, fAbove); }
    }
    if (fC.ok) gather(now, desk);
    std::vector<DeskPanel> panels;
    if (fC.ok) {
      const std::vector<XRectangle> kids = kidsOf(fOwn);
      if (!front) for (const XRectangle& r : kids) if (sk_sp<SkImage> pic = shot(fOwn, r.x, r.y, r.width, r.height)) panels.push_back({pic, r.x, r.y});
      if (!kids.empty()) { fC.redirectKids(fD, fOwn, kManual); fKids = true; }
    }
    if (front) bringUp(fOwn);
    XSync(fD, False);
    return panels;
  }
  void draw(SkCanvas* c, uint64_t w, float x) override {
    const auto it = fPics.find(fFrames.count(w) ? fFrames[w] : 0);
    if (it == fPics.end()) return;
    Pic& p = it->second;
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kSrc);
    if (sk_sp<SkImage> pic = alive(c, p)) c->drawImage(pic.get(), x, 0, smooth(c), &paint);
  }
  std::string name(uint64_t w) override {
    for (const Atom type : {XInternAtom(fD, "UTF8_STRING", False), (Atom)XA_STRING}) {
      Atom got = 0;
      int format = 0;
      unsigned long n = 0, left = 0;
      unsigned char* v = nullptr;
      std::string s;
      if (XGetWindowProperty(fD, w, type == XA_STRING ? (Atom)XA_WM_NAME : XInternAtom(fD, "_NET_WM_NAME", False), 0, 64, False, type, &got, &format, &n, &left, &v) == Success && v && format == 8) s.assign((char*)v, n);
      if (v) XFree(v);
      if (!s.empty()) return s;
    }
    return "Program";
  }
  void windows(SkCanvas* c, uint64_t desk, float x) override {
    for (const Small& s : fSmall) {
      const auto it = fPics.find(s.frame);
      if (s.desk != desk || it == fPics.end()) continue;
      SkPaint paint;
      paint.setBlendMode(SkBlendMode::kSrc);
      c->save();
      c->clipRect(SkRect::MakeXYWH(x, 0, (float)c->getBaseLayerSize().width(), (float)c->getBaseLayerSize().height()));  // one that hangs over the edge
      if (sk_sp<SkImage> pic = alive(c, it->second)) c->drawImage(pic.get(), x + s.x, (float)s.y, smooth(c), &paint);
      c->restore();
    }
  }
  void end(uint64_t front, uint64_t desk) override {
    fSliding = false;
    place(front, desk);
    if (fKids) { fC.unredirectKids(fD, fOwn, kManual); fKids = false; }
    if (front) {
      if (fWasAbove.erase(front)) state(front, true, fAbove);
      bringUp(front);
      // it draws straight to the screen again, once it stands there: before, what is covered would be lost
      fLater([this, front, live = std::weak_ptr<int>(fLive)] { if (live.lock() && !fSliding && this->front() == front) release(fFrames[front]); });
    }
    fLater([this, live = std::weak_ptr<int>(fLive)] {
      if (!live.lock() || fSliding) return;
      for (const Small& s : fSmall) {
        if (!s.away) release(s.frame);
        else fC.unredirect(fD, s.frame, kManual);  // it is behind Fortuan by now, so it doesn't flash up
      }
      XFlush(fD);
    });
    XFlush(fD);
  }

 private:
  static SkSamplingOptions smooth(SkCanvas* c) { return c->getTotalMatrix().getScaleX() == 1 ? SkSamplingOptions() : SkSamplingOptions(SkFilterMode::kLinear); }  // small, while all desktops are shown
  struct Pic {
    Pixmap pix = 0;
    GLXPixmap glx = 0;
    GLuint tex = 0;
    int w = 0, h = 0, depth = 0;
    bool bound = false, upside = false, copied = false, small = false;
    sk_sp<SkImage> image;
  };

  std::vector<Window> words(Window w, Atom name, Atom type) {
    std::vector<Window> out;
    Atom got = 0;
    int format = 0;
    unsigned long n = 0, left = 0;
    unsigned char* v = nullptr;
    if (XGetWindowProperty(fD, w, name, 0, 1024, False, type, &got, &format, &n, &left, &v) == Success && v && format == 32)
      out.assign((unsigned long*)v, (unsigned long*)v + n);
    if (v) XFree(v);
    return out;
  }
  bool fills(Window w) {  // a normal window over the whole screen, full screen or as large as it goes
    XWindowAttributes a{}, r{};
    Window of = 0;
    if (!XGetWindowAttributes(fD, w, &a) || a.map_state != IsViewable || !XGetWindowAttributes(fD, fRoot, &r)) return false;
    if (a.width < r.width * 0.98 || a.height < r.height * 0.98) return false;
    if (XGetTransientForHint(fD, w, &of) && of) return false;
    const std::vector<Window> t = words(w, fType, XA_ATOM), s = words(w, fState, XA_ATOM);
    return (t.empty() || std::find(t.begin(), t.end(), fNormal) != t.end()) && std::find(s.begin(), s.end(), fHidden) == s.end();
  }
  std::vector<XRectangle> kidsOf(Window w) {
    std::vector<XRectangle> out;
    Window root = 0, up = 0, *kids = nullptr;
    unsigned n = 0;
    XWindowAttributes me{};
    if (!XGetWindowAttributes(fD, w, &me) || !XQueryTree(fD, w, &root, &up, &kids, &n)) return out;
    for (unsigned i = 0; i < n; ++i) {
      XWindowAttributes a{};
      if (!XGetWindowAttributes(fD, kids[i], &a) || a.map_state != IsViewable || a.c_class != InputOutput) continue;
      const int l = std::max(0, a.x), t = std::max(0, a.y), r = std::min(me.width, a.x + a.width), b = std::min(me.height, a.y + a.height);
      if (r - l > 8 && b - t > 8) out.push_back({(short)l, (short)t, (unsigned short)(r - l), (unsigned short)(b - t)});
    }
    if (kids) XFree(kids);
    return out;
  }
  sk_sp<SkImage> shot(Drawable from, int x, int y, int w, int h) {
    XImage* im = XGetImage(fD, from, x, y, (unsigned)w, (unsigned)h, AllPlanes, ZPixmap);
    if (!im) return nullptr;
    sk_sp<SkImage> out;
    if (im->bits_per_pixel == 32)
      out = SkImages::RasterFromData(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB()), SkData::MakeWithCopy(im->data, (size_t)im->bytes_per_line * h), im->bytes_per_line);
    XDestroyImage(im);
    return out;
  }
  void bringUp(Window w) {
    XEvent e{};
    e.xclient.type = ClientMessage;
    e.xclient.window = w;
    e.xclient.message_type = fActive;
    e.xclient.format = 32;
    e.xclient.data.l[0] = 2;  // as a pager asks: always followed
    e.xclient.data.l[1] = CurrentTime;
    XSendEvent(fD, fRoot, False, SubstructureNotifyMask | SubstructureRedirectMask, &e);
  }

  void state(Window w, bool on, Atom what) {
    XEvent e{};
    e.xclient.type = ClientMessage;
    e.xclient.window = w;
    e.xclient.message_type = fState;
    e.xclient.format = 32;
    e.xclient.data.l[0] = on;
    e.xclient.data.l[1] = (long)what;
    e.xclient.data.l[3] = 2;
    XSendEvent(fD, fRoot, False, SubstructureNotifyMask | SubstructureRedirectMask, &e);
  }

  // ---- smaller windows of other programs: each belongs to the desktop on which it was seen last. On the others it waits behind
  // Fortuan (BELOW), still open; whoever takes BELOW away and raises it has brought it to the desktop that is seen
  struct Small { Window win = 0, frame = 0; uint64_t desk = 0; int x = 0, y = 0; bool above = false, away = false, active = false; };
  Window frameOf(Window w) {
    for (int i = 0; i < 8; ++i) {
      Window root = 0, up = 0, *kids = nullptr;
      unsigned n = 0;
      if (!XQueryTree(fD, w, &root, &up, &kids, &n)) return 0;
      if (kids) XFree(kids);
      if (!up || up == root) return w;
      w = up;
    }
    return 0;
  }
  void gather(const std::vector<uint64_t>& full, uint64_t desk) {
    const std::vector<Small> old = std::move(fSmall);
    fSmall.clear();
    const std::vector<Window> act = words(fRoot, fActive, XA_WINDOW);
    bool over = false;  // over Fortuan: what lies behind it by itself is not seen on any desktop
    for (const Window w : words(fRoot, fStack, XA_WINDOW)) {
      over |= w == fOwn;
      if (w == fOwn || std::find(full.begin(), full.end(), w) != full.end()) continue;
      const std::vector<Window> s = words(w, fState, XA_ATOM), t = words(w, fType, XA_ATOM);
      const auto has = [&](Atom a) { return std::find(s.begin(), s.end(), a) != s.end(); };
      if (has(fSticky) || has(fHidden) || (!t.empty() && std::find(t.begin(), t.end(), fNormal) == t.end())) continue;
      XWindowAttributes a{};
      Small n;
      n.win = w;
      n.frame = frameOf(w);
      if (!n.frame || !XGetWindowAttributes(fD, n.frame, &a) || a.map_state != IsViewable) continue;
      n.x = a.x;
      n.y = a.y;
      n.desk = desk;
      const auto was = std::find_if(old.begin(), old.end(), [&](const Small& o) { return o.win == w; });
      if (was != old.end() && was->away && has(fBelow)) n = {w, n.frame, was->desk, a.x, a.y, was->above, true, was->active};
      else if (!over) continue;
      else n.above = has(fAbove), n.active = !act.empty() && act[0] == w;
      keep(n.frame, true);
      fSmall.push_back(n);
    }
    for (auto it = fPics.begin(); it != fPics.end();) {
      if (!it->second.small || std::any_of(fSmall.begin(), fSmall.end(), [&](const Small& s) { return s.frame == it->first; })) { ++it; continue; }
      drop(it->second);
      it = fPics.erase(it);
    }
    for (const Small& s : fSmall) if (!s.away) fC.redirect(fD, s.frame, kManual);  // off the screen; it moves inside our picture now
  }
  void place(uint64_t front, uint64_t desk) {
    if (!front) bringUp(fOwn);
    for (Small& s : fSmall) {
      const bool was = s.away;
      s.away = front || s.desk != desk;
      if (s.away && !was) { state(s.win, false, fAbove); state(s.win, true, fBelow); }
      if (!s.away && was) { state(s.win, false, fBelow); if (s.above) state(s.win, true, fAbove); }
      if (!s.away && s.active) bringUp(s.win);
    }
    XSync(fD, False);
    for (const Small& s : fSmall) if (!s.away) fC.unredirect(fD, s.frame, kManual);  // no such one is only an error that is passed over
  }

  // ---- the picture of a program that others cover
  void keep(Window w, bool small = false) {
    XWindowAttributes a{};
    if (!XGetWindowAttributes(fD, w, &a)) return;
    Pic& p = fPics[w];
    if (p.pix && p.w == a.width && p.h == a.height) return;
    const bool fresh = !p.pix;
    drop(p);
    if (fresh) fC.redirect(fD, w, kAutomatic);
    p.pix = fC.name(fD, w);
    p.w = a.width;
    p.h = a.height;
    p.depth = a.depth;
    p.small = small;
  }
  void release(Window w) {
    const auto it = fPics.find(w);
    if (it == fPics.end()) return;
    drop(it->second);
    fPics.erase(it);
    fC.unredirect(fD, w, kAutomatic);
    XFlush(fD);
  }
  void drop(Pic& p) {
    p.image.reset();
    if (p.glx) {
      if (p.bound && fRelease) fRelease(fGl, p.glx, GLX_FRONT_LEFT_EXT);
      glXDestroyPixmap(fGl, p.glx);
    }
    if (p.tex) fDead.push_back(p.tex);  // when our own drawing is the current one again
    if (p.pix) XFreePixmap(fD, p.pix);
    p = Pic{};
  }
  bool toTexture(Pic& p) {
    if (!fBind) {
      fBind = (PFNGLXBINDTEXIMAGEEXTPROC)glXGetProcAddressARB((const GLubyte*)"glXBindTexImageEXT");
      fRelease = (PFNGLXRELEASETEXIMAGEEXTPROC)glXGetProcAddressARB((const GLubyte*)"glXReleaseTexImageEXT");
      const char* ext = glXQueryExtensionsString(fGl, DefaultScreen(fGl));
      fCan = fBind && fRelease && ext && std::string(ext).find("GLX_EXT_texture_from_pixmap") != std::string::npos;
    }
    if (!fCan) return false;
    const bool alpha = p.depth == 32;
    const int want[] = {GLX_DRAWABLE_TYPE, GLX_PIXMAP_BIT, alpha ? GLX_BIND_TO_TEXTURE_RGBA_EXT : GLX_BIND_TO_TEXTURE_RGB_EXT, True,
                        GLX_BIND_TO_TEXTURE_TARGETS_EXT, GLX_TEXTURE_2D_BIT_EXT, GLX_X_RENDERABLE, True, GLX_DOUBLEBUFFER, False, None};
    int n = 0;
    GLXFBConfig* all = glXChooseFBConfig(fGl, DefaultScreen(fGl), want, &n);
    GLXFBConfig use = nullptr;
    for (int i = 0; i < n && !use; ++i) {
      XVisualInfo* v = glXGetVisualFromFBConfig(fGl, all[i]);
      if (v && v->depth == p.depth) use = all[i];
      if (v) XFree(v);
    }
    if (all) XFree(all);
    if (!use) return false;
    int inv = 0;
    glXGetFBConfigAttrib(fGl, use, GLX_Y_INVERTED_EXT, &inv);
    p.upside = inv == False;
    const int how[] = {GLX_TEXTURE_TARGET_EXT, GLX_TEXTURE_2D_EXT, GLX_TEXTURE_FORMAT_EXT, alpha ? GLX_TEXTURE_FORMAT_RGBA_EXT : GLX_TEXTURE_FORMAT_RGB_EXT, None};
    p.glx = glXCreatePixmap(fGl, use, p.pix, how);
    if (!p.glx) return false;
    glGenTextures(1, &p.tex);
    return true;
  }
  sk_sp<SkImage> alive(SkCanvas* c, Pic& p) {
    GrRecordingContext* rec = c->recordingContext();
    GrDirectContext* ctx = rec ? rec->asDirectContext() : nullptr;
    if (!ctx || !p.pix) return nullptr;
    if (!fDead.empty()) { glDeleteTextures((GLsizei)fDead.size(), fDead.data()); fDead.clear(); ctx->resetContext(kTextureBinding_GrGLBackendState); }
    if (p.copied) return p.image;
    if (!p.glx && !toTexture(p)) {  // no such way on this computer: one copy, which stands still
      p.copied = true;
      return p.image = shot(p.pix, 0, 0, p.w, p.h);
    }
    // bound again for every frame: what the program has drawn since
    glBindTexture(GL_TEXTURE_2D, p.tex);
    if (p.bound) fRelease(fGl, p.glx, GLX_FRONT_LEFT_EXT);
    fBind(fGl, p.glx, GLX_FRONT_LEFT_EXT, nullptr);
    if (!p.bound) {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    p.bound = true;
    glBindTexture(GL_TEXTURE_2D, 0);
    ctx->resetContext(kTextureBinding_GrGLBackendState);
    if (!p.image) {
      GrGLTextureInfo t;
      t.fTarget = GL_TEXTURE_2D;
      t.fID = p.tex;
      t.fFormat = 0x8058;  // GL_RGBA8
      p.image = SkImages::BorrowTextureFrom(ctx, GrBackendTextures::MakeGL(p.w, p.h, skgpu::Mipmapped::kNo, t), p.upside ? kBottomLeft_GrSurfaceOrigin : kTopLeft_GrSurfaceOrigin,
                                            kRGBA_8888_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB());
    }
    return p.image;
  }

  Display *fD, *fGl;   // our own connection, and the one of the app's drawing
  Window fOwn, fRoot = 0;
  std::function<void(std::function<void()>)> fLater;
  Composite fC;
  Atom fList, fStack, fActive, fType, fNormal, fState, fHidden, fSticky, fAbove, fBelow;
  std::vector<Small> fSmall;
  std::map<Window, Window> fFrames;
  std::set<Window> fWasAbove;
  std::map<Window, Pic> fPics;
  std::vector<GLuint> fDead;
  std::shared_ptr<int> fLive = std::make_shared<int>(0);
  PFNGLXBINDTEXIMAGEEXTPROC fBind = nullptr;
  PFNGLXRELEASETEXIMAGEEXTPROC fRelease = nullptr;
  bool fCan = false, fKids = false, fSliding = false;
};

}  // namespace

std::unique_ptr<DeskSystem> makeDesks(void* display, unsigned long window, std::function<void(std::function<void()>)> later) {
  Display* mine = display ? XOpenDisplay(nullptr) : nullptr;  // another connection has to be possible
  if (!mine) return nullptr;
  XCloseDisplay(mine);
  return std::make_unique<Desks>(static_cast<Display*>(display), window, std::move(later));
}

}  // namespace fn::platform::x11
