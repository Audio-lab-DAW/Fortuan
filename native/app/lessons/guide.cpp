// Fortuan Native: the box, the ring, the green result and the hand of a tutorial (guide.h).
#include "lessons/guide.h"

#include <cmath>

#include "core/safe_text.h"
#include "core/ui/anim.h"
#include "include/core/SkPathBuilder.h"
#include "tips/stage.h"
#include "yoga/Yoga.h"

namespace fn::lessons {

using namespace fn::ui;

namespace {
constexpr float kBox = 324, kGap = 32;  // the gap holds the arrow
constexpr float kLine = 1.9f, kRing = 4, kShort = 6;  // the line around box and arrow, the ring's distance, where the arrow stops before it
constexpr double kSlide = .4;           // seconds; a long way takes up to half as long again, and the arrow going first a quarter

float ease(float p) { p = std::clamp(p, 0.f, 1.f); return p < .5f ? 4 * p * p * p : 1 - std::pow(2 - 2 * p, 3.f) / 2; }
float mix(float a, float b, float t) { return a + (b - a) * t; }
SkPoint mix(SkPoint a, SkPoint b, float t) { return {mix(a.x(), b.x(), t), mix(a.y(), b.y(), t)}; }

// The arrow: it grows out of the side of the box and ends in a round point at `t`. It starts at the nearest place inside the
// box, so while the box slides it wanders around the corners by itself. Empty when the point is inside the box.
SkPath arrowOf(const SkRect& b, SkPoint t) {
  if (b.contains(t.x(), t.y())) return SkPath();
  const float ix = std::min(34.f, b.width() / 2), iy = std::min(34.f, b.height() / 2);
  const SkPoint r{std::clamp(t.x(), b.left() + ix, b.right() - ix), std::clamp(t.y(), b.top() + iy, b.bottom() - iy)};
  SkPoint d = t - r;
  const float all = d.length();
  if (all < 3) return SkPath();
  float u = 1;  // how far along the way the box ends
  if (d.x() > 0) u = std::min(u, (b.right() - r.x()) / d.x());
  if (d.x() < 0) u = std::min(u, (b.left() - r.x()) / d.x());
  if (d.y() > 0) u = std::min(u, (b.bottom() - r.y()) / d.y());
  if (d.y() < 0) u = std::min(u, (b.top() - r.y()) / d.y());
  const SkPoint e{r.x() + d.x() * u, r.y() + d.y() * u};
  const float len = all * (1 - u);
  if (len < 2) return SkPath();
  d.scale(1 / all);
  const SkPoint n{-d.y(), d.x()};
  const float wide = std::min(30.f, .4f * (std::fabs(n.x()) * b.width() + std::fabs(n.y()) * b.height()));
  auto at = [&](float along, float side) { return SkPoint{e.x() + d.x() * along + n.x() * side, e.y() + d.y() * along + n.y() * side}; };
  const float back = -std::min(1.f, 2 * std::fabs(d.x() * d.y())) * wide - 1, point = std::min(4.5f, len / 2);
  auto foot = [&](float side) {  // never beside the box
    SkPoint q = at(back, side);
    if (std::fabs(d.y()) <= .9f) q.fY = std::clamp(q.y(), b.top() + 7, b.bottom() - 7);
    if (std::fabs(d.x()) <= .9f) q.fX = std::clamp(q.x(), b.left() + 7, b.right() - 7);
    return q;
  };
  SkPathBuilder p;
  p.moveTo(foot(-wide)).quadTo(at(len * .2f, -wide * .66f), at(len - point, -3.4f)).quadTo(at(len + 1, 0), at(len - point, 3.4f)).quadTo(at(len * .2f, wide * .66f), foot(wide)).close();
  return p.detach();
}

// the box has its place, its clicks and its corner, and nothing to paint: Guide::paint draws box and arrow as one shape
class Body : public Box {
 public:
  Body() : Box(Box::Panel2, kWindowCorner, false) {}
  void paint(SkCanvas*, const Ctx&) override {}
};

SkPaint fillOf(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
SkPaint lineOf(SkColor c, float w) { SkPaint p = fillOf(c); p.setStyle(SkPaint::kStroke_Style); p.setStrokeWidth(w); p.setStrokeCap(SkPaint::kRound_Cap); p.setStrokeJoin(SkPaint::kRound_Join); return p; }
void tickIn(SkCanvas* c, const SkRect& r, SkColor col) {
  SkPathBuilder b;
  b.moveTo(r.left() + r.width() * .27f, r.top() + r.height() * .53f).lineTo(r.left() + r.width() * .44f, r.top() + r.height() * .69f).lineTo(r.left() + r.width() * .74f, r.top() + r.height() * .33f);
  c->drawPath(b.detach(), lineOf(col, 1.6f));
}

// one step in the list: a dot (green with a tick when it is done, the accent for the one now) and its name
class StepRow : public View {
 public:
  StepRow(Guide* g, int at, const char* title) : fG(g), fAt(at) {
    row().alignItems(1).gap(7);
    height(20);
    YGNodeStyleSetPadding(node(), YGEdgeLeft, 21);
    cursor = Cursor::Point;
    fL = add<Label>(title, 1, Label::Custom);
    fL->oneLine();
    fL->shrink(1);
    fL->colorFn = [this](const Theme& t) { return fNow || hovered() ? t.ink : t.mut; };
  }
  void set(bool done, bool now) {
    if (done == fDone && now == fNow) return;
    fDone = done;
    fNow = now;
    fL->setWeight(now ? 600 : 400);
    fL->refresh();
    invalidate();
  }
  void hoverChanged() override { fL->refresh(); invalidate(); }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect r = SkRect::MakeXYWH(1, bounds().height() / 2 - 6.5f, 13, 13);
    if (fDone) { c->drawOval(r, fillOf(x.th.ok)); tickIn(c, r, inkOn(x.th.ok)); if (fNow) c->drawOval(r.makeOutset(1.5f, 1.5f), lineOf(x.th.accent, 1.2f)); }
    else if (fNow) c->drawOval(r, fillOf(x.th.accent));
    else c->drawOval(r.makeInset(.5f, .5f), lineOf(x.th.mut, 1));
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.kind == PointerEvent::Down && e.button == 0) return true;
    if (e.kind == PointerEvent::Up && bounds().contains(p.x(), p.y())) { fG->jumpTo(fAt); return true; }
    return e.kind == PointerEvent::Up;
  }
  std::string describe() const override { return fL->text(); }

