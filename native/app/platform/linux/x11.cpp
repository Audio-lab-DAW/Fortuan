// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "platform/linux/x11.h"

#include <dlfcn.h>
#include <GL/glx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/dpms.h>

namespace fn::platform::x11 {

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
  static bool typing = false;  // the keyboard is inside a plug-in
  auto* e = static_cast<XEvent*>(event);
  Display* d = e->xany.display;
  if (e->type == GenericEvent) {  // the mouse comes this way; its data is there already
    if (typing && e->xcookie.evtype == XI_ButtonPress && e->xcookie.data && static_cast<const XIDeviceEvent*>(e->xcookie.data)->event == window)
      XSetInputFocus(d, window, RevertToParent, CurrentTime);  // a click in the app ends the typing in the plug-in
    return;
  }
  if ((e->type != FocusIn && e->type != FocusOut) || e->xany.window != window || e->xfocus.mode == NotifyGrab || e->xfocus.mode == NotifyUngrab) return;
  const bool now = e->type == FocusOut && e->xfocus.detail == NotifyInferior;
  if (now == typing) return;
  typing = now;
  if (typing) XUngrabKey(d, AnyKey, AnyModifier, window);
  else ownKeys(d, window);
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
