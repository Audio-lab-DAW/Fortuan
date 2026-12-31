// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Settings > System > Pointer (os/input.h): the picture of the acceleration, with four dots to drag for one's own; and the lists of
// keyboards and places, read from the system's own files.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "core/pointers.h"
#include "core/ui/materials.h"
#include "core/ui/widgets.h"
#include "frame/settings.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRRect.h"
#include "include/core/SkPathBuilder.h"
#include "mixer/mixer_look.h"
#include "os/input.h"
#include "os/radio.h"
#include "yoga/Yoga.h"

namespace fn::os {
using namespace ui;
using frame::Json;

namespace {
constexpr double kMostV = 2.6;     // the right edge: 260 mm a second
constexpr double kMostGain = 3.2;  // the upper edge

const char* ownId(int i) {
  static const char* const ids[FN_OWN_POINTS] = {"sys.own1", "sys.own2", "sys.own3", "sys.own4"};
  return ids[i];
}

class AccelView : public View {
 public:
  explicit AccelView(frame::Prefs& p) : fP(p) {
    height(150);
    clips = true;
    fObs = p.observe([this](const std::string& id) { if (id.rfind("sys.", 0) == 0) invalidate(); });
  }
  ~AccelView() override { fP.unobserve(fObs); }
  std::string describe() const override { return "Acceleration"; }

  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const float r = std::min(5.f, t.radiusL);
    drawWell(c, t, SkRRect::MakeRectXY(bounds(), r, r), t.well);
    SkPaint p;
    p.setAntiAlias(true);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1);
    p.setColor(withAlpha(t.lab, 0.12f));
    for (int g = 1; g <= 3; ++g) c->drawLine(at(0, g), at(kMostV, g), p);
    const std::string kind = fP.text("sys.accelKind"), live = fP.text("sys.accelLive");
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeJoin(SkPaint::kRound_Join);
    if (live != "same" && live != kind) {
      p.setStrokeWidth(1.5f);
      p.setColor(withAlpha(t.lab, 0.5f));
      c->drawPath(curve(accelOf(live)), p);
    }
    p.setStrokeWidth(2.5f);
    p.setColor(t.accent);
    c->drawPath(curve(accelOf(kind)), p);
    if (own())
      for (int i = 0; i < FN_OWN_POINTS; ++i) {
        SkPaint d;
        d.setAntiAlias(true);
        d.setColor(i == fDrag || i == fHot ? t.ink : t.accent);
        c->drawCircle(at(i * FN_OWN_STEP, fP.number(ownId(i))), i == fDrag || i == fHot ? 6.5f : 5, d);
      }
    const SkRect b = bounds();
    auto right = [&](const std::string& say, float y) {
      SkFont f = x.text.ui();
      f.setSize(t.fs1);
      const float w = f.measureText(say.data(), say.size(), SkTextEncoding::kUTF8);
      lookText(c, x, say, b.right() - 12 - w, y, t.fs1, t.mut, w + 2);
    };
    lookText(c, x, "Slow finger", b.left() + 12, b.bottom() - 8, t.fs1, t.mut, 200);
    lookText(c, x, "Pointer goes further", b.left() + 12, b.top() + 18, t.fs1, t.mut, 200);
    right("Quick finger", b.bottom() - 8);
    if (live != "same" && live != kind) right("Grey: while Live is on", b.top() + 18);
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (!own()) return false;
    if (e.kind == PointerEvent::Move && fDrag < 0) {
      const int h = dotAt(p);
      if (h != fHot) { fHot = h; cursor = h >= 0 ? Cursor::SizeV : Cursor::Arrow; invalidate(); }
      return false;
    }
    if (e.kind == PointerEvent::Leave) { fHot = -1; invalidate(); return false; }
    if (e.kind == PointerEvent::Down) {
      fDrag = dotAt(p);
      if (fDrag < 0) return false;
      if (e.button == 1 || e.clicks == 2) { fP.reset(ownId(std::exchange(fDrag, -1))); return true; }
    }
    if (fDrag >= 0) {
      const SkRect a = room();
      fP.set(ownId(fDrag), Json(std::clamp(std::round((a.bottom() - p.y()) / a.height() * kMostGain * 20) / 20, 0.2, 3.0)));
    }
    if (e.kind == PointerEvent::Up) { fDrag = -1; invalidate(); }
    return true;
  }