 private:
  Guide* fG;
  int fAt;
  Label* fL;
  bool fDone = false, fNow = false;
};

class Shut : public Button {
 public:
  explicit Shut(std::function<void()> go) : Button("", std::move(go)) { width(24).height(22); tip = "Close"; menuMark = false; label()->setHidden(true); YGNodeStyleSetMinHeight(node(), 22); }
  void paint(SkCanvas* c, const Ctx& x) override {
    if (hovered()) c->drawRRect(SkRRect::MakeRectXY(bounds(), ctlCorner(5), ctlCorner(5)), fillOf(withAlpha(x.th.ink, .1f)));
    const SkPoint m{bounds().centerX(), bounds().centerY()};
    const SkPaint p = lineOf(hovered() ? x.th.ink : x.th.lab, 1.4f);
    c->drawLine(m.x() - 4, m.y() - 4, m.x() + 4, m.y() + 4, p);
    c->drawLine(m.x() + 4, m.y() - 4, m.x() - 4, m.y() + 4, p);
  }
  std::string describe() const override { return "Close tutorial"; }
};
}  // namespace

Guide::Guide(Runner& r) : R(r) {
  ownSize = wholeWindow = true;
  movable = false;
  onTop = stays = true;
  dimsUnder = false;
  outset = 0;
  winId = "tutorial";
  fBox = add<Body>();
  fBox->width(kBox).padding(11).gap(5);
  YGNodeStyleSetPositionType(fBox->node(), YGPositionTypeAbsolute);
  fBox->alpha = 0;  // until it has its place
  View* head = fBox->add<View>();
  head->row().alignItems(1).gap(6);
  fName = head->add<Label>("", 1, Label::Mut, 600);
  fName->grow();
  fName->oneLine();
  head->add<Shut>([this] { act(Close); });
  fSteps = fBox->add<View>();
  View* t = fBox->add<View>();
  t->row().gap(6);
  YGNodeStyleSetMargin(t->node(), YGEdgeTop, 3);
  fTick = t->add<Label>("✓", 3, Label::Custom, 700);
  fTick->colorFn = [](const Theme& th) { return th.ok; };
  fTitle = t->add<Label>("", 3, Label::Ink, 600);
  fTitle->shrink(1);
  fTitle->lines(2);
  fHow = fBox->add<Label>("", 2, Label::Lab);
  fHow->lines(3);
  fLive = fBox->add<Label>("", 2, Label::Custom);
  fLive->colorFn = [this](const Theme& th) { return R.ok ? th.ok : th.accent; };
  fLive->lines(2);
  fRow = fBox->add<View>();
  fRow->row().gap(6).alignItems(1);
  YGNodeStyleSetMargin(fRow->node(), YGEdgeTop, 5);
  auto b = [&](const char* text, Do a, bool lit = false) {
    Button* q = fRow->add<Button>(text, [this, a] { act(a); });
    q->glows = false;
    q->menuMark = false;
    q->setOn(lit);
    return q;
  };
  fSkip = b("Skip", Skip);
  fList = b("Tutorials", List);
  fRow->add<View>()->grow();
  fShow = b("Show me", Show);
  fDoIt = b("Do it for me", DoIt);
  fStop = b("Stop", Stop);
  fTake = b("Take away", Take);
  fKeep = b("Keep", Keep, true);
  fNext = b("Next", Next, true);
  fMore = b("", Next, true);
}
Guide::~Guide() {
  if (R.guide != this) return;
  R.guide = nullptr;  // closed with all windows: the tutorial is over
  R.les = nullptr;
  R.ended = false;
  R.hand.on = false;
}

