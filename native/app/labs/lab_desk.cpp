// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "labs/lab_desk.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/ui/resources.h"
#include "frame/json.h"

namespace fn::labs {
using frame::Json;

// ------------------------------------------------------------------------------------------------ another rate
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kHalf = RateFeed::kHalf, kPhases = RateFeed::kPhases;
std::vector<float> table(double cut) {  // [phase][tap], Kaiser window
  auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= x / 2 / k * (x / 2 / k); s += t; } return s; };
  std::vector<float> tab((size_t)(kPhases + 1) * 2 * kHalf);
  for (int p = 0; p <= kPhases; ++p) {
    double sum = 0;
    for (int k = 0; k < 2 * kHalf; ++k) {
      const double x = k - kHalf + 1 - (double)p / kPhases, w = x / kHalf, y = kPi * x * cut;
      const double v = std::abs(w) >= 1 ? 0 : (std::abs(y) < 1e-9 ? 1 : std::sin(y) / y) * i0(10 * std::sqrt(1 - w * w)) / i0(10);
      tab[(size_t)p * 2 * kHalf + k] = (float)v;
      sum += v;
    }
    for (int k = 0; k < 2 * kHalf; ++k) tab[(size_t)p * 2 * kHalf + k] = (float)(tab[(size_t)p * 2 * kHalf + k] / sum);
  }
  return tab;
}
}  // namespace

// up: everything the sound holds is kept. Down (96 kHz on a 48 kHz output): only what the output can carry
RateFeed::RateFeed() : fUp(table(0.94)), fDown(table(0.46)), fL(4096), fR(4096) {}

void RateFeed::set(double from, double to) {
  if (from == fFrom && to == fTo) return;
  fFrom = from; fTo = to; fStep = from / to; fPos = 0; fHave = 0;
  std::fill(fL.begin(), fL.end(), 0.f);
  std::fill(fR.begin(), fR.end(), 0.f);
}

void RateFeed::render(LabMixer& m, float* L, float* R, int n) {
  if (fFrom == fTo) { m.render(L, R, n); return; }
  const std::vector<float>& tab = fStep > 1.3 ? fDown : fUp;
  for (int i = 0; i < n; ++i) {
    while ((int)fPos + 2 * kHalf > fHave) {
      if (fHave + kPull > (int)fL.size()) {
        const int drop = std::min((int)fPos, fHave);
        std::memmove(fL.data(), fL.data() + drop, sizeof(float) * (fHave - drop));
        std::memmove(fR.data(), fR.data() + drop, sizeof(float) * (fHave - drop));
        fHave -= drop; fPos -= drop;
      }
      m.render(fL.data() + fHave, fR.data() + fHave, kPull);
      fHave += kPull;
    }
    const int at = (int)fPos;
    const double ph = (fPos - at) * kPhases;
    const int p = (int)ph;
    const float f = (float)(ph - p);
    const float *a = &tab[(size_t)p * 2 * kHalf], *b = a + 2 * kHalf;
    double l = 0, r = 0;
    for (int k = 0; k < 2 * kHalf; ++k) {
      const float c = a[k] + (b[k] - a[k]) * f;
      l += c * fL[at + k];
      r += c * fR[at + k];
    }
    L[i] = (float)l; R[i] = (float)r;
    fPos += fStep;
  }
}

// ------------------------------------------------------------------------------------------------ the Lab
LabDesk::LabDesk(const std::string& settingsDir, const std::string& id, bool sound, LabOutput out)
    : fFolder(settingsDir, id), fOut(std::move(out)), fSound(sound) {}

LabDesk::~LabDesk() {
  *fAlive = false;
  if (fHeld && fOut.give) fOut.give();
}

std::string LabDesk::before(double rate, bool sound) {
  Json l = Json::object();
  l.set("sound", sound).set("rate", rate).set("mic", true);  // Labs open on the Mac only, and it can listen
  std::string js;
  for (const res::Blob* b = res::kBlobs; b->name; ++b)
    if (!std::strcmp(b->name, "labs/lab_page.js")) js.assign((const char*)b->data, b->size);
  return "window.__LAB=" + l.dump() + ";\n" + js;
}

