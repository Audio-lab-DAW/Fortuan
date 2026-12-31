// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the Outputs window (os/outputs.h; docs/native-ui/own-system-outputs.md). Ilja's picks, 27 Dec
// 2026: channel strips with the Mixer's Column faders, points on a curve, a notch filter against feedback with one press, DIM
// large and red, the other buttons for all outputs as pictures only, everything that explains behind the question mark.
// Levels and the spectrum move only while an output plays.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/draw_util.h"
#include "core/app_core.h"
#include "core/room_fix.h"
#include "core/sound_cards.h"
#include "core/sound_page.h"
#include "core/ui/face_button.h"
#include "core/ui/materials.h"
#include "core/ui/menu_icons.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/utils/SkParsePath.h"
#include "mixer/fader_looks.h"
#include "os/dim_button.h"
#include "os/outputs.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"

namespace fn::os {
using namespace ui;

namespace {
constexpr float kStripW = 88, kTall = 452, kCurveW = 560, kMostDb = 18;

// ---- pictures of this window, 16 x 16 as those of the menus
Glyph sign(const char* name) {
  static std::map<std::string, SkPath> all;
  if (all.empty())
    for (const auto& [n, d] : std::initializer_list<std::pair<const char*, const char*>>{
             {"laptop", "M3.2 3.4H12.8V10.4H3.2ZM1.6 12.8H14.4"},
             {"web", "M2.200 8a5.800 5.800 0 1 0 11.600 0a5.800 5.800 0 1 0 -11.600 0M2.200 8H13.800M8 2.200C5 5 5 11 8 13.800M8 2.200C11 5 11 11 8 13.800"},
             {"into", "M2 8H13M9.600 4.600L13 8L9.600 11.400"},
             {"card", "M1.8 4.2H14.2V11.8H1.8ZM3.7 8a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0M8 8a1.1 1.1 0 1 0 2.2 0a1.1 1.1 0 1 0 -2.2 0M12.2 6.4V9.6"},
             {"dim", "M1.6 6V10H4L7.4 13V3L4 6ZM11.8 4V11.4M9.6 9.2L11.8 11.4L14 9.2"},
             {"mono", "M2.4 8a5.6 5.6 0 1 0 11.2 0a5.6 5.6 0 1 0 -11.2 0M6.7 8a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0"},
             {"stereo", "M1.4 8a4.2 4.2 0 1 0 8.4 0a4.2 4.2 0 1 0 -8.4 0M6.2 8a4.2 4.2 0 1 0 8.4 0a4.2 4.2 0 1 0 -8.4 0"},
             {"dots", "M3 8h.01M8 8h.01M13 8h.01"},
             {"help", "M5.4 5.8a2.6 2.6 0 1 1 3.7 2.4c-.8.4-1.1.8-1.1 1.7M8 12.6v.01"},
             {"room", "M2 13.4V5.8L8 2L14 5.8V13.4ZM6.6 6.8a1.4 1.4 0 1 0 2.8 0a1.4 1.4 0 1 0 -2.8 0M5 11.8q3-4 6 0"},
             {"mic", "M8 2a2 2 0 0 1 2 2V7.200a2 2 0 0 1 -4 0V4A2 2 0 0 1 8 2M4 7.2a4 4 0 0 0 8 0M8 11.2V14M5.600 14H10.4"},
             {"low", "M1.6 4H5.4C8.600 4 7.4 10.4 10.8 10.4H14.4"},
             {"bell", "M1.6 11.400C6.4 11.4 5 4.2 8 4.2S9.6 11.4 14.4 11.4"},
             {"high", "M1.6 10.4H5.2C8.600 10.4 7.400 4 10.600 4H14.4"},
             {"notch", "M1.6 4.6H5.800L8 13L10.200 4.6H14.4"},
             {"shield", "M8 2L13.200 4V8C13.200 11.200 10.800 13.200 8 14C5.200 13.200 2.800 11.200 2.800 8V4Z"},
             {"unlock", "M4.5 7.5H11.5V13H4.5ZM6 7.5V5a2 2 0 0 1 3.800 -.8"},
             {"home", "M2.400 7.600L8 2.400L13.600 7.600M4 6.600V13.600H12V6.600"}}) {
      if (auto p = SkParsePath::FromSVGString(d)) all[n] = *p;
    }
  Glyph g;
  if (const auto it = all.find(name); it != all.end()) g.path = &it->second; else g = glyphNamed(name);
  return g;
}
class SignButton : public FaceButton {  // a FaceButton with one of these
 public:
  SignButton(const char* pic, const std::string& text, std::function<void()> click, const std::string& name = "") : FaceButton(Key, "plus", text, std::move(click), 0, name), fPic(pic) {}
  void setPic(const char* p) { if (std::string(p) != fPic) { fPic = p; invalidate(); } }

 protected:
  void picture(SkCanvas* c, SkPoint centre, SkColor col) override { drawGlyph(c, sign(fPic.c_str()), centre, col, 15); }

 private:
  std::string fPic;
};

class TopButton : public SignButton {  // at the top of Fortuan: red while DIM is on
 public:
  using SignButton::SignButton;
  void paint(SkCanvas* c, const Ctx& x) override {
    if (!fOn) { SignButton::paint(c, x); return; }
    c->drawRRect(SkRRect::MakeRectXY(bounds(), ctlCorner(3), ctlCorner(3)), fillP(x.th.rec));
    picture(c, {bounds().left() + 14, bounds().centerY()}, SK_ColorWHITE);
  }
};

class SwitchButton : public Button {  // a picture, a word and a small switch: on or off (Ilja's pick SW1, 28 Dec 2026)
 public:
  SwitchButton(const char* pic, const std::string& text, float wide, std::function<void()> click) : Button("", std::move(click)), fPic(pic), fText(text) {
    fLabel->setHidden(true);
    padding(0);
    width(wide).height(26).shrink(0);
    glows = false;
  }
  std::string describe() const override { return fText; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const SkRect b = bounds();
    const float rad = ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(b, rad, rad), fillP(hovered() ? mix(t.ink, t.strip, .07f) : t.strip));
    drawGlyph(c, sign(fPic), {b.left() + 16, b.centerY()}, fOn ? t.ink : t.lab, 15);
    textAt(c, x, fText, b.left() + 29, b.centerY() + 4.3f, 12, fOn ? t.ink : t.lab);
    const SkRect s = SkRect::MakeXYWH(b.right() - 34, b.centerY() - 7, 26, 14);
    c->drawRRect(SkRRect::MakeRectXY(s, 7, 7), fillP(fOn ? t.accentFill : t.display));
    if (!fOn) c->drawRRect(SkRRect::MakeRectXY(s.makeInset(.5f, .5f), 6.5f, 6.5f), lineP(t.mut));
    c->drawCircle(fOn ? s.right() - 7 : s.left() + 7, s.centerY(), fOn ? 5 : 4, fillP(fOn ? SK_ColorWHITE : t.lab));
  }