void Guide::open(Runner& r) {
  ui::Window& W = r.app.ui();
  Guide* was = r.guide;
  auto g = std::make_unique<Guide>(r);
  Guide* p = g.get();
  r.guide = p;
  if (was) {  // it goes on from where the one before stands
    p->fAt = p->fTo = was->fAt;
    p->fSeen = was->fSeen;
    p->fSide = was->fSide;
    p->fWas = was->fWas;
    W.closeLayer(was);
  }
  W.openLayer(std::move(g), {0, 0}, false, false);
  p->refresh();
  p->wakeAt(W.now());
  if (r.hand.on) p->animate();
}

// ---- keys: the window under it has them, as if it were not here
ui::View* Guide::below() const {
  bool past = false;
  const std::vector<View*> L = window()->layers();
  for (auto it = L.rbegin(); it != L.rend(); ++it) {
    if (*it == this) { past = true; continue; }
    if (!past || window()->isNotice(*it) || *it == window()->tooltip()) continue;
    return window()->behindOver(*it) ? nullptr : *it;
  }
  return nullptr;
}
bool Guide::key(const KeyEvent& e) {
  if (e.key == Key::Escape && R.hand.on) { act(Stop); return true; }
  View* b = below();
  if (!b) return false;
  if (b->key(e)) return true;
  if (e.key == Key::Escape && !b->stays) { window()->closeLayer(b); return true; }
  return false;
}
bool Guide::text(const TextEvent& e) { View* b = below(); return b && b->text(e); }
bool Guide::ownsSpace() const { View* b = below(); return b && b->ownsSpace(); }

