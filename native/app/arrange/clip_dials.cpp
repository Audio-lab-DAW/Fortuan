// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See clip_dials.h. The dials are the app's own (core/ui/widgets.h) and stand on one plane that is moved with the tracks, so
// a scroll lays out nothing. They are made again only when a clip with other knobs plays.
#include "arrange/clip_dials.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/lane_list.h"
#include "arrange/live_row.h"
#include "core/ui/materials.h"
#include "devices/catalog.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "song/env_layers.h"
#include "song/shape.h"
#include "yoga/Yoga.h"

namespace fn::ui {
namespace {

constexpr const char* kEnvKeys[] = {"vol", "pan", "cut", "res"};
const char* envName(const std::string& k) { return k == "vol" ? "Volume" : k == "pan" ? "Pan" : k == "cut" ? "Cutoff" : "Resonance"; }
SkColor envCol(const song::Song& S, const std::string& k) {  // as in its lane (lane_hand.cpp)
  return song::parseColor(S.value().get("acol").get(k).str(), k == "pan" ? 0xff8fe3ff : k == "cut" ? 0xffb583ff : k == "res" ? 0xffff9a8a : 0xffffe08a);  // colour: an envelope has its lane's colour, the song keeps it and it is the same in every theme
}

DialLook lookOf(const ArrangeScreen::KnobLook& k) {
  DialLook l;
  l.lane = k.lane;
  l.on = k.on;
  l.v = (float)k.v;
  l.mod = k.mod.any;
  l.lo = (float)k.mod.lo;
  l.hi = (float)k.mod.hi;
  l.live = k.mod.live;
  l.shown = k.mod.shown;
  l.now = (float)k.mod.now;
  l.wave = k.mod.wave;
  for (int i = 0; i < DialLook::kWave; ++i) l.w[i] = k.mod.w[i];
  l.color = 0xff4cc9f0;  // colour: a moving knob's range, the same blue as on the devices
  return l;
}

// the same knob on this track: a clip that was copied onto another track took its dials along
std::string onTrack(const std::string& pid, const std::string& track) {
  const std::string was = song::pidTrack(pid);
  if (was == track || was.empty()) return pid;
  const size_t at = pid.find(':');
  return at == std::string::npos ? pid : pid.substr(0, at + 1) + track + pid.substr(at + 1 + was.size());
}

MenuItem entry(std::string label, std::function<void()> run, std::string sub = {}) {
  MenuItem m;
  m.label = std::move(label);
  m.run = std::move(run);
  m.sub = std::move(sub);
  return m;
}
MenuItem headRow(std::string label) { MenuItem m = entry(std::move(label), {}); m.head = true; return m; }


// a knob's name in the room of its dial, without "…": the longest word gives letters first, so "Filter attack" and "Filter
// decay" stay apart ("Filt atta", "Filt deca"). The whole name is in the dial's tip
std::string dialName(const std::string& name, const std::function<float(const std::string&)>& wide, float room) {
  std::vector<std::vector<std::string>> words(1);  // of UTF-8 letters
  for (char ch : name) {
    if (ch == ' ') { if (!words.back().empty()) words.emplace_back(); }
    else if (((unsigned char)ch & 0xC0) == 0x80 && !words.back().empty()) words.back().back() += ch;
    else words.back().emplace_back(1, ch);
  }
  for (;;) {
    std::string s;
    for (const auto& w : words) { if (!s.empty() && !w.empty()) s += ' '; for (const std::string& l : w) s += l; }
    if (wide(s) <= room) return s;
    auto big = std::max_element(words.begin(), words.end(), [](const auto& a, const auto& b) { return a.size() <= b.size(); });
    if (big->size() > 3) big->pop_back();
    else if (words.size() > 1) words.pop_back();
    else return s;
  }
}

}  // namespace

// ============================================================================================ the plane they stand on

class ClipDials::Plane : public View {
 public:
  explicit Plane(ClipDials* d) : fD(d) { clips = true; outset = 0; scrolls = 2; }

