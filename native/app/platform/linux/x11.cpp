#include "platform/linux/x11.h"

#include <dlfcn.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>

#include <GL/glx.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/dpms.h>

namespace fn::platform::x11 {

static bool gPlugTyping = false;  // the keyboard is inside a plug-in

void initThreads() { XInitThreads(); }

bool hasKeys(void* display, unsigned long window) {
  auto* d = static_cast<Display*>(display);
  if (!d || !window) return false;
  Window at = 0, root = 0;
  int revert = 0;
  XGetInputFocus(d, &at, &revert);
  for (int i = 0; i < 16 && at > PointerRoot && at != root; ++i) {
    Window of = 0, up = 0, *kids = nullptr;
    unsigned n = 0;
    if (at == window || (XGetTransientForHint(d, at, &of) && of == window)) return true;
    if (!XQueryTree(d, at, &root, &up, &kids, &n)) return false;
    if (kids) XFree(kids);
    at = up;
  }
  return false;
}

void* glContext() { return glXGetCurrentContext(); }

void ownKeys(void* display, unsigned long window) {
  XGrabKey(static_cast<Display*>(display), AnyKey, AnyModifier, window, False, GrabModeAsync, GrabModeAsync);
}

void plugTyping(void* event, unsigned long window) {
  auto* e = static_cast<XEvent*>(event);
  Display* d = e->xany.display;
  if (e->type == GenericEvent) {  // the mouse comes this way; its data is there already
    if (gPlugTyping && e->xcookie.evtype == XI_ButtonPress && e->xcookie.data && static_cast<const XIDeviceEvent*>(e->xcookie.data)->event == window)
      XSetInputFocus(d, window, RevertToParent, CurrentTime);  // a click in the app ends the typing in the plug-in
    return;
  }
  if ((e->type != FocusIn && e->type != FocusOut) || e->xany.window != window || e->xfocus.mode == NotifyGrab || e->xfocus.mode == NotifyUngrab) return;
  const bool now = e->type == FocusOut && e->xfocus.detail == NotifyInferior;
  if (now == gPlugTyping) return;
  gPlugTyping = now;
  if (gPlugTyping) XUngrabKey(d, AnyKey, AnyModifier, window);
  else ownKeys(d, window);
}

bool plugTyping() { return gPlugTyping; }

namespace {
struct RawKeys {
  Display* d = nullptr;
  int stop = -1;
  std::thread thread;
  ~RawKeys() {
    if (thread.joinable()) {
      const uint64_t one = 1;
      (void)!::write(stop, &one, sizeof one);
      thread.join();
    }
    if (stop >= 0) ::close(stop);
    if (d) XCloseDisplay(d);
  }
};
}  // namespace

bool rawKeys(std::function<void(int key, bool down, bool modified)> got) {
  static RawKeys k;
  if (k.d) return false;
  // looked up while it runs, as SDL does: the app links no libXi
  void* lib = dlopen("libXi.so.6", RTLD_LAZY);
  const auto version = lib ? reinterpret_cast<int (*)(Display*, int*, int*)>(dlsym(lib, "XIQueryVersion")) : nullptr;
  const auto select = lib ? reinterpret_cast<int (*)(Display*, Window, XIEventMask*, int)>(dlsym(lib, "XISelectEvents")) : nullptr;
  if (!version || !select || !(k.d = XOpenDisplay(nullptr))) return false;
  int op = 0, ev = 0, err = 0, major = 2, minor = 1;  // 2.1: raw keys also while somebody has the keyboard grabbed
  if (!XQueryExtension(k.d, "XInputExtension", &op, &ev, &err) || version(k.d, &major, &minor) != Success || major * 10 + minor < 21) return false;
  unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {0};
  XISetMask(bits, XI_RawKeyPress);
  XISetMask(bits, XI_RawKeyRelease);
  XIEventMask m{XIAllMasterDevices, sizeof bits, bits};
  select(k.d, DefaultRootWindow(k.d), &m, 1);
  XFlush(k.d);
  if ((k.stop = eventfd(0, EFD_CLOEXEC)) < 0) return false;
  k.thread = std::thread([op, got = std::move(got)] {
    pollfd fds[2] = {{ConnectionNumber(k.d), POLLIN, 0}, {k.stop, POLLIN, 0}};
    for (;;) {
      while (XPending(k.d)) {
        XEvent e;
        XNextEvent(k.d, &e);
        if (e.type != GenericEvent || e.xcookie.extension != op || !XGetEventData(k.d, &e.xcookie)) continue;
        const int kind = e.xcookie.evtype;
        if (kind == XI_RawKeyPress || kind == XI_RawKeyRelease) {
          const int code = static_cast<const XIRawEvent*>(e.xcookie.data)->detail - 8;  // X counts from 8 up
          XkbStateRec st{};
          if (kind == XI_RawKeyPress) XkbGetState(k.d, XkbUseCoreKbd, &st);  // as the layout has it, a moved Ctrl too
          got(code, kind == XI_RawKeyPress, st.mods & (ShiftMask | ControlMask | Mod1Mask | Mod4Mask));
        }
        XFreeEventData(k.d, &e.xcookie);
      }
      if (poll(fds, 2, -1) < 0 && errno != EINTR) return;
      if (fds[1].revents || (fds[0].revents & (POLLERR | POLLHUP))) return;
    }
  });
  return true;
}

void cursorSize(void* display, int px) {
  // libXcursor is what Xlib and SDL draw their shapes with; without it they are X's old small ones
  static void* lib = dlopen("libXcursor.so.1", RTLD_LAZY);
  static auto* f = lib ? reinterpret_cast<int (*)(Display*, int)>(dlsym(lib, "XcursorSetDefaultSize")) : nullptr;
  if (f && display) f(static_cast<Display*>(display), px);
}

void used(void* display) {
  auto* d = static_cast<Display*>(display);
  if (!d) return;
  XResetScreenSaver(d);
  CARD16 level = DPMSModeOn;
  BOOL on = False;
  if (DPMSInfo(d, &level, &on) && on && level != DPMSModeOn) DPMSForceLevel(d, DPMSModeOn);
  XFlush(d);
}

}  // namespace fn::platform::x11