// ---- the words
namespace {
std::string withKeys(AppCore& app, std::string s) {  // {file.export} = its key now
  for (size_t a; (a = s.find('{')) != std::string::npos;) {
    const size_t b = s.find('}', a);
    if (b == std::string::npos) break;
    const std::string id = s.substr(a + 1, b - a - 1), key = app.frame().cmds.keyText(id);
    const frame::CommandDef* d = app.frame().cmds.find(id);
    s.replace(a, b - a + 1, !key.empty() ? key : d ? "\"" + d->title + "\"" : id);
  }
  return s;
}
std::string wayOf(Runner& R, const Place& p) {
  if (!p.way.empty()) return p.way;
  if (!p.type.empty()) return "Type " + p.type;
  switch (p.act) {
    case Place::Twice: case Place::Draw: return "Double-click";
    case Place::Right: return "Right-click";
    case Place::Sweep: return "Right-drag";
    case Place::Keys: {
      std::string s;
      for (auto& id : p.keys) if (const std::string k = R.app.frame().cmds.keyText(id); !k.empty()) s += (s.empty() ? "" : ", then ") + k;
      return s;
    }
    default: return "";
  }
}
}  // namespace

void Guide::build() {
  fFor = R.les;
  fSteps->clearChildren();
  for (size_t k = 0; k < R.les->steps.size(); ++k) fSteps->add<StepRow>(this, (int)k, R.les->steps[k].title);
}
void Guide::words() {
  if (fFor != R.les) build();
  const bool busy = R.hand.on, end = R.ended, film = R.filmAdded(), ask = end && !R.answered && (film || !R.added().empty());
  fName->setText(R.les->title);
  for (size_t k = 0; k < fSteps->children().size(); ++k) static_cast<StepRow*>(fSteps->children()[k].get())->set(R.did.count((int)k) > 0, !end && (int)k == R.i);
  fSteps->setHidden(end);
  const StepDef& st = R.step();
  fTick->setHidden(end ? !R.finished : !R.ok);
  if (end) {
    const size_t n = R.added().size();
    fTitle->setText(R.finished ? "Done" : "Tutorial closed");
    fHow->setText(ask ? (film ? std::string("It added practice film") + (n ? " and " + std::to_string(n) + (n == 1 ? " track" : " tracks") : "") + " to your song. Keep " + (n ? "them?" : "it?") : n == 1 ? "It added one track to your song. Keep it?" : "It added " + std::to_string(n) + " tracks to your song. Keep them?")
                  : R.answered ? (R.kept ? "What it added stays in your song." : "What it added is gone. Undo brings it back.") : "Every step stays in your song.");
    fHow->setHidden(false);
    fLive->setHidden(true);
  } else {
    fTitle->setText(st.title);
    const bool first = !fPlace.first.empty() && !R.ok;
    fHow->setText(first ? fPlace.first : withKeys(R.app, st.body));
    fHow->setRole(first ? Label::Ink : Label::Lab);
    const std::string l = R.live(st.check);
    fLive->setText(R.shows() ? "Watch the hand. It is put back after this" : (R.turn && !R.ok ? "Your turn · " : "") + l);
    fLive->setHidden(fLive->text().empty());
    fLive->refresh();
  }
  const LessonDef* more = end && !ask && R.finished ? nextOf(R.les->id) : nullptr;
  fSkip->setHidden(end || R.ok || busy);
  fShow->setHidden(end || R.ok || busy || !st.fix);
  fDoIt->setHidden(end || R.ok || busy || !st.fix);
  fStop->setHidden(end || !busy);
  fNext->setHidden(end || !R.ok || busy);
  fNext->setText(R.i + 1 == (int)R.les->steps.size() ? "Finish" : "Next");
  fKeep->setHidden(!ask);
  fTake->setHidden(!ask);
  fList->setHidden(!end || ask);
  fMore->setHidden(!more);
  if (more) fMore->setText(std::string("Next: ") + more->title);
}

// ---- where everything stands
SkRect Guide::chipRect() const {
  if (fChip.empty() || fPlace.r.isEmpty() || R.ok) return SkRect::MakeEmpty();
  const float w = 6.6f * (float)fChip.size() + 16;
  const SkSize s = window()->size();
  float x = fPlace.r.right() + 9, y = fPlace.r.centerY() - 10;
  if (!fPlace.around.isEmpty()) x = fPlace.around.right() + 6;  // beside the menu, not over it
  if (x + w > s.width() - 6) x = std::min(fPlace.r.left(), fPlace.around.isEmpty() ? 1e9f : fPlace.around.left()) - 9 - w;
  return SkRect::MakeXYWH(std::max(4.f, x), std::clamp(y, 4.f, std::max(4.f, s.height() - 24)), w, 20);
}
SkRect Guide::reach() const {
  SkRect r = fPlace.r;
  for (auto& g : fPlace.ghost) r.join(g);
  r.join(chipRect());
  r.join(fPlace.around);
  return r;
}
SkRect Guide::handRect() const { return R.hand.on ? SkRect::MakeXYWH(R.hand.at.x() - 24, R.hand.at.y() - 24, 56, 60) : SkRect::MakeEmpty(); }