 private:
  const char* fPic;
  std::string fText;
};

float pos(double db) { return db <= Outputs::kLow + .2 ? 0.f : (float)std::sqrt(std::pow(10, db / 20)); }  // the Mixer's scale, 0 dB at the top: an output only gets quieter
double dbAt(float p) { return p <= .053f ? Outputs::kLow : 40 * std::log10(std::min(p, 1.f)); }
std::string dbText(double db) { if (db <= Outputs::kLow + .2) return "Off"; char t[24]; std::snprintf(t, sizeof t, "%.1f dB", std::abs(db) < .05 ? 0.0 : db); return t; }
std::string hzText(double f) { char t[24]; std::snprintf(t, sizeof t, f < 1000 ? "%.0f Hz" : "%.1f kHz", f < 1000 ? f : f / 1000); return t; }
const char* pictureOf(const Output& o) { return o.web ? "web" : o.usb ? "card" : o.mac || o.name == "Speakers" ? "laptop" : "phones"; }

// ------------------------------------------------------------------------------------------------- one output
class Strip : public View {
 public:
  Strip(Outputs& o, std::string id, std::function<void(const std::string&)> pick, std::function<void(const std::string&, SkPoint)> menu)
      : fO(o), fId(std::move(id)), fPick(std::move(pick)), fMenu(std::move(menu)) {
    width(kStripW).height(kTall);
    paintsOverMeters = true;
    fMeter = add<MeterView>(MeterView::StereoBar);
    fMeter->mixer = true;
    fMute = add<SignButton>("speaker", "", [this] { fO.setMuted(fId, !fO.muted(fId)); }, "Mute");
  }
  const std::string& id() const { return fId; }
  std::string describe() const override { const Output* o = fO.of(fId); return (o && o->web ? "source " : "output ") + (o ? o->name : fId); }
  bool chosen = false;
  void sync() {
    fMute->setOn(fO.muted(fId));
    fMute->setPic(fO.muted(fId) ? "mute" : "speaker");
    fMute->tip = fO.muted(fId) ? "Sound back on" : fId == Outputs::kWeb ? "Mute web" : "Mute this output";
    invalidate();
  }
  void level(const Outputs::Heard& h) {
    const Output* o = fO.of(fId);
    const double g = !o || fO.quiet() || o->db <= Outputs::kLow + .2 ? 0 : std::pow(10, o->db / 20);
    const float l = std::sqrt((float)(h.l * g)), r = std::sqrt((float)(h.r * g));
    if (l == fL && r == fR) return;
    fL = l; fR = r;
    fMeter->setAverage(l, r);
    fMeter->setLevel(l, r);
  }
  void laidOut() override {
    const float top = kTop, h = kTall - top - 58;
    fMeter->placeNow(SkRect::MakeXYWH(kMid - 12, top, 24, h));
    fMute->placeNow(SkRect::MakeXYWH(6, kTall - 30, kStripW - 12, 24));
  }
  void themeChanged() override { fSet = false; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Output* o = fO.of(fId);
    if (!o) return;
    const Theme& t = x.th;
    if (!fSet) { fMeter->setLook(11, 0, 0, MeterView::Column); fMeter->setColumn(t.accent, 0, 1); fSet = true; }
    const SkRect b = bounds();
    const float rad = ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(b, rad, rad), fillP(chosen ? mix(t.accent, t.strip, .16f) : t.strip));
    SkPaint e = lineP(chosen ? t.accent : t.line);
    e.setAntiAlias(true);
    c->drawRRect(SkRRect::MakeRectXY(b.makeInset(.5f, .5f), rad, rad), e);
    drawGlyph(c, sign(pictureOf(*o)), {b.centerX(), 17}, t.lab, 18);
    if (o->now) c->drawCircle(b.right() - 10, 11, 2.5f, fillP(t.ok));  // what plays goes here
    std::string n = o->name;
    while (n.size() > 4 && textW(x, n, 11.5f) > kStripW - 12) n = utf8::cut(n, n.size() - (n.size() > 5 && n.compare(n.size() - 3, 3, "\u2026") == 0 ? 4 : 1)) + "\u2026";
    textAt(c, x, n, b.centerX() - textW(x, n, 11.5f) / 2, 41, 11.5f, t.ink, false, chosen);
    // its curve, small
    const SkRect m = SkRect::MakeXYWH(7, 49, kStripW - 14, 24);
    if (o->web) drawGlyph(c, sign("into"), {m.centerX(), m.centerY()}, t.mut, 16);  // it goes into the outputs beside it
    else c->drawRect(m, fillP(t.display));
    if (o->eq) {
      const Curve& k = fO.curve(fId);
      SkPathBuilder w;
      for (int i = 0; i <= 24; ++i) {
        const float px = m.left() + m.width() * (float)i / 24, py = m.centerY() - (float)std::clamp(k.db(20 * std::pow(1000, i / 24.0)), -12.0, 12.0);
        i ? w.lineTo(px, py) : w.moveTo(px, py);
      }
      SkPaint p = lineP(k.on ? t.accent : t.mut, 1.3f);
      p.setAntiAlias(true);
      c->drawPath(w.detach(), p);
    }
    const SkRect f = lane();
    for (int d : {0, -6, -12, -18, -24, -40}) {
      const float y = std::round(f.bottom() - pos(d) * f.height());
      c->drawRect(SkRect::MakeXYWH(kMid + 14, y - .5f, 6, 1), fillP(t.mut));
      textAt(c, x, std::to_string(-d), kMid + 23, y + 3, 9, d ? t.mut : t.ink);
    }
    paintColumnGround(c, kColumn, false, kMid, f.top(), f.bottom(), f.bottom() - pos(o->db) * f.height(), inks(t));
    const std::string v = dbText(o->db);
    textAt(c, x, v, b.centerX() - textW(x, v, 11) / 2, kTall - 38, 11, t.ink);
  }
  void paintOver(SkCanvas* c, const Ctx& x) override {
    if (const Output* o = fO.of(fId)) paintColumnSign(c, kColumn, kMid, lane().bottom() - pos(o->db) * lane().height(), inks(x.th));
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    const Output* o = fO.of(fId);
    if (!o) return false;
    if (e.kind == PointerEvent::Down) {
      fPick(fId);
      if (e.button == 1) { const SkRect r = winRect(); fMenu(fId, {r.left() + p.x(), r.top() + p.y()}); return true; }
      if (e.button) return false;
      const float y = lane().bottom() - pos(o->db) * lane().height();
      fDrag = p.y() > lane().top() - 12 && p.y() < lane().bottom() + 12;
      // from where it stands: a click beside the fader must not make it jump louder
      fOff = y - p.y();
      return true;
    }
    if (e.kind == PointerEvent::Move && fDrag) {
      const double db = dbAt((lane().bottom() - p.y() - fOff) / lane().height());
      if (std::abs(db - o->db) > .02) fO.setVolume(fId, db);
      return true;
    }
    if (e.kind == PointerEvent::Up) { fDrag = false; return true; }
    return false;
  }
  bool scroll(const ScrollEvent& e, SkPoint) override {
    const Output* o = fO.of(fId);
    if (!o || e.momentum) return true;
    fO.setVolume(fId, std::max(o->db, -40.0) + std::clamp((double)e.dy * (e.precise ? .06 : 1), -1.5, 1.5));
    return true;
  }
  Cursor cursorAt(SkPoint p, uint32_t) const override { return p.y() > lane().top() - 12 && p.y() < lane().bottom() + 12 ? Cursor::SizeV : Cursor::Arrow; }
  bool dragsLayer(SkPoint) const override { return false; }
  std::string helpAt(SkPoint, SkRect*) const override { const Output* o = fO.of(fId); if (o && o->web) return "Volume of web's sound. It never gets into a song"; return o ? o->name + (o->now ? ". Plays now" : "") + (o->eq ? "" : ". This card works without equalizer") : ""; }

