#include "frame/settings_picker.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "arrange/draw_util.h"
#include "arrange/mouse_tools.h"
#include "frame/settings_look.h"
#include "frame/settings_mouse.h"
#include "picker/picker.h"
#include "yoga/Yoga.h"

namespace fn::frame {
using namespace ui;
using picker::Picker;
using picker::Sets;

std::string& pickerChosen() {
  static std::string id;
  return id;
}

namespace {
constexpr float kLabel = 84, kCardW = 148, kCardH = 132, kPicH = 90, kPlusW = 56;

SkRRect box(const SkRect& r, float corner) { return SkRRect::MakeRectXY(r, corner, corner); }
SkPaint ring(SkColor col, float w) {
  SkPaint p = fillP(col);
  p.setStroke(true);
  p.setStrokeWidth(w);
  return p;
}
SkColor ground(const Theme& th, bool on, bool hot) { return on ? withAlpha(th.accent, 0.16f) : withAlpha(th.ink, hot ? 0.09f : 0.045f); }

class PickerPage;

// every picker as it opens, small; the + makes another one
class PickerCards : public View {
 public:
  explicit PickerCards(PickerPage& p) : fPage(p) { setMeasured(); }
  std::string describe() const override { return "Tool Pickers"; }
  SkSize measure(float w, bool, float, bool) override { return {w, place(w)}; }
  SkRect boxOf(const std::string& id) { place(bounds().width()); for (auto& c : fCards) if (c.id == id) return c.r; return SkRect::MakeEmpty(); }
  void paint(SkCanvas* c, const Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }

 private:
  struct Card { std::string id; SkRect r; };
  float place(float w);
  PickerPage& fPage;
  std::vector<Card> fCards;
  int fHot = -1;
};

// some small drawings beside each other, one of them chosen
class Drawings : public View {
 public:
  using Draw = std::function<void(SkCanvas*, const Ctx&, const SkRect&, SkColor ink, SkColor grey)>;
  struct One { std::string value, name; Draw draw; };
  Drawings(std::string of, std::vector<One> all, std::function<std::string()> now, std::function<void(const std::string&)> pick, float w = 58, float h = 54)
      : fOf(std::move(of)), fAll(std::move(all)), fNow(std::move(now)), fPick(std::move(pick)), fW(w), fH(h) { setMeasured(); cursor = Cursor::Point; }
  std::string describe() const override { return "Drawings: " + fOf; }
  const std::string& of() const { return fOf; }
  SkSize measure(float w, bool, float, bool) override {
    const float all = (float)fAll.size() * (fW + 4) - 4, use = w >= fW ? std::min(w, all) : all;
    const int per = inRow(use);
    return {use, (float)(((int)fAll.size() + per - 1) / per) * (fH + 4) - 4};
  }
  SkRect boxOf(const std::string& v) { for (size_t i = 0; i < fAll.size(); ++i) if (fAll[i].value == v) return r((int)i); return SkRect::MakeEmpty(); }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& th = x.th;
    const std::string now = fNow();
    for (size_t i = 0; i < fAll.size(); ++i) {
      const SkRect b = r((int)i);
      const bool on = fAll[i].value == now, hot = (int)i == fHot;
      c->drawRRect(box(b, ctlCorner(3)), fillP(ground(th, on, hot)));
      if (on) c->drawRRect(box(b.makeInset(0.75f, 0.75f), ctlCorner(3)), ring(th.accent, 1.5f));
      fAll[i].draw(c, x, SkRect::MakeLTRB(b.left() + 9, b.top() + 7, b.right() - 9, b.bottom() - 18), on ? th.accent : th.lab, th.mut);
      textAt(c, x, fAll[i].name, std::round(b.centerX() - textW(x, fAll[i].name, 9.5f) / 2), b.bottom() - 6, 9.5f, on ? th.ink : th.lab);
    }
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    int i = -1;
    for (int k = 0; k < (int)fAll.size(); ++k) if (r(k).contains(p.x(), p.y())) i = k;
    if (i != fHot && e.kind == PointerEvent::Move) { fHot = i; invalidate(); }
    if (e.kind != PointerEvent::Down) return false;
    if (e.button == 0 && i >= 0) { fPick(std::string(fAll[(size_t)i].value)); invalidate(); }
    return true;
  }
  void hoverChanged() override { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }

