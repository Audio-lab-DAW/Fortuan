// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: battery, clock and the set's time in the top bar (os/status.h).
#include "os/status.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "os/screens.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"

namespace fn::os {
using namespace ui;
using frame::Json;
namespace fs = std::filesystem;

namespace {
std::string line(const fs::path& p) { std::ifstream f(p); std::string s; std::getline(f, s); return s; }
double number(const fs::path& p) { const std::string s = line(p); return s.empty() ? -1 : std::atof(s.c_str()); }
}  // namespace

Battery readBattery(const std::string& given) {
  const char* t = std::getenv("FORTUAN_OS_POWER");
  const fs::path dir = !given.empty() ? given : t && *t ? t : "/sys/class/power_supply";
  Battery b;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    const fs::path p = e.path();
    if (line(p / "type") == "Mains" && number(p / "online") > 0) b.plugged = true;
    if (line(p / "type") != "Battery" || line(p / "scope") == "Device" || b.there) continue;  // Device: a mouse's own
    b.percent = (int)std::lround(number(p / "capacity"));
    if (b.percent < 0) continue;
    b.there = true;
    const std::string s = line(p / "status");
    if (s == "Full") b.percent = 100;  // a worn battery that is full can be a little over half of what it was when new
    b.charging = s == "Charging";
    b.plugged |= b.charging || s == "Full" || s == "Not charging";
    double now = number(p / "charge_now"), full = number(p / "charge_full"), flow = std::fabs(number(p / "current_now"));
    if (now < 0) { now = number(p / "energy_now"); full = number(p / "energy_full"); flow = std::fabs(number(p / "power_now")); }
    if (now < 0 || full <= 0 || flow < 1000 || (!b.charging && s != "Discharging")) continue;
    const double m = (b.charging ? full - now : now) / flow * 60;
    if (m >= 0 && m < 60 * 48) b.minutes = (int)std::lround(m);
  }
  return b;
}
std::string inHours(int m) { return m < 60 ? std::to_string(m) + " min" : std::to_string(m / 60) + " h" + (m % 60 ? " " + std::to_string(m % 60) + " min" : ""); }
std::string setText(int m, int length) {
  if (length <= 0) return std::to_string(m) + " min";
  return m > length ? std::to_string(length) + " min, " + std::to_string(m - length) + " over" : std::to_string(m) + " / " + std::to_string(length) + " min";
}

namespace {
class Cell : public View {  // the battery's picture
 public:
  Cell() { width(24); height(16); shrink(0); }
  Battery b;
  bool hitSelf(SkPoint) const override { return false; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect r = SkRect::MakeXYWH(bounds().left() + 0.75f, bounds().centerY() - 5, 20, 10);
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.lab);
    c->drawRoundRect(SkRect::MakeXYWH(r.right() + 1, r.centerY() - 2, 1.75f, 4), .8f, .8f, p);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.2f);
    c->drawRoundRect(r, 2.5f, 2.5f, p);
    p.setStyle(SkPaint::kFill_Style);
    p.setColor(b.plugged ? x.th.ok : b.percent <= 10 ? x.th.over : b.percent <= 20 ? x.th.warn : x.th.lab);
    c->drawRoundRect(SkRect::MakeXYWH(r.left() + 2, r.top() + 2, std::max(1.f, (r.width() - 4) * std::min(b.percent, 100) / 100.f), r.height() - 4), 1.2f, 1.2f, p);
  }
};
// takes the click for what stands in it
class Strip : public View {
 public:
  explicit Strip(std::function<void(SkPoint)> menu) : fMenu(std::move(menu)) { row().alignItems(1).gap(6).shrink(0).alignSelf(1); }
  bool pointer(const PointerEvent& e, SkPoint) override {
    if (e.kind != PointerEvent::Down) return e.kind == PointerEvent::Up;
    const SkRect r = winRect();
    fMenu({r.left(), r.bottom() + 2});
    return true;
  }
  std::string describe() const override { return "Battery and clock"; }

 private:
  std::function<void(SkPoint)> fMenu;
};
}  // namespace

struct Status::Parts {
  Strip* strip = nullptr;
  Cell* cell = nullptr;
  Label *power = nullptr, *set = nullptr, *clock = nullptr;
  std::time_t began = 0;   // Live, 0 = off
  int observer = 0;
  std::mutex m;
  std::condition_variable c;
  bool end = false;
  std::thread thread;
  std::shared_ptr<int> here = std::make_shared<int>(0);
};