 private:
  static constexpr float kMid = 37, kTop = 90;
  SkRect lane() const { return SkRect::MakeXYWH(kMid - 12, kTop, 24, kTall - kTop - 58); }
  static ColumnInks inks(const Theme& t) { return {t.display, t.mut, t.ink, t.light ? t.accent : t.ink, t.strip, t.display, t.accent, t.panel}; }
  Outputs& fO;
  std::string fId;
  std::function<void(const std::string&)> fPick;
  std::function<void(const std::string&, SkPoint)> fMenu;
  MeterView* fMeter = nullptr;
  SignButton* fMute = nullptr;
  bool fSet = false, fDrag = false;
  float fOff = 0, fL = -1, fR = -1;
};

// ------------------------------------------------------------------------------------------------- the curve
class CurveView : public View {
 public:
  explicit CurveView(Outputs& o) : fO(o) { width(kCurveW).height(kH); clips = true; }
  static constexpr float kH = 376;
  std::string id;
  int sel = 0;
  std::function<void()> onPick;
  std::string describe() const override { return "equalizer curve"; }
  double ringing() const { return fRing; }
  bool usable() const { const Output* o = fO.of(id); return o && o->eq; }

  float X(double hz) const { return bounds().width() * (float)(std::log10(hz / 20) / 3); }
  float Y(double db) const { return bounds().centerY() - (float)(db / kMostDb) * bounds().height() / 2; }
  double hzAt(float x) const { return 20 * std::pow(1000, std::clamp(x / bounds().width(), 0.f, 1.f)); }
  double dbAtY(float y) const { return std::clamp((double)(bounds().centerY() - y) / (bounds().height() / 2) * kMostDb, -kMostDb + .0, (double)kMostDb); }

