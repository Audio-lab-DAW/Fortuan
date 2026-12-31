// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See load_meter.h.
#include "devices/load_meter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/ui/theme.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkDashPathEffect.h"

namespace fn::dev {
using namespace ui;
namespace {
constexpr float kH = 22;
SkPaint solid(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
std::string ms(double v) {
  char b[24];
  std::snprintf(b, sizeof b, v < 0.095 ? "%.2f ms" : v < 9.95 ? "%.1f ms" : "%.0f ms", v);
  return b;
}
}  // namespace

// ------------------------------------------------------------------------------------------------- LoadMeter
LoadMeter::LoadMeter() {
  width(kW).height(kH).shrink(0);
  cursor = Cursor::Point;
}

void LoadMeter::set(const DeviceLoad& l) {
  const bool same = l.looks(fL);
  fL = l;
  if (!same) invalidate();
}

// the number, unless a word says more: where it only jumps now and then the number looks harmless
std::string LoadMeter::shown() const {
  const bool word = fL.state == DeviceLoad::Spikes || fL.state == DeviceLoad::Gaps || fL.state == DeviceLoad::Stopped || fL.state == DeviceLoad::Off;
  return word ? fL.word() : fL.number();
}

std::string LoadMeter::hintAt(SkPoint) const {
  const std::string n = fL.state == DeviceLoad::Unknown || fL.state == DeviceLoad::Stopped ? "" : "CPU: " + fL.number() + " of one processor core. ";
  return n + fL.sentence() + " Click for more";
}

void LoadMeter::paint(SkCanvas* c, const Ctx& x) {
  const float my = std::round((bounds().height() - 3) / 2);
  const bool dim = fL.state == DeviceLoad::Off || fL.state == DeviceLoad::Unknown || fL.state == DeviceLoad::Idle;
  SkColor col = fL.colour(x.th);
  if (hovered() && !fL.warns()) col = x.th.ink; else if (dim) col = withAlpha(col, .6f);
  drawLoadSign(c, {12, my}, fL.state, col, x.th.well);
  auto t = x.text.paragraph(shown(), x.th.fs1, col, 60);
  const float room = bounds().width() - 21 - 2, w = t->getMaxIntrinsicWidth(), k = w > room ? room / w : 1;
  c->save();
  c->translate(21, my - t->getHeight() * k / 2);
  c->scale(k, k);
  t->paint(c, 0, 0);
  c->restore();
}

bool LoadMeter::pointer(const PointerEvent& e, SkPoint p) {
  if (e.button != 0 && e.button != 1) return false;
  if (e.kind == PointerEvent::Up && bounds().contains(p.x(), p.y()) && onOpen) onOpen();
  return true;
}

// ------------------------------------------------------------------------------------------------- LoadCard
class LoadCard::Graph : public View {  // the last 30 seconds, with lines at 15 and 40 %
 public:
  explicit Graph(LoadCard* o) : fO(o) { height(58).alignSelf(3); }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect b = bounds(), r = b.makeInset(6, 6);
    c->drawRRect(SkRRect::MakeRectXY(b, 3, 3), solid(x.th.well));
    SkPaint p = solid(withAlpha(x.th.ink, .22f));
    const SkScalar dash[] = {2, 3};
    p.setPathEffect(SkDashPathEffect::Make(dash, 0));
    p.setStrokeWidth(1);
    for (float v : {15.f, 40.f}) { const float y = std::round(r.bottom() - std::sqrt(v / 100) * r.height()) + .5f; c->drawLine(r.left(), y, r.right(), y, p); }
    drawLoadBars(c, r, fO->fH.trace ? fO->fH.trace() : nullptr, x.th, LoadBook::kSteps);
  }
  bool hitSelf(SkPoint) const override { return true; }
  std::string hintAt(SkPoint) const override { return "Last 30 seconds. Lines: 15 % and 40 % of a core. Dots: jumps and gaps"; }

 private:
  LoadCard* fO;
};

class LoadCard::Row : public View {  // one of the heaviest: its bar behind its name
 public:
  Row() { height(18).alignSelf(3); cursor = Cursor::Point; }
  void set(Heavy h, double most) {
    const float part = most > 0 ? (float)(h.pct / most) : 0;
    const bool same = h.name == fR.name && h.where == fR.where && h.here == fR.here && Impact::text(h.pct) == Impact::text(fR.pct) && std::fabs(part - fPart) < .01f;
    fR = std::move(h);
    fPart = part;
    tip = "Show " + fR.name;
    if (!same) invalidate();
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect b = bounds();
    const int heat = Impact::heat(fR.pct);
    const SkColor col = heat > 1 ? x.th.over : heat ? x.th.warn : x.th.lab;
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(0, 1, std::max(3.f, b.width() * fPart), b.height() - 2), 2, 2), solid(withAlpha(col, hovered() ? .36f : .22f)));
    auto n = x.text.paragraph(Impact::text(fR.pct), x.th.fs1, heat ? col : x.th.ink, 60);
    n->paint(c, b.width() - 5 - n->getMaxIntrinsicWidth(), (b.height() - n->getHeight()) / 2);
    c->save();
    c->clipRect(SkRect::MakeWH(b.width() - 48, b.height()));
    auto t = x.text.paragraph(fR.name, x.th.fs1, x.th.ink, 400);
    t->paint(c, 6, (b.height() - t->getHeight()) / 2);
    auto w = x.text.paragraph(fR.here ? "this one" : fR.where, x.th.fs1, x.th.lab, 400);
    w->paint(c, 13 + t->getMaxIntrinsicWidth(), (b.height() - w->getHeight()) / 2);
    c->restore();
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.button != 0) return false;
    if (e.kind == PointerEvent::Up && bounds().contains(p.x(), p.y())) if (auto go = fR.go) go();
    return true;
  }
  void hoverChanged() override { invalidate(); }
  std::string describe() const override { return "heavy " + fR.name; }

 private:
  Heavy fR;
  float fPart = 0;
};

