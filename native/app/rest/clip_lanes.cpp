#include "rest/clip_lanes.h"

#include <algorithm>
#include <cmath>

#include "arrange/audio_bar.h"
#include "arrange/draw_util.h"
#include "arrange/warp_bar.h"
#include "clipfx/panel.h"
#include "clipfx/tools.h"
#include "core/app_core.h"
#include "core/ui/flat.h"
#include "json.h"
#include "pianoroll/pic_look.h"
#include "rest/clip_menu.h"
#include "rest/pitch_bar.h"
#include "yoga/Yoga.h"

namespace fn::rest {
using namespace fn::ui;
using MenuItem = fn::ui::MenuItem;
using JV = fm::Value;

namespace {
constexpr float kFoot = 24, kLane = 26, kKnob = 4;  // the values' strip, the least height of a lane, how close to a border takes it
float gWave = 0.56f, gGain = 0.20f;                 // the shares of the wave and the gain lane, as the borders were left
constexpr float kWave0 = 0.56f, kGain0 = 0.20f;
Lanes* gLanes = nullptr;

struct Mode { const char *key, *name; };
constexpr Mode kStretch[] = {{"beats", "Beats"}, {"", "Smooth"}, {"pitch", "Re-Pitch"}, {"cx", "Complex"}, {"ton", "Tones"}, {"tex", "Texture"}};
const char* stretchName(const std::string& m) {
  for (const Mode& k : kStretch) if (m == k.key) return k.name;
  return "Smooth";
}
std::string signedText(const char* f, double v) {  // with a real minus
  char t[24];
  std::snprintf(t, sizeof t, f, std::fabs(v));
  return (v > 0 ? "+" : v < 0 ? "\xE2\x88\x92" : "") + std::string(t);
}
}  // namespace

MenuItem entryOf(ArrangeScreen* s, const std::string& id, const std::string& label) {
  if (!s->sel.count(id) || s->sel.size() != 1) s->select({id}, false);
  for (MenuItem& m : s->clipItems(id)) {
    if (m.label == label) return m;
    for (MenuItem& k : m.kids) if (k.label == label) return k;
  }
  return {};
}
bool runEntry(ArrangeScreen* s, const std::string& id, const std::string& label, int kid) {
  const MenuItem m = entryOf(s, id, label);
  if (m.label.empty() || m.disabled) return false;
  if (kid >= 0) {
    if (kid >= (int)m.kids.size() || !m.kids[(size_t)kid].run) return false;
    m.kids[(size_t)kid].run();
    return true;
  }
  if (!m.run) return false;
  m.run();
  return true;
}

// ---------------------------------------------------------------------------------------------- the gain lane's tools

GainBar::GainBar(AppCore& app, ArrangeScreen* s) : fApp(app), fS(s) {
  row().alignItems(1).gap(4).padding(4, 6);
  height(ArrangeScreen::kEditBarH);
  YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
  outset = 6;
  setHidden(true);
  auto pill = [this](const char* text, bool drop, const char* tip) {
    PicPill* b = add<PicPill>(Ic::None, text, drop, nullptr);
    b->tip = tip;
    fPills.push_back(b);
    return b;
  };
  auto id = [this] { return fS->audioBar()->clipId(); };
  PicPill* shape = pill("Gain line", true, "Ready-made gain lines");
  shape->onClick = [this, id, shape] {
    std::vector<MenuItem> items;
    for (int i = 0; i < clipfx::gainPresets(); ++i) {
      MenuItem m;
      m.label = clipfx::gainPresetName(i);
      m.run = [id, i] {
        auto fx = clipfx::lastInstalled().lock();
        if (!fx) return;
        const JV c = fx->model().clip(id());
        if (c.isObj()) fx->setLine(id(), clipfx::gainPreset(i, c.get("off").num(), c.get("len").num(), c.get("start").num()), "Gain line preset");
      };
      items.push_back(m);
    }
    const SkRect r = shape->winRect();
    if (window()) openMenu(*window(), std::move(items), {r.left(), r.bottom() + 4});
  };
  pill("Reset", false, "A flat line")->onClick = [id] { if (auto fx = clipfx::lastInstalled().lock()) fx->setLine(id(), {}, "Clear gain line"); };
  add<PicSep>();
  pill("Draw on clips", false, "Draw the gain line on every clip, without opening it")->onClick = [this] {
    auto fx = clipfx::lastInstalled().lock();
    fS->audioBar()->close();
    if (fx) fx->setDrawing(true);
  };
}

void GainBar::paint(SkCanvas* c, const Ctx&) { paintPicBar(c, bounds()); }

void GainBar::place() {
  SkRect r;
  const bool on = fS->lanesTools == 1 && fS->lanesClip(r) && r.right() > 8 && r.left() < fS->timelineWidth() - 8;
  if (hidden() == on) setHidden(!on);
  if (!on) return;
  const SkRect ar = fS->winRect(), tl = fS->timeline()->winRect();
  const float W = picBarWidth(fPills, 1), cx = (std::max(r.left(), 0.f) + std::min(r.right(), tl.width())) / 2;
  YGNodeStyleSetPosition(node(), YGEdgeLeft, tl.left() - ar.left() + std::clamp(cx - W / 2, 4.f, std::max(4.f, tl.width() - W - 4)));
  YGNodeStyleSetPosition(node(), YGEdgeTop, tl.top() - ar.top() + fS->editBarTop(r.top(), r.bottom(), 1));
  width(W);
  relayout();
}

// ---------------------------------------------------------------------------------------------- where everything stands

Lanes::Lanes(AppCore& app, ArrangeScreen* s) : fApp(app), fS(s), fPitch(s->add<PitchBar>(app, s)), fGain(s->add<GainBar>(app, s)) {
  fPitch->lane = [this](SkRect& r) {
    SkRect k;
    if (!fS->lanesClip(k)) return false;
    const Room q = room(k);
    r = q.pitch;
    return q.lanes;
  };
}

Lanes::Room Lanes::room(const SkRect& r) {
  Room q;
  const SkRect b = ArrTimeline::clipBody(r);
  q.wave = b;
  if (b.height() < kFoot + 40 + 2 * kLane) return q;  // zoomed out that far it is a clip like the others
  q.lanes = true;
  const float h = b.height() - kFoot, y1 = std::round(b.top() + std::clamp(h * gWave, 40.f, h - 2 * kLane)), y2 = std::round(std::clamp(y1 + h * gGain, y1 + kLane, b.top() + h - kLane));
  q.wave.fBottom = y1;
  q.gain = SkRect::MakeLTRB(r.left(), y1, r.right(), y2);
  q.pitch = SkRect::MakeLTRB(r.left(), y2, r.right(), b.top() + h);
  q.foot = SkRect::MakeLTRB(r.left(), b.top() + h, r.right(), r.bottom());
  return q;
}

float Lanes::soundBottom(const SkRect& r) const {
  const Room q = room(r);
  return q.lanes ? q.wave.bottom() : r.bottom();
}

Lanes::Part Lanes::partAt(SkPoint p, const SkRect& r) const {
  const Room q = room(r);
  if (!q.lanes || !r.contains(p.x(), p.y())) return None;
  if (p.y() >= q.foot.top()) return Foot;
  if (std::fabs(p.y() - q.pitch.top()) <= kKnob) return PitchTop;
  if (p.y() >= q.gain.top() && p.y() - q.gain.top() <= kKnob) return GainTop;  // above it the wave's own lower edge is taken
  return p.y() >= q.pitch.top() ? Pitch : p.y() >= q.gain.top() ? Gain : p.y() >= q.wave.top() ? Wave : None;
}

const song::Clip* Lanes::clip() const {
  int t, c;
  song::Song* S = fS->song();
  return S && !fId.empty() && S->findClip(fId, t, c) ? &S->tracks[t].clips[c] : nullptr;
}

void Lanes::open(const std::string& id) {
  if (id == fId) return;
  fPitch->close();
  fHeld = None;
  fValue = -1;
  fId = id;
  if (id.empty()) place();
}
void Lanes::songChanged() {
  if (fId.empty()) return;
  if (fPitch->clipId() != fId) fPitch->open(fId); else fPitch->sync();  // once the clip has its place on screen
}
void Lanes::place() {
  if (!fPitch->clipId().empty()) fPitch->place();
  fGain->place();
}

void Lanes::tools(int which) {
  if (fS->lanesTools == which) return;
  fS->lanesTools = which;
  if (fS->warpBar()) fS->warpBar()->place();
  place();
  SkRect r;
  if (fS->lanesClip(r)) fS->timeline()->invalidate(r);
}

// ---------------------------------------------------------------------------------------------- the values

std::string Lanes::valueText(int v) const {
  const song::Clip* c = clip();
  if (!c) return {};
  switch (v) {
    case VGain: return c->gain == 0 ? "0 dB" : signedText("%.1f dB", c->gain);
    case VPitch: {
      const JV cd = fS->song()->clipValue(fId).get("cd");
      const double st = cd.get("st").num() + cd.get("ct").num() / 100;
      return st == 0 ? "0 st" : signedText(std::fabs(st - std::round(st)) < 1e-6 ? "%.0f st" : "%.2f st", st);
    }
    case VStretch: return c->warpOn ? stretchName(c->warpMode == "smooth" ? "" : c->warpMode) : "Off";
    case VReverse: return "Reverse";
    default: return "Normalize";
  }
}
namespace {
const char* const kName[] = {"Gain", "Pitch", "Stretch", "", ""};
constexpr float kWide[] = {92, 88, 108, 58, 68};  // the numbers change under the hand: the places stay
}  // namespace

SkRect Lanes::valueRect(int v, const SkRect& r) const {
  const Room q = room(r);
  if (!q.lanes) return SkRect::MakeEmpty();
  float x = std::max(r.left(), 0.f) + 4;
  for (int i = 0; i < v; ++i) x += kWide[i] + 3;
  const SkRect b = SkRect::MakeXYWH(x, q.foot.top() + 3, kWide[v], kFoot - 6);
  return b.right() > std::min(r.right(), fS->timeline()->bounds().width()) - 2 ? SkRect::MakeEmpty() : b;
}
int Lanes::valueAt(SkPoint p, const SkRect& r) const {
  for (int v = 0; v < kValues; ++v) if (const SkRect b = valueRect(v, r); !b.isEmpty() && b.contains(p.x(), p.y())) return v;
  return -1;
}

void Lanes::dragValue(SkPoint p, uint32_t mods, bool last) {
  song::Song* S = fS->song();
  const double d = fAt.y() - p.y();
  if (fValue == VGain) S->setClipGain(fId, std::round(std::clamp(fV0 + d * ((mods & kShift) ? .02 : .1), -60.0, 12.0) * 10) / 10, true);
  else if (auto fx = clipfx::lastInstalled().lock()) {
    const double st = std::clamp((mods & kShift) ? std::round((fV0 + d * .01) * 100) / 100 : std::round(fV0 + d / 8), -24.0, 24.0), whole = std::round(st), ct = std::round((st - whole) * 100);
    clipfx::setCd(fx->model(), fId, {{"st", whole != 0 ? JV::num(whole) : JV()}, {"ct", ct != 0 ? JV::num(ct) : JV()}}, "Transpose", true);
  }
  if (last) return;
  fS->liveEdited();
}

void Lanes::click(int v, bool right, const SkRect& b) {
  const SkRect w = fS->timeline()->winRect();
  const SkPoint at{w.left() + b.left(), w.top() + b.bottom() + 3};
  song::Song* S = fS->song();
  const std::string id = fId;
  if (v == VStretch) stretchMenu(at);
  else if (v == VReverse) runEntry(fS, id, "Reverse");
  else if (v == VNorm && !right) runEntry(fS, id, "Normalize", 0);
  else if (v == VNorm) {
    MenuItem m = entryOf(fS, id, "Normalize");
    MenuItem h;
    h.label = "Normalize: loudest peak to";
    h.head = true;
    m.kids.insert(m.kids.begin(), h);
    if (fS->window()) openMenu(*fS->window(), m.kids, at);
  } else if (v == VGain && right) { if (S->setClipGain(id, 0)) fS->edited(); }
  else if (v == VPitch && right) {
    if (auto fx = clipfx::lastInstalled().lock()) clipfx::setCd(fx->model(), id, {{"st", JV()}, {"ct", JV()}}, "Transpose");
  }
}

void Lanes::stretchMenu(SkPoint at) {
  const song::Clip* c = clip();
  if (!c || !fS->window()) return;
  std::vector<MenuItem> items;
  const std::string now = c->warpMode == "smooth" ? "" : c->warpMode, id = fId;
  const bool on = c->warpOn;
  auto put = [this, id](bool to, const std::string& mode) {
    song::Song* S = fS->song();
    const size_t n = S->history().undoSteps().size();
    int t, k;
    if (!S->findClip(id, t, k)) return;
    bool did = S->tracks[t].clips[k].warpOn != to && S->setWarp(id, to, nullptr, false);
    if (to) did = S->setWarpMode(id, mode) || did;
    S->squashSince(n, "Stretch");
    if (did) fS->edited();
  };
  auto choice = [&](const std::string& l, bool is, std::function<void()> f) { MenuItem m; m.label = l; m.check = true; m.checked = is; m.run = std::move(f); items.push_back(m); };
  choice("Off", !on, [put] { put(false, ""); });
  for (const Mode& k : kStretch) choice(k.name, on && now == k.key, [put, m = std::string(k.key)] { put(true, m); });
  items.push_back({"-"});
  MenuItem big;
  big.label = "Large warp view";
  big.run = [id] { if (ModeBar* M = clipModes()) M->open(ModeBar::Warp, id); };
  items.push_back(big);
  openMenu(*fS->window(), std::move(items), at);
}

// ---------------------------------------------------------------------------------------------- drawing

void Lanes::paint(SkCanvas* c, const Ctx& x, const SkRect& r) {
  const Room q = room(r);
  const song::Clip* k = clip();
  if (!q.lanes || !k) return;
  const Theme& th = x.th;
  const float l = std::max(r.left(), 0.f), e = std::min(r.right(), fS->timeline()->bounds().width());
  if (e - l < 8) return;
  const SkColor ground = th.well, thin = th.line;
  c->drawRect(SkRect::MakeLTRB(r.left(), q.gain.top(), r.right(), r.bottom()), fillP(ground));
  const ArrView& v = fS->view();
  const double step = gridStep(v.ppb, 14);  // the song's bars and beats go on through the gain lane
  for (double b = std::ceil(std::max(k->start, v.x0 + l / v.ppb) / step) * step; b < k->start + k->len && (b - v.x0) * v.ppb < e; b += step)
    c->drawRect(SkRect::MakeXYWH(std::round((float)((b - v.x0) * v.ppb)), q.gain.top(), 1, q.gain.height()), fillP(withAlpha(th.ink, std::fabs(std::remainder(b, 4.0)) < 1e-6 ? .10f : .04f)));
  if (auto fx = clipfx::lastInstalled().lock()) {
    c->save();
    c->clipRect(q.gain);
    fx->drawLane(c, x, fId, q.gain.makeInset(0, 3));
    c->restore();
  }
  fPitch->paintClip(c, x);
  for (float y : {q.gain.top(), q.pitch.top(), q.foot.top()}) c->drawRect(SkRect::MakeLTRB(l, y, e, y + 1), fillP(thin));
  // a lane's name at its right end: the left has the values and the keys. The one whose tools stand below is written in full ink
  auto name = [&](const char* s, float y, int which) {
    const float w = textW(x, s, 10);
    if (e - l <= w + 120) return;
    c->drawRect(SkRect::MakeLTRB(e - w - 11, y - 11, e, y + 4), fillP(ground));  // the line and the notes do not run through it
    textAt(c, x, s, e - w - 6, y, 10, fS->lanesTools == which ? th.ink : th.mut);
  };
  name("Gain", q.gain.top() + 13, 1);
  name("Pitch", q.pitch.top() + 13, 2);
  for (int i = 0; i < kValues; ++i) {
    const SkRect b = valueRect(i, r);
    if (b.isEmpty()) continue;
    const bool on = i == VReverse && k->rev, held = fHeld == Foot && fValue == i;
    c->drawRRect(cornered(b, 3), fillP(on ? th.accentFill : held ? mix(th.ink, th.panel, .12f) : th.panel));
    c->drawRRect(cornered(b.makeInset(.5f, .5f), 3), lineP(held ? th.accent : th.line));
    const std::string t = valueText(i);
    const float y = b.centerY() + 3.5f;
    if (*kName[i]) {
      textAt(c, x, kName[i], b.left() + 6, y, 10, th.lab);
      textAt(c, x, t, b.right() - 6 - textW(x, t, 10), y, 10, th.ink);
    } else textAt(c, x, t, std::round(b.centerX() - textW(x, t, 10) / 2), y, 10, on ? inkOn(th.accentFill) : th.ink);
  }
}

// ---------------------------------------------------------------------------------------------- the hand

bool Lanes::press(int phase, SkPoint p, const SkRect& r, const PointerEvent& e) {
  song::Song* S = fS->song();
  const Room q = room(r);
  if (phase == 0) {
    fHeld = None;
    fValue = -1;
    fMoved = false;
    fAt = p;
    const Part at = partAt(p, r);
    if (at == None) return false;
    if (at == Wave) { if (e.button == 0) tools(0); return false; }
    if (at == Foot) {
      const int v = valueAt(p, r);
      if (v < 0) return e.button == 0;  // beside them: nothing there to take
      if (e.button == 1) { click(v, true, valueRect(v, r)); return true; }
      if (e.button != 0) return false;
      if (e.clicks >= 2 && (v == VGain || v == VPitch)) { click(v, true, valueRect(v, r)); return true; }
      fHeld = Foot;
      fValue = v;
      const song::Clip* c = clip();
      const JV cd = S->clipValue(fId).get("cd");
      fV0 = v == VGain ? (c ? c->gain : 0) : cd.get("st").num() + cd.get("ct").num() / 100;
      fS->timeline()->invalidate(q.foot);
      return true;
    }
    if (e.button != 0) return false;  // the clip's menu
    if (at == GainTop || at == PitchTop) {
      if (e.clicks >= 2) { gWave = kWave0; gGain = kGain0; fS->timeline()->invalidate(r); return true; }
      fHeld = at;
      fV0 = p.y() - (at == GainTop ? q.gain.top() : q.pitch.top());
      return true;
    }
    tools(at == Gain ? 1 : 2);
    if (at == Gain) {
      auto fx = clipfx::lastInstalled().lock();
      if (!fx || !fx->laneGesture(0, fId, p, q.gain.makeInset(0, 3), e.mods, e.clicks)) return true;
    } else fPitch->press(0, p, e.mods, e.clicks);
    fHeld = at;
    return true;
  }
  if (std::fabs(p.x() - fAt.x()) > 2 || std::fabs(p.y() - fAt.y()) > 2) fMoved = true;
  const Part held = fHeld;
  if (phase == 2) fHeld = None;
  switch (held) {
    case Gain:
      if (auto fx = clipfx::lastInstalled().lock()) fx->laneGesture(phase, fId, p, q.gain.makeInset(0, 3), e.mods, 0);
      break;
    case Pitch: fPitch->press(phase, p, e.mods, 0); break;
    case GainTop: case PitchTop: {
      if (phase == 2 || !q.lanes) break;
      const float h = q.foot.top() - q.wave.top(), y = p.y() - (float)fV0;
      if (held == GainTop) {  // the wave against both lanes, which keep their shares of the rest
        const float rest = (q.gain.height()) / std::max(1.f, q.foot.top() - q.gain.top());
        gWave = std::clamp((y - q.wave.top()) / h, 40 / h, 1 - 2 * kLane / h);
        gGain = (1 - gWave) * rest;
      } else gGain = std::clamp((y - q.gain.top()) / h, kLane / h, 1 - gWave - kLane / h);
      fS->timeline()->invalidate(r);
      break;
    }
    case Foot: {
      const int v = fValue;
      const bool number = v == VGain || v == VPitch;
      if (number && fMoved) {
        dragValue(p, e.mods, phase == 2);
        if (phase == 2) { S->endGesture(); fS->edited(); }
      }
      if (phase == 2) {
        fValue = -1;
        fS->timeline()->invalidate(q.foot);
        if (!number && valueAt(p, r) == v) click(v, false, valueRect(v, r));
      }
      break;
    }
    default: break;
  }
  return true;
}

bool Lanes::cursor(SkPoint p, const SkRect& r, Cursor& c) const {
  switch (fHeld != None ? fHeld : partAt(p, r)) {
    case None: case Wave: return false;
    case GainTop: case PitchTop: c = Cursor::SizeV; return true;
    case Gain: c = Cursor::Pen; return true;
    case Pitch: c = Cursor::SizeV; return true;
    case Foot: {
      const int v = fHeld == Foot ? fValue : valueAt(p, r);
      c = v < 0 ? Cursor::None : v == VGain || v == VPitch ? Cursor::SizeV : Cursor::Point;
      return true;
    }
  }
  return false;
}

std::string Lanes::hint(SkPoint p, const SkRect& r) const {
  switch (partAt(p, r)) {
    case GainTop: case PitchTop: return "Drag: taller or lower lane · Double-click: usual heights";
    case Gain: return "Click: add a dot · Drag: draw the gain · Shift on the line: bend · Double-click a dot: delete it";
    case Pitch: return "Drag a note up or down: retune it · Sideways: move it · Its ends: stretch · Double-click: split · Wheel: higher or lower notes";
    case Foot:
      switch (valueAt(p, r)) {
        case VGain: return "Clip gain · Drag up or down · Shift: finer · Double-click: 0 dB";
        case VPitch: return "Clip pitch · Drag up or down: semitones · Shift: cents · Double-click: 0";
        case VStretch: return "How the clip is stretched when it is warped";
        case VReverse: return "Play clip backwards";
        case VNorm: return "Click: loudest peak to −1 dBFS · Right-click: other levels";
        default: return {};
      }
    default: return {};
  }
}

bool Lanes::wheel(SkPoint p, const SkRect& r, float dy) { return partAt(p, r) == Pitch && fPitch->wheel(p, dy); }

Lanes* clipLanes() { return gLanes; }
void installClipLanes(AppCore& app) {
  ArrangeScreen* A = app.arrangement();
  static std::unique_ptr<Lanes> kept;  // one arrangement at a time
  kept = std::make_unique<Lanes>(app, A);
  A->clipLanes = gLanes = kept.get();
}

}  // namespace fn::rest
