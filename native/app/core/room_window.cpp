// Fortuan Native: the Room correction window (core/room_fix.h; docs/native-ui/room-correction.md). Three steps, each a picture with
// little beside it: where the microphone stands, the spots in the room from above, the room before and after. Only the waves of a
// running sweep move, ten times a second.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "clips/clips.h"
#include "core/app_core.h"
#include "core/room_fix.h"
#include "core/sound_page.h"
#include "core/ui/face_button.h"
#include "core/ui/menu_icons.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "frame/settings.h"
#include "frame/settings_look.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkDashPathEffect.h"
#include "rest/rest_util.h"

namespace fn {
using ui::fillP;
using ui::textAt;
using ui::textW;
using ui::withAlpha;
namespace {
constexpr float kW = 600, kStage = 236, kSideW = 190;
constexpr SkPoint kSpots[RoomFix::kMostSpots] = {{180, 142}, {110, 164}, {250, 164}, {140, 200}, {220, 200}};

SkPaint stroke(SkColor c, float w) {
  SkPaint p;
  p.setColor(c); p.setStroke(true); p.setStrokeWidth(w); p.setAntiAlias(true);
  p.setStrokeCap(SkPaint::kRound_Cap); p.setStrokeJoin(SkPaint::kRound_Join);
  return p;
}
void micro(SkCanvas* c, SkPoint m, float s, SkColor col, float w) {  // a microphone, 2 s high
  const SkPaint p = stroke(col, w);
  c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(m.x() - s * 0.3f, m.y() - s, s * 0.6f, s * 1.1f), s * 0.3f, s * 0.3f), p);
  c->drawArc(SkRect::MakeXYWH(m.x() - s * 0.6f, m.y() - s * 0.75f, s * 1.2f, s * 1.2f), 0, 180, false, p);
  c->drawLine(m.x(), m.y() + s * 0.45f, m.x(), m.y() + s, p);
  c->drawLine(m.x() - s * 0.4f, m.y() + s, m.x() + s * 0.4f, m.y() + s, p);
}
void drawDone(SkCanvas* c, SkPoint m, float s, SkColor col, float w) {
  SkPathBuilder b;
  b.moveTo(m.x() - s, m.y()); b.lineTo(m.x() - s * 0.2f, m.y() + s * 0.8f); b.lineTo(m.x() + s, m.y() - s * 0.7f);
  c->drawPath(b.detach(), stroke(col, w));
}

// Microphone, Spots, Result: where the window stands
class Steps : public ui::View {
 public:
  Steps() { height(22); }
  int step = 0;
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    static const char* names[] = {"Microphone", "Spots", "Result"};
    float px = 2;
    const float y = bounds().centerY();
    for (int i = 0; i < 3; ++i) {
      const SkColor col = i == step ? x.th.accent : i < step ? x.th.ok : x.th.mut;
      if (i < step) drawDone(c, {px + 7, y}, 5, col, 1.6f);
      else if (i == 0) micro(c, {px + 7, y}, 6.5f, col, 1.3f);
      else if (i == 1) { c->drawCircle(px + 7, y, 5.5f, stroke(col, 1.3f)); c->drawCircle(px + 7, y, 1.8f, fillP(col)); }
      else {
        SkPathBuilder b;
        b.moveTo(px, y + 1); b.cubicTo(px + 4, y - 9, px + 6, y - 3, px + 7, y); b.cubicTo(px + 9, y + 7, px + 11, y + 5, px + 14, y - 3);
        c->drawPath(b.detach(), stroke(col, 1.4f));
      }
      px += 20;
      textAt(c, x, names[i], px, y + 4, 12, i == step ? x.th.ink : x.th.lab, false, i == step);
      px += textW(x, names[i], 12) + 12;
      if (i < 2) { c->drawRect(SkRect::MakeXYWH(px, std::round(y), 22, 1), fillP(x.th.line)); px += 34; }
    }
  }
};