 private:
  bool own() const { return fP.text("sys.accelKind") == "own" || fP.text("sys.accelLive") == "own"; }
  SkRect room() const { return bounds().makeInset(12, 26); }
  SkPoint at(double v, double gain) const {
    const SkRect a = room();
    return {a.left() + (float)(v / kMostV) * a.width(), a.bottom() - (float)(std::min(gain, kMostGain) / kMostGain) * a.height()};
  }
  SkPath curve(uint32_t kind) const {
    float o[FN_OWN_POINTS];
    for (int i = 0; i < FN_OWN_POINTS; ++i) o[i] = (float)fP.number(ownId(i));
    SkPathBuilder b;
    for (int i = 0; i <= 130; ++i) {
      const double v = kMostV * i / 130;
      if (i) b.lineTo(at(v, fnAccel(kind, o, v))); else b.moveTo(at(v, fnAccel(kind, o, v)));
    }
    return b.detach();
  }
  int dotAt(SkPoint p) const {
    for (int i = 0; i < FN_OWN_POINTS; ++i) if (SkPoint::Distance(p, at(i * FN_OWN_STEP, fP.number(ownId(i)))) < 14) return i;
    return -1;
  }
  frame::Prefs& fP;
  int fObs = 0, fDrag = -1, fHot = -1;
};

// The chosen pointer in every shape, on dark, on light and on a clip's colour
class LookView : public View {
 public:
  explicit LookView(frame::Prefs& p) : fP(p) {
    height(150);
    clips = true;
    fObs = p.observe([this](const std::string& id) { if (id.rfind("sys.look", 0) == 0 || id == "sys.pointer") invalidate(); });
  }
  ~LookView() override { fP.unobserve(fObs); }
  std::string describe() const override { return "Pointer look"; }

  void paint(SkCanvas* c, const Ctx& x) override {
    static const Cursor shapes[] = {Cursor::Arrow, Cursor::Point, Cursor::Text, Cursor::SizeH, Cursor::Grab};
    static const SkColor grounds[] = {0xff101114, 0xfff2f2f0, 0xff3f8f6a};  // colour: grounds to try the pointer on
    const Theme& t = x.th;
    const float r = std::min(5.f, t.radiusL), w = bounds().width() / 3;
    c->clipRRect(SkRRect::MakeRectXY(bounds(), r, r), true);
    auto n = [this](const char* id) { return std::atoi(fP.text(id).c_str()); };
    PointerLook l;
    l.look = n("sys.look");
    l.colour = n("sys.lookColour");
    l.edge = n("sys.lookEdge");
    l.see = n("sys.lookSee");
    const float big = std::clamp(n("sys.pointer"), 100, 300) / 100.f, px = c->getTotalMatrix().getScaleX();
    for (int g = 0; g < 3; ++g) {
      SkPaint p;
      p.setColor(grounds[g]);
      c->drawRect(SkRect::MakeXYWH(g * w, 0, w + 1, bounds().height()), p);
    }
    if (!l.look) { lookText(c, x, "System's own pointer", 12, bounds().height() / 2 + 4, t.fs1, SK_ColorWHITE, w - 20); return; }
    for (int g = 0; g < 3; ++g)
      for (int i = 0; i < 5; ++i) {  // the arrow large, the others under it
        const float k = i ? 1 : big;
        l.see = i ? 0 : n("sys.lookSee");
        std::vector<uint32_t> bits;
        int side = 0;
        float hx = 0, hy = 0;
        if (!pointerPicture(l, shapes[i], k * px, bits, side, hx, hy)) continue;
        const SkPixmap pm(SkImageInfo::Make(side, side, kRGBA_8888_SkColorType, kPremul_SkAlphaType), bits.data(), (size_t)side * 4);
        const SkPoint at = i ? SkPoint{g * w + w * (i - 0.5f) / 4, 118} : SkPoint{g * w + w / 2 - 12 * k, 48 - 14 * k};
        const float s = side / px, dx = i ? s / 2 : hx * k, dy = i ? s / 2 : hy * k;
        c->drawImageRect(SkImages::RasterFromPixmapCopy(pm), SkRect::MakeXYWH(at.x() - dx, at.y() - dy, s, s), SkSamplingOptions(SkFilterMode::kLinear));
      }
  }