 private:
  int inRow(float w) const { return std::max(1, (int)((w + 4.5f) / (fW + 4))); }
  SkRect r(int i) const {
    const int per = inRow(bounds().width());
    return SkRect::MakeXYWH((float)(i % per) * (fW + 4), (float)(i / per) * (fH + 4), fW, fH);
  }
  std::string fOf;
  std::vector<One> fAll;
  std::function<std::string()> fNow;
  std::function<void(const std::string&)> fPick;
  float fW, fH;
  int fHot = -1;
};

// press a button of the mouse or a key while the pointer is on it. A click first, and it waits for a key
class TriggerField : public View {
 public:
  explicit TriggerField(PickerPage& p) : fPage(p) { width(210); height(28); shrink(0); cursor = Cursor::Point; }
  ~TriggerField() override { wait(false); }
  std::string describe() const override { return "Button or key that opens it"; }
  bool sideButtons() const override { return true; }
  bool canFocus() const override { return true; }
  bool keyIsButton(Key k, uint32_t, SkPoint) const override { return canHold(k); }
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  void focusChanged() override { if (!focused()) wait(false); }
  void paint(SkCanvas* c, const Ctx& x) override;

 private:
  void wait(bool on) {
    if (on == fWait) return;
    fWait = on;
    if (window()) window()->keyCapture = on;
    if (on) focus();
    invalidate();
  }
  PickerPage& fPage;
  bool fWait = false;
};

class PickerPage : public View {
 public:
  explicit PickerPage(Prefs& p) : fP(p) {
    gap(12);
    fObs = p.observe([this](const std::string& id) {
      if (id == "arrange.mouseTools") { again(); return; }
      if (id != picker::kPref && id != picker::kWheel) return;
      if (fMine) { if (fCards) fCards->invalidate(); } else again();
    });
  }
  ~PickerPage() override { fP.unobserve(fObs); }
  std::string describe() const override { return "Tool Picker…: page"; }
  void wake(double) override { if (std::exchange(fAgain, false)) build(); }

  const std::vector<Picker>& all() const { static const std::vector<Picker> none; return picker::systemOf() ? picker::systemOf()->sets().all : none; }
  const Picker* now() const {
    for (const Picker& p : all()) if (p.id == pickerChosen()) return &p;
    return all().empty() ? nullptr : &all()[0];
  }
  void choose(const std::string& id) { pickerChosen() = id; again(); }
  void change(const std::function<void(Picker&)>& f, bool quiet = false) {  // quiet: something is typed, the page stays as it is
    if (!now()) return;
    const std::string id = now()->id;
    Sets s = picker::systemOf()->sets();
    for (Picker& p : s.all) if (p.id == id) f(p);
    write(std::move(s), quiet);
  }
  void trigger(const MouseTrigger& t) { change([&](Picker& p) { p.on = t; }); }
  void say(const std::string& s) { fSay = s; again(); }
  void more(SkPoint at) {
    std::vector<ui::MenuItem> v;
    auto add = [&](Picker p, const std::string& name) {
      ui::MenuItem m;
      m.label = name;
      m.run = [this, p]() mutable {
        Sets s = picker::systemOf()->sets();
        if (p.id.empty()) p.id = picker::newId(s);
        pickerChosen() = p.id;
        s.all.push_back(std::move(p));
        write(std::move(s), false);
      };
      v.push_back(std::move(m));
    };
    Picker own;
    own.name = "Picker " + std::to_string(all().size() + 1);
    own.shape = picker::Shape::Circle;
    own.slots.resize(8);
    add(own, "Empty picker");
    if (const Picker* p = now()) {
      Picker k = *p;
      k.id.clear();
      k.name += " 2";
      k.on = Picker::noTrigger();
      add(k, "Copy of " + p->name);
    }
    for (const Picker& p : picker::defaults().all) if (!picker::systemOf()->sets().find(p.id)) add(p, p.name);
    openMenu(*window(), std::move(v), at, this);
  }
  void build();
  void again() {  // on the next frame: the click that asks for it is still in one of its views
    fAgain = true;
    if (window()) wakeAt(window()->now());
  }

