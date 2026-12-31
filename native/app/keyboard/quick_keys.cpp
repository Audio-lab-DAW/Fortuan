// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the computer's keys straight to the engine (see quick_keys.h).
#include "keyboard/quick_keys.h"

#include <utility>

namespace fn::ui {

QuickKeys& quickKeys() { static QuickKeys* k = new QuickKeys; return *k; }  // a reader's thread may outlive main()

void QuickKeys::plays(ctl::DirectRoute r, song::LiveSink sink) {
  std::lock_guard<std::mutex> g(fM);
  ctl::DirectNotes::Routes to;
  fPlays = !r.tracks.empty() && sink;
  if (fPlays) to["keys"] = std::move(r);
  else { fMods = 0; for (int i = 0; i < kPlaces; ++i) { fDown[i] = false; fOn[i] = nullptr; fOff[i] = nullptr; } }  // a key-up may never come now
  fNotes.route(std::move(to), std::move(sink));
}

void QuickKeys::mod(int bit, bool down) {
  std::lock_guard<std::mutex> g(fM);
  fMods = down ? fMods | 1 << bit : fMods & ~(1 << bit);
}

void QuickKeys::key(int place, bool down) {
  if (place <= 0 || place >= kPlaces) return;
  std::lock_guard<std::mutex> g(fM);
  if (!fPlays || fDown[place] == down) return;  // held: the keyboard repeats it
  fDown[place] = down;
  const uint8_t b[3] = {(uint8_t)(down ? 0x90 : 0x80), (uint8_t)place, 100};
  if (!down) { fOff[place] = fNotes.play("keys", b, 3); return; }
  if (fMods) return;
  if (const int64_t at = std::exchange(fApp[place], 0); at && ctl::midiNowNs() - at < 300'000'000) { ++late; return; }
  if ((fOn[place] = fNotes.play("keys", b, 3))) ++first;
}

QuickKeys::Said QuickKeys::took(int place, bool down) {
  if (place <= 0 || place >= kPlaces) return nullptr;
  std::lock_guard<std::mutex> g(fM);
  Said s = std::exchange((down ? fOn : fOff)[place], nullptr);
  if (down) fApp[place] = s || !fPlays ? 0 : ctl::midiNowNs();
  return s;
}

int QuickKeys::placeOfScan(int c) {
  return c == 0x29 ? 1 : c >= 0x02 && c <= 0x0D ? c : c >= 0x10 && c <= 0x1B ? c - 2 : c >= 0x1E && c <= 0x28 ? c - 4 : c >= 0x2C && c <= 0x35 ? c - 7
         : c == 0x2B ? 47 : c == 0x56 ? 48 : 0;
}
int QuickKeys::placeOfHid(int u) {
  static constexpr uint8_t k[] = {0x35, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2D, 0x2E, 0x14, 0x1A, 0x08, 0x15, 0x17, 0x1C, 0x18, 0x0C, 0x12, 0x13, 0x2F,
                                  0x30, 0x04, 0x16, 0x07, 0x09, 0x0A, 0x0B, 0x0D, 0x0E, 0x0F, 0x33, 0x34, 0x1D, 0x1B, 0x06, 0x19, 0x05, 0x11, 0x10, 0x36, 0x37, 0x38, 0x31, 0x64};
  if (u == 0x32) return 47;
  for (int i = 0; i < (int)sizeof k; ++i) if (k[i] == u) return i + 1;
  return 0;
}

}  // namespace fn::ui