  void paint(SkCanvas* c, const Ctx& x) override {
    const song::Song* S = fD->fS->song();
    if (!S) return;
    const Theme& th = x.th;
    const float r = ctlCorner(5);
    for (const Row& w : fD->fRows) {
      const SkRect q = fD->card(w);
      if (q.isEmpty() || q.bottom() < 0 || q.top() > bounds().height()) continue;
      c->drawRRect(SkRRect::MakeRectXY(q, r, r), fillP(th.strip));
      const song::Clip* k = clip(w);
      if (!k) continue;
      for (size_t i = 0; i < w.envs.size(); ++i) {
        const SkRect e = fD->envRect(w, (int)i);
        const bool from = fHeld && fRow == w.track && fKey == w.envs[i];
        env(c, x, *S, *k, w.envs[i], e, from ? 0.35f : k->envOff.count(w.envs[i]) ? 0.4f : 1.f, e.right() <= bounds().width());
        if (!fHeld && fHot == w.track + "|" + w.envs[i]) c->drawRRect(SkRRect::MakeRectXY(e.makeInset(.5f, .5f), 3, 3), line(th.ink, 1));
      }
      if (fHeld && fDrags && !fTo.empty() && fTo == w.track && fTo != fRow) c->drawRRect(SkRRect::MakeRectXY(q.makeInset(1, 1), r, r), line(th.accent, 2));
    }
  }

  void paintOver(SkCanvas* c, const Ctx& x) override {  // the envelope in the hand
    const Row* w = fHeld && fDrags ? row(fRow) : nullptr;
    const song::Clip* k = w ? clip(*w) : nullptr;
    if (!k) return;
    SkRect e = SkRect::MakeXYWH(bounds().width() - kEnvW - 6, fAt.y() - 18, kEnvW, 36);
    env(c, x, *fD->fS->song(), *k, fKey, e, 1);
    c->drawRRect(SkRRect::MakeRectXY(e, 3, 3), line(x.th.accent, 1.5f));
  }

  bool hitSelf(SkPoint p) const override { std::string k; return fHeld || find(p, k); }

  bool pointer(const PointerEvent& e, SkPoint p) override {
    song::Song* S = fD->fS->song();
    if (!S) return false;
    std::string key;
    const Row* w = find(p, key);
    if (e.kind == PointerEvent::Move && !fHeld) {
      hot(w ? w->track + "|" + key : "");
      return false;
    }
    if (e.kind == PointerEvent::Down) {
      if (!w) return false;
      const std::string track = w->track, clip = w->clip;
      if (e.button == 1) { envMenu(track, clip, key, {winRect().left() + p.x() * winScale(), winRect().top() + p.y() * winScale()}); return true; }
      if (e.button != 0) return true;
      fHeld = true;
      fDrags = false;
      fRow = fTo = track;
      fClip = clip;
      fKey = key;
      fAt = fP0 = p;
      return true;
    }
    if (!fHeld) return false;
    if (e.kind == PointerEvent::Move) {
      fDrags = fDrags || std::hypot(p.x() - fP0.x(), p.y() - fP0.y()) > 3;
      fAt = p;
      fTo.clear();
      for (const Row& r : fD->fRows) if (const SkRect q = fD->card(r); !r.clip.empty() && p.y() >= q.top() && p.y() < q.bottom()) fTo = r.track;
      invalidate();
      return true;
    }
    if (e.kind == PointerEvent::Up) {
      const bool drags = fDrags;
      const Row* to = row(fTo);
      fHeld = fDrags = false;
      invalidate();
      if (!drags) {  // a click: its lane opens or closes
        if (const int t = S->trackIndex(fRow); t >= 0) {
          bool on = false;
          for (const song::Lane& l : S->tracks[(size_t)t].lanes) on = on || l.key == fKey;
          if (S->showLane(t, fKey, !on)) fD->fS->edited(false);
        }
      } else if (to && to->clip != fClip) give(fClip, to->clip, fKey, e.mods & kAlt);
      return true;
    }
    return true;
  }

  void hoverChanged() override { if (!hovered()) hot(""); }

  std::string hintAt(SkPoint p) const override {
    std::string k;
    return find(p, k) ? std::string(envName(k)) + " envelope · Drag: onto another track's clip · Alt: a copy · Click: its lane" : std::string();
  }