 private:
  void write(Sets s, bool quiet) {
    fMine = quiet;
    picker::systemOf()->set(std::move(s));
    fMine = false;
  }
  View* line(Card* c, const char* name) {
    View* r = c->add<View>();
    r->row().gap(8);
    YGNodeStyleSetAlignItems(r->node(), YGAlignCenter);
    r->add<Label>(name, 2, Label::Lab)->width(kLabel).shrink(0);
    return r;
  }
  Prefs& fP;
  PickerCards* fCards = nullptr;
  std::string fSay;
  bool fAgain = false, fMine = false;
  int fObs = 0;
};

// ============================================================================================ the pictures

float PickerCards::place(float w) {
  fCards.clear();
  float x = 0, y = 0;
  const float n = (float)fPage.all().size(), wide = std::clamp((w - kPlusW - n * 8) / std::max(1.f, n), 116.f, kCardW);  // a narrow page: smaller, so the + stays beside them
  auto put = [&](const std::string& id, float wide) {
    if (x > 0 && x + wide > w) { x = 0; y += kCardH + 8; }
    fCards.push_back({id, SkRect::MakeXYWH(x, y, wide, kCardH)});
    x += wide + 8;
  };
  for (const Picker& p : fPage.all()) put(p.id, std::floor(wide));
  if ((int)fPage.all().size() < picker::kMostPickers) put("", kPlusW);
  return y + kCardH;
}

void PickerCards::paint(SkCanvas* c, const Ctx& x) {
  const Theme& th = x.th;
  place(bounds().width());
  const Picker* now = fPage.now();
  picker::System* S = picker::systemOf();
  if (!S) return;
  for (size_t i = 0; i < fCards.size(); ++i) {
    const Card& k = fCards[i];
    const bool on = now && now->id == k.id && !k.id.empty(), hot = (int)i == fHot;
    c->drawRRect(box(k.r, cardCorner(6)), fillP(ground(th, on, hot)));
    c->drawRRect(box(k.r.makeInset(on ? 0.75f : 0.5f, on ? 0.75f : 0.5f), cardCorner(6)), ring(on ? th.accent : withAlpha(th.ink, hot ? 0.22f : 0.1f), on ? 1.5f : 1));
    if (k.id.empty()) {
      c->drawRect(SkRect::MakeXYWH(k.r.centerX() - 7, k.r.centerY() - 0.75f, 14, 1.5f), fillP(th.lab));
      c->drawRect(SkRect::MakeXYWH(k.r.centerX() - 0.75f, k.r.centerY() - 7, 1.5f, 14), fillP(th.lab));
      continue;
    }
    const Picker& p = *S->sets().find(k.id);
    Picker q = p;
    q.size = 1;
    const picker::Board b(q, S->actions(), th, x.text, {800, 800}, {1600, 1600});
    const SkRect all = b.L.bounds(), pic = SkRect::MakeXYWH(k.r.left() + 8, k.r.top() + 7, k.r.width() - 16, kPicH - 10);
    const float z = std::min({pic.width() / all.width(), pic.height() / all.height(), 0.62f});
    {
      SkAutoCanvasRestore back(c, true);
      c->translate(pic.centerX() - all.centerX() * z, pic.centerY() - all.centerY() * z);
      c->scale(z, z);
      picker::Board::Pose pose;
      pose.marks = false;
      b.paint(c, x, pose);
    }
    textAt(c, x, picker::fitted(x.text, p.name, 12, k.r.width() - 16), k.r.left() + 9, k.r.top() + kPicH + 14, 12, th.ink, false, on);
    const bool off = !p.hasTrigger(), held = !off && !S->clash(p).empty();
    textAt(c, x, picker::fitted(x.text, off ? "Off" : triggerName(p.on), 10.5f, k.r.width() - 18), k.r.left() + 9, k.r.top() + kPicH + 30, 10.5f, held ? th.warn : th.mut);
  }
}

bool PickerCards::pointer(const PointerEvent& e, SkPoint p) {
  int i = -1;
  for (int k = 0; k < (int)fCards.size(); ++k) if (fCards[(size_t)k].r.contains(p.x(), p.y())) i = k;
  if (e.kind == PointerEvent::Move && i != fHot) { fHot = i; cursor = i >= 0 ? Cursor::Point : Cursor::None; invalidate(); }
  if (e.kind != PointerEvent::Down) return false;
  if (e.button != 0 || i < 0) return e.button == 0;
  const SkRect w = winRect(), r = fCards[(size_t)i].r;
  if (fCards[(size_t)i].id.empty()) fPage.more({w.left() + r.left(), w.top() + r.bottom() + 2});
  else fPage.choose(fCards[(size_t)i].id);
  return true;
}

// ============================================================================================ its button or key

bool TriggerField::pointer(const PointerEvent& e, SkPoint) {
  if (e.kind != PointerEvent::Down) return e.kind == PointerEvent::Up;
  MouseTrigger t{e.mods & kTriggerMods, e.button};
  if (isKeyButton(e.button)) {
    t = holdOf(Key(e.button - kKeyButton));
    if (e.mods & kTriggerMods) t.mods = 0;
  }
  if (t == MouseTrigger{0, 0}) { wait(!fWait); return true; }
  wait(false);
  if (!goodTrigger(t)) { fPage.say("Right button keeps its own tool. Hold a key with it"); return true; }
  fPage.say("");
  fPage.trigger(t);
  return true;
}
bool TriggerField::key(const KeyEvent& e) {
  if (!fWait || !e.down) return false;
  const Key k = e.pad != Key::Unknown ? e.pad : e.key;
  if (k == Key::Unknown || e.repeat) return true;
  wait(false);
  if (k == Key::Escape) return true;
  if (!canHold(k)) { fPage.say(Registry::shortcutText(k, 0) + " keeps its own job"); return true; }
  fPage.say("");
  fPage.trigger(holdOf(k));
  return true;
}
void TriggerField::paint(SkCanvas* c, const Ctx& x) {
  const Theme& th = x.th;
  const Picker* p = fPage.now();
  if (!p) return;
  const SkRect r = bounds();
  c->drawRRect(box(r, ctlCorner(3)), fillP(fieldBg(th)));
  c->drawRRect(box(r.makeInset(0.5f, 0.5f), ctlCorner(3)), ring(fWait ? th.accent : withAlpha(th.ink, hovered() ? 0.35f : 0.16f), fWait ? 1.5f : 1));
  float l = 10;
  if (p->hasTrigger() && !fWait) {
    if (isHoldKey(p->on.button)) {
      const std::string k = Registry::shortcutText(keyOfHold(p->on.button), 0);
      const float w = std::max(18.f, keyCapW(k));
      drawKeyCap(c, x, k, SkRect::MakeXYWH(l, r.centerY() - 8, w, 16), th.ink);
      l += w + 8;
    } else if (p->on.button < 3) { drawMouse(c, SkRect::MakeXYWH(l, r.centerY() - 7, 10, 14), p->on.button, th.ink); l += 18; }
  }
  const std::string s = fWait ? "Press a mouse button or key" : !p->hasTrigger() ? "Off: press a button or key here" : triggerName(p->on);
  textAt(c, x, picker::fitted(x.text, s, 12, r.width() - l - 8), l, r.centerY() + 4.3f, 12, fWait ? th.accent : p->hasTrigger() ? th.ink : th.lab);
}

// ============================================================================================ the page

void PickerPage::build() {
  if (!window() || !picker::systemOf()) return;
  fCards = nullptr;
  clearChildren();
  picker::System* S = picker::systemOf();
  fCards = add<PickerCards>(*this);
  if (const Picker* p = now()) {
    const std::string id = p->id;
    pickerChosen() = id;
    Card* c = add<Card>();
    c->padding(12, 12).gap(10);
    View* r = line(c, "Name");
    TextField* f = r->add<TextField>(p->name, "Name", 210.f);
    f->onChange = [this](const std::string& s) { change([&](Picker& k) { k.name = s; }, true); };
    r->add<View>()->grow(1);
    r->add<Button>("Edit slots", [this, id] {
      View* top = this;
      while (top->parent()) top = top->parent();
      Window* w = window();
      const SkRect t = mouseToolsOf() ? mouseToolsOf()->timeline()->winRect() : SkRect::MakeWH(w->size().width(), w->size().height());
      picker::System* sys = picker::systemOf();
      w->closeLayer(top);
      frame::Registry* R = mouseKeysOf();
      sys->edit(id, {std::round(t.centerX()), std::round(t.centerY())}, -1, [R] { if (R) R->run("picker.page"); });  // and back here
    })->setOn(true);

    r = line(c, "Opens with");
    r->add<TriggerField>(*this);
    const std::string busy = S->clash(*p);
    if (p->hasTrigger()) {
      Button* b = r->add<Button>("Off", [this] { say(""); trigger(Picker::noTrigger()); });
      b->quiet = true;
      b->tip = "No button or key";
    }
    if (!busy.empty()) {
      r = line(c, "");
      r->add<Label>(busy, 2, Label::Custom)->colorFn = [](const Theme& th) { return th.warn; };
      r->add<Button>("Use it here", [this, id] { say(""); picker::systemOf()->useHere(id); });
    } else {
      std::string s = fSay;
      if (s.empty() && p->on.button >= 0 && isHoldKey(p->on.button) && mouseKeysOf()) {
        const Key k = keyOfHold(p->on.button);
        const CommandDef* d = mouseKeysOf()->keyed("arrange", k, 0);
        if (!d) d = mouseKeysOf()->keyed("", k, 0);
        if (d) s = "This key no longer runs " + d->title;
      }
      if (!s.empty()) line(c, "")->add<Label>(s, 1, Label::Mut);
    }

    std::vector<Drawings::One> v;
    const bool joined = p->look == picker::Look::Joined;
    for (const picker::ShapeInfo& i : picker::shapes())
      v.push_back({i.id, i.name, [s = i.shape, joined](SkCanvas* cv, const Ctx&, const SkRect& q, SkColor ink, SkColor) { picker::drawShape(cv, q, s, joined, ink); }});
    r = line(c, "Shape");
    r->add<Drawings>("shape", std::move(v), [this] { return now() ? std::string(picker::shapeInfo(now()->shape).id) : ""; }, [this](const std::string& s) {
      change([&](Picker& k) { for (const picker::ShapeInfo& i : picker::shapes()) if (s == i.id) picker::setShape(k, i.shape); });
    })->grow(1).shrink(1);

    using L = picker::Labels;
    auto slot = [](const char* tool, const char* word, bool picture) {  // one slot: its picture, its word or both
      return [=](SkCanvas* cv, const Ctx& x, const SkRect& q, SkColor ink, float cx) {
        if (picture) for (const ToolInfo& t : arrangeTools()) if (std::string(t.id) == tool) drawToolIcon(cv, t.tool, SkRect::MakeXYWH(cx - 6, *word ? q.top() - 3 : q.centerY() - 6, 12, 12), ink);
        if (*word) textAt(cv, x, word, cx - textW(x, word, 8) / 2, picture ? q.bottom() - 3 : q.centerY() + 3, 8, ink);
      };
    };
    auto two = [slot](bool pic, const char* a, const char* b) {
      return [one = slot("scissors", a, pic), other = slot("glue", b, pic)](SkCanvas* cv, const Ctx& x, const SkRect& q, SkColor ink, SkColor) { one(cv, x, q, ink, q.left() + 11); other(cv, x, q, ink, q.right() - 11); };
    };
    r = line(c, "Names");
    r->add<Drawings>("names", std::vector<Drawings::One>{{"mix", "Smart", two(true, "", "Glue")}, {"icons", "Icons", two(true, "", "")}, {"text", "Words", two(false, "Cut", "Glue")}, {"both", "Both", two(true, "Cut", "Glue")}},
      [this] { const L l = now() ? now()->labels : L::Mix; return std::string(l == L::Icons ? "icons" : l == L::Text ? "text" : l == L::Both ? "both" : "mix"); },
      [this](const std::string& s) { change([&](Picker& k) { k.labels = s == "icons" ? L::Icons : s == "text" ? L::Text : s == "both" ? L::Both : L::Mix; }); })->grow(1).shrink(1);

    auto shaped = [this](bool one) { return [this, one](SkCanvas* cv, const Ctx&, const SkRect& q, SkColor ink, SkColor) { picker::drawShape(cv, q, now() ? now()->shape : picker::Shape::Half, one, ink); }; };
    r = line(c, "Look");
    r->add<Drawings>("look", std::vector<Drawings::One>{{"joined", "One panel", shaped(true)}, {"boxes", "Boxes", shaped(false)}},
      [this] { return std::string(now() && now()->look == picker::Look::Boxes ? "boxes" : "joined"); },
      [this](const std::string& s) { change([&](Picker& k) { k.look = s == "boxes" ? picker::Look::Boxes : picker::Look::Joined; }); });
    r->add<Label>("Size", 2, Label::Lab)->margin(0);
    auto sized = [](float s) { return [s](SkCanvas* cv, const Ctx&, const SkRect& q, SkColor ink, SkColor) { cv->drawRRect(box(SkRect::MakeXYWH(q.centerX() - s / 2, q.centerY() - s / 2, s, s), ctlCorner(2)), fillP(ink)); }; };
    r->add<Drawings>("size", std::vector<Drawings::One>{{"0.82", "Small", sized(12)}, {"1", "Medium", sized(18)}, {"1.23", "Large", sized(25)}},
      [this] { const float z = now() ? now()->size : 1; return std::string(z < 0.92f ? "0.82" : z > 1.1f ? "1.23" : "1"); },
      [this](const std::string& s) { change([&](Picker& k) { k.size = s == "1" ? 1.f : s == "0.82" ? 0.82f : 1.23f; }); });

    r = line(c, "Shows");
    SegRow* g = r->add<SegRow>(std::vector<std::pair<std::string, std::string>>{{"0", "At once"}, {"0.15", "After 0.15 s"}, {"0.3", "After 0.3 s"}}, "Shows", [this](const std::string& s) { change([&](Picker& k) { k.delay = std::atof(s.c_str()); }); });
    g->setValue(p->delay < 0.08 ? "0" : p->delay < 0.22 ? "0.15" : "0.3");
    r->add<View>()->grow(1);
    const Sets usual = picker::defaults();
    if (const Picker* d = usual.find(id); d && !(*d == *p)) r->add<Button>("Reset", [this, k = *d] { say(""); change([&](Picker& o) { o = k; }); });
    r->add<Button>("Remove", [this, id] {
      Sets s = picker::systemOf()->sets();
      std::erase_if(s.all, [&](const Picker& k) { return k.id == id; });
      pickerChosen().clear();
      write(std::move(s), false);
    });
  }

  Card* c = add<Card>();
  c->padding(12, 12).gap(8);
  View* r = line(c, "Drag wheel");
  auto wheel = [](bool picks) {
    return [picks](SkCanvas* cv, const Ctx&, const SkRect& q, SkColor ink, SkColor grey) {
      drawMouse(cv, SkRect::MakeXYWH(q.centerX() - 26, q.centerY() - 7, 10, 14), 2, ink);
      if (picks) { picker::drawShape(cv, SkRect::MakeXYWH(q.centerX() - 6, q.top(), 34, q.height()), picker::Shape::Half, true, ink); return; }
      const float y = q.centerY(), l = q.centerX() - 6;  // the song, moved sideways
      for (int i = 0; i < 3; ++i) cv->drawRect(SkRect::MakeXYWH(l + 7 + (float)(i % 2) * 5, y - 9 + (float)i * 7, 15, 4), fillP(grey));
      for (int s : {-1, 1}) {
        const float at = s < 0 ? l : l + 34;
        const SkPoint v[3] = {{at, y}, {at - (float)s * 5, y - 4}, {at - (float)s * 5, y + 4}};
        cv->drawPath(SkPath::Polygon({v, 3}, true), fillP(ink));
      }
    };
  };
  r->add<Drawings>("wheel", std::vector<Drawings::One>{{"picker", "Opens picker", wheel(true)}, {"move", "Moves view", wheel(false)}}, [this] { return fP.text(picker::kWheel) == "move" ? std::string("move") : std::string("picker"); },
                   [this](const std::string& s) { fP.set(picker::kWheel, Json(s)); }, 92.f, 54.f)->shrink(0);
  r->add<View>()->grow(1);
  Button* bar = r->add<Button>("Tool Bar…", [] { if (Registry* R = mouseKeysOf()) R->run("tool.more"); });
  bar->tip = "Left, right and added mouse tools. They work beside the picker";
  line(c, "")->add<Label>(fP.text(picker::kWheel) == "move" ? "Hold it still: opens picker" : "Shift + wheel button moves view", 1, Label::Mut);
  relayout();
}

template <class F>
View* findView(View* v, const F& f) {
  if (f(v)) return v;
  for (auto& k : v->children()) if (View* r = findView(k.get(), f)) return r;
  return nullptr;
}
}  // namespace

