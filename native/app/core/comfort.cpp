// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/comfort.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

#include "arrange/arrange.h"
#include "arrange/settings_mark.h"
#include "core/app_core.h"
#include "core/ui/anim.h"
#include "core/ui/theme.h"
#include "devices/dock.h"
#include "frame/axolotl.h"
#include "files/files.h"
#include "mixer/mixer.h"
#include "pianoroll/piano_roll.h"
#include "frame/frame.h"
#include "yoga/Yoga.h"

namespace fn {
using frame::Json;

namespace {
constexpr double kIdleAfter = 600;   // ten minutes
constexpr float kIdleBright = 0.12f;
constexpr const char* kLevel = "comfort.nightLevel";  // the one slider: 0 = off, 100 = as dark and warm as Darkest and Warmest say
constexpr const char* kLast = "comfort.nightLast";    // where it stood before it was switched off
constexpr const char* kHad = "comfort.focusHad";  // what Focus closed: "devices,mixer"
}  // namespace

// a view without a size: it ticks while the picture gets darker or brighter, and only then
class Comfort::Fade : public ui::View {
 public:
  explicit Fade(Comfort& c) : fC(c) {
    YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
    width(0).height(0);
  }
  bool hitSelf(SkPoint) const override { return false; }
  void start(float bright, float warm, double seconds) {
    if (bright == fB1 && warm == fW1) return;  // there already, or on its way
    fB0 = fC.fBright, fW0 = fC.fWarm, fB1 = bright, fW1 = warm;
    fDur = ui::Tween::instant ? 0 : seconds;
    fT0 = -1;  // counted from the next frame: after a rest now() is old
    if (fDur <= 0) { fC.show(fB1, fW1); return; }
    animate();
  }
  bool tick(double now) override {
    if (fDur <= 0) return false;
    if (fT0 < 0) fT0 = now;
    const float u = (float)std::clamp((now - fT0) / fDur, 0.0, 1.0);
    fC.show(fB0 + (fB1 - fB0) * u, fW0 + (fW1 - fW0) * u);
    return u < 1;
  }