void Guide::stand() {
  const SkRect f = fBox->frame();
  const float w = f.width(), h = f.height();
  if (w < 10 || h < 10) { fFresh = window()->now(); return; }
  const SkSize W = window()->size();
  const SkRect keep = reach(), screen = SkRect::MakeLTRB(7, 7, W.width() - 7, W.height() - 7);
  struct Spot { SkRect r; char side; };
  std::vector<Spot> L;
  auto put = [&](float x, float y, char s) { L.push_back({SkRect::MakeXYWH(std::round(x), std::round(y), w, h), s}); };
  if (!fPlace.r.isEmpty()) {
    const SkRect t = keep;
    const SkPoint grip = this->grip();
    const float ax = std::clamp(grip.x() - w / 2, 8.f, std::max(8.f, W.width() - w - 8)), ay = std::clamp(grip.y() - h / 2, 8.f, std::max(8.f, W.height() - h - 8));
    std::string order = "brla";
    if (t.top() > W.height() * .55f) order = "arlb";                                       // the bars and devices at the foot: above them
    else if (t.width() < 260 && t.left() < W.width() * .35f && t.top() > 90) order = "rbal";  // the headers: beside them
    if (fSide) order.insert(order.begin(), fSide);                                         // where it stands, as long as it can
    for (float gap : {kGap, kGap * .6f}) for (char s : order) {  // closer rather than away from it
      if (s == 'b') put(ax, t.bottom() + gap, s);
      if (s == 'a') put(ax, t.top() - gap - h, s);
      if (s == 'r') put(t.right() + gap, ay, s);
      if (s == 'l') put(t.left() - gap - w, ay, s);
    }
  } else if (!fStands.isEmpty()) {
    put(fStands.left(), std::min(fStands.top(), W.height() - h - 8), 0);
  }
  put(W.width() - w - 14, W.height() - h - 60, 0);
  put(14, W.height() - h - 60, 0);
  put(W.width() - w - 14, 50, 0);
  put(14, 50, 0);
  const Spot* best = nullptr;
  for (auto& s : L)
    if (screen.contains(s.r) && !(s.r.makeOutset(4, 4)).intersects(keep.isEmpty() ? SkRect::MakeXYWH(-9, -9, 1, 1) : keep)) { best = &s; break; }
  if (!best) {  // it is everywhere: the corner that hides least of it
    float least = 1e9f;
    for (size_t k = L.size() - 4; k < L.size(); ++k) {
      SkRect over = L[k].r.makeOutset(4, 4), on = over;
      const float a = (over.intersect(keep) ? over.width() * over.height() : 0) + (on.intersect(fPlace.r) ? 1e6f : 0);
      if (a < least) { least = a; best = &L[k]; }
    }
  }
  const bool shown = fBox->alpha > 0, moved = best->r != fStands || !shown, other = W != fWas;
  fSide = best->side;
  fWas = W;
  if (moved) {
    fStands = best->r;
    YGNodeStyleSetPosition(fBox->node(), YGEdgeLeft, fStands.left());
    YGNodeStyleSetPosition(fBox->node(), YGEdgeTop, fStands.top());
    fBox->alpha = 1;
    fBox->relayout();
  }
  aim(other && fSeen);
}

