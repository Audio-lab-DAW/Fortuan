// Fortuan Native: ChoiceStrip (choice_strip.h).
#include "devices/choice_strip.h"
#include "core/ui/flat.h"

#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "core/ui/materials.h"
#include "core/ui/theme.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "modules/skparagraph/include/Paragraph.h"

namespace fn::dev {
using ui::cornered;

namespace {
constexpr float kTitle = 13, kH = 24, kPad = 2;

// 0 none, else which wave to draw
int waveOf(const std::string& v) {
  if (v == "sine" || v == "sin") return 1;
  if (v == "triangle" || v == "tri") return 2;
  if (v == "sawtooth" || v == "saw") return 3;
  if (v == "square" || v == "pulse") return 4;
  return 0;
}

void drawWave(SkCanvas* c, int wave, const SkRect& r, const SkPaint& p) {
  const float x0 = r.left(), w = r.width(), mid = r.centerY(), a = r.height() / 2;
  SkPathBuilder b;
  if (wave == 1) {
    for (int i = 0; i <= 24; ++i) {
      const float t = i / 24.f, y = mid - a * std::sin(t * 6.2831853f);
      if (i) b.lineTo(x0 + w * t, y); else b.moveTo(x0, y);
    }
  } else if (wave == 2) {
    b.moveTo(x0, mid).lineTo(x0 + w * .25f, mid - a).lineTo(x0 + w * .75f, mid + a).lineTo(x0 + w, mid);
  } else if (wave == 3) {
    b.moveTo(x0, mid + a).lineTo(x0 + w * .5f, mid - a).lineTo(x0 + w * .5f, mid + a).lineTo(x0 + w, mid - a).lineTo(x0 + w, mid + a);
  } else {
    b.moveTo(x0, mid + a).lineTo(x0, mid - a).lineTo(x0 + w * .5f, mid - a).lineTo(x0 + w * .5f, mid + a).lineTo(x0 + w, mid + a).lineTo(x0 + w, mid - a);
  }
  c->drawPath(b.detach(), p);
}

// The Limiter's characters as tiles: the line is the body, the spikes are the snaps, 32 x 16. What comes after them in the
// list (sounds by others) stands behind one last tile, which opens the list
constexpr int kTiles = 5;
constexpr float kTileW = 46, kTileH = 40;
bool tiled(const std::vector<std::pair<std::string, std::string>>& o) { return o.size() > kTiles && o[1].first == "velvet"; }
void drawCharacter(SkCanvas* c, int i, float x, float y, const SkPaint& p) {
  struct Look { float a, dip, base, up[3]; int curves; };  // the body's ends and its bend, where the snaps stand and how high
  static const Look k[kTiles] = {{12, 6, 12, {5, 0, 5}, 3}, {12, 8, 11, {2, 0, 2}, 1}, {13, 8, 11, {6, 0, 6}, 3}, {10, 6, 8, {5, 0, 5}, 1}, {14, 14, 14, {2, 7, 2}, 1}};
  const Look& q = k[i];
  SkPathBuilder b;
  const float w = 30.f / q.curves;
  auto line = [&](float dy) {
    b.moveTo(x + 1, y + q.a + dy);
    for (int n = 0; n < q.curves; ++n) b.quadTo(x + 1 + w * (n + .5f), y + q.dip + dy, x + 1 + w * (n + 1), y + q.a + dy);
  };
  line(0);
  if (i == 3) line(3);  // Ember: thick
  static const float kAt[3] = {8, 11, 24};
  for (int n = 0; n < 3; ++n) if (q.up[n] > 0) b.moveTo(x + kAt[n], y + q.base).lineTo(x + kAt[n], y + q.up[n]);
  c->drawPath(b.detach(), p);
}
}  // namespace

bool ChoiceStrip::fits(const std::vector<std::pair<std::string, std::string>>& opts) {
  if (tiled(opts)) return true;
  if (opts.size() < 2 || opts.size() > 5) return false;
  bool waves = true;
  size_t chars = 0;
  for (auto& [v, l] : opts) {
    waves = waves && waveOf(v);
    chars += l.size();
    if (l.size() > 9) return waves && opts.size() <= 5;
  }
  return waves || chars <= 26;
}

ChoiceStrip::ChoiceStrip(std::string name, std::vector<std::pair<std::string, std::string>> opts, SkColor color)
    : fName(std::move(name)), fOpts(std::move(opts)), fColor(color) {
  cursor = Cursor::Point;
  fWaves = true;
  for (auto& [v, l] : fOpts) fWaves = fWaves && waveOf(v);
  float w = 2 * kPad;
  if (tiled(fOpts)) {
    fTiles = true;
    fW.assign(kTiles + 1, kTileW);
    width(2 * kPad + kTileW * (float)fW.size()).height(kTitle + kTileH + 2 * kPad).shrink(0);
    tip = fName;
    return;
  }
  for (auto& [v, l] : fOpts) {
    fW.push_back(fWaves ? 30 : std::max(26.f, 6.4f * (float)l.size() + 12));
    w += fW.back();
  }
  width(std::max(w, 6.2f * (float)fName.size())).height(kTitle + kH).shrink(0);
  tip = fName;
}

void ChoiceStrip::setValue(const std::string& v) {
  if (v != fValue) choose(v, false);
}

void ChoiceStrip::choose(const std::string& v, bool byHand) {
  fFrom = -1;
  for (int i = 0; i < (int)fOpts.size(); ++i) if (fOpts[(size_t)i].first == fValue) fFrom = std::min(i, (int)fW.size() - 1);
  fValue = v;
  for (int i = 0; i < (int)fOpts.size(); ++i) if (fOpts[(size_t)i].first == v && std::min(i, (int)fW.size() - 1) == fFrom) fFrom = -1;  // both behind the last tile
  fGo = {};
  fGo.w.jump(1);
  fGo.to = 1;
  if (byHand && fFrom >= 0 && window() && !ui::standing() && ui::LightEngine::power > 0) {
    fGo.w.jump(0);
    fGo.to = 0;
    fGo.aim(1, kFade);
    animate();
  } else {
    fFrom = -1;
  }
  invalidate();
}

// one step of the fade: the block that goes out, the one that lights up and the edges they reach
bool ChoiceStrip::tick(double now) {
  const bool more = fGo.step(now);
  if (!more) fFrom = -1;
  invalidate();
  return more;
}

void ChoiceStrip::bare() {
  fBare = true;
  height(fTiles ? kTileH + 2 * kPad : kH);
}

float ChoiceStrip::title() const { return fBare ? 0 : kTitle; }

SkRect ChoiceStrip::cell(int i) const {
  float x = kPad;
  for (int k = 0; k < i; ++k) x += fW[(size_t)k];
  return SkRect::MakeXYWH(x, title() + kPad, fW[(size_t)i], fTiles ? kTileH : kH - 2 * kPad);
}

int ChoiceStrip::at(SkPoint p) const {
  if (p.y() < title()) return -1;
  for (int i = 0; i < (int)fW.size(); ++i) if (p.x() >= cell(i).left() && p.x() < cell(i).right()) return i;
  return -1;
}

std::string ChoiceStrip::hintAt(SkPoint p) const {
  const int i = at(p);
  if (fTiles && i >= 0) {
    static const char* const kSays[] = {"Neutral: adds nothing of its own", "Velvet: smooth, full body, sharp snaps", "Glass: open and pure, nothing added", "Ember: warm and thick, softer snaps",
                                        "Flint: dry and hard, louder snaps", "Limiters made by others"};
    return kSays[i];
  }
  return i < 0 ? fName : fName + ": " + fOpts[(size_t)i].second;
}

void ChoiceStrip::paint(SkCanvas* c, const ui::Ctx& x) {
  if (!fBare) x.text.paragraph(fName, 10, x.th.lab, 400)->paint(c, 1, -1);
  float w = 2 * kPad;
  for (float v : fW) w += v;
  // one well with a mark under each option, the chosen one tinted in the device's colour (ui::drawChoiceCell)
  const SkColor wellC = x.th.light ? ui::shade(x.th.line, -0.06f) : x.th.display;
  SkPaint f;
  f.setAntiAlias(true);
  f.setColor(wellC);
  c->drawRRect(cornered(SkRect::MakeXYWH(0, title(), w, fTiles ? kTileH + 2 * kPad : kH), 2), f);
  const SkColor col = fColor ? fColor : x.th.accent;
  int more = -1;  // the chosen one is behind the last tile
  if (fTiles) for (int k = kTiles; k < (int)fOpts.size(); ++k) if (fOpts[(size_t)k].first == fValue) more = k;
  // the light of the chosen block. Eight steps on the way over: the light engine keeps each as a small picture and draws it again next time
  const float go = fFrom < 0 ? 1.f : std::round(std::clamp(fGo.at(x.now), 0.f, 1.f) * 8) / 8;
  auto chosen = [&](int i) { return fTiles && i == kTiles ? more >= 0 : fOpts[(size_t)i].first == fValue; };
  auto lamp = [&](int i) { return chosen(i) ? go : i == fFrom ? 1 - go : 0.f; };
  ui::Lit lit(this, c, x);
  for (int i = 0; i < (int)fW.size() && alpha >= 1; ++i) lit.lamp(cell(i), col, ui::Lit::choice * lamp(i), ui::Lit::kChoiceReach);  // pale: the choice does nothing now, so it does not shine
  lit.ready();
  lit.well(SkRect::MakeXYWH(0, title(), w, fTiles ? kTileH + 2 * kPad : kH), ui::flatCorner(2));
  for (int i = 0; i < (int)fW.size(); ++i) {
    const SkRect r = cell(i);
    const bool on = chosen(i), hot = i == fHot && hovered();
    const float k = lamp(i);  // the filled block fades over with its light
    if (k < 1) ui::drawChoiceCell(c, x.th, r, col, false, hot);
    if (k > 0) {
      if (k < 1) c->saveLayerAlphaf(&r, k);
      ui::drawChoiceCell(c, x.th, r, col, true, hot);
      if (k < 1) c->restore();
    }
    const SkColor ink = on || hot ? x.th.ink : x.th.lab;
    if (fTiles) {
      SkPaint p;
      p.setAntiAlias(true);
      p.setStyle(SkPaint::kStroke_Style);
      p.setStrokeWidth(1.4f);
      p.setStrokeCap(SkPaint::kRound_Cap);
      p.setColor(on ? x.th.ink : ink);
      if (i < kTiles) drawCharacter(c, i, r.centerX() - 16, r.top() + 4, p);
      else {
        SkPathBuilder b;
        b.moveTo(r.centerX() - 5, r.top() + 10).lineTo(r.centerX(), r.top() + 15).lineTo(r.centerX() + 5, r.top() + 10);
        c->drawPath(b.detach(), p);
      }
      auto t = x.text.paragraph(i < kTiles ? fOpts[(size_t)i].second : more >= 0 ? fOpts[(size_t)more].second : std::string("Others"), 10.5f, ink, 400, on);
      t->paint(c, r.centerX() - t->getMaxIntrinsicWidth() / 2, r.bottom() - 16 - ui::kChoiceLift);
    } else if (fWaves) {
      SkPaint p;
      p.setAntiAlias(true);
      p.setStyle(SkPaint::kStroke_Style);
      p.setStrokeWidth(on ? 1.7f : 1.3f);
      p.setStrokeJoin(SkPaint::kRound_Join);
      p.setStrokeCap(SkPaint::kRound_Cap);
      p.setColor(on ? ui::mix(col, SK_ColorWHITE, 0.45f) : ink);
      drawWave(c, waveOf(fOpts[(size_t)i].first), SkRect::MakeXYWH(r.centerX() - 8, r.centerY() - 5 - ui::kChoiceLift, 16, 9), p);
    } else {
      auto t = x.text.paragraph(fOpts[(size_t)i].second, 10.5f, ink, 400, on);
      t->paint(c, r.centerX() - t->getMaxIntrinsicWidth() / 2, r.centerY() - ui::kChoiceLift - t->getHeight() / 2);
    }
  }
}

bool ChoiceStrip::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind == PointerEvent::Move) {
    const int i = at(p);
    if (i != fHot) { fHot = i; invalidate(); }
    return false;
  }
  if (e.kind != PointerEvent::Down) return false;
  if (e.button == 1) { if (onMenu) onMenu({e.x, e.y}); return onMenu != nullptr; }
  if (e.button != 0) return false;
  const int i = at(p);
  if (i < 0) return false;
  if (fTiles && i == kTiles) {
    const SkRect w = winRect();
    if (onMenu) onMenu({w.left() + cell(i).left(), w.top() + cell(i).bottom()});
    return true;
  }
  if (fOpts[(size_t)i].first != fValue) {
    choose(fOpts[(size_t)i].first, true);
    if (onPick) onPick(fValue);
  }
  return true;
}

bool ChoiceStrip::scroll(const ScrollEvent& e, SkPoint) {
  if (e.dy == 0 || std::abs(e.dx) > std::abs(e.dy)) return false;  // sideways moves the chain
  fAcc += e.dy;
  if (std::abs(fAcc) < (e.precise ? 30.f : 1.f)) return true;
  int i = 0;
  for (int k = 0; k < (int)fOpts.size(); ++k) if (fOpts[(size_t)k].first == fValue) i = k;
  const int to = std::clamp(i + (fAcc > 0 ? -1 : 1), 0, (int)fOpts.size() - 1);
  fAcc = 0;
  if (to != i) {
    choose(fOpts[(size_t)to].first, true);
    if (onPick) onPick(fValue);
  }
  return true;
}

SkPoint ChoiceStrip::placeOf(const std::string& v) const {
  const SkRect w = winRect();
  for (size_t i = 0; i < fOpts.size(); ++i) if (fOpts[i].first == v) { const SkRect r = cell(std::min((int)i, (int)fW.size() - 1)); return {w.left() + r.centerX(), w.top() + r.centerY()}; }
  return w.center();
}

}  // namespace fn::dev