  void show(const std::vector<float>& db, double binHz) {  // the spectrum: one height every 4 points
    std::vector<float> v((size_t)(kCurveW / 4) + 1);
    for (size_t i = 0; i < v.size(); ++i) {
      const int a = std::max(1, (int)(hzAt((float)i * 4 - 2) / binHz)), b = std::max(a, (int)(hzAt((float)i * 4 + 2) / binHz));
      float m = -140;
      for (int k = a; k <= b && k < (int)db.size(); ++k) m = std::max(m, db[(size_t)k]);
      const float now = std::clamp((m + 96) / 90, 0.f, 1.f);
      v[i] = std::max(now, i < fSpec.size() ? fSpec[i] - .05f : 0.f);
    }
    fSpec = std::move(v);
    invalidate();
  }
  void rest() { if (!fSpec.empty() || fRing > 0) { fSpec.clear(); fRing = 0; invalidate(); } }
  void ring(double hz, double now) {  // 0 = nothing heard this time: the button stays a moment, so that it can be pressed
    if (hz > 0) { fRingT = now; if (fRing != hz) { fRing = hz; invalidate(); } }
    else if (fRing > 0 && now - fRingT > 2.5) { fRing = 0; invalidate(); }
  }
  void cut() {
    if (fRing <= 0) return;
    if (!fO.notch(id, fRing) && window()) window()->notify("No more than 8 notch filters", 2);
    fRing = 0;
    invalidate();
  }

  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const SkRect b = bounds();
    fTags.clear();
    fCut = SkRect::MakeEmpty();
    c->drawRect(b, fillP(t.display));
    for (int hz : {50, 100, 200, 500, 1000, 2000, 5000, 10000}) {
      const float px = std::round(X(hz));
      c->drawRect(SkRect::MakeXYWH(px, 0, 1, b.height()), fillP(withAlpha(t.ink, .06f)));
      textAt(c, x, hz < 1000 ? std::to_string(hz) : std::to_string(hz / 1000) + "k", px + 4, b.bottom() - 6, 10, t.mut);
    }
    for (int d : {-12, -6, 0, 6, 12}) {
      const float py = std::round(Y(d));
      c->drawRect(SkRect::MakeXYWH(0, py, b.width(), 1), fillP(withAlpha(t.ink, d ? .06f : .16f)));
      textAt(c, x, (d > 0 ? "+" : "") + std::to_string(d), 5, py - 4, 10, t.mut);
    }
    if (!usable()) {
      const std::string s = "This sound card works without equalizer";
      textAt(c, x, s, b.centerX() - textW(x, s, 13) / 2, b.centerY() - 14, 13, t.lab);
      return;
    }
    if (!fSpec.empty()) {
      SkPathBuilder w;
      w.moveTo(0, b.bottom());
      for (size_t i = 0; i < fSpec.size(); ++i) w.lineTo((float)i * 4, b.bottom() - fSpec[i] * b.height() * .92f);
      w.lineTo(b.right(), b.bottom());
      w.close();
      c->drawPath(w.detach(), fillP(withAlpha(t.accent, .2f)));
    }
    const Curve& k = fO.curve(id);
    const bool shut = fO.locked();
    SkPathBuilder w;
    for (float px = 0; px <= b.width() + 1; px += 2) { const float py = Y(std::clamp(k.db(hzAt(px)), -30.0, 30.0)); px > 0 ? w.lineTo(px, py) : w.moveTo(px, py); }
    const SkPath line = w.snapshot();
    w.lineTo(b.width() + 1, Y(0));
    w.lineTo(0, Y(0));
    w.close();
    const SkColor col = !k.on || shut ? t.lab : t.accent;
    c->drawPath(w.detach(), fillP(withAlpha(col, .1f)));
    SkPaint p = lineP(col, 2);
    p.setAntiAlias(true);
    c->drawPath(line, p);
    for (size_t i = 0; i < k.points.size(); ++i) {
      const SkPoint m{X(k.points[i].f), Y(k.points[i].g)};
      const bool now = (int)i == sel;
      c->drawCircle(m, now ? 9 : 8, fillP(!k.on || shut ? t.mut : now ? t.ink : t.accent));
      const std::string n = std::to_string(i + 1);
      textAt(c, x, n, m.x() - textW(x, n, 10.5f) / 2, m.y() + 3.8f, 10.5f, !k.on || shut ? t.display : now ? t.display : t.onAccent, false, true);
    }
    float below = 8;
    for (size_t i = 0; i < k.notches.size(); ++i) {  // a tag for each notch filter: a click takes it away
      const std::string n = hzText(k.notches[i].f);
      const float wide = textW(x, n, 10.5f) + 38, at = std::clamp(X(k.notches[i].f) - wide / 2, 4.f, b.width() - wide - 4);
      SkRect r = SkRect::MakeXYWH(at, below, wide, 20);
      for (const SkRect& o : fTags) if (SkRect::Intersects(o.makeOutset(3, 0), r)) r.offsetTo(at, std::max(r.top(), o.bottom() + 3));
      face(c, x, r, t.strip);
      drawGlyph(c, sign("notch"), {r.left() + 11, r.centerY()}, t.lab, 12);
      textAt(c, x, n, r.left() + 21, r.centerY() + 3.8f, 10.5f, t.ink);
      drawGlyph(c, glyphNamed("cross"), {r.right() - 9, r.centerY()}, t.mut, 9);
      fTags.push_back(r);
    }
    if (fRing > 0) {
      const float px = X(fRing), top = 84;
      SkPathBuilder s;
      s.moveTo(px - 24, b.bottom());
      s.quadTo(px - 5, b.bottom() - 40, px, top);
      s.quadTo(px + 5, b.bottom() - 40, px + 24, b.bottom());
      s.close();
      c->drawPath(s.detach(), fillP(withAlpha(t.rec, .85f)));
      const std::string n = "Notch " + hzText(fRing);
      const float wide = textW(x, n, 13) + 46;
      fCut = SkRect::MakeXYWH(std::clamp(px - wide / 2, 6.f, b.width() - wide - 6), top - 38, wide, 32);
      face(c, x, fCut, t.rec);
      drawGlyph(c, sign("notch"), {fCut.left() + 18, fCut.centerY()}, SK_ColorWHITE, 17);
      textAt(c, x, n, fCut.left() + 33, fCut.centerY() + 4.6f, 13, SK_ColorWHITE, false, true);
    }
    fLock = SkRect::MakeEmpty();
    if (fO.live()) {
      fLock = SkRect::MakeXYWH(b.right() - 34, 8, 26, 26);
      face(c, x, fLock, shut ? t.accentFill : t.strip);
      drawGlyph(c, sign(shut ? "lock" : "unlock"), {fLock.centerX(), fLock.centerY()}, shut ? t.onAccent : t.ink, 15);
    }
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (!usable()) return false;
    if (e.kind == PointerEvent::Down && e.button == 0) {
      if (fCut.contains(p.x(), p.y())) { cut(); return true; }
      if (fLock.contains(p.x(), p.y())) { fO.unlock(fO.locked()); return true; }
      Curve k = fO.curve(id);
      for (size_t i = 0; i < fTags.size() && i < k.notches.size(); ++i) if (fTags[i].contains(p.x(), p.y())) {
        if (fO.locked()) return refuse();
        k.notches.erase(k.notches.begin() + (long)i);
        fO.setCurve(id, k);
        return true;
      }
      focus();
      const int hit = at(p);
      if (fO.locked()) return refuse();
      if (hit >= 0) { sel = hit; fDrag = true; fOff = {X(k.points[(size_t)hit].f) - p.x(), Y(k.points[(size_t)hit].g) - p.y()}; }
      else if (e.clicks == 2 && k.points.size() < Outputs::kMostPoints) {
        k.points.push_back({'b', hzAt(p.x()), std::round(dbAtY(p.y()) * 10) / 10, 1});
        k.on = true;
        sel = (int)k.points.size() - 1;
        fDrag = true;
        fOff = {0, 0};
        fO.setCurve(id, k);
      }
      if (onPick) onPick();
      invalidate();
      return true;
    }
    if (e.kind == PointerEvent::Move && fDrag) {
      Curve k = fO.curve(id);
      if (sel < 0 || sel >= (int)k.points.size()) return true;
      EqPoint& q = k.points[(size_t)sel];
      q.f = hzAt(p.x() + fOff.x());
      q.g = std::round(dbAtY(p.y() + fOff.y()) * 10) / 10;
      if (std::abs(q.g) < .35) q.g = 0;
      fMoved = true;
      fO.setCurve(id, k, false);
      return true;
    }
    if (e.kind == PointerEvent::Up) { if (fDrag && fMoved) fO.setCurve(id, fO.curve(id)); fDrag = fMoved = false; return true; }
    return false;
  }
  bool scroll(const ScrollEvent& e, SkPoint p) override {
    if (!usable() || e.momentum || fO.locked()) return true;
    Curve k = fO.curve(id);
    const int i = at(p) >= 0 ? at(p) : sel;
    if (i < 0 || i >= (int)k.points.size()) return true;
    sel = i;
    k.points[(size_t)i].q = std::clamp(k.points[(size_t)i].q * std::exp((e.precise ? .01 : .12) * (double)e.dy), .2, 16.0);
    fO.setCurve(id, k);
    if (onPick) onPick();
    return true;
  }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.key != Key::Delete && e.key != Key::Backspace) return false;
    remove();
    return true;
  }
  void remove() {
    Curve k = fO.curve(id);
    if (fO.locked() || sel < 0 || sel >= (int)k.points.size()) return;
    k.points.erase(k.points.begin() + sel);
    sel = std::max(0, sel - 1);
    fO.setCurve(id, k);
    if (onPick) onPick();
  }
  Cursor cursorAt(SkPoint p, uint32_t) const override {
    if (fCut.contains(p.x(), p.y()) || fLock.contains(p.x(), p.y())) return Cursor::Point;
    for (const SkRect& r : fTags) if (r.contains(p.x(), p.y())) return Cursor::Point;
    return at(p) >= 0 && !fO.locked() ? Cursor::Grab : Cursor::Arrow;
  }
  bool dragsLayer(SkPoint) const override { return false; }
  std::string helpAt(SkPoint p, SkRect*) const override {
    if (fLock.contains(p.x(), p.y())) return fO.locked() ? "Curves are locked while Live is on. Click to unlock" : "Lock curves again";
    if (fCut.contains(p.x(), p.y())) return "Notch filter at this frequency";
    for (const SkRect& r : fTags) if (r.contains(p.x(), p.y())) return "Notch filter. Click to remove";
    return {};
  }
  SkRect cutRect() const { return fCut; }   // tests

 private:
  bool refuse() { if (window()) window()->notify("lock", "Curves are locked while Live is on. The lock opens them", 0, {}, 3); return true; }
  static void face(SkCanvas* c, const Ctx& x, const SkRect& r, SkColor col) {
    const float rad = ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), fillP(col));
    SkPaint e = lineP(x.th.line);
    e.setAntiAlias(true);
    c->drawRRect(SkRRect::MakeRectXY(r.makeInset(.5f, .5f), rad, rad), e);
  }
  int at(SkPoint p) const {
    const Curve& k = fO.curve(id);
    int best = -1;
    float d = 16;
    for (size_t i = 0; i < k.points.size(); ++i) if (const float q = std::hypot(X(k.points[i].f) - p.x(), Y(k.points[i].g) - p.y()); q < d) { d = q; best = (int)i; }
    return best;
  }
  Outputs& fO;
  std::vector<float> fSpec;
  std::vector<SkRect> fTags;
  SkRect fCut = SkRect::MakeEmpty(), fLock = SkRect::MakeEmpty();
  double fRing = 0, fRingT = 0;
  bool fDrag = false, fMoved = false;
  SkPoint fOff{0, 0};
};

