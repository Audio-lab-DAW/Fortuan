// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Windows: the keyboard for the keyboard piano, by raw input on a thread of its own (keyboard/quick_keys.h). The
// window goes on getting its keys as ever. Only while one of this program's windows is in front.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <thread>

#include "keyboard/quick_keys.h"
#include "platform/quick_keys.h"

namespace {

bool inFront() {
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  return pid == GetCurrentProcessId();
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
  if (m != WM_INPUT) return DefWindowProcW(w, m, wp, lp);
  RAWINPUT r;
  UINT n = sizeof r;
  if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && r.header.dwType == RIM_TYPEKEYBOARD) {
    const RAWKEYBOARD& k = r.data.keyboard;
    const bool down = !(k.Flags & RI_KEY_BREAK), ext = k.Flags & (RI_KEY_E0 | RI_KEY_E1);
    fn::ui::QuickKeys& q = fn::ui::quickKeys();
    if (k.VKey == VK_SHIFT) q.mod(k.MakeCode == 0x36 ? 1 : 0, down);
    else if (k.VKey == VK_CONTROL) q.mod(ext ? 3 : 2, down);
    else if (k.VKey == VK_MENU) q.mod(ext ? 5 : 4, down);
    else if (k.VKey == VK_LWIN || k.VKey == VK_RWIN) q.mod(k.VKey == VK_LWIN ? 6 : 7, down);
    else if (!ext && (!down || inFront())) q.key(fn::ui::QuickKeys::placeOfScan(k.MakeCode), down);
  }
  return DefWindowProcW(w, m, wp, lp);  // it frees the message
}

void run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  WNDCLASSW c{};
  c.lpfnWndProc = proc;
  c.hInstance = GetModuleHandleW(nullptr);
  c.lpszClassName = L"FortuanQuickKeys";
  RegisterClassW(&c);
  const HWND w = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
  // INPUTSINK: the window in front is another one, the app's own
  const RAWINPUTDEVICE d{1, 6, RIDEV_INPUTSINK, w};
  if (!w || !RegisterRawInputDevices(&d, 1, sizeof d)) return;
  for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) DispatchMessageW(&m);
}

}  // namespace

void fn::platform::readQuickKeys() { std::thread(run).detach(); }