 private:
  frame::Prefs& fP;
  int fObs = 0;
};

// "us|English" for every keyboard X knows, a Mac's own of a country under it as "ch:fr_mac|French (Switzerland, Macintosh)"
std::vector<std::string> keyboards() {
  std::ifstream f("/usr/share/X11/xkb/rules/evdev.lst");
  std::vector<std::pair<std::string, std::string>> v;  // name, value
  std::string part;
  for (std::string l; std::getline(f, l);) {
    if (l.rfind("! ", 0) == 0) { part = l.substr(2); continue; }
    std::istringstream in(l);
    std::string id, rest;
    in >> id;
    std::getline(in >> std::ws, rest);
    if (id.empty() || rest.empty()) continue;
    // plain "English", first in the list (Ilja, 28 Dec 2026): these are the letters on every English Mac keyboard but the British one
    if (part == "layout" && id == "us") { v.push_back({" English", id}); continue; }
    if (part == "layout" && id != "custom") v.push_back({rest, id});
    if (part == "variant" && rest.find("Macintosh") != std::string::npos)  // "  mac  de: German (Macintosh)"
      if (const size_t c = rest.find(": "); c != std::string::npos) v.push_back({rest.substr(c + 2), rest.substr(0, c) + ":" + id});
  }
  std::sort(v.begin(), v.end());
  std::vector<std::string> o;
  for (auto& [name, id] : v) o.push_back(id + "|" + (name[0] == ' ' ? name.substr(1) : name));
  return o;
}
// "Europe/Brussels|Brussels"; the same name twice keeps its part of the world behind it
std::vector<std::string> places() {
  std::ifstream f("/usr/share/zoneinfo/zone.tab");
  std::vector<std::pair<std::string, std::string>> v;
  for (std::string l; std::getline(f, l);) {
    if (l.empty() || l[0] == '#') continue;
    std::istringstream in(l);
    std::string land, where, zone;
    in >> land >> where >> zone;
    if (zone.empty()) continue;
    std::string name = zone.substr(zone.rfind('/') + 1);
    std::replace(name.begin(), name.end(), '_', ' ');
    v.push_back({name, zone});
  }
  std::sort(v.begin(), v.end());
  std::vector<std::string> o;
  for (auto& [name, zone] : v) o.push_back(zone + "|" + name);
  return o;
}
}  // namespace

void addInputPage(View* page, frame::Prefs& p, Input& in) {
  const auto& tabs = frame::settingsSchema();
  for (size_t i = 0; i < tabs.size(); ++i) {
    if (tabs[i].id != "system") continue;
    const double at = p.run["settings.page." + std::to_string(i)];  // in the order of subDefs (settings_visual.cpp)
    if (at == 0) page->add<AccelView>(p);
    if (at == 1) page->add<LookView>(p);
    if (at == 3) addRadioPage(page, in.radio());
  }
}
void fillInputLists() {
  if (auto k = keyboards(); !k.empty()) frame::settingChoices()["sys.layout"] = std::move(k);
  if (auto z = places(); !z.empty()) frame::settingChoices()["sys.zone"] = std::move(z);
}

}  // namespace fn::os
