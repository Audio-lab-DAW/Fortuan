// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see warp_menu.h.
#include "rest/warp_menu.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "../../engine/jobs/aj_listen.h"
#include "arrange/arrange.h"
#include "arrange/warp_bar.h"
#include "clipfx/audio.h"
#include "clipfx/panel.h"
#include "core/app_core.h"
#include "frame/store.h"
#include "json.h"
#include "pianoroll/note_ops.h"
#include "pianoroll/piano_roll.h"
#include "rest/analysis.h"
#include "rest/rest_util.h"
#include "rest/warp_kinds.h"
#include "timing/auto_warp.h"
#include "timing/beats.h"

namespace fn::rest {
using fm::Value;
using ui::MenuItem;

namespace {
std::shared_ptr<const clipfx::Buf> soundOf(const std::string& buf) {
  auto fx = clipfx::lastInstalled().lock();
  auto b = fx ? fx->model().source(buf) : nullptr;
  return b && b->frames() ? b : nullptr;
}
const song::Clip* clipOf(song::Song* S, const std::string& id) {
  int t, c;
  return S && S->findClip(id, t, c) ? &S->tracks[(size_t)t].clips[(size_t)c] : nullptr;
}

// ---- a recording knows its warp again: told by its length and how loud 32 parts of it are, so the same file is known in any song
constexpr int kParts = 32;
constexpr size_t kMost = 1500;
struct Kept { double n = 0; std::vector<double> f; Value warp; };
std::vector<Kept> gKept;  // the newest last
std::string gPath;

std::vector<double> partsOf(const float* L, size_t n) {
  std::vector<double> f(kParts, 0.0);
  for (int k = 0; k < kParts; ++k) {
    const size_t a = n * (size_t)k / kParts, z = n * (size_t)(k + 1) / kParts;
    double s = 0;
    for (size_t i = a; i < z; ++i) s += (double)L[i] * L[i];
    f[(size_t)k] = std::sqrt(s / (double)std::max<size_t>(1, z - a));
  }
  return f;
}
bool same(const Kept& k, double n, const std::vector<double>& f) {
  if (k.n != n || k.f.size() != f.size()) return false;
  for (size_t i = 0; i < f.size(); ++i) if (std::fabs(k.f[i] - f[i]) > 1e-4 + f[i] * .002) return false;
  return true;
}
void readKept() {
  std::string text;
  if (!frame::readFile(gPath, &text)) return;
  Value v;
  std::string err;
  if (!fm::json::read(text, v, err)) return;
  for (size_t i = 0; i < v.size(); ++i) {
    Kept k;
    k.n = v.at(i).get("n").isNum() ? v.at(i).get("n").num() : 0;
    const Value f = v.at(i).get("f");
    for (size_t j = 0; j < f.size(); ++j) k.f.push_back(f.at(j).isNum() ? f.at(j).num() : 0);
    k.warp = v.at(i).get("w");
    if (k.n > 0 && k.f.size() == kParts && k.warp.isObj()) gKept.push_back(std::move(k));
  }
}
void writeKept() {
  std::vector<Value> a;
  for (const Kept& k : gKept) {
    std::vector<Value> f;
    for (double x : k.f) f.push_back(Value::num(std::round(x * 1e7) / 1e7));
    fm::ObjBuilder o;
    o.set(fm::key("n"), Value::num(k.n));
    o.set(fm::key("f"), fm::makeArr(std::move(f)));
    o.set(fm::key("w"), k.warp);
    a.push_back(o.build());
  }
  frame::writeFileAtomic(gPath, fm::json::toText(fm::makeArr(std::move(a))));
}
void keepWarp(AppCore& app, const std::string& id) {
  song::Song* S = songOf(app);
  const song::Clip* c = clipOf(S, id);
  if (!c || c->midi || !c->warpOn || c->warp.size() < 2) return;
  const bool plain = c->warp.size() < 3 && c->warpHow.plain();
  const auto b = soundOf(c->buf);
  if (!b) return;
  // the markers have to span this recording: a clip whose sound was swapped is not kept
  if (std::fabs(c->warp.back().s - b->seconds()) > .05) return;
  const Value w = S->clipValue(id).get("warp");
  background(app, [b, w, plain]() -> std::function<void()> {
    auto f = std::make_shared<std::vector<double>>(partsOf(b->ch[0].data(), b->frames()));
    const double n = (double)b->frames();
    return [f, n, w, plain] {
      auto it = std::find_if(gKept.begin(), gKept.end(), [&](const Kept& k) { return same(k, n, *f); });
      if (it != gKept.end() && !plain && fm::equal(it->warp, w)) return;
      if (it == gKept.end() && plain) return;  // nothing worth keeping
      if (it != gKept.end()) gKept.erase(it);
      if (!plain) gKept.push_back({n, *f, w});
      if (gKept.size() > kMost) gKept.erase(gKept.begin(), gKept.begin() + (long)(gKept.size() - kMost));
      writeKept();
    };
  });
}
}  // namespace

bool beatsFrom(AppCore& app, const std::string& id, double s) {
  song::Song* S = songOf(app);
  const song::Clip* c = clipOf(S, id);
  const auto b = c ? soundOf(c->buf) : nullptr;
  if (!b) { app.ui().notify("This clip's audio is not loaded", 2); return false; }
  const double song = S->tempo.bpmAt(S->beatOfSecond(*c, s));
  double before = 0;  // the speed of the piece before the marker
  for (size_t i = 1; i < c->warp.size(); ++i)
    if (std::fabs(c->warp[i].s - s) < 1e-3 && c->warp[i].s - c->warp[i - 1].s > .1) before = 60 * (c->warp[i].b - c->warp[i - 1].b) / (c->warp[i].s - c->warp[i - 1].s);
  AppCore* ap = &app;
  background(app, [ap, b, id, s, song, before]() -> std::function<void()> {
    const size_t a = std::min(b->frames(), (size_t)std::max(0.0, (s - .05) * b->sr));
    std::vector<timing::Press> P = timing::pressesIn(b->ch[0].data() + a, b->ch.back().data() + a, b->frames() - a, b->sr);
    const double pin = s - (double)a / b->sr;
    timing::BeatAsk q;
    q.pins = {pin};
    // a short piece can be counted several ways: tried freely, at the speed before the marker and at the song's; the count whose
    // beats have hits, and whose hits are on beats, wins
    timing::Beats B;
    double top = 0;
    for (double bpm : {0.0, before, song}) {
      if (bpm < 0 || (bpm > 0 && (bpm < 40 || bpm > 260))) continue;
      q.bpm = bpm;
      timing::Beats C = timing::findBeats(P, q);
      if (!C.found || C.at.size() < 3) continue;
      double on = 0, all = 0, full = 0;
      for (const timing::Press& p : P) {
        all += p.w;
        for (double t : C.at) if (std::fabs(t - p.t) < .035) { on += p.w; break; }
      }
      for (double t : C.at) if (std::any_of(P.begin(), P.end(), [&](const timing::Press& p) { return std::fabs(t - p.t) < .035; })) ++full;
      const double x = on / std::max(1e-9, all), y = full / (double)C.at.size(), v = 2 * x * y / std::max(1e-9, x + y);
      if (v > top + .02) { top = v; B = C; }
    }
    if (B.found && B.at.size() > 2) {  // half or twice as fast as the song: counted the song's way
      const double bpm = 60 * (double)(B.at.size() - 1) / (B.at.back() - B.at.front());
      const double by = bpm > song * 1.5 ? .5 : bpm < song / 1.5 ? 2 : 1;
      if (by != 1) {
        q.bpm = bpm * by;
        if (timing::Beats C = timing::findBeats(P, q); C.found) B = C;
      }
    }
    std::vector<double> at;
    if (B.found) for (double t : B.at) if (t > pin + .05) at.push_back(t + (double)a / b->sr);
    return [ap, id, s, at] {
      song::Song* S = songOf(*ap);
      if (!clipOf(S, id)) return;
      if (at.empty() || !S->warpFrom(id, s, song::Song::From::Beats, &at)) { ap->ui().notify("No steady beat found after this marker", 1); return; }
      ap->arrangement()->edited();
      ap->ui().notify("Beats found: every beat after this marker is on the grid", 0);
    };
  });
  return true;
}

void leadTempo(AppCore& app, const std::string& id) {
  song::Song* S = songOf(app);
  if (!S || !clipOf(S, id)) return;
  const bool on = S->tempoLeader() != id;
  if (!S->setTempoLeader(on ? id : "")) { app.ui().notify("This clip can't lead tempo", 1); return; }
  app.arrangement()->edited(true);
  app.ui().notify(on ? "The song tempo follows this clip now. Move its markers and the tempo goes along" : "Song has its own tempo again", 0);
}

std::vector<MenuItem> markerItems(AppCore& app, const std::string& id, double s) {
  AppCore* ap = &app;
  std::vector<MenuItem> items;
  auto add = [&](const char* label, const char* tip, std::function<void()> f) {
    MenuItem m;
    m.label = label;
    m.tip = tip;
    m.run = std::move(f);
    items.push_back(m);
  };
  auto go = [ap, id, s](song::Song::From w) { return [ap, id, s, w] { if (song::Song* S = songOf(*ap); S && S->warpFrom(id, s, w)) ap->arrangement()->edited(); }; };
  add("This Is Beat 1", "The recording slides until this marker is on the closest bar line", go(song::Song::From::BeatOne));
  add("Straight From Here", "One steady tempo from here to the end", go(song::Song::From::Straight));
  add("Find Beats From Here", "Listens, and puts every beat after this marker on the grid", [ap, id, s] { beatsFrom(*ap, id, s); });
  add("Own Speed From Here", "Not stretched from here on: it plays as recorded", go(song::Song::From::Own));
  items.push_back({"-"});
  add("Remove Marker", "", [ap, id, s] { ap->arrangement()->deleteWarpMarker(id, s); });
  return items;
}

void installWarpMenu(AppCore& app) {
  AppCore* ap = &app;
  ui::ArrangeScreen* A = app.arrangement();
  A->markerItems = [ap](const std::string& id, double s) { return markerItems(*ap, id, s); };
  A->keySteps = [A]() -> unsigned { return A->pianoRoll() ? A->pianoRoll()->keyMask() : 0; };
  // the hits of a recording, heard once
  auto heard = std::make_shared<std::map<std::string, std::unique_ptr<std::vector<double>>>>();
  A->clipHits = [ap, A, heard](const std::string& buf) -> const std::vector<double>* {
    if (auto it = heard->find(buf); it != heard->end()) return it->second.get();
    const auto b = soundOf(buf);
    if (!b) return nullptr;
    if (heard->size() > 200) heard->clear();
    (*heard)[buf] = nullptr;  // on its way
    background(*ap, [A, b, buf, heard]() -> std::function<void()> {
      auto h = std::make_shared<std::vector<double>>(al::aj::onsets(b->ch[0].data(), b->ch.back().data(), b->frames(), b->sr));
      return [A, buf, h, heard] {
        (*heard)[buf] = std::make_unique<std::vector<double>>(*h);
        if (A->timeline()) A->timeline()->invalidate();
      };
    });
    return nullptr;
  };
  gKept.clear();
  gPath = app.host().settingsDir() + "/warp-markers.json";
  readKept();
  A->onWarpLeft = [ap](const std::string& id) { keepWarp(*ap, id); };
  timing::keptWarp = [](const float* L, size_t n) -> Value {
    if (!L || !n || gKept.empty()) return {};
    std::vector<double> f;
    for (auto k = gKept.rbegin(); k != gKept.rend(); ++k) {
      if (k->n != (double)n) continue;
      if (f.empty()) f = partsOf(L, n);
      if (same(*k, (double)n, f)) return k->warp;
    }
    return {};
  };
}
}  // namespace fn::rest
