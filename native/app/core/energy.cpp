// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/energy.h"

#include <algorithm>
#include <chrono>

namespace fn {

Energy::Energy() {
  clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
}

void Energy::set(Mode m, const Parts& p) {
  if (m != fMode) fPaused = false;
  fMode = m;
  fParts = p;
  byHand();
}

void Energy::power(const Power& p) {
  const bool plugged = fPower.battery == 1 && p.battery == 0;
  fPower = p;
  if (p.battery == 0 || p.percent > kWarnAgain) fWarned = false;  // charged: the next discharge warns anew
  if (plugged || !wanted()) fPaused = false;  // the pause ends with the plug, or with what it was for
  if (!fHeard) { fHeard = p != Power{}; byHand(); return; }  // the first answer is how the app starts, not a change
  byItself();
}

void Energy::pause(bool on) {
  if (on && !wanted()) return;
  fPaused = on;
  byHand();
}

bool Energy::wanted() const {
  if (fMode == Mode::Auto) return fPower.battery == 1 || fPower.low == 1;
  return fMode == Mode::On;
}

bool Energy::strong() const {
  return active() && fParts.lowBattery && fPower.battery == 1 && fPower.percent >= 0 && fPower.percent < kLow;
}

std::string Energy::reason() const {
  if (wanted()) return fMode == Mode::On ? "always" : fPower.battery == 1 ? "on battery" : "low power mode";
  if (fMode == Mode::Off) return "";
  if (fPower.battery != 0) return "power source not known";
  return fPower.percent < 0 ? "no battery" : "plugged in";
}

std::string Energy::detail() const {
  std::string s = reason();
  if (wanted() && fPower.battery == 1 && fPower.percent >= 0) s += (fMode == Mode::On ? ", battery " : ", ") + std::to_string(fPower.percent) + " %";
  if (strong()) s += ", saves more";
  return s;
}

std::string Energy::state() const {
  if (fMode == Mode::Off) return "Off";
  if (fPaused) return fPower.battery == 1 ? "Paused until plugged in" : "Paused";
  return (wanted() ? "On: " : "Off: ") + detail();
}

std::string Energy::tip() const {
  const bool plug = fPower.battery == 1;
  if (fPaused) return std::string("Energy saver paused") + (plug ? " until plugged in" : "") + ". Click to save energy again";
  return "Energy saver: " + detail() + ". Click for full speed" + (plug ? " until plugged in" : "");
}

double Energy::frames() const {
  if (!active() || !fParts.frames) return 0;
  if (strong()) return kFrames;
  const double t = clock() - fTouched;
  return t >= 0 && t < kTouchFor ? kTouched : kFrames;
}

double Energy::meters() const { return !active() || !fParts.meters ? 0 : strong() ? kMetersLow : kMeters; }

void Energy::byHand() {
  fTold = active();
  fDue = -1;
}

void Energy::byItself() {
  if (active() == fTold) fDue = -1;  // back as it was: nothing to tell
  else if (fDue < 0) fDue = clock() + kSettle;
}

double Energy::noticeIn() const { return fDue < 0 ? -1 : std::max(0.0, fDue - clock()); }

std::string Energy::notice() {
  if (fDue < 0 || clock() < fDue - 0.02) return "";
  fDue = -1;
  if (active() == fTold) return "";
  fTold = active();
  if (fTold) return "Energy saver on: " + (fMode == Mode::On ? std::string("plugged in again") : reason());
  return "Energy saver off: " + reason();
}

}  // namespace fn