  void knobSpots(std::vector<KnobSpot>& out) const override {
    for (const Row& w : fD->fRows)
      for (size_t i = 0; i < w.dials.size(); ++i)
        if (w.dials[i] && !w.pids[i].empty()) out.push_back({w.pids[i], w.dials[i]->frame().makeOffset(0, scrollOff.y())});
  }

  std::string describe() const override { return "Clip dials"; }

 private:
  static SkPaint line(SkColor c, float w) { SkPaint p = lineP(c, w); p.setAntiAlias(true); return p; }
  void hot(const std::string& k) { if (k != fHot) { fHot = k; invalidate(); } }
  const Row* row(const std::string& track) const { for (const Row& r : fD->fRows) if (r.track == track) return &r; return nullptr; }
  const song::Clip* clip(const Row& w) const {
    const song::Song* S = fD->fS->song();
    int t, i;
    return S && !w.clip.empty() && S->findClip(w.clip, t, i) ? &S->tracks[(size_t)t].clips[(size_t)i] : nullptr;
  }
  const Row* find(SkPoint p, std::string& key) const {
    for (const Row& w : fD->fRows)
      for (size_t i = 0; i < w.envs.size(); ++i) if (fD->envRect(w, (int)i).contains(p.x(), p.y())) { key = w.envs[i]; return &w; }
    return nullptr;
  }

  // the line over the whole clip, small
  static void env(SkCanvas* c, const Ctx& x, const song::Song& S, const song::Clip& k, const std::string& key, const SkRect& q, float a, bool name = true) {
    c->drawRRect(SkRRect::MakeRectXY(q, 3, 3), fillP(withAlpha(x.th.bg, 0.9f)));
    const auto it = k.env.find(key);
    if (it == k.env.end() || it->second.empty()) return;
    const std::vector<song::Pt>& P = it->second;
    const bool named = name && q.height() >= 30;  // no name while the column slides open
    const SkRect in = SkRect::MakeLTRB(q.left() + 3, q.top() + (named ? 13 : 3), q.right() - 3, q.bottom() - 3);
    SkPath line;
    const int n = std::max(2, (int)in.width());
    for (int i = 0; i <= n; ++i) {
      const float px = in.left() + in.width() * (float)i / (float)n, py = in.bottom() - in.height() * (float)std::clamp(song::ptsAt(P, k.len * i / n, song::envRest(key)), 0.0, 1.0);
      if (i) line.lineTo(px, py);
      else line.moveTo(px, py);
    }
    c->save();
    c->clipRect(q);
    SkPaint p = lineP(withAlpha(envCol(S, key), a), 1.4f);
    p.setAntiAlias(true);
    c->drawPath(line, p);
    if (named) textAt(c, x, cutTo(x, envName(key), 9, q.width() - 6), q.left() + 3, q.top() + 10, 9, x.th.lab);
    c->restore();
  }

  // the envelope of one clip goes onto another, over what is there (song/env_layers.h). One undo step
  void give(const std::string& from, const std::string& to, const std::string& key, bool copy) {
    song::Song* S = fD->fS->song();
    int a, b, c, d;
    if (!S->findClip(from, a, b) || !S->findClip(to, c, d)) return;
    const song::Clip &A = S->tracks[(size_t)a].clips[(size_t)b], &B = S->tracks[(size_t)c].clips[(size_t)d];
    const auto it = A.envL.find(key);
    if (it == A.envL.end()) return;
    std::vector<song::EnvLayer> on;
    if (const auto o = B.envL.find(key); o != B.envL.end()) on = o->second;
    double z = song::envTopZ(*S);
    for (song::EnvLayer l : it->second) {
      l.id = song::newLayerId();
      l.z = z++;
      if (l.win && l.s >= B.len) continue;  // it begins after the other clip's end
      if (l.win) song::setEnvWin(B, l, l.s, std::min(l.e, B.len));
      on.push_back(std::move(l));
    }
    std::vector<song::Song::EnvEdit> e;
    if (!copy) e.push_back({from, key, {}});
    e.push_back({to, key, std::move(on)});
    if (S->setEnvLayers(e, copy ? "Copy envelope" : "Move envelope")) fD->fS->envelopesChanged();
    fD->sync();
  }

