// Fortuan Native: the Room correction window (core/room_fix.h; docs/native-ui/room-correction.md): the room from above, whose spots
// are measured in any order, and beside it the curve as it is heard. Nothing sounds different before Apply.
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
constexpr float kW = 760, kStage = 260;

SkPaint stroke(SkColor c, float w) {
  SkPaint p;
  p.setColor(c); p.setStroke(true); p.setStrokeWidth(w); p.setAntiAlias(true);
  p.setStrokeCap(SkPaint::kRound_Cap); p.setStrokeJoin(SkPaint::kRound_Join);
  return p;
}

// the room from above: the speakers, and the spots to press
class RoomView : public ui::View {
 public:
  explicit RoomView(RoomFix& r) : fR(r) { grow().shrink(1).height(kStage); }
  std::string describe() const override { return "room from above"; }
  int chosen = 0;
  std::function<void(int)> onChoose;
  int count() const { return fR.place() ? fR.place()->count : 5; }
  // where a spot lies, inside this view. The first few are drawn as far apart as the kind of room asks, only not to scale with the speakers
  SkPoint at(int i) const {
    const RoomPoint* q = roomKind(fR.place() ? fR.place()->kind : "").spots;
    float most = 0.01f;
    for (int k = 0; k < count(); ++k) most = std::max({most, std::fabs(q[k].x), std::fabs(q[k].y)});
    const float k = most < 0.02f ? 0 : 58 / most;
    return {bounds().centerX() + q[i].x * k * 1.35f, bounds().top() + kStage * 0.6f - q[i].y * k};
  }
  int hit(SkPoint p) const {
    for (int i = 0; i < count(); ++i) if (SkPoint::Distance(p, at(i)) < 17) return i;
    return -1;
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.kind != PointerEvent::Down || e.button != 0) return false;
    const int i = hit(p);
    if (i < 0) return false;
    chosen = i;
    invalidate();
    if (onChoose) onChoose(i);
    return true;
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const ui::Theme& t = x.th;
    const float r = ui::ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(bounds(), r, r), fillP(t.display));
    const int n = fR.place() ? fR.place()->speakers : 2;
    for (int k = 0; k < n; ++k) {
      const float sx = bounds().centerX() + (n == 1 ? 0 : k ? 90.f : -90.f), sy = bounds().top() + 14;
      const bool plays = fR.measuring() && fR.live().step == "sweep" && (n == 1 || fR.live().speaker == k);
      SkPathBuilder b;
      b.moveTo(sx - 14, sy); b.lineTo(sx + 14, sy); b.lineTo(sx + 14, sy + 14); b.lineTo(sx + 20, sy + 22); b.lineTo(sx - 20, sy + 22); b.lineTo(sx - 14, sy + 14); b.close();
      c->drawPath(b.detach(), fillP(plays ? t.accent : t.lab));
    }
    for (int i = 0; i < count(); ++i) {
      const SkPoint m = at(i);
      const int g = fR.grade(i);
      const SkColor col = g == 0 ? t.lab : g == 1 ? t.warn : t.ok;
      if (g) c->drawCircle(m, 14, fillP(col)); else c->drawCircle(m, 14, stroke(col, 1.3f));
      if (i == chosen) c->drawCircle(m, 18, stroke(t.accent, 2));
      if (fR.measuring() && fR.live().spot == i) {
        SkPaint q = stroke(t.accent, 4);
        c->drawArc(SkRect::MakeXYWH(m.x() - 18, m.y() - 18, 36, 36), -90, (float)(360 * fR.live().at), false, q);
      }
      const std::string w = std::to_string(i + 1);
      textAt(c, x, w, m.x() - textW(x, w, 13) / 2, m.y() + 4.5f, 13, g ? t.onAccent : t.ink);
      if (fR.takes(i) > 1) textAt(c, x, "×" + std::to_string(fR.takes(i)), m.x() + 16, m.y() - 12, 11, t.ink);
    }
  }

 private:
  RoomFix& fR;
};

