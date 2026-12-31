// Fortuan Native on Linux: the few questions to X11 that SDL has no answer for. Xlib's header gives plain words (None, Bool,
// Always) a meaning of their own, so only x11.cpp includes it.
#pragma once
#include <functional>

namespace fn::platform::x11 {
void initThreads();  // first of all: plug-ins use X11 on threads of their own
// the keyboard is with this window, or with a window that belongs to it (a plug-in's own); display = SDL's Display*
bool hasKeys(void* display, unsigned long window);
// the OpenGL context in use on this thread, whoever made it: SDL only knows its own, and plug-ins draw with theirs here too
void* glContext();
// X11 gives every key to the window under the pointer, so Space or the keyboard piano would go to a plug-in's panel that the
// pointer only rests on. ownKeys: they go to the app's window. plugTyping, called with each of SDL's events (XEvent*) before
// SDL reads it, leaves them to a plug-in while its text field has the keyboard.
void ownKeys(void* display, unsigned long window);
void plugTyping(void* event, unsigned long window);
// a dark screen comes back, and the time until it goes dark starts again
void used(void* display);
// Every key of every keyboard as it moves, on a thread and a connection of its own: it waits for keys and nothing else, never
// for the display. key = the kernel's number (KEY_A = 30), modified = Shift, Ctrl, Alt or Cmd counts now. false = X cannot
bool plugTyping();  // a plug-in's text field has the keyboard
bool rawKeys(std::function<void(int key, bool down, bool modified)> got);
// how big the system's own pointer shapes are from now on, in pixels (made new after it)
void cursorSize(void* display, int px);
}  // namespace fn::platform::x11
