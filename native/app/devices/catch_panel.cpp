// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Catch's sounds and harmonies, all in view in its panel (Ilja, 30 Dec 2026: no empty room, easier to understand).
// Each sound is a tile with one wave of it, worked out from the engine's own overtones (engine/core/catch_sounds.h); each harmony a
// tile with the played note and the notes it adds.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "../engine/core/catch_sounds.h"
#include "core/ui/view.h"
#include "devices/echo_cells.h"
#include "devices/panel.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"

namespace fn::dev {
namespace {
constexpr SkColor kAmber = 0xffffb454, kSoft = 0xff8fb4ff;  // colour: sound B and the harmony, as in its picture (fx_pics_catch.cpp)
const char* const kKeys[3] = {"snd", "snd2", "harm"};
struct Add { const char* id; const char* name; const char* tip; int a, b; };  // a, b: which way its notes lie, as rows of the drawing
constexpr Add kAdds[] = {{"off", "None", "Only what is played", 0, 0}, {"3", "Third", "A third above", 1, 0}, {"5", "Fifth", "A fifth above", 2, 0}, {"35", "Chord", "A third and a fifth above", 1, 2},
                         {"3dn", "Under", "A third below", -1, 0}, {"8", "Oct up", "An octave above", 3, 0}, {"8dn", "Oct down", "An octave below", -3, 0}};
}  // namespace

bool drawCatchSign(SkCanvas* c, const std::string& s, SkPoint m, SkColor col) {
  namespace cn = al::catchn;
  if (s.rfind("wave:", 0) == 0) {
    float own[cn::kOwnOver], y[29], top = 1e-6f;
    for (int h = 0; h < cn::kOwnOver; ++h) own[h] = 1.f / (float)std::pow(h + 1, 1.3);
    const int snd = cn::soundOf(s.substr(5));
    for (int i = 0; i <= 28; ++i) {
      double v = 0;
      for (int h = 1; h <= 14; ++h) v += cn::overtone(snd, h, 220. * h, .7, .15, own) * std::sin(2 * M_PI * h * i / 28 + .6);
      y[i] = (float)v;
      top = std::max(top, std::fabs(y[i]));
    }
    SkPathBuilder b;
    for (int i = 0; i <= 28; ++i) { const SkPoint q{m.x() - 14 + (float)i, m.y() - 5.5f * y[i] / top}; if (i) b.lineTo(q); else b.moveTo(q); }
    SkPaint p;
    p.setAntiAlias(true);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.3f);
    p.setStrokeJoin(SkPaint::kRound_Join);
    p.setColor(col);
    c->drawPath(b.detach(), p);
    return true;
  }
  if (s.rfind("harm:", 0) == 0) {
    const Add* a = kAdds;
    for (const Add& q : kAdds) if (s.substr(5) == q.id) a = &q;
    const int up = std::max({0, a->a, a->b}), low = std::min({0, a->a, a->b});
    const float base = m.y() + 3.3f * (float)(up + low) / 2;
    SkPaint p;
    p.setAntiAlias(true);
    auto bar = [&](int row, bool add) { p.setColor(add ? col : SkColorSetA(col, 110)); c->drawRect(SkRect::MakeXYWH(m.x() - 9, base - 3.3f * (float)row - 1, 18, 2), p); };
    bar(0, a->a == 0);
    if (a->a) bar(a->a, true);
    if (a->b) bar(a->b, true);
    return true;
  }
  return false;
}

void DevicePanel::addCatchCell(ui::View* to, const std::string& k) {
  const int n = k == "@snda" ? 0 : k == "@sndb" ? 1 : 2;
  std::vector<EchoStrip::Cell> cells;
  if (n == 2) for (const Add& a : kAdds) cells.push_back({std::string("harm:") + a.id, a.name, a.tip});
  else if (const ChoiceDef* q = fD.choice(kKeys[n])) for (auto& o : q->opts) cells.push_back({"wave:" + o.first, o.second, o.first == "own" ? "Sound that plays notes now" : ""});
  EchoStrip* s = fCatch[n] = to->add<EchoStrip>(n == 0 ? "Sound A" : n == 1 ? "Sound B" : "Add notes", cells, n == 2 ? 4 : 5, n == 0 ? fD.color : n == 1 ? kAmber : kSoft);
  if (n < 2) s->lead(n ? "B" : "A");
  s->onPick = [this, n](int i) {
    const std::string to = n == 2 ? kAdds[i].id : fD.choice(kKeys[n])->opts[(size_t)i].first;
    std::vector<std::string> keys;
    if (fS.s[kKeys[n]] != to) { fS.s[kKeys[n]] = to; keys.push_back(std::string("c:") + kKeys[n]); }
    if (n == 1 && fS.get(fD, "blend") <= 0) { fS.v["blend"] = 50; keys.push_back("blend"); }     // a sound that is picked is heard
    if (n == 0 && fS.get(fD, "blend") >= 100) { fS.v["blend"] = 50; keys.push_back("blend"); }
    if (keys.empty()) return;
    fS.preset.clear();
    sync();
    for (auto& q : keys) emit(q);
  };
}

void DevicePanel::syncCatch() {
  for (int n = 0; n < 3; ++n) {
    if (!fCatch[n]) continue;
    const auto it = fS.s.find(kKeys[n]);
    const std::string now = it == fS.s.end() || it->second.empty() ? (n == 0 ? "warm" : n == 1 ? "strings" : "off") : it->second;
    int at = -1;
    if (n == 2) { for (int i = 0; i < (int)std::size(kAdds); ++i) if (now == kAdds[i].id) at = i; }
    else if (const ChoiceDef* q = fD.choice(kKeys[n])) for (size_t i = 0; i < q->opts.size(); ++i) if (q->opts[i].first == now) at = (int)i;
    fCatch[n]->set(at);
  }
}

}  // namespace fn::dev