// the room from above: two speakers, the spots, and the waves while the sweep plays
class RoomView : public ui::View {
 public:
  explicit RoomView(RoomFix& r) : fR(r) { grow().height(kStage); }
  std::string describe() const override { return "room from above"; }
  bool first = true;  // the first step: one microphone, no numbers yet
  void run(bool on, double now) {
    if (on == fRun) return;
    fRun = on;
    fT0 = now;
    invalidate();
    if (on) wakeAt(now + 0.1);
  }
  double part(double now) const { return fRun ? std::clamp((now - fT0) / (al::room::kSweep + al::room::kTail), 0.0, 1.0) : 0; }
  void wake(double now) override {
    if (!fRun) return;
    fNow = now;
    invalidate();
    if (onWave) onWave(part(now));
    wakeAt(now + 0.1);
  }
  std::function<void(double)> onWave;
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const ui::Theme& t = x.th;
    const float r = ui::ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(bounds(), r, r), fillP(t.display));
    c->save();
    const float k = std::min((bounds().width() - 20) / 300, (bounds().height() - 20) / 220);
    c->translate(bounds().centerX() - 180 * k, bounds().centerY() - 116 * k);
    c->scale(k, k);
    c->drawRect(SkRect::MakeXYWH(30, 6, 300, 220), stroke(t.lab, 1.5f));
    for (float sx : {100.f, 260.f}) {
      SkPathBuilder b;
      b.moveTo(sx - 14, 14); b.lineTo(sx + 14, 14); b.lineTo(sx + 14, 28); b.lineTo(sx + 20, 36); b.lineTo(sx - 20, 36); b.lineTo(sx - 14, 28); b.close();
      c->drawPath(b.detach(), fillP(t.accent));
      if (!fRun) continue;
      const float go = (float)std::fmod((fNow - fT0) * 0.9, 1.0);
      for (int i = 0; i < 3; ++i) {
        const float q = 14 + 26 * ((float)i + std::max(0.f, go));
        c->drawArc(SkRect::MakeXYWH(sx - q, 36 - q * 0.6f, 2 * q, 2 * q), 35, 110, false, stroke(withAlpha(t.accent, 0.75f - q / 125), 2));
      }
    }
    if (first) micro(c, {kSpots[0].x(), kSpots[0].y() + 4}, 26, t.ink, 2.4f);
    for (int i = 0; !first && i < RoomFix::kMostSpots; ++i) {
      const bool did = i < fR.spots(), now = i == fR.spots();
      if (did) c->drawCircle(kSpots[i], 13, fillP(t.ok));
      else if (now) { c->drawCircle(kSpots[i], 13, fillP(t.accent)); c->drawCircle(kSpots[i], 15.5f, stroke(withAlpha(t.accent, 0.5f), 2)); }
      else c->drawCircle(kSpots[i], 13, stroke(t.lab, 1.2f));
      if (did) { drawDone(c, kSpots[i], 5, t.onAccent, 2); continue; }
      const std::string n = std::to_string(i + 1);
      textAt(c, x, n, kSpots[i].x() - textW(x, n, 13) / 2, kSpots[i].y() + 4.5f, 13, now ? t.onAccent : t.lab);
    }
    c->restore();
  }

 private:
  RoomFix& fR;
  bool fRun = false;
  double fT0 = 0, fNow = 0;
};

class Progress : public ui::View {
 public:
  Progress() { height(4); }
  void set(double v) { if (v != fV) { fV = v; invalidate(); } }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    c->drawRect(bounds(), fillP(withAlpha(x.th.ink, 0.12f)));
    c->drawRect(SkRect::MakeXYWH(0, 0, bounds().width() * (float)fV, bounds().height()), fillP(x.th.accent));
  }
 private:
  double fV = 0;
};