// 20 Hz to 20 kHz: what the microphone hears while it measures; else the room as it is and as it will be
class CurveView : public ui::View {
 public:
  explicit CurveView(RoomFix& r) : fR(r) { grow().shrink(1).height(kStage); }
  std::string describe() const override { return "room before and after"; }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const ui::Theme& t = x.th;
    const SkRect b = bounds();
    const float r = ui::ctlCorner(3);
    c->drawRRect(SkRRect::MakeRectXY(b, r, r), fillP(t.display));
    const auto X = [&](double hz) { return b.left() + b.width() * (float)(std::log10(hz / 20) / 3); };
    for (int hz : {50, 100, 200, 500, 1000, 2000, 5000, 10000}) {
      const float px = std::round(X(hz));
      c->drawRect(SkRect::MakeXYWH(px, b.top(), 1, b.height()), fillP(withAlpha(t.ink, 0.07f)));
      if (hz == 50 || hz == 200 || hz == 1000 || hz == 5000) textAt(c, x, hz < 1000 ? std::to_string(hz) : std::to_string(hz / 1000) + "k", px + 4, b.bottom() - 6, 10.5f, t.lab);
    }
    double middle = 0;
    const auto line = [&](const std::vector<double>& v, const SkPaint& q) {
      SkPathBuilder w;
      bool pen = false;
      for (int i = 0; i < (int)v.size(); ++i) {
        if (!std::isfinite(v[(size_t)i])) { pen = false; continue; }
        const SkPoint m{X(al::room::pointHz(i)), b.centerY() + 4 - (float)std::clamp(v[(size_t)i] - middle, -26.0, 22.0) * (b.height() - 30) / 48};
        if (pen) w.lineTo(m); else w.moveTo(m);
        pen = true;
      }
      c->drawPath(w.detach(), q);
    };
    c->save();
    c->clipRect(b);
    std::vector<std::pair<std::string, SkColor>> key;
    const SkColor sides[2] = {t.accent, t.warn};
    if (fR.measuring() && fR.live().step != "listen") {
      double top = -200;
      for (const auto& v : fR.live().db) for (double d : v) if (std::isfinite(d)) top = std::max(top, d);
      middle = std::max(top, -60.0) - 12;  // room above it, and it hardly moves
      line(fR.live().noise, stroke(withAlpha(t.lab, 0.6f), 1));
      for (size_t k = 0; k < fR.live().db.size(); ++k) line(fR.live().db[k], stroke(sides[k & 1], 2.2f));
      if (fR.live().db.size() > 1) key = {{"Left", sides[0]}, {"Right", sides[1]}};
    } else if (const RoomPlace* p = fR.place(); p && p->fit.ok) {
      static const SkScalar on[2] = {4, 4};
      SkPaint d = stroke(t.lab, 1);
      d.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(on, 2), 0));
      line(p->fit.target, d);
      std::vector<double> before(al::room::kPoints, 0.0), after = before;
      for (const al::room::FitSide& f : p->fit.side)
        for (size_t i = 0; i < before.size(); ++i) before[i] += f.before[i] / (double)p->fit.side.size(), after[i] += (f.before[i] + f.correction[i] * p->amount) / (double)p->fit.side.size();
      line(before, stroke(withAlpha(t.warn, 0.6f), 1.4f));
      line(after, stroke(t.ok, 2.4f));
      key = {{"Before", t.warn}, {"After", t.ok}};
    }
    c->restore();
    float px = b.left() + 10;
    for (const auto& k : key) {
      c->drawRect(SkRect::MakeXYWH(px, b.top() + 12, 14, 2.5f), fillP(k.second));
      textAt(c, x, k.first, px + 20, b.top() + 17, 11.5f, t.ink);
      px += 66;
    }
  }

 private:
  RoomFix& fR;
};