  void envMenu(const std::string& track, const std::string& clip, const std::string& key, SkPoint at) {
    song::Song* S = fD->fS->song();
    int t, i;
    if (!window() || !S->findClip(clip, t, i)) return;
    const bool off = S->tracks[(size_t)t].clips[(size_t)i].envOff.count(key) > 0;
    std::vector<MenuItem> v{headRow(std::string(envName(key)) + " envelope")};
    MenuItem by = entry("Bypass", [d = fD, clip, key, off] { if (d->fS->song()->setEnvOff({{clip, key}}, !off)) d->fS->envelopesChanged(); });
    by.check = true;
    by.checked = off;
    v.push_back(std::move(by));
    v.push_back(entry("Show Lane", [d = fD, track, key] { song::Song* S = d->fS->song(); if (const int t = S->trackIndex(track); t >= 0 && S->showLane(t, key, true)) d->fS->edited(false); }));
    MenuItem rm = entry("Remove", [d = fD, clip, key] { if (d->fS->song()->setEnvLayers({{clip, key, {}}}, "Remove envelope")) d->fS->envelopesChanged(); d->sync(); });
    rm.danger = true;
    v.push_back(std::move(rm));
    openMenu(*window(), std::move(v), at);
  }

  ClipDials* fD;
  bool fHeld = false, fDrags = false;
  std::string fRow, fClip, fKey, fTo, fHot;
  SkPoint fP0{0, 0}, fAt{0, 0};
};

// ============================================================================================ which clip, which knobs

ClipDials::ClipDials(ArrangeScreen* s) : fS(s) {
  clips = true;
  outset = 0;
  scrolls = 2;
  fPlane = add<Plane>(this);
  YGNodeStyleSetPositionType(fPlane->node(), YGPositionTypeAbsolute);
  for (YGEdge e : {YGEdgeLeft, YGEdgeRight, YGEdgeBottom}) YGNodeStyleSetPosition(fPlane->node(), e, 0);
}

View* ClipDials::plane() const { return fPlane; }

float ClipDials::wide() const {
  if (!fS->liveDials()) return 0;
  bool envs = false;  // the place for envelopes is there when the song has one
  if (const song::Song* S = fS->song())
    for (const song::Track& t : S->tracks) for (const song::Clip& c : t.clips) for (const auto& [k, l] : c.envL) envs = envs || !l.empty();
  return kPad * 2 + kDials * kSlot + (envs ? kEnvW + kPad : 0) + 4;
}

// the clip under the playhead of this track; between two clips the next one, so its dials are there before it plays
void ClipDials::clipAt(Row& r) const {
  const song::Song* S = fS->song();
  const song::Track& t = S->tracks[(size_t)r.t];
  double beat = fS->beatNow(), a = 0, b = 1e9;
  if (fS->livePlay().held(t.id)) fS->livePlay().heldBeat(t.id, beat);
  fS->liveSpanOf(r.t, a, b);
  if (beat < a - 1e-6 || beat >= b - 1e-6) { a = 0; b = 1e9; }  // the song stands and the playhead was put elsewhere
  const song::Clip *now = nullptr, *next = nullptr, *last = nullptr;
  for (const song::Clip& c : t.clips) {
    if (c.mute || c.start >= b - 1e-6 || c.start + c.len <= a + 1e-6) continue;
    if (c.start <= beat + 1e-6) {
      if (beat < c.start + c.len - 1e-6) { if (!now || c.start >= now->start) now = &c; }
      else if (!last || c.start > last->start) last = &c;
    } else if (!next || c.start < next->start) next = &c;
  }
  r.a = std::max(a, now ? now->start : last ? last->start + last->len : a);
  r.b = std::min(b, std::min(now ? now->start + now->len : b, next ? next->start : b));
  const song::Clip* c = now ? now : next ? next : last;
  r.clip = c ? c->id : "";
}

// what a clip shows that has none of its own: the first dials of the instrument, of the effects, a send or the pan, then the
// level. It depends only on what stands on the track, never on what is played or turned, so nothing changes under the hand
std::vector<std::string> ClipDials::standard(int ti) const {
  std::vector<std::string> inst, fx, rest, out;
  std::string vol;
  std::map<std::string, int> seen;
  for (const song::Knob& k : song::knobsOf(fS->song()->shown().get("tracks"), ti, true)) {
    if (k.kind == song::Knob::Vol) vol = k.pid;
    else if (k.kind == song::Knob::Inst) { if (inst.size() < 2) inst.push_back(k.pid); }
    else if (k.kind == song::Knob::Fx) { if (seen[k.pid.substr(0, k.pid.rfind(':'))]++ == 0) fx.push_back(k.pid); }
    else if (k.kind == song::Knob::Send || k.kind == song::Knob::Pan) rest.push_back(k.pid);
  }
  std::stable_partition(rest.begin(), rest.end(), [](const std::string& p) { return p.find(":sd-") != std::string::npos; });
  for (const auto* l : {&inst, &fx, &rest}) for (const std::string& p : *l) if ((int)out.size() < kDials - 1) out.push_back(p);
  if (!vol.empty()) out.push_back(vol);
  out.resize(kDials);
  return out;
}

std::vector<std::string> ClipDials::dialsOf(int ti, const std::string& clip) const {
  const song::Song* S = fS->song();
  if (!S || ti < 0 || ti >= (int)S->tracks.size()) return {};
  const fm::Value own = S->clipValue(clip).get("dials");
  if (!own.isArr() || !own.size()) return standard(ti);
  std::vector<std::string> out((size_t)kDials), std_;
  const fm::Value T = S->shown().get("tracks");
  for (int i = 0; i < kDials && i < (int)own.size(); ++i) {
    const std::string pid = onTrack(std::string(own.at((size_t)i).str()), S->tracks[(size_t)ti].id);
    if (!pid.empty() && song::findKnob(T, pid)) out[(size_t)i] = pid;  // a device that is gone leaves its place empty
  }
  return out;
}

bool ClipDials::setDials(const std::vector<std::string>& clips, const std::vector<std::string>& pids, const char* label) {
  song::Song* S = fS->song();
  if (!S) return false;
  std::vector<std::string> all;  // a repeated clip is one clip
  for (const std::string& c : clips) for (const std::string& r : S->chainOf(c)) if (std::find(all.begin(), all.end(), r) == all.end()) all.push_back(r);
  const size_t steps = S->history().undoSteps().size();
  int n = 0;
  for (const std::string& c : all)
    n += S->editClip(c, label, [&](fm::Value& v) {
      if (pids.empty()) { if (!v.find("dials")) return false; v = fm::objWithout(v, fm::key("dials")); return true; }
      std::vector<fm::Value> a;
      for (const std::string& p : pids) a.push_back(fm::Value::str(p));
      v = fm::objWith(v, fm::key("dials"), fm::makeArr(std::move(a)));
      return true;
    });
  if (n > 1) S->squashSince(steps, label);
  if (n) fS->edited(false);
  sync();
  return n > 0;
}

bool ClipDials::setDial(const std::string& clip, int slot, const std::string& pid) {
  song::Song* S = fS->song();
  int t, i;
  if (!S || slot < 0 || slot >= kDials || !S->findClip(clip, t, i)) return false;
  std::vector<std::string> p = dialsOf(t, clip);
  p.resize(kDials);
  if (const auto was = std::find(p.begin(), p.end(), pid); !pid.empty() && was != p.end()) std::swap(*was, p[(size_t)slot]);  // it is there already: the two change places
  else p[(size_t)slot] = pid;
  return setDials({clip}, p, "Choose a clip's dial");
}

// ============================================================================================ making and moving them

SkRect ClipDials::card(const Row& r) const {
  if (r.clip.empty() || r.h < kLeast) return SkRect::MakeEmpty();
  return SkRect::MakeXYWH(0, r.top - fS->view().y0 + 1, std::max(0.f, bounds().width() - 4), r.h - 2);
}
SkRect ClipDials::envRect(const Row& r, int i) const {
  const SkRect q = card(r);
  const int n = (int)r.envs.size();
  if (q.isEmpty() || !n) return SkRect::MakeEmpty();
  const float h = std::min(44.f, (q.height() - 2 * kPad + 2) / (float)n - 2), top = q.centerY() - ((h + 2) * (float)n - 2) / 2;
  return SkRect::MakeXYWH(kPad + kDials * kSlot, std::round(top + (h + 2) * (float)i), kEnvW, std::floor(h));
}

void ClipDials::drop(Row& r) {
  for (Dial* d : r.dials) if (d) fPlane->removeChild(d);
  r.dials.clear();
}

void ClipDials::fill(Row& r) {
  const fm::Value T = fS->song()->shown().get("tracks");
  const std::string track = r.track;
  Label* ruler = fPlane->add<Label>("", 1, Label::Lab);  // measures a name as the dial writes it
  ruler->oneLine();
  auto wide = [ruler](const std::string& s) { ruler->setText(s); return ruler->measure(1000, false, 0, false).width(); };
  for (int i = 0; i < kDials; ++i) {
    const song::Knob k = r.pids[(size_t)i].empty() ? song::Knob() : song::findKnob(T, r.pids[(size_t)i]);
    Dial* d = fPlane->add<Dial>(k ? k.kind == song::Knob::Vol ? std::string("Level") : dialName(k.label, wide, kSlot - 3) : std::string("Choose"), r.size);
    d->width(kSlot);
    YGNodeStyleSetPositionType(d->node(), YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(d->node(), YGEdgeLeft, kPad + (float)i * kSlot);
    auto clip = [this, track] { for (const Row& w : fRows) if (w.track == track) return w.clip; return std::string(); };
    d->onMenu = [this, clip, i](SkPoint at) { dialMenu(clip(), i, at); };
    if (!k) {  // an empty place: a press opens the list
      d->format = [](float) { return std::string(); };
      d->setValue(0);
      d->onPress = [this, d, clip, i] { const SkRect w = d->winRect(); dialMenu(clip(), i, {w.left(), w.bottom()}); };
      d->tip = "Choose a knob for this clip";
      d->refresh();
      r.dials.push_back(d);
      continue;
    }
    if (k.def) {
      d->defaultValue = (float)k.def->toNorm(k.def->def);
      d->bipolar = k.def->lo < 0 && k.def->hi > 0;
      if (k.def->count && k.def->hi - k.def->lo < 128) d->steps = (int)std::lround(k.def->hi - k.def->lo) + 1;
      d->kind = k.plug.empty() ? k.def->kind() : ValueKind::None;
    } else if (k.kind == song::Knob::Pan) {
      d->defaultValue = 0.5f;
      d->bipolar = true;
    } else {
      d->defaultValue = k.kind == song::Knob::Vol ? (float)song::taperPos(0) : 0;
      d->kind = ValueKind::Level;
    }
    d->format = [k](float n) { return k.text(n); };
    d->tip = k.device.empty() ? k.label : k.name();
    const std::string pid = k.pid;
    d->onPress = [this, pid] { fS->noteKnob(pid); fS->holdKnob(pid, true); };
    d->onChange = [this, pid](float n) { if (!fSyncing) fS->turnKnob(pid, n); };
    d->onRelease = [this, pid] { fS->holdKnob(pid, false); sync(); };  // the clip may have changed meanwhile
    d->refresh();
    r.dials.push_back(d);
  }
  fPlane->removeChild(ruler);
}

void ClipDials::sync(bool all) {
  const song::Song* S = fS->song();
  if (!S || !fS->liveShown() || !fS->liveDials() || fS->mode() == ArrangeScreen::Mode::Clips) {
    for (Row& r : fRows) drop(r);
    fRows.clear();
    if (!hidden()) setHidden(true);
    return;
  }
  if (hidden()) setHidden(false);
  if (const float w = wide(); fS->liveRowH() == LiveRow::high(fS) && YGNodeStyleGetWidth(node()).value != w) { width(w); relayout(); }  // the first envelope came, or the last one went
  if (const float top = fS->rowsTop(); YGNodeStyleGetPosition(fPlane->node(), YGEdgeTop).value != top) {
    YGNodeStyleSetPosition(fPlane->node(), YGEdgeTop, top);
    relayout();
  }
  if (fPlane->scrollOff.y() != -fS->view().y0) { fPlane->scrollOff = {0, -fS->view().y0}; fPlane->invalidate(); }
  std::vector<Row> was;
  was.swap(fRows);
  bool fresh = false;
  for (int t = 0; t < (int)S->tracks.size(); ++t) {
    const song::Track& k = S->tracks[(size_t)t];
    Row r;
    if (const auto o = std::find_if(was.begin(), was.end(), [&](const Row& q) { return q.track == k.id; }); o != was.end()) { r = std::move(*o); was.erase(o); }
    r.track = k.id;
    r.t = t;
    const float top = fS->rowTop(t), h = fS->rowShown(t) ? fS->rowHeight(t) : 0;
    const bool moved = r.top != top || r.h != h;
    r.top = top;
    r.h = h;
    const bool hand = std::any_of(r.dials.begin(), r.dials.end(), [](Dial* d) { return d && d->held(); });
    double beat = fS->beatNow();
    if (fS->livePlay().held(k.id)) fS->livePlay().heldBeat(k.id, beat);
    if (!hand && (all || moved || r.ver != S->version || beat < r.a - 1e-6 || beat >= r.b - 1e-6)) {  // what the hand holds stays there until it lets go
      r.ver = S->version;
      clipAt(r);
      std::vector<std::string> envs, pids;
      int a, b;
      if (S->findClip(r.clip, a, b))
        for (const char* key : kEnvKeys) if (const auto& L = S->tracks[(size_t)a].clips[(size_t)b].envL; L.count(key) && !L.at(key).empty()) envs.push_back(key);
      if (envs != r.envs) { r.envs = std::move(envs); fPlane->invalidate(); }
      const float size = h >= 62 ? Dial::kStd : Dial::kTrim;
      if (!r.clip.empty() && h >= kLeast) pids = dialsOf(t, r.clip);
      if (pids != r.pids || size != r.size || r.dials.empty() != pids.empty()) {
        drop(r);
        r.pids = std::move(pids);
        r.size = size;
        if (!r.pids.empty()) fill(r);
        fresh = true;
      }
    }
    if (moved || fresh)
      for (Dial* d : r.dials) {
        const float at = std::round(top + (h - (r.size >= Dial::kStd ? 58.f : 50.f)) / 2);
        if (YGNodeStyleGetPosition(d->node(), YGEdgeTop).value == at) continue;
        YGNodeStyleSetPosition(d->node(), YGEdgeTop, at);
        relayout();
      }
    if (moved) fPlane->invalidate();
    fRows.push_back(std::move(r));
  }
  for (Row& r : was) drop(r);
  if (fresh) { fPlane->invalidate(); follow(true); }
}

void ClipDials::beatTo(double beat) {
  if (hidden()) return;
  for (const Row& r : fRows) {
    double b = beat;
    if (fS->livePlay().held(r.track)) fS->livePlay().heldBeat(r.track, b);
    if (b >= r.a - 1e-6 && b < r.b - 1e-6) continue;
    sync(false);
    return;
  }
}

void ClipDials::follow(bool all) {
  if (hidden() || !fS->song()) return;
  fSyncing = true;
  fMoving = false;
  for (Row& r : fRows)
    for (size_t i = 0; i < r.dials.size(); ++i) {
      Dial* d = r.dials[i];
      if (!d || r.pids[i].empty() || (!all && !d->look().lane && !d->look().mod)) continue;
      if (all && !d->held()) if (const double n = fS->knobNow(r.pids[i]); n >= 0 && std::fabs(n - d->value()) > 1e-5) d->setValue((float)n);
      d->setLook(lookOf(fS->knobLook(r.pids[i])));
      fMoving = fMoving || (d->look().mod && (d->look().live || d->look().shown));
    }
  fSyncing = false;
  if (fMoving && !fS->playing()) animate();  // a modulated dial goes on moving while the song stands, as everywhere
}

bool ClipDials::tick(double t) {
  if (hidden() || !fMoving || fS->playing()) return false;
  if (t >= fLookT && t - fLookT < 1 / 31.0) return true;
  fLookT = t;
  follow(false);
  return fMoving;
}

bool ClipDials::scroll(const ScrollEvent& e, SkPoint p) { return fS->headers()->scroll(e, p); }

void ClipDials::covers(std::vector<SkRRect>& out) const {
  if (hidden()) return;
  const SkRect w = fPlane->winRect();
  const float s = fPlane->winScale(), c = ctlCorner(5) * s;
  for (const Row& r : fRows) {
    SkRect q = card(r);
    if (q.isEmpty() || !q.intersect(fPlane->bounds())) continue;
    out.push_back(SkRRect::MakeRectXY(SkRect::MakeXYWH(w.left() + q.left() * s, w.top() + q.top() * s, q.width() * s, q.height() * s), c, c));
  }
}

// ============================================================================================ choosing

void ClipDials::dialMenu(const std::string& clip, int slot, SkPoint at) {
  song::Song* S = fS->song();
  int t, ci;
  if (!S || !window() || !S->findClip(clip, t, ci)) return;
  const song::Track& T = S->tracks[(size_t)t];
  const std::vector<std::string> now = dialsOf(t, clip);
  const std::string is = slot < (int)now.size() ? now[(size_t)slot] : "";
  auto pick = [&](const std::string& pid, std::string label) {
    MenuItem m = entry(std::move(label), [this, clip, slot, pid] { setDial(clip, slot, pid); });
    m.check = true;
    m.checked = pid == is;
    return m;
  };
  std::vector<MenuItem> v{headRow(T.clips[(size_t)ci].name.empty() ? T.name : T.clips[(size_t)ci].name)};
  v.back().sub = "Dial " + std::to_string(slot + 1) + ", this clip only";
  // the likely ones first: moved a moment ago, often automated (the list of "Add automation")
  std::vector<LaneChoice> all = laneChoices(fS, t);
  std::vector<const LaneChoice*> best;
  for (const LaneChoice& c : all) if (!c.pid.empty() && c.score >= 10) best.push_back(&c);
  std::stable_sort(best.begin(), best.end(), [](const LaneChoice* a, const LaneChoice* b) { return a->score > b->score; });
  if (best.size() > 5) best.resize(5);
  for (const LaneChoice* c : best) v.push_back(pick(c->pid, c->dev == "Track" ? c->name : c->dev + " · " + c->name));
  v.push_back({"-"});
  for (size_t i = 0; i < all.size();) {  // then every knob, by device
    MenuItem d = entry(all[i].dev, {});
    const std::string dev = all[i].pid.empty() ? "" : all[i].pid.substr(0, all[i].pid.rfind(':')), name = all[i].dev;
    size_t k = i;
    for (; k < all.size() && !all[k].pid.empty() && all[k].dev == name && all[k].pid.substr(0, all[k].pid.rfind(':')) == dev; ++k) d.kids.push_back(pick(all[k].pid, all[k].name));
    if (!d.kids.empty()) v.push_back(std::move(d));
    i = std::max(k, i + 1);
  }
  v.push_back({"-"});
  if (!is.empty()) {
    v.push_back(entry("Leave Empty", [this, clip, slot] { setDial(clip, slot, ""); }));
    fS->partKnobItems(is, v);
  }
  v.push_back(entry("Use These on Every Clip of Track", [this, clip] {
    song::Song* S = fS->song();
    int t, i;
    if (!S->findClip(clip, t, i)) return;
    std::vector<std::string> ids;
    for (const song::Clip& c : S->tracks[(size_t)t].clips) ids.push_back(c.id);
    setDials(ids, dialsOf(t, clip), "Same dials on a track's clips");
  }));
  MenuItem back = entry("Standard Dials", [this, clip] { setDials({clip}, {}, "Standard clip dials"); });
  back.disabled = !S->clipValue(clip).get("dials").isArr();
  v.push_back(std::move(back));
  openMenu(*window(), std::move(v), at);
}

}  // namespace fn::ui