// ---- the slide
SkPoint Guide::grip() const {
  const SkRect& r = fPlace.r;
  if (fPlace.hold.x() >= 0) return fPlace.hold;
  return {fPlace.act != Place::Drag && r.width() > 140 ? r.left() + 60 : r.centerX(), r.centerY()};
}
// just before the ring, and before a green result or a menu that lies between
SkPoint Guide::tipAt(const SkRect& b) const {
  if (!fSide || fPlace.r.isEmpty()) return {b.centerX(), b.centerY()};
  const SkPoint g = grip();
  SkRect r = fPlace.r.makeOutset(kRing, kRing);
  const bool upright = fSide == 'a' || fSide == 'b';
  auto past = [&](const SkRect& o) {
    if (o.isEmpty() || (upright ? g.x() < o.left() - 8 || g.x() > o.right() + 8 : g.y() < o.top() - 8 || g.y() > o.bottom() + 8)) return;
    r.join(o);
  };
  for (auto& o : fPlace.ghost) past(o);
  past(chipRect());
  past(fPlace.around);
  if (fSide == 'b') return {g.x(), std::min(r.bottom() + kShort, b.top() - 3)};
  if (fSide == 'a') return {g.x(), std::max(r.top() - kShort, b.bottom() + 3)};
  if (fSide == 'r') return {std::min(r.right() + kShort, b.left() - 3), g.y()};
  return {std::max(r.left() - kShort, b.right() + 3), g.y()};
}
void Guide::aim(bool jump) {
  Look to;
  to.box = fStands;
  to.ring = fPlace.r;
  to.tip = tipAt(fStands);
  if (fSeen && to == fTo) return;
  auto way = [](SkPoint a, SkPoint b) { return SkPoint::Distance(a, b); };
  const float d = std::max(way({to.box.centerX(), to.box.centerY()}, {fTo.box.centerX(), fTo.box.centerY()}), way(to.tip, fTo.tip));
  if (!fSeen || jump || Tween::instant || (!fSlides && d < (fStep == R.i ? 30 : 2))) {  // the thing itself moved a little (the song scrolls): it stays at it
    fStep = R.i;
    fSeen = true;
    fSlides = false;
    fTo = to;
    show(to);
  } else if (d < 30) {
    fTo = to;  // on its way already
    show(fAt);  // fStands is new: it stays where it is seen
  } else {
    fStep = R.i;
    fFrom = fAt;
    if (fSlides) fFrom.ring = slid() < .5f ? fFrom.ring : fTo.ring;
    fTo = to;
    fSlides = true;
    fGo = -1;
    fSecs = kSlide * (.8 + .5 * std::min(1.f, d / 700)) * 1.25;
    show(fFrom);
    animate();
  }
}
float Guide::slid() const { return !fSlides ? 1.f : fGo < 0 ? 0.f : (float)std::clamp((fNow - fGo) / fSecs, 0., 1.); }
bool Guide::glide(double now) {
  if (!fSlides) return false;
  for (const View* v = window()->captured(); v; v = v->parent())
    if (v == fBox) {  // the mouse is down on one of its buttons: it waits, so the click counts
      if (fGo >= 0) fGo += now - fNow;
      fNow = now;
      return true;
    }
  if (fGo < 0) fGo = now;  // the first picture after a rest starts the clock
  fNow = now;
  const float p = slid();
  if (p >= 1 || Tween::instant) { fSlides = false; show(fTo); return false; }
  const float e = ease((p - .3f) / .7f), first = ease(p / .55f);
  Look l = fTo;
  const SkPoint q = mix({fFrom.box.left(), fFrom.box.top()}, {fTo.box.left(), fTo.box.top()}, e);
  l.box.offsetTo(q.x(), q.y());
  l.tip = mix(fFrom.tip, fTo.tip, first);
  show(l);
  return true;
}
void Guide::show(const Look& l) {
  fAt = l;
  const float k = std::max(1.f, pixelScale());
  const SkPoint off{std::round((l.box.left() - fStands.left()) * k) / k, std::round((l.box.top() - fStands.top()) * k) / k};
  invalidate(fDrew);
  if (off != scrollOff) { scrollOff = off; relayout(); }  // the box moves as it is: nothing is measured again
  fDrew = shape();
  invalidate(fDrew);
  if (!fFrom.ring.isEmpty()) invalidate(fFrom.ring.makeOutset(12, 12));
  if (!fPlace.r.isEmpty()) invalidate(reach().makeOutset(16, 16));
}
SkRect Guide::shape() const {
  SkRect r = SkRect::MakeXYWH(fAt.box.left(), fAt.box.top(), fStands.width(), fStands.height());
  r.join(SkRect::MakeXYWH(fAt.tip.x() - 1, fAt.tip.y() - 1, 2, 2));
  return r.makeOutset(14, 14);
}