Status::Status(System& s) : fSys(s), fP(std::make_unique<Parts>()) {
  Parts& P = *fP;
  AppCore& A = s.app;
  View* bar = A.arrangement() ? A.arrangement()->topBar() : nullptr;
  if (!bar) return;
  frame::Prefs& prefs = A.frame().prefs;
  P.strip = bar->add<Strip>([this, &A, &prefs](SkPoint at) {
    std::vector<ui::MenuItem> m;
    const int now = (int)prefs.number("sys.setMinutes");
    ui::MenuItem set{"Set length"};
    for (int n : {0, 20, 30, 45, 60, 75, 90, 120}) {
      ui::MenuItem i{n ? std::to_string(n) + " min" : "None", [&prefs, n] { prefs.set("sys.setMinutes", Json(n)); }};
      i.checked = i.check = n == now;
      set.kids.push_back(std::move(i));
    }
    m.push_back(std::move(set));
    m.push_back({"Count again from zero", [this] { fP->began = std::time(nullptr); minute(fP->began); }});
    m.back().disabled = !fP->began;
    m.push_back({"System settings…", [&A, &prefs] { frame::openSettings(A.ui(), prefs, {}, "system"); }});
    openMenu(A.ui(), std::move(m), at);
  });
  P.set = P.strip->add<Label>("", 2, Label::Ink, 600);
  P.set->mono().oneLine();
  P.cell = P.strip->add<Cell>();
  P.power = P.strip->add<Label>("", 2, Label::Lab);
  P.power->mono().oneLine();
  P.clock = P.strip->add<Label>("", 2, Label::Ink);
  P.clock->mono().oneLine();
  P.observer = prefs.observe([this](const std::string& id) { if (id == "sys.setMinutes" || id == "sys.topBattery" || id == "sys.topClock" || id == "sys.zone") minute(std::time(nullptr)); });
  minute(std::time(nullptr));
  P.thread = std::thread([this, &P] {
    std::unique_lock<std::mutex> l(P.m);
    while (!P.end) {
      P.c.wait_for(l, std::chrono::seconds(60 - std::time(nullptr) % 60), [&P] { return P.end; });
      if (!P.end) platform::onMain([this, alive = std::weak_ptr<int>(P.here)] { if (!alive.expired()) minute(std::time(nullptr)); });
    }
  });
}
Status::~Status() {
  { std::lock_guard<std::mutex> l(fP->m); fP->end = true; }
  fP->c.notify_all();
  if (fP->thread.joinable()) fP->thread.join();
  if (fP->observer) fSys.app.frame().prefs.unobserve(fP->observer);
  if (fP->strip && fP->strip->parent()) fP->strip->parent()->removeChild(fP->strip);
}

void Status::look() {
  ArrangeScreen* A = fSys.app.arrangement();
  const bool live = A && A->livePlay().on();
  if (!fP->strip || live == (fP->began != 0)) return;
  fP->began = live ? std::time(nullptr) : 0;
  minute(std::time(nullptr));
}

void Status::minute(std::time_t now) {
  Parts& P = *fP;
  if (!P.strip) return;
  const frame::Prefs& prefs = fSys.app.frame().prefs;
  const Battery b = readBattery();
  const bool shows = b.there && prefs.flag("sys.topBattery"), clock = prefs.flag("sys.topClock");
  P.cell->setHidden(!shows);
  P.power->setHidden(!shows);
  if (shows) {
    if (b.percent != P.cell->b.percent || b.plugged != P.cell->b.plugged) P.cell->invalidate();
    P.cell->b = b;
    P.power->setText(std::to_string(b.percent) + " %");
  }
  std::tm t{};
  tzset();  // Settings > System may have moved us
  localtime_r(&now, &t);
  char s[8];
  std::strftime(s, sizeof s, "%H:%M", &t);
  P.clock->setHidden(!clock);
  P.clock->setText(s);
  P.set->setHidden(!P.began);
  if (P.began) {
    const int m = (int)((now - P.began) / 60), length = (int)prefs.number("sys.setMinutes");
    P.set->setText(setText(m, length));
    P.set->setRole(length > 0 && m >= length - 5 ? Label::Accent : Label::Ink);
  }
  fSys.screens().tell(P.began, (int)prefs.number("sys.setMinutes"));
  P.strip->setHidden(!shows && !clock && !P.began);
  std::string tip;
  if (shows) tip = b.minutes < 0 ? (b.plugged ? "Plugged in" : "") : b.charging ? "Full in " + inHours(b.minutes) : inHours(b.minutes) + " left";
  P.strip->tip = tip.empty() ? "Click: set length" : tip + ". Click: set length";
}

}  // namespace fn::os