// 20 Hz to 20 kHz: the room as it is, the room as it is now heard, and where it should go
class CurveView : public ui::View {
 public:
  explicit CurveView(RoomFix& r) : fR(r) { height(kStage); }
  std::string describe() const override { return "room before and after"; }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const ui::Theme& t = x.th;
    const SkRect b = bounds();
    const float r = ui::ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(b, r, r), fillP(t.display));
    const RoomPlace* p = fR.place();
    if (!p) return;
    const auto X = [&](double hz) { return b.left() + b.width() * (float)(std::log10(hz / 20) / 3); };
    const auto Y = [&](double db) { return b.centerY() + 4 - (float)std::clamp(db, -24.0, 20.0) * (b.height() - 30) / 44; };
    for (int hz : {50, 100, 200, 500, 1000, 2000, 5000, 10000}) {
      const float px = std::round(X(hz));
      c->drawRect(SkRect::MakeXYWH(px, b.top(), 1, b.height()), fillP(withAlpha(t.ink, 0.07f)));
      textAt(c, x, hz < 1000 ? std::to_string(hz) : std::to_string(hz / 1000) + "k", px + 4, b.bottom() - 6, 10.5f, t.lab);
    }
    const auto line = [&](const std::vector<double>& v, SkPaint q) {
      SkPathBuilder w;
      for (int i = 0; i < (int)v.size(); ++i) i ? w.lineTo(X(al::room::pointHz(i)), Y(v[(size_t)i])) : w.moveTo(X(al::room::pointHz(i)), Y(v[(size_t)i]));
      c->drawPath(w.detach(), q);
    };
    c->save();
    c->clipRect(b);
    static const SkScalar on[2] = {4, 4};
    SkPaint d = stroke(t.lab, 1);
    d.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(on, 2), 0));
    line(p->fit.target, d);
    const bool fixed = fR.on();
    std::vector<double> after = p->fit.before;
    for (size_t i = 0; i < after.size(); ++i) after[i] += (p->fit.after[i] - p->fit.before[i]) * p->amount;
    line(p->fit.before, stroke(withAlpha(t.warn, fixed ? 0.55f : 1), fixed ? 1.4f : 2.4f));
    line(after, stroke(withAlpha(t.ok, fixed ? 1 : 0.45f), fixed ? 2.4f : 1.4f));
    c->restore();
    float px = b.left() + 10;
    for (int k = 0; k < 2; ++k) {
      c->drawRect(SkRect::MakeXYWH(px, b.top() + 12, 14, 2.5f), fillP(k ? t.ok : t.warn));
      textAt(c, x, k ? "After" : "Before", px + 20, b.top() + 17, 11.5f, t.ink);
      px += 76;
    }
  }

 private:
  RoomFix& fR;
};