void Guide::refresh() {
  if (!R.les || !window()) return;
  Place p = R.ended ? Place{} : R.place();
  // nothing to point at behind a dialog, and nothing to open first for a step that is right already
  if (!p.r.isEmpty() && window()->dialogOpen() && !window()->viewUnder({p.r.centerX(), p.r.centerY()}, this)) p = Place{};
  if (R.ok && !p.first.empty()) p = Place{};
  if (!(p == fPlace)) {
    invalidate(reach().makeOutset(16, 16));
    fPlace = p;
    fChip = p.goal.empty() ? wayOf(R, p) : p.goal;
    invalidate(reach().makeOutset(16, 16));
    fFresh = window()->now();
  }
  words();
  const SkSize s{fBox->frame().width(), fBox->frame().height()};
  if (s != fSized) { fSized = s; fFresh = window()->now(); }
  stand();
  if (window()->now() - fFresh < .3) animate();
}

bool Guide::tick(double now) {
  if (!R.les) return false;
  const bool more = glide(now);
  if (R.hand.on) {
    const SkRect was = fHandWas;
    R.handStep(now);
    if (!R.les || R.guide != this) return false;
    fHandWas = handRect();
    if (!was.isEmpty()) invalidate(was);
    if (!fHandWas.isEmpty()) invalidate(fHandWas);
    if (!R.hand.on) refresh();
    return true;
  }
  if (!fHandWas.isEmpty()) { invalidate(fHandWas); fHandWas = SkRect::MakeEmpty(); }
  if (now - fFresh >= .3) return more;
  refresh();
  return true;
}

void Guide::wake(double now) {
  const Do a = fDo;
  const int j = fJump;
  fDo = None;
  fJump = -1;
  Runner& r = R;
  if (!r.les || r.guide != this) return;
  AppCore& app = r.app;
  switch (a) {  // some of them close this: only r and app from there on
    case Close: lessons::close(); break;
    case Skip: lessons::next(); break;
    case Show: lessons::showMe(); break;
    case DoIt: lessons::doIt(); break;
    case Stop: r.stopHand(); break;
    case Keep: case Take: lessons::keep(a == Keep); break;
    case List: lessons::end(); openList(app); return;
    case Next:
      if (!r.ended) { lessons::next(); break; }
      if (const LessonDef* l = nextOf(r.les->id)) { const std::string id = l->id; const int p = progress(id); lessons::start(id, p); return; }
      break;
    case None: break;
  }
  if (!r.les || r.guide != this) return;
  if (j >= 0) lessons::jump(j);
  r.pass();
  if (!r.les || r.guide != this) return;
  // a window that was opened over it: in front of that one again. A menu closes by itself
  ui::Window* W = window();
  bool above = false, past = false;
  for (View* l : W->layers()) {
    if (past && !W->isNotice(l) && l != W->tooltip()) above = true;
    if (l == this) past = true;
  }
  if (above && (!W->menuOpen(this) || !fPlace.around.isEmpty())) { open(r); return; }  // the row of a menu it shows: in front of that
  wakeAt(now + .15);
}

