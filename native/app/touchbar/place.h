// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: which page of the touch strip belongs to what the person works at (Ilja, 26 Dec 2026: "it will generally just
// follow what's open"). Mixer: Volumes. Browser: Presets. Devices: Device. Note editor: Notes. Tracks: Song.
#pragma once
#include "touchbar/page.h"

namespace fn { class AppCore; }

namespace fn::tbar {

class Place {
 public:
  explicit Place(AppCore& a) : fApp(a) {}
  Kind now();

 private:
  bool open(Kind k) const;
  Kind area() const;
  AppCore& fApp;
  Kind fAt = Kind::Song;
  bool fWas[kKinds] = {};       // what stood open
  const void* fArea = nullptr;  // the part of the window clicked last
  std::string fKnob;
};

}  // namespace fn::tbar