class RoomSheet : public rest::Sheet {
 public:
  explicit RoomSheet(AppCore& a) : Sheet("Room correction", kW), fA(a), fR(a.room()) {
    fSteps = body->add<Steps>();
    // ---- microphone and spots: the picture at the left, one thing to do at the right
    fPage = body->add<ui::View>();
    fPage->row().gap(14);
    fRoom = fPage->add<RoomView>(fR);
    ui::View* side = fPage->add<ui::View>();
    side->width(kSideW).gap(10).padding(4);
    side->add<ui::View>()->height(6);
    fBig = side->add<ui::Label>("", 4, ui::Label::Ink);
    fSay = side->add<ui::Label>("", 1, ui::Label::Mut);
    fSay->lines(4);
    fInput = side->add<ui::FaceButton>(ui::FaceButton::Drop, "", "System default", [this] { inputs(); });
    fInput->tip = "Microphone";
    fLoud = side->add<frame::SegRow>(std::vector<std::pair<std::string, std::string>>{{"-32", "Quiet"}, {"-20", "Normal"}, {"-12", "Loud"}}, "sweep level", [this](const std::string& v) { fR.level = std::atof(v.c_str()); sync(); });
    fBar = side->add<Progress>();
    fGo = side->add<ui::FaceButton>(ui::FaceButton::Main, "play", "Measure", [this] { fMic = false; fR.sweep(); sync(); });
    fStop = side->add<ui::FaceButton>(ui::FaceButton::Key, "stop", "Stop", [this] { fR.stop(); });
    fEnough = side->add<ui::FaceButton>(ui::FaceButton::Key, "", "Enough", [this] { if (fR.finish()) fNew = false; sync(); });
    fEnough->tip = "Go on with spots so far";
    fRoom->onWave = [this](double v) { fBar->set(v); };
    // ---- result
    fDone = body->add<ui::View>();
    fDone->gap(10);
    fCurve = fDone->add<CurveView>(fR);
    ui::View* r = fDone->add<ui::View>();
    r->row().alignItems(1).gap(12);
    fTarget = r->add<frame::SegRow>(std::vector<std::pair<std::string, std::string>>{{"0", "Even"}, {"1", "Warm"}, {"2", "More bass"}}, "room target", [this](const std::string& v) { fR.setTarget(std::atoi(v.c_str())); });
    fAmount = r->add<ui::Slider>(150.f);
    fAmount->setLook(ui::Slider::Named, "Amount");
    fAmount->defaultValue = 1;
    fAmount->onChange = [this](float v) { fR.setAmount(v, false); };
    fAmount->onDone = [this] { fR.setAmount(fAmount->value()); };
    r->add<ui::View>()->grow();
    fOn = r->add<frame::SegRow>(std::vector<std::pair<std::string, std::string>>{{"0", "Before"}, {"1", "After"}}, "room correction", [this](const std::string& v) { fR.setOn(v == "1"); sync(); });
    ui::View* q = fDone->add<ui::View>();
    q->row().alignItems(1).gap(8);
    fName = q->add<ui::FaceButton>(ui::FaceButton::Drop, "", "Room", [this] { places(); });
    fName->tip = "Another place, its name";
    fWhy = q->add<ui::Label>("", 1, ui::Label::Mut);
    fWhy->lines(1).grow().shrink(1);
    q->add<ui::FaceButton>(ui::FaceButton::Key, "", "Measure again", [this] { start(); });
    note->setHidden(true);
    fNew = !fR.place();
    fR.begin();
    fR.onChanged = [this] { sync(); };
    sync();
  }
  ~RoomSheet() override {
    if (RoomFix* r = fA.roomIf()) { r->onChanged = nullptr; r->stop(); }
  }
  void start() { fNew = fMic = true; fR.begin(); sync(); }
  void sync() {
    if (fNew && fHad < (int)fR.places().size() && !fMic) fNew = false;  // the last spot made a new place
    fHad = (int)fR.places().size();
    const bool run = fR.sweeping();
    const int n = fR.spots();
    if (run || n) fMic = false;
    fSteps->step = !fNew ? 2 : fMic ? 0 : 1;
    fSteps->invalidate();
    fPage->setHidden(!fNew);
    fDone->setHidden(fNew);
    if (fNew) {
      fRoom->first = fMic;
      fRoom->run(run, fA.ui().now());
      fRoom->invalidate();
      if (!run) fBar->set(0);
      fBig->setText(fMic ? "Where you listen" : std::to_string(n) + " of " + std::to_string(RoomFix::kMostSpots));
      fSay->setText(!fR.trouble().empty() ? fR.trouble() : run ? "Quiet, please" : fMic ? "Microphone at ear height. Fortuan plays a sweep" : "Microphone to spot " + std::to_string(n + 1));
      fInput->setText(inputName());
      fInput->setHidden(!fMic);
      char t[16];
      std::snprintf(t, sizeof t, "%.0f", fR.level);
      fLoud->setValue(t);
      fLoud->setHidden(run);
      fBar->setHidden(!run);
      fGo->setHidden(run);
      fStop->setHidden(!run);
      fEnough->setHidden(run || !n);
    } else if (const RoomPlace* p = fR.place()) {
      fCurve->invalidate();
      fTarget->setValue(std::to_string(p->target));
      if (!fAmount->dragging()) fAmount->setValue((float)p->amount);
      fOn->setValue(fR.on() ? "1" : "0");
      fName->setText(p->name);
      fWhy->setText(fR.why());
    } else { start(); return; }
    body->relayout();
  }

