// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "rest/double_bar.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "arrange/draw_util.h"
#include "core/app_core.h"
#include "pianoroll/pic_look.h"
#include "rest/analysis.h"
#include "rest/rest_util.h"
#include "timing/double.h"

namespace fn::rest {
using namespace fn::ui;
using MenuItem = fn::ui::MenuItem;
using song::Song;

namespace {
constexpr float kGapH = 15, kGrab = 6;    // over each lane: the room for the lines; how near the pointer has to be
constexpr double kReach = .8;             // how far apart the same word may be, seconds
constexpr double kLike = .4;              // from here on it is the same words sung again (measured: docs/native-ui/tempo-lineup.md)
constexpr float kLevelLo = -24, kSoftTop = 18;
constexpr size_t kMostTakes = 8;
constexpr float kLeadH = 1.4f;            // the lead's lane, against one of a double
constexpr float kIcon = 18;               // the speaker in front of a lane's name

bool turnedRound(const fm::Value& c) { const fm::Value v = c.get("cd").get("rev"); return v.isBool() ? v.boolean() : v.isNum() && v.num() != 0; }
}  // namespace

DoubleBar::DoubleBar(AppCore& app, ArrangeScreen* s) : InClipBar(app, s) {
  fBy = pill("Doubled by: Your take", true, "Your take: sung again with new timing and pitch. My other takes: recordings of the same words", nullptr);
  fBy->onClick = [this] { const SkRect r = fBy->winRect(); if (window()) openMenu(*window(), sources(), {r.left(), r.bottom() + 4}); };
  fGo = pill("Double it", false, "Two doubles, left and right, on tracks below", [this] { go(); });
  sep();
  const char* names[] = {"Tight", "Level", "Width", "Soften S"};
  const char* tips[] = {"Loose, or exactly on lead", "How loud doubles are", "From middle to sides", "Less S and T in the doubles, so they are heard once"};
  for (int k = 0; k < kKnobs; ++k) {
    Slider* q = fKnobs[k] = add<Slider>(k == Soft ? 128.f : 112.f);
    q->setLook(Slider::Named, names[k]);
    q->tip = tips[k];
    q->onRelease = k == Tight || k == Soft;  // the sound is made anew: when the mouse lets go
    q->onChange = [this, k](float v) { turn((Knob)k, v, true); };
    q->onLetGo = [this] { if (Song* S = fS->song()) S->endGesture(); };
  }
}

std::string DoubleBar::leadOf(const Song& S, const std::string& id) {
  std::string lead;
  Song::DoubleSetting d;
  int t, c;
  if (S.doubleOf(id, lead, d) && S.findClip(lead, t, c)) return lead;
  if (const Song::LinedUp k = S.linedUpOf(id); !k.spots.empty() && !k.leads.empty() && S.findClip(k.leads[0], t, c)) return k.leads[0];
  return id;
}

float DoubleBar::xOf(double sec) const { return (float)((fS->song()->tempo.beatOf(sec) - fS->view().x0) * fS->view().ppb); }
double DoubleBar::secPerPoint() const {
  const ArrView& v = fS->view();
  const song::Clip* c = clip();
  return 60 / fS->song()->tempo.bpmAt(c ? c->start : 0) / v.ppb;
}

// ---------------------------------------------------------------------------------------------- open, read, close

bool DoubleBar::opened() {
  timing::Part p;
  Song* S = fS->song();
  if (!timing::partOf(*S, fId, p)) { fApp.ui().notify("The audio for this clip is not loaded", 2); return false; }
  if (turnedRound(S->clipValue(fId))) { fApp.ui().notify("Turn Reverse off first", 2); return false; }
  fLane = fMark = -1;
  fDx = 0;
  fSet = {};
  fSrc = Worked;
  read();
  if (fLanes.empty()) {  // nothing worked out: takes that were lined up before
    fSrc = Takes;
    read();
    if (fLanes.empty()) { fSrc = Worked; read(); }
  }
  return true;
}

void DoubleBar::closed() {
  ++fJob;
  fBusy = fDrawing = fAgain = false;
  fLanes.clear();
  fShapes.clear();
  fHeard.clear();
  fHeardOf.clear();
}

void DoubleBar::changed() {
  if (fMark >= 0) return;
  read();
  if (fSrc == Takes) listen();
  show();
}

void DoubleBar::read() {
  Song* S = fS->song();
  fLanes.clear();
  int lt;
  const song::Clip* L = clip(&lt);
  if (!S || !L) return;
  const timing::TimeLine line = S->recordingLine(fId);
  for (size_t t = 0; t < S->tracks.size(); ++t) for (const song::Clip& c : S->tracks[t].clips) {
    if (c.midi || c.id == fId) continue;
    std::string lead;
    Song::DoubleSetting set;
    const bool made = S->doubleOf(c.id, lead, set);
    if (made != (fSrc == Worked) || (made && lead != fId)) continue;
    const Song::LinedUp k = S->linedUpOf(c.id);
    const auto of = std::find(k.leads.begin(), k.leads.end(), fId);
    const Heard* h = nullptr;
    if (!made && (k.spots.empty() || of == k.leads.end())) {
      for (const Heard& q : fHeard) if (q.id == c.id) h = &q;
      if (!h || (h->like < kLike && !h->use)) continue;
    }
    Lane n;
    n.id = c.id;
    n.name = S->tracks[t].name;
    n.track = (int)t;
    n.col = S->tracks[t].color;
    n.mute = S->tracks[t].mute;
    n.made = made;
    n.lined = !h && !made;
    if (h) {
      n.use = h->use;
      for (const timing::Pull& p : h->pulls) n.marks.push_back({p.to, p.from, 0, (int)p.kind, false});  // orange comes with Line up
    } else {
      const timing::TimeLine own = S->recordingLine(c.id);
      for (const Song::WordSpot& p : k.spots) n.marks.push_back({timing::along(p.lead < (int)k.leads.size() && k.leads[(size_t)p.lead] != fId ? S->recordingLine(k.leads[(size_t)p.lead]) : line, p.l), timing::along(own, p.s), p.o, p.kind, p.unsure});
    }
    if (made && fLanes.empty() && !fAgain) fSet = set;
    fLanes.push_back(std::move(n));
  }
  waves();
}

int DoubleBar::unsure() const {
  int n = 0;
  for (const Lane& l : fLanes) if (l.lined) for (const Mark& m : l.marks) n += m.unsure;
  return n;
}

double DoubleBar::tightest() const {
  double t = 0;
  for (const Lane& l : fLanes) if (l.lined) t = std::max(t, fS->song()->linedUpOf(l.id).tight);
  return t;
}

void DoubleBar::show() {
  Song* S = fS->song();
  if (!S || !clip()) return;
  const bool takes = fSrc == Takes;
  int all = 0, waiting = 0, done = 0;
  for (const Lane& l : fLanes) { if (l.made || l.lined) { ++done; all += (int)l.marks.size(); } else waiting += l.use; }
  fBy->setText(takes ? "Doubled by: My other takes" : "Doubled by: Your take");
  fGo->setText(takes ? "Line up" : "Double it");
  fGo->tip = takes ? "Every word, S and T of the other takes onto this one" : "Two doubles, left and right, on tracks below";
  const bool want = takes ? waiting > 0 : !done;
  if (fGo->hidden() == want) fGo->setHidden(!want);
  fGo->setEnabled(!fBusy);
  fGo->setOn(true);  // the one thing to do here
  const int u = unsure();
  std::string s;
  if (fBusy) s = takes ? "Listening…" : "Singing…";
  else if (!takes) s = done ? std::to_string(done) + (done > 1 ? " doubles" : " double") : "One vocal, no doubles yet";
  else if (fLanes.empty()) s = "No other take found";
  else if (waiting && !done) s = std::to_string(waiting) + (waiting > 1 ? " takes found, not lined up yet" : " take found, not lined up yet");
  else if (double t = tightest(); !u && t < .995) s = std::to_string(all) + " spots, " + std::to_string((int)std::lround(t * 100)) + " % tight";
  else s = u ? std::to_string(all - u) + " of " + std::to_string(all) + " lined up. Check orange" : "All " + std::to_string(all) + " spots lined up";
  fSay = s;
  extra = 0;
  // the settings: of the doubles that are there
  const Lane* one = nullptr;
  double wide = 0;
  for (const Lane& l : fLanes) if (l.made || l.lined) { if (!one) one = &l; wide = std::max(wide, std::fabs(S->tracks[(size_t)l.track].pan)); }
  for (Slider* k : fKnobs) {
    if (k->hidden() == (one != nullptr)) k->setHidden(!one);
    if (one) extra += (k == fKnobs[Soft] ? 128 : 112) + 4;
  }
  if (one) {
    int t, c;
    S->findClip(one->id, t, c);
    const double db = S->tracks[(size_t)t].clips[(size_t)c].gain - clip()->gain;
    double soft = fSet.soft;
    if (takes) { const fm::Value e = S->clipValue(one->id).get("cd").get("sp").get("rp").get("ess"); soft = e.isObj() && e.get("p").get("r").isNum() ? e.get("p").get("r").num() : 0; }
    const double v[] = {takes ? S->linedUpOf(one->id).tight : fSet.tight, (db - kLevelLo) / -kLevelLo, wide, soft / kSoftTop};
    char r[24];
    for (int k = 0; k < kKnobs; ++k) if (!fKnobs[k]->dragging()) {
      fKnobs[k]->setValue((float)std::clamp(v[k], 0.0, 1.0));
      if (k == Level) std::snprintf(r, sizeof r, "%.1f dB", db); else std::snprintf(r, sizeof r, "%d %%", (int)std::lround(v[k] * 100));
      fKnobs[k]->setRead(r);
      fKnobs[k]->setEnabled(!fBusy || k == Level || k == Width);
    }
  }
  fS->timeline()->invalidate();
  place();
}

// ---------------------------------------------------------------------------------------------- the sources

void DoubleBar::setSource(Source s) {
  if (s == fSrc || fBusy) return;
  fSrc = s;
  changed();
}

std::vector<MenuItem> DoubleBar::sources() {
  std::vector<MenuItem> m;
  auto item = [&](std::string l, bool on, std::function<void()> f) { MenuItem i; i.label = std::move(l); i.check = true; i.checked = on; i.run = std::move(f); m.push_back(i); };
  item("Your Take", fSrc == Worked, [this] { setSource(Worked); });
  item("My Other Takes", fSrc == Takes, [this] { setSource(Takes); });
  if (fSrc != Takes || fHeard.empty()) return m;
  m.push_back({"-"});  // which recordings are takes; what does not sound like one is off
  for (const Heard& h : fHeard) {
    int t, c;
    if (!fS->song()->findClip(h.id, t, c)) continue;
    bool lined = false;
    for (const Lane& l : fLanes) lined = lined || (l.id == h.id && l.lined);
    if (lined) continue;
    item(fS->song()->tracks[(size_t)t].name, h.use, [this, id = h.id] { for (Heard& q : fHeard) if (q.id == id) q.use = !q.use; read(); show(); });
  }
  return m;
}

// the other audio that plays while the lead sings: by its values, so that it is listened to again only when one of them changed
std::string DoubleBar::others(const song::Clip& lead) const {
  std::string k = lead.id + "|" + lead.buf + "|" + std::to_string(lead.start) + "|" + std::to_string(lead.len) + "|" + std::to_string(lead.off);
  const Song& S = *fS->song();
  for (const song::Track& t : S.tracks) for (const song::Clip& c : t.clips)
    if (!c.midi && c.id != lead.id && c.start < lead.start + lead.len && c.start + c.len > lead.start) k += "|" + c.id + "," + c.buf + "," + std::to_string(c.start) + "," + std::to_string(c.off) + "," + std::to_string(c.len);
  return k;
}

void DoubleBar::listen() {
  Song* S = fS->song();
  int lt;
  const song::Clip* L = clip(&lt);
  if (!L || fBusy) return;
  const std::string key = others(*L);
  if (key == fHeardOf) return;
  fHeardOf = key;
  timing::Part lead;
  if (!timing::partOf(*S, fId, lead)) return;
  struct One { timing::Part p; fm::Value v; int away; };
  std::vector<One> list;
  for (int t = 0; t < (int)S->tracks.size(); ++t) for (const song::Clip& c : S->tracks[(size_t)t].clips) {
    if (t == lt || c.midi || c.mute || c.buf.empty() || S->held(c.id)) continue;
    const double common = std::min(c.start + c.len, L->start + L->len) - std::max(c.start, L->start);
    if (common < .5 * std::min(c.len, L->len)) continue;
    One o{{}, S->clipValue(c.id), std::abs(t - lt)};
    if (o.v.get("dbl").isObj() || turnedRound(o.v) || !timing::partOf(*S, c.id, o.p)) continue;
    list.push_back(std::move(o));
  }
  std::stable_sort(list.begin(), list.end(), [](const One& a, const One& b) { return a.away < b.away; });
  if (list.size() > kMostTakes) list.resize(kMostTakes);
  if (list.empty()) { fHeard.clear(); read(); return; }
  fBusy = true;
  const int job = ++fJob;
  background(fApp, [this, job, lead, list = std::move(list)]() -> std::function<void()> {
    const double a = std::max(0.0, lead.a - kReach), z = lead.z + kReach;
    const timing::Frames F = timing::framesIn({lead}, a, z, true);
    auto got = std::make_shared<std::vector<Heard>>();
    for (const One& o : list) {
      const timing::Frames G = timing::framesIn({o.p}, a, z, true);
      Heard h{o.p.id, o.v, timing::lineUp(F, G, kReach)};
      h.like = timing::alike(F, G, h.pulls);
      h.use = h.like >= kLike;
      for (timing::Pull& p : h.pulls) { p.from += a; p.to += a; }
      got->push_back(std::move(h));
    }
    return [this, job, got] {
      if (job != fJob) return;
      fBusy = false;
      fHeard = std::move(*got);
      read();
      show();
    };
  });
}

// ---------------------------------------------------------------------------------------------- the one button

void DoubleBar::go() {
  if (fBusy || fId.empty()) return;
  if (fSrc == Takes) lineUp(); else make();
}

void DoubleBar::lineUp() {
  Song* S = fS->song();
  timing::Part lead;
  if (!timing::partOf(*S, fId, lead)) return;
  std::vector<Song::LineUp> list;
  for (const Heard& h : fHeard) {
    timing::Part p;
    const Song::LinedUp k = S->linedUpOf(h.id);
    if (!h.use || h.pulls.empty() || std::find(k.leads.begin(), k.leads.end(), fId) != k.leads.end() || !fm::equal(S->clipValue(h.id), h.clip) || !timing::partOf(*S, h.id, p)) continue;
    list.push_back(timing::tiedTo(h.clip, p, {lead}, h.pulls));
  }
  if (list.empty() || !S->lineUpClips(list, 1)) { fApp.ui().notify("They are together already", 1); return; }
  fHeardOf = others(*clip());  // what was heard stays true
  fS->edited();
}

namespace {
struct Sung { std::vector<timing::Doubled> d; };
std::vector<Song::WordSpot> spotsOf(const timing::Doubled& d, const timing::TimeLine& line) {
  std::vector<Song::WordSpot> r;
  for (const timing::Tie& p : d.ties) {
    Song::WordSpot q;
    q.s = p.d;
    q.l = p.s;
    q.d = timing::along(line, p.d) - timing::along(line, p.s);
    q.kind = p.kind;
    r.push_back(q);
  }
  return r;
}
timing::DoubleSet setOf(const Song::DoubleSetting& s) { return {(uint32_t)std::max(1.0, s.seed), s.tight, s.loose, s.size, s.soft}; }
bool take(Song& S, const timing::Doubled& d, std::string& buf) {
  std::string err;
  buf = S.addAudio(d.sound.ch[0], d.sound.ch.back(), d.sound.sr, err);
  return !buf.empty();
}
}  // namespace

void DoubleBar::make() {
  timing::Part lead;
  if (!timing::partOf(*fS->song(), fId, lead)) return;
  std::vector<Song::DoubleSetting> sets(2, fSet);
  for (int i = 0; i < 2; ++i) { sets[(size_t)i].seed = i + 1; sets[(size_t)i].size = i ? -.25 : .25; }
  fBusy = true;
  const int job = ++fJob;
  show();
  background(fApp, [this, job, lead, sets, was = fS->song()->clipValue(fId)]() -> std::function<void()> {
    auto got = std::make_shared<Sung>();
    for (const auto& s : sets) got->d.push_back(timing::makeDouble(*lead.buf, setOf(s)));
    return [this, job, got, sets, lead, was] {
      if (job != fJob) return;
      fBusy = false;
      Song* S = fS->song();
      if (!fm::equal(S->clipValue(fId), was)) { show(); return; }  // the clip was changed meanwhile
      std::vector<Song::NewDouble> list;
      int t, c;
      if (!S->findClip(fId, t, c)) return;
      const std::string name = S->tracks[(size_t)t].name;
      for (size_t i = 0; i < got->d.size(); ++i) {
        Song::NewDouble n;
        if (got->d[i].ties.empty() || !take(*S, got->d[i], n.buf)) continue;
        n.name = name + " double " + std::to_string(i + 1);
        n.pan = i ? .7 : -.7;
        n.set = sets[i];
        n.spots = spotsOf(got->d[i], lead.line);
        list.push_back(std::move(n));
      }
      if (list.empty() || S->addDoubles(fId, list).empty()) { fApp.ui().notify("No voice was found in this clip", 2); show(); return; }
      fS->edited();
      sync();
    };
  });
}

void DoubleBar::again() {
  if (fBusy) { fAgain = true; return; }  // the newest wish follows
  timing::Part lead;
  if (!timing::partOf(*fS->song(), fId, lead)) return;
  std::vector<std::pair<std::string, Song::DoubleSetting>> list;
  for (const Lane& l : fLanes) {
    std::string of;
    Song::DoubleSetting d;
    if (!l.made || !fS->song()->doubleOf(l.id, of, d)) continue;
    d.tight = fSet.tight;
    d.soft = fSet.soft;
    list.push_back({l.id, d});
  }
  if (list.empty()) return;
  fBusy = true;
  const int job = ++fJob;
  show();
  background(fApp, [this, job, lead, list]() -> std::function<void()> {
    auto got = std::make_shared<Sung>();
    for (const auto& s : list) got->d.push_back(timing::makeDouble(*lead.buf, setOf(s.second)));
    return [this, job, got, list, lead] {
      if (job != fJob) return;
      fBusy = false;
      if (std::exchange(fAgain, false)) { again(); return; }
      Song* S = fS->song();
      bool first = true;
      for (size_t i = 0; i < list.size(); ++i) {
        Song::NewDouble n;
        if (!take(*S, got->d[i], n.buf)) continue;
        n.set = list[i].second;
        n.spots = spotsOf(got->d[i], lead.line);
        if (!first) S->amendNext();
        if (S->redoDouble(list[i].first, n)) first = false; else S->amendNext(false);
      }
      if (!first) fS->edited();
      sync();
    };
  });
}

void DoubleBar::turn(Knob k, float v, bool) {
  Song* S = fS->song();
  if (!S || fLanes.empty() || !clip()) return;
  const bool takes = fSrc == Takes;
  if (!takes && (k == Tight || k == Soft)) {
    (k == Tight ? fSet.tight : fSet.soft) = k == Tight ? v : v * kSoftTop;
    again();
    return;
  }
  bool any = false;
  if (k == Tight) {
    for (const Lane& l : fLanes) {
      if (!l.lined) continue;
      if (any) S->amendNext();
      if (S->tightenLineUp(l.id, v)) any = true; else S->amendNext(false);
    }
  } else {
    std::vector<Song::DoubleMix> list;
    double now = NAN;
    int side = 0;
    for (const Lane& l : fLanes) {
      int t, c;
      if ((!l.made && !l.lined) || !S->findClip(l.id, t, c)) continue;
      Song::DoubleMix m;
      m.clip = l.id;
      if (k == Level) {  // the first one goes to the number, the others keep their distance to it
        const double g = S->tracks[(size_t)t].clips[(size_t)c].gain;
        if (std::isnan(now)) now = g;
        m.db = g - now + clip()->gain + kLevelLo * (1 - v);
      } else if (k == Width) m.pan = (side++ % 2 ? v : -v);
      else m.soft = v * kSoftTop;
      list.push_back(m);
    }
    const char* names[] = {"Tight", "Level of doubles", "Width of doubles", "Soften S"};
    any = S->mixDoubles(list, names[k], k != Soft);
  }
  if (any) fS->edited();
}

// ---------------------------------------------------------------------------------------------- the picture

SkRect DoubleBar::laneRect(int i) const {
  SkRect b;
  if (!body(b)) return SkRect::MakeEmpty();
  const float h = b.height() / ((float)std::max<size_t>(1, fLanes.size()) + kLeadH);
  return i < 0 ? SkRect::MakeXYWH(b.left(), b.top(), b.width(), h * kLeadH) : SkRect::MakeXYWH(b.left(), b.top() + h * ((float)i + kLeadH), b.width(), h);
}

float DoubleBar::markX(int l, size_t m) const { return xOf(fLanes[(size_t)l].marks[m].own) + (l == fLane && (int)m == fMark ? fDx : 0); }

void DoubleBar::waves() {
  Song* S = fS->song();
  std::vector<std::string> ids{fId};
  for (const Lane& l : fLanes) ids.push_back(l.id);
  fShapes.erase(std::remove_if(fShapes.begin(), fShapes.end(), [&](const Shape& s) { return std::find(ids.begin(), ids.end(), s.id) == ids.end(); }), fShapes.end());
  if (fDrawing) return;
  std::vector<std::pair<timing::Part, fm::Value>> want;
  for (const std::string& id : ids) {
    timing::Part p;
    const fm::Value v = S->clipValue(id);
    const auto s = std::find_if(fShapes.begin(), fShapes.end(), [&](const Shape& q) { return q.id == id; });
    if ((s == fShapes.end() || !fm::equal(s->of, v)) && timing::partOf(*S, id, p)) want.push_back({std::move(p), v});
  }
  if (want.empty()) return;
  fDrawing = true;
  background(fApp, [this, of = fId, want = std::move(want)]() -> std::function<void()> {
    auto got = std::make_shared<std::vector<Shape>>();
    for (const auto& [p, v] : want) got->push_back({p.id, v, p.a, timing::waveOf({p}, p.a, p.z)});
    return [this, of, got] {
      fDrawing = false;
      if (fId.empty()) return;
      if (of == fId) for (Shape& s : *got) {
        const auto q = std::find_if(fShapes.begin(), fShapes.end(), [&](const Shape& o) { return o.id == s.id; });
        if (q == fShapes.end()) fShapes.push_back(std::move(s)); else *q = std::move(s);
      }
      waves();  // changed meanwhile
      fS->timeline()->invalidate();
    };
  });
}

void DoubleBar::paintClip(SkCanvas* c, const Ctx& x) {
  SkRect b;
  if (!body(b)) return;
  const float W = fS->timeline()->frame().width();
  c->save();
  c->clipRect(b);
  c->drawRect(b, fillP(x.th.well));
  const double per = secPerPoint();
  auto wave = [&](const SkRect& r, const std::string& id, SkColor col) {
    const auto s = std::find_if(fShapes.begin(), fShapes.end(), [&](const Shape& q) { return q.id == id; });
    if (s == fShapes.end()) return;
    float top = 1e-3f;
    for (float v : s->w.v) top = std::max(top, v);
    const SkPaint p = fillP(col);
    const float mid = r.centerY(), h = r.height() * .47f;
    for (int i = (int)std::max(0.f, r.left()), e = (int)std::min(W, r.right()); i < e; ++i) {
      const double t = fS->song()->tempo.secOf(fS->view().x0 + i / fS->view().ppb);
      if (const float q = s->w.at(t, t + per) / top * h; q > .2f) c->drawRect(SkRect::MakeLTRB((float)i, mid - q, (float)i + 1, mid + q), p);
    }
  };
  int t;
  if (!clip(&t)) { c->restore(); return; }
  const SkRect top = laneRect(-1);
  wave(SkRect::MakeLTRB(top.left(), top.top() + 4, top.right(), top.bottom() - 2), fId, x.th.clipCol(fS->song()->tracks[(size_t)t].color));
  auto main = [](const Mark& m) { return m.kind == timing::Pull::Word || m.kind == timing::Pull::Hiss || m.kind == timing::Pull::Hit; };
  auto inkOf = [&](const Mark& m) { return m.unsure ? x.th.warn : m.kind == timing::Pull::Hiss || m.kind == timing::Pull::Hit ? x.th.ok : withAlpha(x.th.ink, main(m) ? .75f : .35f); };
  if (!fLanes.empty()) {  // where its own words stand
    float free = -10;
    for (const Mark& m : fLanes[0].marks) if (const float a = xOf(m.lead); main(m) && a - free > 3 && a > 0 && a < W) { c->drawRect(SkRect::MakeXYWH(a - .5f, top.top() + 1, 1, top.height()), fillP(withAlpha(inkOf(m), .55f))); free = a; }
  }
  const float left = std::max(top.left(), 0.f) + 4;
  auto plate = [&](const std::string& s, float px, float y, SkColor ink) {  // writing that can be read over a wave; where it ends
    SkFont f = x.text.ui();
    f.setSize(11);
    f.setEmbolden(true);
    const float w = f.measureText(s.data(), s.size(), SkTextEncoding::kUTF8);
    c->drawRoundRect(SkRect::MakeXYWH(px, y - 11, w + 8, 15), 3, 3, fillP(withAlpha(x.th.well, .85f)));
    textAt(c, x, s, px + 4, y, 11, ink, false, true);
    return px + w + 10;
  };
  auto name = [&](const SkRect& r, const std::string& s, bool on) {  // with its speaker: a click turns it on or off
    const float y = r.top() + kGapH + 12;
    c->drawRoundRect(SkRect::MakeXYWH(left, y - 11, kIcon + 2, 15), 3, 3, fillP(withAlpha(x.th.well, .85f)));
    picIcon(c, on ? Ic::Speaker : Ic::Mute, left + 10, y - 4, on ? x.th.ink : x.th.dis);
    plate(s, left + kIcon, y, on ? x.th.ink : x.th.dis);
  };
  plate(fSay, plate("Lead", left, top.top() + 15, x.th.ink), top.top() + 15, unsure() ? x.th.warn : x.th.lab);
  if (fLanes.empty()) {
    textAt(c, x, fSrc == Takes ? (fBusy ? "Listening for other takes…" : "Put another take of the same words on a track of its own") : "Double it: two doubles appear here", left + 4, laneRect(0).centerY() + 4, 12, x.th.mut, false, true);
    c->restore();
    return;
  }
  static const char* letters[] = {"", "", "S", "T", "", ""};
  for (int l = 0; l < (int)fLanes.size(); ++l) {
    const Lane& n = fLanes[(size_t)l];
    const SkRect r = laneRect(l);
    c->drawRect(SkRect::MakeLTRB(r.left(), r.top(), r.right(), r.top() + 1), fillP(x.th.line));
    const bool on = !n.mute && (n.made || n.lined || n.use);
    wave(SkRect::MakeLTRB(r.left(), r.top() + kGapH, r.right(), r.bottom() - 2), n.id, withAlpha(mix(x.th.clipCol(n.col), x.th.lab, n.made ? .6f : .3f), on ? .85f : .3f));  // calmer than the lead
    float free = -10;
    for (int turn = 0; turn < 2; ++turn) for (size_t i = 0; i < n.marks.size(); ++i) {  // the orange ones on top, and never left out
      const Mark& m = n.marks[i];
      if (m.unsure != (turn == 1)) continue;
      const float a = xOf(m.lead), z = markX(l, i);
      if (std::max(a, z) < b.left() || std::min(a, z) > std::min(W, b.right()) || (!m.unsure && z - free < 4)) continue;
      const bool held = l == fLane && (int)i == fMark;
SkPaint p = fillP(held ? x.th.accent : inkOf(m));
      p.setStyle(SkPaint::kStroke_Style);
      p.setStrokeWidth(held || m.unsure ? 2.5f : 1.f);
      c->drawLine(a, r.top() + 1, z, r.top() + kGapH, p);
      c->drawLine(z, r.top() + kGapH, z, r.bottom() - 2, p);
      if (const char* k = letters[std::clamp(m.kind, 0, 5)]; *k && z - free > 9) textAt(c, x, k, z + 3, r.top() + kGapH + 9, 10, p.getColor(), true, true);
      if (!m.unsure) free = z;
    }
    name(r, n.name + (n.mute ? "  off" : !n.made && !n.lined && !n.use ? "  left out" : ""), on);
  }
  c->restore();
}

std::string DoubleBar::hint(SkPoint p) const {
  for (int l = 0; l < (int)fLanes.size(); ++l) {
    const SkRect r = laneRect(l);
    if (p.y() < r.top() || p.y() >= r.bottom()) continue;
    if (p.y() < r.top() + kGapH + 15 && p.x() < std::max(r.left(), 0.f) + 14 + kIcon + 6.5f * (float)fLanes[(size_t)l].name.size()) return "Click: on or off";
    return fLanes[(size_t)l].made || fLanes[(size_t)l].lined ? "Drag a line: move its word · Click an orange one: it is right · Double-click: put it back" : "Lines lean where words are apart · Line up: pull them onto the lead";
  }
  return "Lead: it is never changed";
}

bool DoubleBar::press(int phase, SkPoint p, uint32_t, int clicks) {
  Song* S = fS->song();
  if (phase == 1) {
    if (fMark >= 0) { fDx = p.x() - fX0; if (std::fabs(fDx) < 2) fDx = 0; fS->timeline()->invalidate(); }
    return true;
  }
  if (phase == 2) {
    if (fMark < 0) return true;
    const int l = std::exchange(fLane, -1), m = std::exchange(fMark, -1);
    const float dx = std::exchange(fDx, 0.f);
    bool ok = false;
    if (l < (int)fLanes.size() && m < (int)fLanes[(size_t)l].marks.size()) {
      const Mark& k = fLanes[(size_t)l].marks[(size_t)m];
      ok = dx != 0 ? S->moveSpot(fLanes[(size_t)l].id, (size_t)m, k.off + dx * secPerPoint()) : k.unsure && S->checkSpot(fLanes[(size_t)l].id, (size_t)m);
    }
    if (ok) fS->edited(); else fS->timeline()->invalidate();
    return true;
  }
  if (phase != 0 || fBusy) return true;
  for (int l = 0; l < (int)fLanes.size(); ++l) {
    const SkRect r = laneRect(l);
    if (p.y() < r.top() || p.y() >= r.bottom()) continue;
    const Lane& n = fLanes[(size_t)l];
    if (p.x() < std::max(r.left(), 0.f) + 14 + kIcon + 6.5f * (float)n.name.size() && p.y() < r.top() + kGapH + 15) {  // its name: on or off
      if (n.made || n.lined) { S->setTrackFlag(n.track, "mute", !n.mute); fS->edited(); }
      else { for (Heard& h : fHeard) if (h.id == n.id) h.use = !h.use; read(); show(); }
      return true;
    }
    if (!n.made && !n.lined) return true;
    float best = kGrab;
    int hit = -1;
    for (size_t i = 0; i < n.marks.size(); ++i) if (const float d = std::fabs(markX(l, i) - p.x()) - (n.marks[i].unsure ? 2 : 0); d < best) { best = d; hit = (int)i; }
    if (hit < 0) return true;
    if (clicks >= 2) { if (n.marks[(size_t)hit].off != 0 && S->moveSpot(n.id, (size_t)hit, 0)) fS->edited(); return true; }
    fLane = l;
    fMark = hit;
    fX0 = p.x();
    fDx = 0;
    fS->timeline()->invalidate();
    return true;
  }
  return true;
}

namespace { DoubleBar* gDouble = nullptr; }
DoubleBar* doubleBar() { return gDouble; }
DoubleBar* installDoubleBar(AppCore& app, ArrangeScreen* s) { return gDouble = s->add<DoubleBar>(app, s); }

}  // namespace fn::rest