// ------------------------------------------------------------------------------------------------- the question mark
class HelpView : public View {
 public:
  HelpView() { width(kCurveW).height(kTall); }
  std::string describe() const override { return "help for outputs"; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const float rad = ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(bounds(), rad, rad), fillP(t.display));
    struct Line { const char *pic, *name, *a, *b; };
    static const Line L[] = {{"dim", "DIM", "Suddenly too loud? Press it.", "Everything drops by 20 dB at once."}, {"mute", "Mute", "Silence on every output.", ""},
                             {"mono", "Mono", "Left and right as one,", "to check your mix."},              {"curve", "Equalizer", "Drag a point. Double-click adds one,", "scrolling changes its width."},
                             {"room", "Room Correction", "Evens out a room, measured", "with a microphone."},     {"lock", "Lock", "In Live, curves are locked.", "Click lock to open them."},
                             {"shield", "Limiter", "Lights up when it holds back a peak.", ""},              {"card", "Sound Cards", "Behind three dots:", "several cards in step."}};
    for (int i = 0; i < 8; ++i) {
      const float px = 18 + (float)(i % 2) * (kCurveW / 2), py = 20 + (float)(i / 2) * 60;
      drawGlyph(c, sign(L[i].pic), {px + 9, py + 9}, t.accent, 18);
      textAt(c, x, L[i].name, px + 30, py + 9, 12.5f, t.ink, false, true);
      textAt(c, x, L[i].a, px + 30, py + 25, 11.5f, t.lab);
      textAt(c, x, L[i].b, px + 30, py + 40, 11.5f, t.lab);
    }
    c->drawRect(SkRect::MakeXYWH(18, 264, kCurveW - 36, 1), fillP(t.line));
    textAt(c, x, "Feedback", 18, 288, 12.5f, t.ink, false, true);
    auto pen = [&](SkColor col, float w = 2) { SkPaint p = lineP(col, w); p.setAntiAlias(true); p.setStrokeCap(SkPaint::kRound_Cap); p.setStrokeJoin(SkPaint::kRound_Join); return p; };
    static const char* says[3][2] = {{"A microphone hears its own", "speaker, round and round."}, {"One frequency gets louder", "and louder."}, {"A notch filter turns down", "only that frequency."}};
    for (int i = 0; i < 3; ++i) {
      const float l = 18 + (float)i * 178, y = 304;
      SkPathBuilder p;
      if (i == 0) {
        p.moveTo(l + 8, y + 26); p.lineTo(l + 18, y + 26); p.lineTo(l + 32, y + 14); p.lineTo(l + 32, y + 62); p.lineTo(l + 18, y + 50); p.lineTo(l + 8, y + 50); p.close();
        c->drawPath(p.detach(), fillP(t.accent));
        c->drawArc(SkRect::MakeXYWH(l + 22, y + 24, 28, 28), -45, 90, false, pen(t.accent));
        c->drawArc(SkRect::MakeXYWH(l + 18, y + 14, 48, 48), -45, 90, false, pen(t.accent));
        c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(l + 104, y + 12, 14, 26), 7, 7), fillP(t.ink));
        c->drawArc(SkRect::MakeXYWH(l + 98, y + 14, 26, 32), 0, 180, false, pen(t.ink));
        c->drawLine(l + 111, y + 46, l + 111, y + 56, pen(t.ink));
        c->drawLine(l + 104, y + 70, l + 24, y + 70, pen(t.rec));
        c->drawLine(l + 24, y + 70, l + 31, y + 65, pen(t.rec));
        c->drawLine(l + 24, y + 70, l + 31, y + 75, pen(t.rec));
      } else if (i == 1) {
        p.moveTo(l, y + 72); p.cubicTo(l + 20, y + 30, l + 40, y + 66, l + 66, y + 50); p.cubicTo(l + 90, y + 38, l + 120, y + 60, l + 146, y + 72);
        c->drawPath(p.detach(), pen(t.accent));
        SkPathBuilder s;
        s.moveTo(l + 66, y + 72); s.quadTo(l + 78, y + 56, l + 80, y + 6); s.quadTo(l + 82, y + 56, l + 94, y + 72); s.close();
        c->drawPath(s.detach(), fillP(t.rec));
        c->drawLine(l, y + 72, l + 146, y + 72, pen(t.mut, 1.5f));
      } else {
        p.moveTo(l, y + 26); p.lineTo(l + 62, y + 26); p.quadTo(l + 70, y + 28, l + 72, y + 64); p.quadTo(l + 74, y + 28, l + 82, y + 26); p.lineTo(l + 146, y + 26);
        c->drawPath(p.detach(), pen(t.accent));
        c->drawLine(l, y + 72, l + 146, y + 72, pen(t.mut, 1.5f));
      }
      textAt(c, x, says[i][0], l, y + 98, 11.5f, t.lab);
      textAt(c, x, says[i][1], l, y + 113, 11.5f, t.lab);
    }
  }
};