void LabDesk::render(float* L, float* R, int n) {
  LabMixer* m = fNow.load(std::memory_order_acquire);
  if (const double real = fReal.load(std::memory_order_acquire); m && real > 0) {  // silence until the output's rate is known
    fFeed.set(m->rate(), real);
    fFeed.render(*m, L, R, n);
  } else {
    std::memset(L, 0, sizeof(float) * n);
    std::memset(R, 0, sizeof(float) * n);
  }
  fRenders.fetch_add(1, std::memory_order_release);
}

void LabDesk::lost() {
  fHeld = false;
  fHeldRate = 0;
  fReal.store(0, std::memory_order_release);
}

void LabDesk::front() {
  if (!fHeld && fActive) hear(fActive);
}

void LabDesk::hear(int ctx) {
  auto it = fMix.find(ctx);
  if (it == fMix.end()) return;
  const double rate = it->second->rate();
  fActive = ctx;
  if (fHeld && fHeldRate == rate) { fNow.store(it->second.get(), std::memory_order_release); return; }
  fReal.store(0, std::memory_order_release);
  fNow.store(it->second.get(), std::memory_order_release);
  fHeld = true;
  fHeldRate = rate;
  if (fOut.take)
    fOut.take(rate, [this](float* L, float* R, int n) { render(L, R, n); },
              [this, rate, alive = fAlive](double real) { if (*alive && fHeldRate == rate) fReal.store(real, std::memory_order_release); },
              [this, alive = fAlive] { if (*alive) lost(); });
}

void LabDesk::message(const std::string& text) {
  bool ok = false;
  const Json m = Json::parse(text, &ok);
  if (!ok) return;
  if (auto* p = m.find("put")) {
    fFolder.put(p->str());
    if (onPut) onPut(p->str());
    return;
  }
  if (m.find("hello")) { fHello = true; fFolder.changed(); fTicks = -1; return; }
  if (!fSound) return;
  if (auto* o = m.find("open")) {
    const double r = m.getNum("rate", 48000);
    if (fMix.size() < 16 && r >= 8000 && r <= 768000) fMix.emplace((int)o->num(), std::make_unique<LabMixer>(r));
    return;
  }
  if (auto* o = m.find("close")) {
    auto it = fMix.find((int)o->num());
    if (it == fMix.end()) return;
    if (fActive == it->first) { fNow.store(nullptr, std::memory_order_release); fActive = 0; }
    fGrave.emplace_back(fRenders.load(std::memory_order_acquire) + 2, std::move(it->second));  // the sound thread may still be in it
    fMix.erase(it);
    return;
  }
  const int c = (int)m.getNum("c");
  auto it = fMix.find(c);
  if (it == fMix.end()) return;
  if (auto* v = m.find("v")) {
    std::vector<float> f;
    if (floatsFrom64(v->str(), f)) it->second->chunk((int)m.getNum("b"), (int)m.getNum("ch"), (size_t)std::max(0.0, m.getNum("at")), f.data(), f.size());
    return;
  }
  const Json ops = Json::parse(m.get("ops"), &ok);
  if (!ok) return;
  bool starts = false;
  for (const Json& o : ops.a) starts |= !o.a.empty() && o.a[0].str() == "s";
  if (starts) hear(c);
  it->second->order(ops);
}

std::string LabDesk::all() {
  Json outs = Json::array();
  for (std::string& s : fFolder.out()) outs.push(Json(std::move(s)));
  return "__lab.data(" + Json(fFolder.in()).dump() + "," + outs.dump() + ")";
}

std::vector<std::string> LabDesk::tick() {
  std::vector<std::string> js;
  if (!fHello) return js;
  if (++fTicks % 30 == 0 && (fFolder.changed() || fTicks == 0)) js.push_back(all());
  for (auto& [id, m] : fMix) {
    const LabMixer::Tick t = m->poll();
    if (id != fActive && t.ended.empty()) continue;
    Json e = Json::array();
    for (int x : t.ended) e.push(Json(x));
    char s[64];
    std::snprintf(s, sizeof s, "__lab.tick(%d,%.6f,", id, t.time);
    js.push_back(s + e.dump() + ")");
  }
  const uint64_t r = fRenders.load(std::memory_order_acquire);
  std::erase_if(fGrave, [&](auto& g) { return !fHeld || g.first <= r; });
  return js;
}

}  // namespace fn::labs