class RoomSheet : public rest::Sheet {
 public:
  explicit RoomSheet(AppCore& a) : Sheet("Room correction", kW), fA(a), fR(a.room()) {
    using Rows = std::vector<std::pair<std::string, std::string>>;
    body->gap(10);
    const auto row = [this] { ui::View* v = body->add<ui::View>(); v->row().alignItems(1).gap(8); return v; };
    ui::View* top = row();
    fInput = drop(top, "Microphone", [this] { inputs(); });
    fMic = drop(top, "Microphone type", [this] { mics(); });
    fKind = drop(top, "Room", [this] { kinds(); });
    fCount = drop(top, "Spots", [this] { counts(); });
    top->add<ui::View>()->grow();
    fName = drop(top, "Another place, its name", [this] { places(); });
    ui::View* page = row();
    fRoom = page->add<RoomView>(fR);
    fRoom->onChoose = [this](int) { sync(); };
    fCurve = page->add<CurveView>(fR);
    ui::View* go = row();
    fGo = go->add<ui::FaceButton>(ui::FaceButton::Main, "play", "Measure", [this] { fR.measure(fRoom->chosen); sync(); });
    fStop = go->add<ui::FaceButton>(ui::FaceButton::Key, "stop", "Stop", [this] { fR.stop(); });
    fAgain = go->add<ui::FaceButton>(ui::FaceButton::Key, "", "Add a pass", [this] { fR.measure(fRoom->chosen, 1, true, aim()); });
    fReset = go->add<ui::FaceButton>(ui::FaceButton::Key, "", "Reset spot", [this] { fR.resetSpot(fRoom->chosen); });
    fLoud = go->add<frame::SegRow>(Rows{{"-32", "Quiet"}, {"-20", "Normal"}, {"-12", "Loud"}}, "sweep level", [this](const std::string& v) { fR.level = std::atof(v.c_str()); sync(); });
    fSay = go->add<ui::Label>("", 1, ui::Label::Mut);
    fSay->lines(2).grow().shrink(1);
    ui::View* end = row();
    fTarget = end->add<frame::SegRow>(Rows{{"0", "Even"}, {"1", "Warm"}, {"2", "More bass"}}, "room target", [this](const std::string& v) { fR.setTarget(std::atoi(v.c_str())); });
    fAmount = end->add<ui::Slider>(130.f);
    fAmount->setLook(ui::Slider::Named, "Amount");
    fAmount->defaultValue = 1;
    fAmount->onChange = [this](float v) { fR.setAmount(v, false); };
    fAmount->onDone = [this] { fR.setAmount(fAmount->value()); };
    end->add<ui::View>()->grow();
    fOn = end->add<frame::SegRow>(Rows{{"0", "Before"}, {"1", "After"}}, "room correction", [this](const std::string& v) { fR.setOn(v == "1"); sync(); });
    fApply = end->add<ui::FaceButton>(ui::FaceButton::Main, "", "Apply", [this] { fR.apply(); sync(); });
    note->setHidden(true);
    fR.onChanged = [this] { sync(); };
    fR.onLive = [this] { fCurve->invalidate(); fRoom->invalidate(); };
    sync();
  }
  ~RoomSheet() override {
    if (RoomFix* r = fA.roomIf()) { r->onChanged = r->onLive = nullptr; r->stop(); r->preview(false); r->compare(false); }
  }
  void sync() {
    const RoomPlace* p = fR.place();
    const RoomKind& k = roomKind(p ? p->kind : "");
    const bool run = fR.measuring();
    fRoom->chosen = std::min(fRoom->chosen, fRoom->count() - 1);
    const int i = fRoom->chosen, n = fR.takes(i);
    fInput->setText(inputName());
    fMic->setText(micName(p ? p->mic : "omni"));
    fKind->setText(k.name);
    fCount->setText(std::to_string(fRoom->count()) + (fRoom->count() == 1 ? " spot" : " spots"));
    fName->setText(p ? p->name : "Room 1");
    const RoomPoint q = k.spots[i];
    std::string where = i == 0 ? "Where you listen" : num(std::fabs(q.x)) + " " + (q.x < 0 ? "left" : "right") + (q.y == 0 ? "" : ", " + num(std::fabs(q.y)) + (q.y > 0 ? " forward" : " back")) + " of spot 1";
    if (q.x == 0 && i) where = num(std::fabs(q.y)) + (q.y > 0 ? " in front of" : " behind") + " spot 1";
    where += ", " + num(q.z) + " high";
    if (fR.aims()) where += aim() == kAimAway ? ", aimed away from speakers" : ", aimed at speakers";
    fSay->setText(!fR.trouble().empty() ? fR.trouble() : run ? "Quiet, please" : !fR.hint(i).empty() ? fR.hint(i) : !fR.why().empty() ? fR.why() : where);
    fGo->setText(n && !fR.aims() ? "Measure again" : "Measure");
    fGo->setHidden(run);
    fStop->setHidden(!run);
    fAgain->setHidden(run || !n);
    fReset->setHidden(run || !n);
    char t[16];
    std::snprintf(t, sizeof t, "%.0f", fR.level);
    fLoud->setValue(t);
    fTarget->setValue(std::to_string(p ? p->target : 1));
    if (!fAmount->dragging()) fAmount->setValue(p ? (float)p->amount : 1);
    fOn->setValue(fR.on() ? "1" : "0");
    fOn->setHidden(!fR.applied());
    fApply->setText(fR.stale() ? "Apply changes" : fR.applied() ? "Applied" : "Apply");
    fApply->setEnabled(fR.canApply() && !run);
    fRoom->invalidate();
    fCurve->invalidate();
    body->relayout();
  }