class Rule : public View {  // between sources and outputs
 public:
  Rule() { width(1).height(kTall); }
  void paint(SkCanvas* c, const Ctx& x) override { c->drawRect(bounds(), fillP(x.th.line)); }
};

class Limit : public View {  // the limiter's sign
 public:
  Limit() { width(22).height(24); tip = "Limiter: lights up when it holds back a peak"; }
  std::string describe() const override { return "limiter"; }
  void held(double db, double now) {
    if (db > .4) { fT = now; if (!fLit) { fLit = true; invalidate(); } }
    else if (fLit && now - fT > .6) { fLit = false; invalidate(); }
  }
  void paint(SkCanvas* c, const Ctx& x) override { drawGlyph(c, sign("shield"), {bounds().centerX(), bounds().centerY()}, fLit ? x.th.warn : x.th.mut, 17); }

 private:
  bool fLit = false;
  double fT = -10;
};

// ------------------------------------------------------------------------------------------------- the window
class OutputsSheet : public rest::Sheet {
 public:
  explicit OutputsSheet(System& s) : rest::Sheet("Outputs", kStripW + kCurveW + 42), fS(s), fO(s.outputs()) {
    View* top = body->add<View>();
    top->row().alignItems(1).gap(6);
    top->height(40);
    fPlaces = top->add<View>();
    fPlaces->row().alignItems(1).gap(4);
    top->add<View>()->grow();
    fDim = top->add<DimButton>([this](bool on) { fO.setDim(on); });
    top->add<View>()->width(14);
    fQuiet = top->add<SignButton>("mute", "", [this] { fO.setQuiet(!fO.quiet()); }, "Mute all outputs");
    fQuiet->tip = "Mute: silence on every output";
    fMono = top->add<SignButton>("stereo", "", [this] { fO.setMono(!fO.mono()); }, "Mono");
    fMore = top->add<SignButton>("dots", "", [this] { more(); }, "More");
    fMore->tip = "Sound cards";
    top->add<View>()->width(6);
    fAsk = top->add<SignButton>("help", "", [this] { fHelp->setHidden(!fHelp->hidden()); fEq->setHidden(!fEq->hidden()); fAsk->setOn(!fHelp->hidden()); relayout(); }, "Help for outputs");
    fAsk->tip = "What is what";
    for (SignButton* b : {fQuiet, fMono, fMore, fAsk}) b->width(32).height(28);
    View* two = body->add<View>();
    two->row().gap(12);
    fStrips = two->add<View>();
    fStrips->row().gap(6);
    fEq = two->add<View>();
    fEq->width(kCurveW).gap(8);
    fHelp = two->add<HelpView>();
    fHelp->setHidden(true);
    View* h = fEq->add<View>();
    h->row().alignItems(1).gap(6);
    fName = h->add<Label>("", 3, Label::Ink, 600);
    fName->oneLine();
    h->add<View>()->width(4);
    fOn = h->add<SwitchButton>("curve", "Equalizer", 128, [this] { edit([](Curve& c) { c.on = !c.on; }); });
    fRoom = h->add<SwitchButton>("room", "Room Correction", 174, [this] { if (fS.app.room().place()) fS.app.room().setOn(!fS.app.room().on()); else openRoomWindow(fS.app); sync(); });
    fMeasure = h->add<SignButton>("mic", "", [this] { openRoomWindow(fS.app); }, "Measure room");
    fMeasure->tip = "Measure a room, or choose one";
    fFlat = h->add<SignButton>("back", "", [this] { edit([](Curve& c) { for (EqPoint& p : c.points) p.g = 0; }); }, "Flat");
    fFlat->tip = "Flat: every point back to 0 dB";
    h->add<View>()->grow();
    fLimit = h->add<Limit>();
    fCurve = fEq->add<CurveView>(fO);
    fCurve->onPick = [this] { sync(); };
    fRow = fEq->add<View>();
    fRow->row().alignItems(1).gap(6);
    fNo = fRow->add<Label>("1", 2, Label::Ink, 600);
    fNo->width(18);
    const std::pair<const char*, const char*> kinds[] = {{"low", "Low Shelf"}, {"bell", "Bell"}, {"high", "High Shelf"}};
    for (int i = 0; i < 3; ++i) {
      fKind[i] = fRow->add<SignButton>(kinds[i].first, "", [this, i] { point([i](EqPoint& p) { p.kind = "lbh"[i]; }); }, kinds[i].second);
      fKind[i]->tip = kinds[i].second;
    }
    fRow->add<View>()->width(4);
    fHz = fRow->add<NumberField>(1000, 20, 20000, "Hz", 0);
    fHz->step = 5;
    fHz->onChange = [this](double v) { point([v](EqPoint& p) { p.f = v; }); };
    fDb = fRow->add<NumberField>(0, -kMostDb, kMostDb, "dB", 1);
    fDb->onChange = [this](double v) { point([v](EqPoint& p) { p.g = v; }); };
    fQ = fRow->add<NumberField>(1, .2, 16, "Q", 2);
    fQ->step = .05;
    fQ->onChange = [this](double v) { point([v](EqPoint& p) { p.q = v; }); };
    fBin = fRow->add<SignButton>("bin", "", [this] { fCurve->remove(); }, "Remove point");
    fBin->tip = "Remove this point";
    note->setHidden(true);
    fO.onChange = [this] { sync(); };
    fO.listen(true);
    fO.ask();
    for (const Output& o : fO.list()) if (o.now) fSel = o.id;
    sync();
  }
  ~OutputsSheet() override { fO.onChange = nullptr; fO.listen(false); }
  std::string describe() const override { return "outputs window"; }

