// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: when the Detail devices of the song render, see detail_run.h.
#include "rest/detail_run.h"

#include <algorithm>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "devices/detail_state.h"
#include "devices/dock.h"
#include "rest/rest_util.h"
#include "scene.h"

namespace fn::rest {

DetailRun::DetailRun(AppCore& app) : fApp(app) { setHidden(true); }
DetailRun::~DetailRun() { *fAlive = false; }

bool DetailRun::any() const {
  song::Song* S = songOf(fApp);
  if (!S) return false;
  auto in = [](const fm::Value& F) {
    for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("type").str() == "detail") return true;
    return false;
  };
  if (in(S->value().get("mfx"))) return true;
  const fm::Value T = S->shown().get("tracks");
  for (size_t i = 0; i < T.size(); ++i) if (in(T.at(i).get("fx"))) return true;
  return false;
}

void DetailRun::clock(double in) { wakeAt(now() + in); }

void DetailRun::look() {
  if (!any()) { fPending = fWatch = false; return; }
  fPending = fWatch = true;
  fSceneAsked = false;
  fBusy = 0;
  fQuietAt = now() + kQuietSec;
  if (!fRunning) clock(.1);
}

void DetailRun::turned(const std::string& id) {
  if (auto i = dev::detail::states().find(id); i != dev::detail::states().end() && i->second.recorded) i->second.ready = 0;
  fWatch = true;
  if (!fRunning) clock(.15);
}

void DetailRun::wake(double t) {
  ui::ArrangeScreen* A = fApp.arrangement();
  if (!A) return;
  if (fRunning || fAsking) A->engine().poll();
  if (fWatch && !fAsking) ask();
  if (!fPending && !fWatch && !fRunning) return;
  if (fPending && !fRunning && !A->playing() && !A->recording() && !A->engine().loading()) {
    if (t >= fQuietAt) step();
    else return clock(std::min(.25, fQuietAt - t));
  }
  clock(.25);
}

void DetailRun::step() {
  fRunning = true;
  fApp.arrangement()->engine().send("{\"cmd\":\"detail\",\"maxMB\":" + std::to_string(kMemoryMB) + "}", [this, alive = fAlive](const std::string& a) { if (*alive) answer(a); });
}

void DetailRun::answer(const std::string& a) {
  fRunning = false;
  bool ok = false;
  const frame::Json j = frame::Json::parse(a, &ok);
  auto is = [&](const char* k) { const frame::Json* v = ok ? j.find(k) : nullptr; return v && v->b; };
  fWatch = true;
  if (ok && j.find("made")) return clock(.02);  // the next device may need this one
  if (is("cancelled")) { fQuietAt = std::max(fQuietAt, now() + kQuietSec); return clock(.1); }
  if (is("busy")) { fQuietAt = now() + (++fBusy < 40 ? .5 : 3); return clock(.25); }  // a key was just played, another render runs, a device in front still renders
  if (is("dirty") && !fSceneAsked) {  // knobs moved since the engine got the song: it gets it as it is now
    fSceneAsked = true;
    fApp.arrangement()->soundChanged(true);
    fQuietAt = now() + .3;
    return clock(.3);
  }
  fPending = false;
}

void DetailRun::ask() {
  fAsking = true;
  fApp.arrangement()->engine().send("{\"cmd\":\"detail\",\"state\":true}", [this, alive = fAlive](const std::string& a) { if (*alive) heard(a); });
}

void DetailRun::heard(const std::string& a) {
  fAsking = false;
  bool ok = false;
  const frame::Json j = frame::Json::parse(a, &ok);
  const frame::Json* D = ok ? j.find("devices") : nullptr;
  if (!D) return;
  std::map<std::string, dev::detail::State> now;
  bool done = !fPending && !fRunning;
  for (const frame::Json& d : D->a) {
    dev::detail::State s;
    auto of = [&](const char* k) { return d.find(k); };
    if (const auto* v = of("recorded")) s.recorded = v->b;
    if (const auto* v = of("ready")) s.ready = v->num();
    if (const auto* v = of("why")) s.why = v->str();
    s.playing = fApp.arrangement()->playing();
    s.recording = fRunning && !s.recorded && s.why.empty();
    if (s.recorded && s.ready < 1) done = false;
    if (const auto* v = of("id")) now[v->str()] = s;
  }
  if (done) fWatch = false;
  if (now == dev::detail::states()) return;
  dev::detail::states() = std::move(now);
  if (auto* K = fApp.devicesDock()) K->pictureNews("detail");
}

}  // namespace fn::rest