 private:
  static std::string num(double m) { char t[24]; if (m < 1) std::snprintf(t, sizeof t, "%.0f cm", m * 100); else std::snprintf(t, sizeof t, "%.1f m", m); return t; }
  RoomAim aim() const { return fR.aims() && fR.takes(fRoom->chosen, kAimSpeakers) && !fR.takes(fRoom->chosen, kAimAway) ? kAimAway : kAimSpeakers; }
  ui::FaceButton* drop(ui::View* in, const char* tip, std::function<void()> f) {
    auto* b = in->add<ui::FaceButton>(ui::FaceButton::Drop, "", "", std::move(f));
    b->tip = tip;
    return b;
  }
  static std::string micName(const std::string& id) {
    static const std::vector<std::pair<const char*, const char*>> names = {{"measure", "Measurement"}, {"omni", "Small all-round"}, {"studio", "Studio"}, {"stage", "Stage"}, {"shotgun", "Shotgun"}, {"lavalier", "Clip-on"}, {"phone", "Phone or tablet"}, {"computer", "Built in"}, {"headset", "Headset"}};
    for (const auto& n : names) if (id == n.first) return n.second;
    return id;
  }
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
  static ui::MenuItem item(const std::string& name, bool on, std::function<void()> f) {
    ui::MenuItem m{name, std::move(f)};
    m.check = true;
    m.checked = on;
    return m;
  }
  void need() { if (!fR.place()) fR.add(); }
  void inputs() {
    std::vector<ui::MenuItem> v;
    AppCore* a = &fA;
    const std::string now = a->frame().prefs.text("audio.input");
    for (const std::string& c : frame::settingChoices()["audio.input"]) {
      const size_t bar = c.find('|');
      if (bar != std::string::npos) v.push_back(item(c.substr(bar + 1), c.substr(0, bar) == now, [this, a, uid = c.substr(0, bar)] { a->frame().prefs.set("audio.input", frame::Json(uid)); sync(); }));
    }
    menu(fInput, std::move(v));
  }
  void mics() {
    std::vector<ui::MenuItem> v;
    need();
    for (const al::room::MicKind& m : al::room::micKinds()) v.push_back(item(micName(m.id), fR.place()->mic == m.id, [this, id = std::string(m.id)] { fR.setMic(id); }));
    v.push_back({"-"});
    const std::string file = fR.place()->micName;
    v.push_back({file.empty() ? "Calibration File…" : file, [this] { fA.host().openFileDialog([this](std::vector<std::string> f) { if (!f.empty() && !fR.setMicFile(f[0])) fSay->setText("No microphone curve in this file"); }); }});
    menu(fMic, std::move(v));
  }
  void kinds() {
    std::vector<ui::MenuItem> v;
    need();
    int g = 0;
    for (const RoomKind& k : roomKinds()) {
      if (k.group != g) v.push_back({"-"});
      g = k.group;
      v.push_back(item(k.name, fR.place()->kind == k.id, [this, id = std::string(k.id)] { fR.setKind(id); }));
    }
    menu(fKind, std::move(v));
  }
  void counts() {
    std::vector<ui::MenuItem> v;
    need();
    for (int n : {1, 3, 5}) v.push_back(item(n == 1 ? "1 Spot" : std::to_string(n) + " Spots", fR.place()->count == n, [this, n] { fR.setCount(n); }));
    v.push_back({"-"});
    v.push_back(item("Two Speakers", fR.place()->speakers == 2, [this] { fR.setSpeakers(2); }));
    v.push_back(item("One Small Speaker", fR.place()->speakers == 1, [this] { fR.setSpeakers(1); }));
    menu(fCount, std::move(v));
  }
  void places() {
    std::vector<ui::MenuItem> v;
    RoomFix* r = &fR;
    need();
    for (int i = 0; i < (int)r->places().size(); ++i) {
      ui::MenuItem m = item(r->places()[(size_t)i].name, i == r->now(), [r, i] { r->pick(i); });
      m.sub = r->places()[(size_t)i].output;
      v.push_back(std::move(m));
    }
    v.push_back({"-"});
    v.push_back({"New Place", [r] { r->add(); }});
    v.push_back({"Rename…", [this, r] { ui::askText(fA.ui(), "Rename place", r->place()->name, [r](const std::string& n) { r->rename(n); }); }});
    v.push_back({"Reset All Spots", [r] { r->resetAll(); }});
    ui::MenuItem d{"Delete This Place", [this, r] {
      ui::openDialog(fA.ui(), "Delete “" + r->place()->name + "”?", "To get it back, you have to measure again.", {"Cancel", "Delete"}, [r](int i) { if (i == 1) r->remove(); });
    }};
    d.danger = true;
    v.push_back(std::move(d));
    menu(fName, std::move(v));
  }
  AppCore& fA;
  RoomFix& fR;
  RoomView* fRoom = nullptr;
  CurveView* fCurve = nullptr;
  ui::Label* fSay = nullptr;
  ui::FaceButton *fInput = nullptr, *fMic = nullptr, *fKind = nullptr, *fCount = nullptr, *fName = nullptr, *fGo = nullptr, *fStop = nullptr, *fAgain = nullptr, *fReset = nullptr, *fApply = nullptr;
  frame::SegRow *fLoud = nullptr, *fTarget = nullptr, *fOn = nullptr;
  ui::Slider* fAmount = nullptr;
};
}  // namespace

void openRoomWindow(AppCore& app) {
  if (rest::Sheet* s = rest::findSheet("room correction")) { s->close(); return; }
  if (app.sound()) app.sound()->findDevices(false);
  rest::Sheet* s = rest::openSheet(app, "room correction", std::make_unique<RoomSheet>(app));
  app.ui().placeLayer(s, {std::max(8.f, (app.ui().size().width() - kW) / 2), 96});
}

}  // namespace fn