std::function<void()> addPickerPage(View* page, Prefs& p) {
  auto* v = page->add<PickerPage>(p);
  return [v] { v->build(); };
}

View* openPickerSettings(Window& w, Prefs& p, std::function<void(const std::string&)> run) {
  const auto& sch = settingsSchema();
  const auto subs = settingSubPages("keys");
  for (size_t i = 0; i < sch.size(); ++i) {
    if (sch[i].id != "keys") continue;
    for (size_t k = 0; k < subs.size(); ++k)
      if (subs[k] == "Tool Picker") p.run["settings.page." + std::to_string(i)] = (int)k;
  }
  return openSettings(w, p, std::move(run), "keys");
}

SkRect pickerCardRect(View* page, const std::string& id) {
  View* v = findView(page, [](View* k) { return k->describe() == "Tool Pickers"; });
  return v ? static_cast<PickerCards*>(v)->boxOf(id).makeOffset(v->winRect().left(), v->winRect().top()) : SkRect::MakeEmpty();
}
SkRect pickerChoiceRect(View* page, const std::string& of, const std::string& value) {
  View* v = findView(page, [&](View* k) { return k->describe() == "Drawings: " + of; });
  return v ? static_cast<Drawings*>(v)->boxOf(value).makeOffset(v->winRect().left(), v->winRect().top()) : SkRect::MakeEmpty();
}

}  // namespace fn::frame