  void begin() { fNext = now(); wakeAt(now() + .05); }
  void wake(double t) override {  // 30 times a second while something plays, else four looks a second that draw nothing
    bool plays = false;
    for (Strip* s : fList) {
      const Outputs::Heard h = fO.heard(s->id());
      plays |= h.plays;
      s->level(h);
      if (s->id() == fSel) {
        fLimit->held(h.held, t);
        if (!h.plays) fCurve->rest();
        else if (t >= fNext && !fEq->hidden()) {  // every other time: the spectrum, and feedback in it
          fNext = t + .06;
          double bin = 0;
          if (fO.spectrum(fSel, fSpec, bin)) {
            fCurve->show(fSpec, bin);
            // only where a microphone goes through Fortuan there is something that can feed back
            const bool mic = fS.app.sound() && fS.app.sound()->inputInUse && fS.app.sound()->inputInUse();
            fCurve->ring(mic ? fEar.hear(fSpec, bin, t) : 0, t);
          }
        }
      }
    }
    if (const Output* w = fO.of(Outputs::kWeb); (w ? w->db : 1) != fWebDb) { fWebDb = w ? w->db : 1; sync(); }  // it came, went, or its fader at the top moved
    if (fO.live() != fLive) { fLive = fO.live(); if (fLive) fO.unlock(false); sync(); }
    if (fS.app.room().on() != fRoom->on()) sync();
    wakeAt(t + (plays ? 1 / 30.0 : .25));
  }

  void sync() {
    std::vector<std::string> ids;
    const bool web = fO.of(Outputs::kWeb);
    if (web) ids.push_back(Outputs::kWeb);  // sources first, a line, then where it all goes
    for (const Output& o : fO.list()) ids.push_back(o.id);
    if (ids != fIds) {
      fIds = ids;
      fList.clear();
      fStrips->clearChildren();
      if (!fO.of(fSel)) { fSel = fO.list().empty() ? "" : fO.list()[0].id; for (const Output& o : fO.list()) if (o.now) fSel = o.id; }
      for (const std::string& id : ids) {
        fList.push_back(fStrips->add<Strip>(fO, id, [this](const std::string& i) { pick(i); }, [this](const std::string& i, SkPoint at) { menu(i, at); }));
        if (id == Outputs::kWeb) fStrips->add<Rule>();
      }
      if (fO.list().empty()) { Label* l = fStrips->add<Label>("No sound card found", 1, Label::Mut); l->width(kStripW); l->lines(3); }
      width((float)(std::max<size_t>(1, fO.list().size()) + (web ? 1 : 0)) * (kStripW + 6) + (web ? 7 : 0) - 6 + kCurveW + 12 + 28);
      relayout();
    }
    for (Strip* s : fList) { s->chosen = s->id() == fSel; s->sync(); }
    fDim->setOn(fO.dim());
    fQuiet->setOn(fO.quiet());
    fMono->setOn(fO.mono());
    fMono->setPic(fO.mono() ? "mono" : "stereo");
    fMono->tip = fO.mono() ? "Mono is on: left and right as one" : "Mono: left and right as one";
    const std::vector<std::string> places = fO.places();
    if (places != fNames || fO.place() != fAt) {
      fNames = places;
      fAt = fO.place();
      fPlaces->clearChildren();
      for (int i = 0; i < (int)places.size(); ++i) {
        SignButton* b = fPlaces->add<SignButton>(i ? "pin" : "home", places[(size_t)i], nullptr);
        b->onClick = [this, i, alive = std::weak_ptr<int>(fHere)] { platform::onMain([this, i, alive] { if (!alive.expired()) fO.setPlace(i); }); };
        b->onRightClick = [this, i, b, alive = std::weak_ptr<int>(fHere)] {  // later: another place makes these buttons again
          const SkRect r = b->winRect();
          platform::onMain([this, i, r, alive] { if (!alive.expired()) { fO.setPlace(i); placeMenu({r.left(), r.bottom() + 2}); } });
        };
        b->setOn(i == fAt);
        b->tip = "Curves for this place";
      }
      SignButton* p = fPlaces->add<SignButton>("plus", "", [this] { ask("New place", "", [this](const std::string& n) { fO.addPlace(n); }); }, "New place");
      p->tip = "New place, with the curves as they are";
      relayout();
    }
    fCurve->id = fSel;
    const Output* o = fO.of(fSel);
    const Curve& c = fO.curve(fSel);
    const bool eq = o && o->eq, shut = fO.locked();
    if (fCurve->sel >= (int)c.points.size()) fCurve->sel = std::max(0, (int)c.points.size() - 1);
    fName->setText(o ? o->name : "");
    fOn->setOn(c.on && eq);
    fOn->setEnabled(eq && !shut);
    fFlat->setEnabled(eq && !shut);
    const RoomFix& r = fS.app.room();
    fRoom->setOn(r.on());
    fRoom->tip = !r.place() ? "Evens out a room. Measure it first" : r.on() && !r.why().empty() ? r.why() : r.place()->name;
    const bool has = eq && fCurve->sel < (int)c.points.size();
    for (View* v : std::initializer_list<View*>{fKind[0], fKind[1], fKind[2], fHz, fDb, fQ, fBin}) v->setEnabled(has && !shut);
    if (has) {
      const EqPoint& p = c.points[(size_t)fCurve->sel];
      fNo->setText(std::to_string(fCurve->sel + 1));
      for (int i = 0; i < 3; ++i) fKind[i]->setOn(p.kind == "lbh"[i]);
      if (!fHz->editing()) fHz->setValue(p.f);
      if (!fDb->editing()) fDb->setValue(p.g);
      if (!fQ->editing()) fQ->setValue(p.q);
    }
    fCurve->invalidate();
  }
  CurveView* curveView() { return fCurve; }