 private:
  Comfort& fC;
  float fB0 = 1, fW0 = 0, fB1 = 1, fW1 = 0;
  double fT0 = -1, fDur = 0;
};

Comfort::Comfort(AppCore& app) : fA(app) {
  clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  minuteOfDay = [] {
    const std::time_t t = std::time(nullptr);
    std::tm m{};
#if defined(_WIN32)
    localtime_s(&m, &t);
#else
    localtime_r(&t, &m);
#endif
    return m.tm_hour * 60 + m.tm_min;
  };
  auto& p = app.frame().prefs;
  p.define(kHad, Json(std::string()));
  p.define(kLast, Json(50.0));
  if (p.flag("comfort.night")) {  // up to 1.870 Night was a switch with Brightness 80 and Warmth 40: the same picture on the slider
    const bool own = !p.isDefault("comfort.brightness") || !p.isDefault("comfort.warmth");
    if (own && p.isDefault("comfort.brightness")) p.set("comfort.brightness", Json(80.0));
    if (own && p.isDefault("comfort.warmth")) p.set("comfort.warmth", Json(40.0));
    p.set(kLevel, Json(own ? 100.0 : 50.0));
    p.reset("comfort.night");
  }
  fFade = app.ui().root()->add<Fade>(*this);
  fLast = clock();
}

sk_sp<SkColorFilter> Comfort::filter(float bright, float warm) {
  if (bright > 0.999f && warm < 0.001f) return nullptr;
  const float r = bright, g = bright * (1 - 0.28f * warm), b = bright * (1 - 0.65f * warm);
  const float m[20] = {r, 0, 0, 0, 0, 0, g, 0, 0, 0, 0, 0, b, 0, 0, 0, 0, 0, 1, 0};
  return SkColorFilters::Matrix(m);
}

static int minuteOf(const std::string& hour) { return std::clamp(std::atoi(hour.c_str()), 0, 23) * 60; }

bool Comfort::night() const {
  auto& p = fA.frame().prefs;
  if (p.number(kLevel) <= 0) return false;
  if (p.text("comfort.nightWhen") != "clock") return true;
  const int from = minuteOf(p.text("comfort.nightFrom")), to = minuteOf(p.text("comfort.nightTo")), t = minuteOfDay();
  return from <= to ? t >= from && t < to : t >= from || t < to;
}

bool Comfort::busy() const {
  const ui::ArrangeScreen* A = fA.arrangement();
  return A && (A->playing() || fA.fileServices().recording());
}

float Comfort::level() const { return (float)std::clamp(fA.frame().prefs.number(kLevel), 0.0, 100.0); }

void Comfort::setLevel(float v) {
  auto& p = fA.frame().prefs;
  v = std::round(std::clamp(v, 0.f, 100.f));
  if (v != level()) p.set(kLevel, Json((double)v));
}

void Comfort::flipNight() {
  auto& p = fA.frame().prefs;
  setLevel(level() > 0 ? 0 : std::max(5.f, (float)p.number(kLast)));
}

void Comfort::show(float bright, float warm) {
  fBright = bright;
  fWarm = warm;
  fA.ui().setVeil(filter(bright, warm));
}

void Comfort::aim(double seconds) {
  auto& p = fA.frame().prefs;
  const bool n = night();
  const float u = n ? level() / 100 : 0;
  const float bright = (1 - u * (1 - std::clamp((float)p.number("comfort.brightness") / 100, 0.5f, 1.f))) * (fIdle ? kIdleBright : 1.f);
  const float warm = u * std::clamp((float)p.number("comfort.warmth") / 100, 0.f, 1.f);
  fFade->start(bright, warm, seconds);
}

// one call back at the next moment something can change: the end of the ten minutes, or an end of the night
void Comfort::arm() {
  auto& p = fA.frame().prefs;
  const double now = clock();
  double in = -1;
  if (p.flag("comfort.idleDim") && !fIdle) in = std::max(1.0, fLast + kIdleAfter - now);
  if (level() > 0 && p.text("comfort.nightWhen") == "clock") {
    const int t = minuteOfDay();
    for (const char* k : {"comfort.nightFrom", "comfort.nightTo"}) {
      const int d = (minuteOf(p.text(k)) - t + 1440) % 1440;
      const double s = (d ? d : 1440) * 60.0;
      in = in < 0 ? s : std::min(in, s);
    }
  }
  if (in < 0) { fArmed = -1; return; }
  if (fArmed > now && fArmed <= now + in + 0.5) return;  // an earlier call comes anyway and looks again
  fArmed = now + in;
  fA.host().callLater(in);
}

void Comfort::later() {
  const double now = clock();
  if (fArmed < 0 || now < fArmed - 0.5) return;  // an older call
  fArmed = -1;
  if (busy()) fLast = now;
  const bool idle = fA.frame().prefs.flag("comfort.idleDim") && now - fLast >= kIdleAfter - 1;
  const bool began = idle && !fIdle;
  fIdle = idle;
  aim(began ? 2 : 1);
  arm();
}

void Comfort::input() {
  if (!fA.frame().prefs.flag("comfort.idleDim")) return;
  fLast = clock();
  if (!fIdle) return;
  fIdle = false;
  fA.arrangement()->settingsMark()->turn();
  frame::axolotlTurn();
  aim(0.2);
  arm();
}

void Comfort::frame() {
  if (fIdle && busy()) input();
}

void Comfort::apply(const std::string& id) {
  auto& p = fA.frame().prefs;
  if (id.empty() || id == "comfort.staticDim") {
    ui::staticBright = p.flag("comfort.staticDim") ? 0.7f : 1.f;
    if (!id.empty()) fA.ui().invalidateAll();
  }
  if (id.empty() || id == "comfort.focus") setFocus(p.flag("comfort.focus"));
  if (id == "comfort.focus" || id == "comfort.staticDim") return;
  if (id == kLevel && level() > 0) p.set(kLast, Json((double)level()));
  if (id == kLast) return;
  if (id == "comfort.idleDim") { fIdle = false; fLast = clock(); }
  aim(id.empty() ? 0 : 0.2);
  arm();
}

// Focus closes the devices, the Mixer and the note editor and hides the top bar. Each can be opened again while it is on;
// at its end what it closed comes back.
void Comfort::setFocus(bool on) {
  if (on == fFocus) return;
  fFocus = on;
  auto& p = fA.frame().prefs;
  ui::ArrangeScreen* A = fA.arrangement();
  A->showTopBar(!on);
  if (on) {
    std::string had;
    if (fA.devicesOn()) { had += fA.devicesDock()->folded() ? "devices,folded," : "devices,"; fA.showDevices(false); }
    if (A->mixer() && !A->mixer()->hidden()) { had += "mixer,"; A->toggleMixer(); }
    if (A->pianoRoll()->isOpen()) A->pianoRoll()->close();
    if (!had.empty()) p.set(kHad, Json(had));  // at a start with Focus on nothing is open yet: the older answer stays
  } else {
    const std::string had = p.text(kHad);
    p.set(kHad, Json(std::string()));
    if (had.find("devices") != std::string::npos) fA.showDevices(true);
    if (had.find("folded") != std::string::npos) fA.devicesDock()->setFolded(true);
    if (had.find("mixer") != std::string::npos && A->song() && A->mixer() && A->mixer()->hidden()) A->toggleMixer();
  }
}

}  // namespace fn
