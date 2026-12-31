// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the quick settings of a Vocal channel (vocal_quick.h).
#include "mixer/vocal_quick.h"

#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "core/ui/materials.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "mixer/strip_draw.h"
#include "song/knobs.h"
#include "vocal/singer_look.h"

namespace fn::ui {
using namespace strip;

namespace {
constexpr float kDialRow = 44, kDialSize = 26, kChipRow = 18, kChipH = 15, kChipGap = 3, kEditH = 18, kGap = 4;
constexpr float kSweep = 270, kFrom = 135;  // as the opened channel's dials
struct D { const char *key, *name, *tip; };
constexpr D kD[VocalQuick::kDials] = {
    {"vlead", "Lead", "Lead|Lead singer's volume."},
    {"vdbl", "Doubles", "Doubles|How loud the doubles, rhymes and ad-libs are."},
    {"vhar", "Harmony", "Harmony|How loud the higher, lower and octave voices are."},
    {"width", "Width", "Width|How far left and right the singers stand."},
    {"vdist", "Distance", "Distance|Up: every singer steps back, softer and darker."},
    {"vess", "S sounds", "S sounds|How sharp S and T sounds are. Down for a softer one."},
};
int perRow(float w) { return w < 150 ? 3 : 4; }
int chipRows(int singers, float w, int size) {
  const int all = (singers + perRow(w) - 1) / perRow(w);
  return size <= 0 ? all : size == 1 ? std::min(all, 2) : size == 2 ? std::min(all, 1) : 0;
}
int dialRows(int size) { return size >= 4 ? 1 : 2; }
}  // namespace

bool VocalQuick::vocal(const song::Song& s, int track) {
  return track >= 0 && track < (int)s.tracks.size() && s.tracks[(size_t)track].kind != "group" && s.tracks[(size_t)track].kind != "return" &&
         s.trackValue(track).get("inst").get("preset").str() == "thrt";
}
std::string VocalQuick::pid(const song::Song& s, int track, int k) {
  return track >= 0 && track < (int)s.tracks.size() && k >= 0 && k < kDials ? "i:" + s.tracks[(size_t)track].id + ":" + kD[k].key : std::string();
}
bool VocalQuick::spread(const ArrangeScreen* A, const song::Song& s, int track, double& width, double& back) {
  bool moves = false;
  auto now = [&](int k, double rest) {
    const std::string id = pid(s, track, k);
    const ArrangeScreen::KnobLook l = A->knobLook(id);
    moves |= l.mod.any || l.lane;
    const double n = l.mod.any && (l.mod.live || l.mod.shown) ? l.mod.now : A->knobNow(id);
    return n < 0 ? rest : std::clamp(n, 0.0, 1.0);
  };
  width = 100 * now(3, .7);
  back = now(4, 0);
  return moves;
}
const char* VocalQuick::tip(int k) { return k >= 0 && k < kDials ? kD[k].tip : ""; }

float VocalQuick::height(int singers, float w, int size) {
  const int rows = chipRows(singers, w, size);
  return dialRows(size) * kDialRow + (rows ? rows * kChipRow + kGap : 0) + kEditH;
}

float VocalQuick::lay(const song::Song& s, int track, float x, float y, float w, int size) {
  clear();
  crew = song::vocals::crew(s.trackValue(track));
  names = vocal::singerNames(crew);
  plain = !song::vocals::robot(s.trackValue(track));
  const float cw = w / 3;
  for (int k = 0; k < 3 * dialRows(size); ++k) dials[k] = SkRect::MakeXYWH(x + (k % 3) * cw, y + (k / 3) * kDialRow, cw, kDialRow - 4);
  y += dialRows(size) * kDialRow;
  const int n = perRow(w), rows = chipRows((int)crew.size(), w, size), room = std::min((int)crew.size(), rows * n);
  const float iw = (w - (n - 1) * kChipGap) / n;
  for (int i = 0; i < room; ++i) chips.push_back(SkRect::MakeXYWH(x + (i % n) * (iw + kChipGap), y + (i / n) * kChipRow, iw, kChipH));
  if (rows) y += rows * kChipRow + kGap;
  edit = SkRect::MakeXYWH(x, y, w, kEditH);
  return edit.bottom();
}

VocalQuick::At VocalQuick::at(SkPoint p) const {
  if (!shown()) return {};
  for (int k = 0; k < kDials; ++k) if (dials[k].contains(p.x(), p.y())) return {Dial, k};
  for (size_t i = 0; i < chips.size(); ++i) if (chips[i].contains(p.x(), p.y())) return {Chip, (int)i};
  return edit.contains(p.x(), p.y()) ? At{Edit, 0} : At{};
}
SkRect VocalQuick::rect(At a) const {
  return a.what == Dial ? dials[a.i] : a.what == Chip && a.i < (int)chips.size() ? chips[(size_t)a.i] : a.what == Edit ? edit : SkRect::MakeEmpty();
}
std::string VocalQuick::help(At a) const {
  switch (a.what) {
    case Dial: return idle(a.i) ? std::string(kD[a.i].name) + "|Robot effect only" : tip(a.i);
    case Chip: return "Singer|Click to silence this singer, again to hear it.";
    case Edit: return "Edit voice|Opens Vocal window: words, melody and where singers stand.";
    default: return {};
  }
}

bool VocalQuick::toggle(song::Song& s, int track, int chip) const {
  if (chip < 0 || chip >= (int)chips.size()) return false;
  if (chip + 1 == (int)chips.size() && chips.size() < crew.size()) return false;
  std::vector<song::vocals::Singer> to = song::vocals::crew(s.trackValue(track));
  const int id = crew[(size_t)chip].id;
  for (song::vocals::Singer& q : to)
    if (q.id == id) return q.off = !q.off, song::vocals::setCrew(s, track, to, q.off ? "Silence singer" : "Hear singer");
  return false;
}

void VocalQuick::paint(SkCanvas* c, const Ctx& x, Lit& lit, const ArrangeScreen* A, const song::Song& s, int track, int held, double n, At hot) const {
  const Theme& th = x.th;
  const SkColor ink = inkC(), lab = labC();
  for (int k = 0; k < kDials; ++k) {
    const SkRect& r = dials[k];
    if (r.isEmpty() || c->quickReject(r)) continue;
    const bool in = held == k, idle_ = idle(k);
    const std::string id = pid(s, track, k);
    const double v = in ? n : std::max(0.0, A->knobNow(id));
    std::string name = kD[k].name;
    if (in) if (const song::Knob kn = song::findKnob(song::knobTracks(s.shown(), id), id)) name = kn.text(v);  // in the hand it says where it stands
    capDial(c, th, {r.centerX(), r.top() + kDialSize / 2}, kDialSize, v, kFrom, kFrom + kSweep, 0, idle_ ? th.dis : th.accent, idle_ ? th.dis : in ? pageC(SK_ColorWHITE) : ink);
    drawFit(c, x, name, r.centerX(), r.top() + kDialSize + 10, 9, 8, idle_ ? th.dis : in ? ink : lab, r.width() - 1, true, in);
  }
  const float rad = corner(4, kCtlR);
  for (size_t i = 0; i < chips.size(); ++i) {
    const SkRect& r = chips[i];
    const bool over = hot == At{Chip, (int)i};
    if (i + 1 == chips.size() && chips.size() < crew.size()) {  // those without a chip of their own
      c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), fillP(pageC(kRow)));
      drawTxt(c, x, "+" + std::to_string(crew.size() - chips.size() + 1), r.centerX(), r.centerY() + 3.2f, 9, over ? ink : lab, r.width() - 4, true);
      continue;
    }
    const song::vocals::Singer& q = crew[i];
    const SkColor col = vocal::singerColor(th, q.kind), face = q.off ? pageC(kRow) : mix(col, pageC(kRow), over ? .5f : .38f);
    c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), fillP(face));
    const std::string& name = names[i];
    const SkColor say = q.off ? (over ? lab : pageC(0xff8a8e9b)) : ink;
    const float tw = std::min(r.width() - 4, txtW(x, name, 9));
    drawFit(c, x, name, r.centerX(), r.centerY() + 3.2f, 9, 8, say, r.width() - 4, true);
    if (q.off) c->drawRect(SkRect::MakeXYWH(r.centerX() - tw / 2 - 1, r.centerY(), tw + 2, 1), fillP(say));  // struck out: silent
  }
  lit.button(edit, {.hot = hot.what == Edit, .radius = rad});
  const std::string word = "Edit voice";
  const float tw = txtW(x, word, 10);
  drawTxt(c, x, word, edit.centerX() - tw / 2 + 8, edit.centerY() + 3.6f, 10, th.btnInk, edit.width() - 24);
  vocal::micIcon(c, SkRect::MakeXYWH(edit.centerX() - tw / 2 - 7, edit.centerY() - 5.5f, 11, 11), th.btnInk);
}

void singersIcon(SkCanvas* c, const SkRect& r, SkColor col) {
  const float u = r.width() / 12, mx = r.left(), y = r.top();
  auto head = [&](float cx, float cy, float k, SkColor q) {
    c->drawCircle(mx + cx * u, y + cy * u, 2.1f * k * u, fillP(q));
    SkPathBuilder p;
    p.moveTo(mx + (cx - 3.6f * k) * u, y + 10.5f * u);
    p.cubicTo(mx + (cx - 3.6f * k) * u, y + (cy + 2 * k) * u, mx + (cx + 3.6f * k) * u, y + (cy + 2 * k) * u, mx + (cx + 3.6f * k) * u, y + 10.5f * u).close();
    c->drawPath(p.detach(), fillP(q));
  };
  head(8.6f, 4.2f, .85f, withAlpha(col, .55f));
  head(4.2f, 3.4f, 1, col);
}

}  // namespace fn::ui
