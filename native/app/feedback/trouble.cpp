// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: when the sound had gaps or the pictures came too late, Fortuan offers to report it (Ilja, 29 Dec 2026: "ask
// people to send reports so it's not forced or anything, and they know what's going on"). It asks at most once a day, only
// while nothing plays, in one small line that goes by itself. And it says when a crash this computer reported is fixed.
// No timer: it counts after each drawn picture.
#include <algorithm>
#include <cmath>
#include <ctime>
#include <memory>
#include <sstream>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/resources.h"
#include "core/ui/theme.h"
#include "crash/crash.h"
#include "feedback/feedback.h"
#include "fn_version.h"
#include "frame/frame.h"

namespace fn::feedback {
namespace {
using namespace fn::ui;

constexpr double kSpan = 300;     // seconds looked at together
constexpr int kGaps = 8;          // sound gaps in that time
constexpr int kSlow = 60;         // pictures that took more than kLate ms: opening a song costs a few, that is no trouble
constexpr double kLate = 50;

struct Watch {
  double from = -1, look = 0;
  long long gaps0 = -1;
  int slow = 0;
  std::string kind, what;  // what is to be asked once nothing plays
};
Watch gW;

double today() { return (double)(std::time(nullptr) / 86400); }

void report(AppCore& app, const crash::Report& r) { send(app, crash::bodyOf(r, ""), "Report sent: " + r.what + ". Thank you"); }

class TroubleWindow : public Box {
 public:
  TroubleWindow(AppCore& app, crash::Report r) : Box(Box::Panel2, kWindowCorner, true), fApp(app), fR(std::move(r)) {
    question = true;
    outset = 12;
    width(440).padding(18).gap(12);
    add<Label>("Performance report", 4, Label::Ink, 600);
    add<Label>("This is all that is sent. It helps to find what is slow.", 2, Label::Lab);
    auto* s = add<ScrollView>();
    s->height(170);
    s->content()->padding(8);
    s->content()->add<Label>(crash::asText(fR), 1, Label::Lab)->table();
    View* line = add<View>();
    line->row().alignItems(1).gap(7);
    line->add<Toggle>(app.frame().prefs.text("trouble.reports") == "always", [this](bool on) { fApp.frame().prefs.set("trouble.reports", frame::Json(std::string(on ? "always" : "ask"))); });
    line->add<Label>("Always send these", 1, Label::Lab)->oneLine();
    View* foot = add<View>();
    foot->row().justify(2).gap(8);
    foot->add<Button>("Don't send", [this] { window()->closeLayer(this); });
    foot->add<Button>("Send", [this] { AppCore& a = fApp; const crash::Report r = fR; window()->closeLayer(this); report(a, r); })->setOn(true);
  }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.key == Key::Escape) { window()->closeLayer(this); return true; }
    return e.key != Key::Tab;
  }
  std::string describe() const override { return "Performance report"; }

 private:
  AppCore& fApp;
  crash::Report fR;
};

void ask(AppCore& app) {
  const std::string how = app.frame().prefs.text("trouble.reports");
  if (how == "never") return;
  const crash::Report r = crash::soFar(gW.kind, gW.what);
  if (how == "always") return report(app, r);
  if (app.frame().prefs.number("trouble.asked") == today()) return;
  app.frame().prefs.set("trouble.asked", frame::Json(today()));
  AppCore* a = &app;
  app.ui().notify("trouble", "Fortuan had " + gW.what + ". Report it?", 0,
                  {{"Send", [a, r] { report(*a, r); }},
                   {"Show", [a, r] { a->ui().focus(a->ui().openLayer(std::make_unique<TroubleWindow>(*a, r), {0, 0}, true)); }},
                   {"Never", [a] { a->frame().prefs.set("trouble.reports", frame::Json(std::string("never"))); }}}, 20);
}
}  // namespace

void installTrouble(AppCore& app) {
  gW = Watch{};
  app.frame().prefs.define("trouble.asked", frame::Json(0.0));
  app.frame().prefs.define("reports.sent", frame::Json::array());
}

void troubleFrame(AppCore& app, double cpuMs) {
  if (cpuMs > kLate) ++gW.slow;
  const double now = app.ui().now();
  if (now < gW.look) return;
  gW.look = now + 1;
  ArrangeScreen* A = app.arrangement();
  if (!A || !A->song()) return;
  const long long gaps = A->engine().dropouts();
  if (gW.from < 0 || now - gW.from > kSpan || gaps < gW.gaps0) { gW.from = now; gW.gaps0 = gaps; gW.slow = 0; }  // (the count starts again with a new output)
  const long long g = gaps - gW.gaps0;
  if (g >= kGaps || gW.slow >= kSlow) {
    const int min = std::max(1, (int)std::lround((now - gW.from) / 60));
    gW.kind = g >= kGaps ? "late" : "slow";
    gW.what = (g >= kGaps ? std::to_string(g) + " sound gaps" : std::to_string(gW.slow) + " slow pictures") + " in " + std::to_string(min) + " min";
  }
  if (gW.kind.empty() || A->playing() || app.ui().dialogOpen()) return;
  ask(app);
  gW = Watch{};
  gW.look = now + 600;
}

std::vector<std::string> fixedFor(const std::string& list, std::vector<std::string>& sent) {
  std::vector<std::string> out;
  std::istringstream in(list);
  for (std::string l; std::getline(in, l);) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    std::istringstream w(l);
    std::string mark, ver, text;
    if (l.empty() || l[0] == '#' || !(w >> mark >> ver) || !std::getline(w >> std::ws, text)) continue;
    const auto at = std::find(sent.begin(), sent.end(), mark);
    if (at == sent.end()) continue;
    sent.erase(at);
    const std::string say = "Fixed in " + ver + ": " + text;
    if (std::find(out.begin(), out.end(), say) == out.end()) out.push_back(say);
  }
  return out;
}

void sayFixed(AppCore& app) {
  const frame::Json l = app.frame().prefs.get("reports.sent");
  const res::Blob* b = res::find("feedback/fixed-reports.txt");
  if (!b || l.type != frame::Json::Arr || l.a.empty()) return;
  std::vector<std::string> sent;
  for (auto& x : l.a) sent.push_back(x.str());
  const size_t n = sent.size();
  for (const std::string& t : fixedFor(std::string((const char*)b->data, b->size), sent)) app.frame().notices.post(t + ". You reported it, thank you", 1, frame::Notices::Loud);
  if (sent.size() == n) return;
  frame::Json rest = frame::Json::array();
  for (auto& s : sent) rest.push(frame::Json(s));
  app.frame().prefs.set("reports.sent", rest);
}

}  // namespace fn::feedback