 private:
  void pick(const std::string& id) { if (id == fSel || id == Outputs::kWeb) return; fSel = id; fCurve->sel = 0; fCurve->rest(); fEar.clear(); sync(); }
  template <class F> void edit(F f) { Curve c = fO.curve(fSel); f(c); fO.setCurve(fSel, c); }
  template <class F> void point(F f) {
    const int i = fCurve->sel;
    edit([&](Curve& c) { if (i >= 0 && i < (int)c.points.size()) f(c.points[(size_t)i]); });
  }
  void ask(const std::string& title, const std::string& now, std::function<void(const std::string&)> done) {
    askText(fS.app.ui(), title, now, [done, alive = std::weak_ptr<int>(fHere)](const std::string& n) { if (!alive.expired()) done(n); });
  }
  void placeMenu(SkPoint at) {
    std::vector<ui::MenuItem> m;
    m.push_back({"Rename…", [this] { ask("Rename place", fO.places()[(size_t)fO.place()], [this](const std::string& n) { fO.renamePlace(n); }); }});
    ui::MenuItem d{"Delete This Place", [this] {
      openDialog(fS.app.ui(), "Delete “" + fO.places()[(size_t)fO.place()] + "”?", "Its curves are gone for good", {"Cancel", "Delete"}, [this, alive = std::weak_ptr<int>(fHere)](int i) { if (i == 1 && !alive.expired()) fO.removePlace(); });
    }};
    d.danger = true;
    d.disabled = fO.places().size() < 2;
    m.push_back(std::move(d));
    openMenu(fS.app.ui(), std::move(m), at, this);
  }
  void menu(const std::string& id, SkPoint at) {
    const Output* o = fO.of(id);
    if (!o || o->web) return;
    std::vector<ui::MenuItem> m;
    ui::MenuItem p{"Play Through This Output", [this, id] { fO.play(id); }};
    m.push_back(std::move(p));
    m.push_back({"Full Volume", [this, id] { fO.setVolume(id, 0); }});
    openMenu(fS.app.ui(), std::move(m), at, this);
  }
  void more() {
    const SkRect r = fMore->winRect();
    AppCore* a = &fS.app;
    openMenu(fS.app.ui(), {{"Sound Cards…", [a] { openCardsWindow(*a); }}}, {r.left(), r.bottom() + 2}, this);
  }
  System& fS;
  Outputs& fO;
  std::vector<Strip*> fList;
  std::vector<std::string> fIds, fNames;
  std::string fSel;
  View *fPlaces = nullptr, *fStrips = nullptr, *fEq = nullptr, *fRow = nullptr, *fHelp = nullptr;
  DimButton* fDim = nullptr;
  SwitchButton *fOn = nullptr, *fRoom = nullptr;
  SignButton *fQuiet = nullptr, *fMono = nullptr, *fMore = nullptr, *fAsk = nullptr, *fMeasure = nullptr, *fFlat = nullptr, *fBin = nullptr, *fKind[3] = {};
  Label *fName = nullptr, *fNo = nullptr;
  NumberField *fHz = nullptr, *fDb = nullptr, *fQ = nullptr;
  CurveView* fCurve = nullptr;
  Limit* fLimit = nullptr;
  std::vector<float> fSpec;
  FeedbackEar fEar;
  double fNext = 0, fWebDb = 1;
  int fAt = -1;
  bool fLive = false;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};
}  // namespace

// ------------------------------------------------------------------------------------------------- DIM
DimButton::DimButton(std::function<void(bool)> set) : Button("", nullptr), fSet(std::move(set)) {
  fLabel->setHidden(true);
  padding(0);
  width(70).height(28);
  shrink(0);
  glows = false;
  tip = "Dim: everything 20 dB quieter at once. Press again: the sound fades back up";
}
bool DimButton::pointer(const PointerEvent& e, SkPoint p) {
  if (e.button == 0 && e.kind == PointerEvent::Down) {
    fJust = !fOn;
    if (fJust) fSet(true);
    invalidate();
    return true;
  }
  if (e.button == 0 && e.kind == PointerEvent::Up) {
    if (!std::exchange(fJust, false) && fOn && bounds().contains(p.x(), p.y())) fSet(false);
    invalidate();
    return true;
  }
  return Button::pointer(e, p);
}
void DimButton::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  const SkRect b = bounds();
  const float rad = ctlCorner(3), line = 1.5f;
  c->drawRRect(SkRRect::MakeRectXY(b, rad, rad), fillP(fOn ? t.rec : mix(t.rec, t.panel, hovered() ? .34f : .2f)));
  SkPaint e = lineP(t.rec, line);
  e.setAntiAlias(true);
  c->drawRRect(SkRRect::MakeRectXY(b.makeInset(line / 2, line / 2), rad, rad), e);
  const SkColor ink = fOn ? SK_ColorWHITE : t.ink;
  const float size = 12.5f, w = textW(x, "DIM", size), pic = 15;
  float px = b.centerX() - (pic + 6 + w) / 2;
  drawGlyph(c, sign("dim"), {px + pic / 2, b.centerY()}, ink, pic);
  px += pic + 6;
  textAt(c, x, "DIM", px, b.centerY() + size * .36f, size, ink, false, true);
}

// ------------------------------------------------------------------------------------------------- at the top of Fortuan
void Outputs::addTop() {
  ArrangeScreen* A = fSys.app.arrangement();
  if (!A || !A->topBar()) return;
  fTop = A->topBar()->add<TopButton>("speaker", "Outputs", [this] { openOutputs(fSys); });
  fTop->height(20).alignSelf(1).shrink(0);
  fTop->glows = false;
}

double ringing() { rest::Sheet* o = rest::findSheet("outputs"); return o ? static_cast<OutputsSheet*>(o)->curveView()->ringing() : 0; }
void openOutputs(System& s) {
  if (rest::Sheet* o = rest::findSheet("outputs")) { o->close(); return; }
  auto* w = static_cast<OutputsSheet*>(rest::openSheet(s.app, "outputs", std::make_unique<OutputsSheet>(s)));
  const float wide = (float)std::max<size_t>(1, s.outputs().list().size()) * (kStripW + 6) + kCurveW + 34;
  s.app.ui().placeLayer(w, {std::max(8.f, (s.app.ui().size().width() - wide) / 2), 58});
  w->begin();
}

}  // namespace fn::os