LoadCard::LoadCard(Host h) : Box(Box::Panel, 6, true), fH(std::move(h)) {
  width(304).padding(12).gap(8);
  View* head = add<View>();
  head->row().alignItems(1).gap(8);
  head->add<Label>(fH.name, 2, Label::Ink, 600)->oneLine().grow(1);
  fWord = head->add<Label>("", 1, Label::Custom, 600);
  fWord->oneLine();
  fWord->colorFn = [this](const Theme& t) { return fH.load().colour(t); };
  fSays = add<Label>("", 1, Label::Ink);
  fSays->lines(2);
  fGraph = add<Graph>(this);
  View* nums = add<View>();
  nums->row().gap(6);
  static const char* const kName[] = {"Now", "Longest", "Gaps", "Delay"};
  static const char* const kTip[] = {"How much of one processor core it needs", "Longest it took for one step in the last 10 seconds", "How often sound came too late because of it, last 30 seconds",
                                     "How late it makes sound"};
  for (int i = 0; i < 4; ++i) {
    View* one = nums->add<View>();
    one->grow(1).width(60);
    one->tip = kTip[i];
    one->add<Label>(kName[i], 1, Label::Lab)->oneLine();
    fNum[i] = one->add<Label>("\u2013", 2, Label::Ink, 600);
    fNum[i]->mono().oneLine();
  }
  fSince = add<Label>("", 1, Label::Lab);
  fSince->oneLine();
  fList = add<View>();
  fList->gap(2);
  fList->add<Label>("Heaviest in song", 1, Label::Lab)->oneLine();
  for (int i = 0; i < 4; ++i) fRows.push_back(fList->add<Row>());
  fActs = add<View>();
  fActs->row().gap(5).wrap();
  sync();
}

void LoadCard::sync() {
  const DeviceLoad l = fH.load();
  fWord->setText(l.word());
  fWord->refresh();
  fSays->setText(l.sentence());
  fNum[0]->setText(l.number());
  const bool known = l.state != DeviceLoad::Unknown;
  fNum[1]->setText(known && l.top > 0 ? ms(l.top) : "\u2013");
  fNum[2]->setText(known ? std::to_string(l.gaps) : "\u2013");
  fNum[3]->setText(fH.delay ? fH.delay() : "\u2013");
  double d = 0;
  const bool since = fH.since && fH.since(&d);
  char b[64];
  std::snprintf(b, sizeof b, std::fabs(d) < .1 ? "Your last change cost nothing" : "Since your last change: %s%.1f%%", d < 0 ? "\u2212" : "+", std::fabs(d));
  fSince->setHidden(!since);
  if (since) fSince->setText(b);
  fGraph->invalidate();
  std::vector<Heavy> v = fH.heaviest ? fH.heaviest() : std::vector<Heavy>();
  fList->setHidden(v.empty());
  for (size_t i = 0; i < fRows.size(); ++i) {
    fRows[i]->setHidden(i >= v.size());
    if (i < v.size()) fRows[i]->set(v[i], v[0].pct);
  }
  std::vector<Host::Fix> f = fH.fixes ? fH.fixes() : std::vector<Host::Fix>();
  bool same = f.size() == fFixes.size();
  for (size_t i = 0; same && i < f.size(); ++i) same = f[i].text == fFixes[i].text;
  if (same) return;  // (the buttons under the hand stay)
  fFixes = std::move(f);
  while (!fActs->children().empty()) fActs->takeChild(fActs->children().back().get());
  fButtons.clear();
  for (const auto& x : fFixes) {
    auto* q = fActs->add<Button>(x.text, x.run);
    q->tip = x.tip;
    fButtons.push_back({x.id, q});
  }
  relayout();
}

Button* LoadCard::button(const std::string& id) const {
  for (auto& [k, b] : fButtons) if (k == id) return b;
  return nullptr;
}

LoadCard* LoadCard::open(Window& w, Host h, SkRect from) {
  auto* c = static_cast<LoadCard*>(w.openLayer(std::make_unique<LoadCard>(std::move(h)), {from.left(), from.top()}, false, true));
  w.layoutNow();
  const SkRect b = c->bounds();
  const float up = from.top() - b.height() - 6;
  w.placeLayer(c, {std::clamp(from.right() - b.width(), 8.f, std::max(8.f, w.size().width() - b.width() - 8)),
                   up >= 8 ? up : std::min(from.bottom() + 6, std::max(8.f, w.size().height() - b.height() - 8))});
  return c;
}

}  // namespace fn::dev