 private:
  static std::string cut(const std::string& s) { return s.size() > 24 ? utf8::cut(s, 22) + "…" : s; }
  std::string inputName() const {
    const std::string uid = fA.frame().prefs.text("audio.input");
    for (const std::string& c : frame::settingChoices()["audio.input"]) if (c.compare(0, uid.size() + 1, uid + "|") == 0) return cut(c.substr(uid.size() + 1));
    return "System default";
  }
  void menu(ui::View* under, std::vector<ui::MenuItem> v) {
    const SkRect r = under->winRect();
    ui::openMenu(fA.ui(), std::move(v), {r.left(), r.bottom() + 2}, this);
  }
  void inputs() {
    std::vector<ui::MenuItem> v;
    AppCore* a = &fA;
    const std::string now = a->frame().prefs.text("audio.input");
    for (const std::string& c : frame::settingChoices()["audio.input"]) {
      const size_t bar = c.find('|');
      if (bar == std::string::npos) continue;
      ui::MenuItem m{c.substr(bar + 1), [this, a, uid = c.substr(0, bar)] { a->frame().prefs.set("audio.input", frame::Json(uid)); sync(); }};
      m.check = true;
      m.checked = c.substr(0, bar) == now;
      v.push_back(std::move(m));
    }
    menu(fInput, std::move(v));
  }
  void places() {
    std::vector<ui::MenuItem> v;
    RoomFix* r = &fR;
    for (int i = 0; i < (int)r->places().size(); ++i) {
      ui::MenuItem m{r->places()[(size_t)i].name, [r, i] { r->pick(i); }};
      m.check = true;
      m.checked = i == r->now();
      m.sub = r->places()[(size_t)i].output;
      v.push_back(std::move(m));
    }
    v.push_back({"-"});
    v.push_back({"New Place…", [this] { start(); }});
    v.push_back({"Rename…", [this, r] { ui::askText(fA.ui(), "Rename place", r->place()->name, [r](const std::string& n) { r->rename(n); }); }});
    ui::MenuItem d{"Delete This Place", [this, r] {
      ui::openDialog(fA.ui(), "Delete “" + r->place()->name + "”?", "To get it back, you have to measure again.", {"Cancel", "Delete"}, [r](int i) { if (i == 1) r->remove(); });
    }};
    d.danger = true;
    v.push_back(std::move(d));
    menu(fName, std::move(v));
  }
  AppCore& fA;
  RoomFix& fR;
  Steps* fSteps = nullptr;
  ui::View *fPage = nullptr, *fDone = nullptr;
  RoomView* fRoom = nullptr;
  CurveView* fCurve = nullptr;
  Progress* fBar = nullptr;
  ui::Label *fBig = nullptr, *fSay = nullptr, *fWhy = nullptr;
  ui::FaceButton *fInput = nullptr, *fGo = nullptr, *fStop = nullptr, *fEnough = nullptr, *fName = nullptr;
  frame::SegRow *fLoud = nullptr, *fTarget = nullptr, *fOn = nullptr;
  ui::Slider* fAmount = nullptr;
  bool fNew = true, fMic = true;  // measuring a new place; its first step
  int fHad = 0;
};
}  // namespace

void openRoomWindow(AppCore& app) {
  if (rest::Sheet* s = rest::findSheet("room correction")) { s->close(); return; }
  if (app.sound()) app.sound()->findDevices(false);
  rest::Sheet* s = rest::openSheet(app, "room correction", std::make_unique<RoomSheet>(app));
  app.ui().placeLayer(s, {std::max(8.f, (app.ui().size().width() - kW) / 2), 96});
}

}  // namespace fn
