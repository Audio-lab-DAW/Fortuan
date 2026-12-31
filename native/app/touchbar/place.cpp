// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "touchbar/place.h"

#include "arrange/arrange.h"
#include "mixer/mixer.h"
#include "core/app_core.h"
#include "devices/dock.h"
#include "pianoroll/piano_roll.h"

namespace fn::tbar {

bool Place::open(Kind k) const {
  ui::ArrangeScreen* A = fApp.arrangement();
  dev::DevicesDock* D = fApp.devicesDock();
  switch (k) {
    case Kind::Volumes: return A->mixer() && !A->mixer()->hidden();
    case Kind::Presets: return D && D->browserShows();
    case Kind::Device: return D && !D->hidden();
    case Kind::Notes: return A->pianoRoll() && A->pianoRoll()->isOpen();
    default: return true;
  }
}

Kind Place::area() const {
  ui::ArrangeScreen* A = fApp.arrangement();
  const ui::View* a = fApp.ui().activeArea();
  Kind k = Kind::Song;
  if (a && a == A->mixer()) k = Kind::Volumes;
  else if (a && a == A->pianoRoll()) k = Kind::Notes;
  else if (a && a == fApp.devicesDock()) k = open(Kind::Presets) ? Kind::Presets : Kind::Device;
  return open(k) ? k : Kind::Song;
}

Kind Place::now() {
  Kind to = fAt;
  const void* a = fApp.ui().activeArea();
  if (a != fArea) { fArea = a; if (a != fApp.bottomBar()) to = area(); }  // Play and its neighbours are no other place
  if (const std::string& k = fApp.arrangement()->lastKnob(); k != fKnob) {  // a dial of a device, though the browser is open too
    fKnob = k;
    if (a && a == fApp.devicesDock()) to = Kind::Device;
  }
  for (Kind k : {Kind::Volumes, Kind::Presets, Kind::Notes}) {  // what was opened just now. The devices mostly stand open: they count when used
    bool& was = fWas[(int)k];
    const bool is = open(k);
    if (is && !was) to = k;
    was = is;
  }
  if (!open(to)) to = area();  // it was closed
  return fAt = to;
}

}  // namespace fn::tbar