// ---- the marks
void Guide::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  const float at = slid(), old = std::clamp(1 - at / .4f, 0.f, 1.f), in = fSlides ? std::clamp((at - .6f) / .4f, 0.f, 1.f) : 1;
  const float q = ctlCorner(7);
  auto ringAt = [&](const SkRect& r, SkColor col) {
    c->drawRRect(SkRRect::MakeRectXY(r.makeOutset(kRing, kRing), q, q), lineOf(withAlpha(col, .22f), 7));
    c->drawRRect(SkRRect::MakeRectXY(r.makeOutset(kRing, kRing), q, q), lineOf(col, 2));
  };
  // the ring fades over: out at the thing before, in at the next one
  auto faded = [&](const SkRect& around, float a) { const SkRect all = around.makeOutset(16, 16); c->saveLayerAlphaf(&all, a); };
  if (fSlides && old > 0 && !fFrom.ring.isEmpty()) { faded(fFrom.ring, old); ringAt(fFrom.ring, t.accent); c->restore(); }
  if (!fPlace.r.isEmpty() && in > 0) {
    if (in < 1) faded(reach(), in);
    const SkColor col = R.ok ? t.ok : t.accent;
    for (auto& g : fPlace.ghost) {
      const float r = std::min(3.f, g.height() / 3);
      c->drawRRect(SkRRect::MakeRectXY(g, r, r), fillOf(withAlpha(t.ok, .3f)));
      c->drawRRect(SkRRect::MakeRectXY(g.makeInset(.75f, .75f), r, r), lineOf(t.ok, 1.5f));
    }
    if (fPlace.zoneA >= 0 && fPlace.zoneB > fPlace.zoneA && !R.ok) {
      const SkRect& r = fPlace.dial.isEmpty() ? fPlace.r : fPlace.dial;
      const float a = std::clamp(fPlace.zoneA, 0.f, 1.f), b = std::clamp(fPlace.zoneB, 0.f, 1.f);
      const SkPaint p = lineOf(t.ok, 3);
      if (r.width() > 2.2f * r.height()) c->drawLine(r.left() + r.width() * a, r.bottom() + 1, r.left() + r.width() * b, r.bottom() + 1, p);
      else if (r.height() > 2.2f * r.width()) c->drawLine(r.right() + 1, r.bottom() - r.height() * a, r.right() + 1, r.bottom() - r.height() * b, p);
      else {
        const float k = std::min(r.width(), r.height()) / 2 + 2.5f;
        c->drawArc(SkRect::MakeLTRB(r.centerX() - k, r.centerY() - k, r.centerX() + k, r.centerY() + k), 135 + 270 * a, 270 * (b - a), false, p);
      }
    }
    ringAt(fPlace.r, col);
    if (const SkRect k = chipRect(); !k.isEmpty()) {
      const SkColor back = fPlace.goal.empty() ? t.accent : t.ok;  // how to press it, or the number it should reach
      c->drawRRect(SkRRect::MakeRectXY(k, 5, 5), fillOf(back));
      const SkFont f = x.text.inter(600, 11.5f);
      utf8::draw(c, fChip, k.centerX() - utf8::width(f, fChip) / 2, k.centerY() + 4, f, fillOf(inkOn(back)));
    }
    if (in < 1) c->restore();
  }
  // box and arrow, one shape: a fat line around both, then both filled over it, so no line is left between them
  if (fBox->alpha <= 0 || !fSeen) return;
  const float k = fBox->cornerRadius();
  const SkRect b = fBox->winRect();
  const SkRRect box = SkRRect::MakeRectXY(b, k, k);
  const SkPath arrow = arrowOf(b, fAt.tip);
  auto both = [&](const SkPaint& p) { c->drawRRect(box, p); if (!arrow.isEmpty()) c->drawPath(arrow, p); };
  both(lineOf(SkColorSetARGB(t.light ? 36 : 72, 0, 0, 0), 13));
  both(lineOf(R.ok || (R.ended && R.finished) ? t.ok : t.accent, 2 * kLine));
  both(fillOf(t.flat ? t.panel : t.panel2));
}
void Guide::paintOver(SkCanvas* c, const Ctx& x) {
  if (!R.hand.on) return;
  const Runner::Hand& h = R.hand;
  const double dt = x.now - h.downAt;
  if (dt >= 0 && dt < .45) c->drawCircle(h.at, 6 + 14 * (float)(dt / .45), lineOf(withAlpha(x.th.accent, 1 - (float)(dt / .45)), 2.5f));
  if (h.down) c->drawCircle(h.at, 7, fillOf(withAlpha(x.th.accent, .4f)));
  tips::drawHand(c, Cursor::Arrow, h.at, 1.35f, pixelScale());
}

}  // namespace fn::lessons
