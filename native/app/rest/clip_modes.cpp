// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "rest/clip_modes.h"

#include <algorithm>
#include <cmath>

#include "arrange/audio_bar.h"
#include "arrange/draw_util.h"
#include "arrange/warp_bar.h"
#include "clipfx/panel.h"
#include "clipfx/tools.h"
#include "core/app_core.h"
#include "core/note_name.h"
#include "pianoroll/pic_look.h"
#include "devices/catalog.h"
#include "pianoroll/piano_roll.h"
#include "rest/analysis.h"
#include "rest/clip_lanes.h"
#include "rest/warp_kinds.h"
#include "rest/warp_menu.h"
#include "rest/double_bar.h"
#include "rest/pitch_bar.h"
#include "rest/rest_util.h"
#include "spectral/view.h"
#include "yoga/Yoga.h"

namespace fn::rest {
using namespace fn::ui;
using MenuItem = fn::ui::MenuItem;

namespace {
constexpr float kBarH = 30, kHead = 16, kGap = 5;

void floating(View* v) {
  v->row().alignItems(1).gap(4).padding(4, 6);
  v->height(kBarH);
  YGNodeStyleSetPositionType(v->node(), YGPositionTypeAbsolute);
  v->outset = 6;
  v->setHidden(true);
}
std::string fxName(const std::string& type) {
  const dev::DeviceDef* d = dev::Catalog::get().fx(type);
  return d ? d->name : type;
}
}  // namespace

// ---------------------------------------------------------------------------------------------- what the two bars share

InClipBar::InClipBar(AppCore& app, ArrangeScreen* s) : fApp(app), fS(s) { floating(this); }

PicPill* InClipBar::pill(const char* text, bool drop, const char* tip, std::function<void()> run) {
  PicPill* b = add<PicPill>(Ic::None, text, drop, std::move(run));
  b->tip = tip;
  fPills.push_back(b);
  return b;
}
void InClipBar::sep() { add<PicSep>(); ++fSeps; }
void InClipBar::paint(SkCanvas* c, const Ctx&) { paintPicBar(c, bounds()); }

const song::Clip* InClipBar::clip(int* track) const {
  song::Song* S = fS->song();
  int t, c;
  if (fId.empty() || !S || !S->findClip(fId, t, c)) return nullptr;
  if (track) *track = t;
  return &S->tracks[t].clips[c];
}

float InClipBar::rowH() const {
  const float L = fS->timeline()->frame().height() > 50 ? fS->timeline()->frame().height() : 700;
  return std::round(std::min(340.f, std::max(fS->view().rowH, L * .8f - 2 * (kBarH + kGap))) * fS->view().scale / fScale0);
}

bool InClipBar::body(SkRect& r) const {
  int t;
  const song::Clip* c = clip(&t);
  if (!c) return false;
  const ArrView& v = fS->view();
  const float y = fS->rowTop(t) - v.y0;
  const double from = fTo > fFrom ? fFrom : c->start, to = fTo > fFrom ? fTo : c->start + c->len;
  r = SkRect::MakeLTRB(float((from - v.x0) * v.ppb) + .5f, y + 1.5f + kHead, float((to - v.x0) * v.ppb) - .5f, y + fS->rowHeight(t) - 1.5f);
  return true;
}

bool InClipBar::open(const std::string& id) {
  song::Song* S = fS->song();
  int t, ci;
  if (!S || !S->findClip(id, t, ci) || S->tracks[t].clips[ci].midi || S->tracks[t].clips[ci].buf.empty()) return false;
  if (id == fId) return true;
  if (PianoRoll* R = fS->pianoRoll(); R && R->isOpen() && R->inClip) R->close();  // one editor in a clip at a time
  if (fS->audioBar()) fS->audioBar()->close();
  if (fS->tool != ArrangeScreen::Tool::Pointer) fS->setTool(ArrangeScreen::Tool::Pointer);
  if (fS->inClip) fS->inClip->close();
  fId = id;
  fTrack = t;
  if (!opened()) { fId.clear(); fTrack = -1; return false; }
  fS->inClip = this;
  fScale0 = fS->view().scale;
  fS->select({id}, false);
  fS->rowsChanged();
  const float lane = fS->timeline()->frame().height(), top = fS->rowTop(t) - fS->view().y0, foot = top + fS->rowHeight(t) + 2 * (kBarH + kGap) + 6;
  if (lane > 50) fS->scrollBy(0, foot - lane > 0 ? std::min(foot - lane, top) : std::min(0.f, top));  // the tall track and its bars in view
  sync();
  return true;
}

void InClipBar::close() {
  if (fId.empty()) return;
  fId.clear();
  fTrack = -1;
  setHidden(true);
  closed();
  fS->rowsChanged();
}

void InClipBar::sync() {
  if (fId.empty()) return;
  int t;
  const song::Clip* c = clip(&t);
  if (!c || c->midi || c->buf.empty()) { close(); return; }
  if (t != fTrack) { fTrack = t; fS->rowsChanged(); }
  changed();
  place();
}

void InClipBar::place() {
  SkRect b;
  if (fId.empty() || !body(b)) return;
  const SkRect ar = fS->winRect(), tl = fS->timeline()->winRect();
  const bool seen = b.right() > 8 && b.left() < tl.width() - 8 && b.bottom() > 0 && b.top() < tl.height();
  if (hidden() == seen) setHidden(!seen);
  placed(b);
  if (!seen) return;
  const float W = picBarWidth(fPills, fSeps) + extra, cx = (std::max(b.left(), 0.f) + std::min(b.right(), tl.width())) / 2;
  const float T = fS->editBarTop(b.top() - kHead - 1.5f, b.bottom() + 1.5f, 1);
  YGNodeStyleSetPosition(node(), YGEdgeLeft, tl.left() - ar.left() + std::clamp(cx - W / 2, 4.f, std::max(4.f, tl.width() - W - 4)));
  YGNodeStyleSetPosition(node(), YGEdgeTop, tl.top() - ar.top() + T);
  width(W);
  relayout();
}

// ---------------------------------------------------------------------------------------------- Slices

SliceBar::SliceBar(AppCore& app, ArrangeScreen* s) : InClipBar(app, s) {
  auto list = [this](PicPill* b, std::vector<MenuItem> items) {
    const SkRect r = b->winRect();
    if (window()) openMenu(*window(), std::move(items), {r.left(), r.bottom() + 4});
  };
  auto item = [](std::string l, bool on, std::function<void()> f) { MenuItem m; m.label = std::move(l); m.check = true; m.checked = on; m.run = std::move(f); return m; };
  fBy = pill("Cut at: Hits", true, "Where the clip is cut. Click a slice: hear it. Double-click: add or remove a cut. Drag: move it. Alt-click: remove it", nullptr);
  fBy->onClick = [this, list, item] {
    std::vector<MenuItem> m;
    if (!fK.own.empty()) m.push_back(item("Slices of file", fK.mode == "file", [this] { fK.mode = "file"; find(); }));
    for (auto [k, l] : {std::pair{"hits", "Hits"}, {"grid", "Beat grid"}, {"equal", "Equal parts"}}) m.push_back(item(l, fK.mode == k, [this, k = std::string(k)] { fK.mode = k; find(); }));
    list(fBy, m);
  };
  fEvery = pill("Every 1/8", true, "How long a slice is", nullptr);
  fEvery->onClick = [this, list, item] {
    std::vector<MenuItem> m;
    if (fK.mode == "grid") {
      for (auto [g, l] : {std::pair{.25, "1/16"}, {.5, "1/8"}, {1.0, "1/4"}, {2.0, "1/2"}, {4.0, "1 bar"}}) m.push_back(item(l, fK.grid == g, [this, g = g] { fK.grid = g; find(); }));
    } else for (int n : {2, 3, 4, 6, 8, 12, 16, 24, 32, 64}) m.push_back(item(std::to_string(n) + " parts", fK.parts == n, [this, n] { fK.parts = n; find(); }));
    list(fEvery, m);
  };
  pill("Find again", false, "Find the cuts again (your edits are replaced)", [this] { find(); });
  fCount = add<Label>("", 1, Label::Mut);
  fCount->width(58);
  extra = 58 + 4;
  sep();
  fPlay = pill("Add a clip", false, "Also makes a clip that plays the slices in order", [this] { fClipToo = !fClipToo; fPlay->setOn(fClipToo); });
  fPlay->setOn(true);
  auto make = [this](bool pads) { if (fBusy) return; const std::string t = fK.make(fApp, pads, fClipToo); if (!t.empty()) fApp.ui().notify(t, 1); };
  pill("To pads", false, "A new Drum kit, one pad per slice (first 16)", [make] { make(true); });
  const std::string keys = "A new Sampler: keys from " + noteName(36) + " up play slice 1, 2, 3...";
  pill("To Sampler", false, keys.c_str(), [make] { make(false); });
}

bool SliceBar::opened() {
  auto fx = clipfx::lastInstalled().lock();
  const bool again = fK.id == fId;
  const auto was = fK.buf;
  if (!fx || !fK.take(fApp, fId, fx->model().source(clip()->buf)) || !fK.buf->frames()) { fApp.ui().notify("The audio for this clip is not loaded", 2); return false; }
  fSel = fDrag = -1;
  if (again && was == fK.buf && !fK.cuts.empty()) show();  // back in the same clip: its cuts are still there
  else find();
  return true;
}

void SliceBar::closed() {
  ++fJob;
  fBusy = false;
  fApp.arrangement()->engine().previewStop();
}

void SliceBar::changed() {
  if (fDrag > 0) return;
  auto fx = clipfx::lastInstalled().lock();
  const song::Clip* c = clip();
  const double f0 = fK.f0, f1 = fK.f1, spb = fK.spb;
  const auto was = fK.buf;
  if (!fx || !fK.take(fApp, fId, fx->model().source(c->buf))) return;
  if (was != fK.buf || f0 != fK.f0 || f1 != fK.f1 || spb != fK.spb) find();  // another part of the recording, or its beats moved
}

void SliceBar::find() {
  const int job = ++fJob;
  fBusy = false;
  if (fK.needsHits()) {
    fBusy = true;
    fK.cuts = {fK.f0};
    background(fApp, [this, job, b = fK.buf]() -> std::function<void()> {
      auto h = SliceCuts::listen(*b);
      return [this, job, h = std::move(h)] {
        if (job != fJob) return;
        fK.hits = h;
        fK.heard = true;
        find();
      };
    });
  } else fK.find();
  fSel = -1;
  show();
}

void SliceBar::show() {
  fBy->setText(fK.mode == "hits" ? "Cut at: Hits" : fK.mode == "file" ? "Cut at: File" : fK.mode == "grid" ? "Cut at: Grid" : "Cut at: Parts");
  fEvery->setHidden(fK.mode == "hits" || fK.mode == "file");
  if (fK.mode == "equal") fEvery->setText(std::to_string(fK.parts) + " parts");
  else for (auto [g, l] : {std::pair{.25, "1/16"}, {.5, "1/8"}, {1.0, "1/4"}, {2.0, "1/2"}, {4.0, "1 bar"}}) if (fK.grid == g) fEvery->setText(std::string("Every ") + l);
  fCount->setText(fBusy ? "Listening…" : std::to_string(fK.slices().size()) + " slices");
  fS->timeline()->invalidate();
  place();
}

float SliceBar::xOf(double s) const {
  const song::Clip* c = clip();
  return c ? (float)((c->start + fK.beat(s) - fS->view().x0) * fS->view().ppb) : 0;
}
double SliceBar::secAt(float x) const {
  const song::Clip* c = clip();
  return c ? fK.sec(fS->view().x0 + x / fS->view().ppb - c->start + fK.clip.off) : 0;
}
int SliceBar::cutAt(float x) const {
  int hit = -1;
  float d = 6;
  for (size_t i = 1; i < fK.cuts.size(); ++i) if (const float q = std::fabs(xOf(fK.cuts[i]) - x); q < d) { d = q; hit = (int)i; }
  return hit;
}

void SliceBar::paintClip(SkCanvas* c, const Ctx& x) {
  SkRect b;
  if (!body(b)) return;
  const auto L = fK.slices();
  const SkColor cut = x.th.flat ? x.th.ink : 0xfff5c84c, held = x.th.flat ? x.th.accent : 0xffffffff;
  c->save();
  c->clipRect(b);
  for (size_t i = 0; i < L.size(); ++i) {
    const float a = xOf(L[i].first), z = xOf(L[i].second);
    if (z < 0 || a > fS->timeline()->frame().width()) continue;
    c->drawRect(SkRect::MakeLTRB(a, b.top(), z, b.bottom()), fillP((int)i == fSel ? (x.th.flat ? withAlpha(x.th.accent, 0.35f) : 0x38f5c84c) : i % 2 ? 0x24000000 : 0x0cffffff));
    if (z - a > 16) textAt(c, x, std::to_string(i + 1), a + 5, b.top() + 18, 10, 0xb0ffffff, false, true);
  }
  for (size_t i = 1; i < fK.cuts.size(); ++i) {
    const float X = xOf(fK.cuts[i]);
    c->drawRect(SkRect::MakeXYWH(X - .75f, b.top(), 1.5f, b.height()), fillP((int)i == fDrag ? held : cut));
    c->drawRect(SkRect::MakeXYWH(X - 3.5f, b.top(), 7, 6), fillP((int)i == fDrag ? held : cut));
  }
  c->restore();
}

bool SliceBar::press(int phase, SkPoint p, uint32_t mods, int clicks) {
  if (fBusy) return true;
  if (phase == 1 && fDrag > 0) { fK.cuts[(size_t)fDrag] = std::clamp(secAt(p.x()), fK.f0 + .005, fK.f1 - .005); show(); return true; }
  if (phase == 2) {
    if (fDrag > 0) { fDrag = -1; std::sort(fK.cuts.begin(), fK.cuts.end()); show(); }
    return true;
  }
  if (phase != 0) return true;
  const int hit = cutAt(p.x());
  if (hit > 0) {
    if ((mods & kAlt) || clicks >= 2) { fK.cuts.erase(fK.cuts.begin() + hit); fSel = -1; }
    else fDrag = hit;
    show();
    return true;
  }
  const double s = secAt(p.x());
  if (clicks >= 2) { fApp.arrangement()->engine().previewStop(); fK.add(s); fSel = -1; show(); return true; }
  const auto L = fK.slices();
  fSel = -1;
  for (size_t i = 0; i < L.size(); ++i) if (s >= L[i].first && s < L[i].second) fSel = (int)i;
  if (!fS->playing()) fK.hear(fApp, fSel);
  fS->timeline()->invalidate();
  return true;
}

// ---------------------------------------------------------------------------------------------- Spectral

SpectralBar::SpectralBar(AppCore& app, ArrangeScreen* s) : InClipBar(app, s) {
  for (auto [k, n, tp] : {std::tuple{"time", "Time", "Every frequency in a time range (T)"}, {"freq", "Frequency", "A band over whole clip (F)"}, {"box", "Box", "Drag a box around a sound (R)"},
                          {"lasso", "Lasso", "Draw around a sound (L)"}, {"harm", "Harmonics", "Drag along a tone: picks the tone and its overtones (H)"}, {"brush", "Brush", "Paint over a sound (B)"}})
    fTools.push_back({k, pill(n, false, tp, [this, k = std::string(k)] { spectral::editorSetTool(fE, k); })});
  sep();
  pill("Hear", false, "Hear only selection", [this] { spectral::editorHear(fE); });
  pill("Delete", false, "Take selected sound out", [this] { spectral::editorApply(fE, "erase"); });
  pill("Heal", false, "Fill the selection from the sound around it", [this] { spectral::editorApply(fE, "heal"); });
  pill("Extract", false, "Copy the selected sound to a new audio track", [this] { spectral::editorExtract(fE); });
  sep();
  pill("Repair…", false, "The Spectrum window: all edits, Depth, De-noise, De-hum and the other repairs", [this] {
    const std::string id = fId;
    auto* m = spectral::installedModel();
    close();
    if (m && window()) spectral::openSpectral(*window(), *m, id);
  });
}

bool SpectralBar::opened() {
  auto* m = spectral::installedModel();
  if (!m) return false;
  fE = spectral::embedSpectral(fS, *m, fId, [this](SkCanvas* c) {
    View* v = spectral::editorView(fE);
    if (!v) return;
    const float x = (float)((fS->playBeat() - fS->view().x0) * fS->view().ppb) + fS->timeline()->winRect().left() - v->winRect().left();
    if (x > -4 && x < v->bounds().width() + 4 && window()) drawPlayheadLine(c, v, fS, window()->theme(), x, 0, v->bounds().height());
  }, [this] { sel(); }, [this] { close(); });
  sel();
  return true;
}

void SpectralBar::closed() {
  if (!fE) return;
  spectral::editorGone(fE);
  View* v = spectral::editorView(fE);
  v->setHidden(true);
  fOld.push_back(v);
  fE = nullptr;
  wakeAt(now());
}
void SpectralBar::wake(double) {
  for (View* v : fOld) fS->removeChild(v);
  fOld.clear();
}

void SpectralBar::sel() { for (auto& [k, b] : fTools) b->setOn(spectral::editorTool(fE) == k); }

void SpectralBar::placed(const SkRect& b) {
  if (!fE) return;
  const song::Clip* c = clip();
  const SkRect ar = fS->winRect(), tl = fS->timeline()->winRect();
  SkRect r = b;
  View* v = spectral::editorView(fE);
  const bool on = r.intersect(SkRect::MakeWH(tl.width(), tl.height())) && r.width() > 12 && r.height() > 12;
  if (v->hidden() == on) v->setHidden(!on);
  if (!on) return;
  const ArrView& w = fS->view();
  const double at = c->off - c->start + w.x0;
  spectral::editorPlace(fE, r.makeOffset(tl.left() - ar.left(), tl.top() - ar.top()), at + r.left() / w.ppb, at + r.right() / w.ppb);
}

// ---------------------------------------------------------------------------------------------- Silence

SilenceBar::SilenceBar(AppCore& app, ArrangeScreen* s) : InClipBar(app, s) {}

bool SilenceBar::opened() {
  auto fx = clipfx::lastInstalled().lock();
  const song::Clip* c = clip();
  if (!fx || !c) return false;
  fFrom = c->start;
  fTo = c->start + c->len;
  fWhole = fOver = false;
  // over by itself: kept, undone, or on in the window. The clip is not looked at from inside that: at the next frame
  fRow = clipfx::openSilenceRow(*fx, *fS, fId, this, [this](bool whole) { fWhole = whole; fOver = true; wakeAt(now()); });
  if (!fRow) { fTo = -1; return false; }
  extra = fRow->rowWidth();
  return true;
}
SkRect SilenceBar::home(SkRect r) const {
  if (fTo > fFrom) { r.fLeft = fS->timeline()->xOf(fFrom); r.fRight = fS->timeline()->xOf(fTo); }
  return r;
}
void SilenceBar::closed() {
  fTo = -1;
  if (!fRow) return;
  clipfx::SilenceRow* row = std::exchange(fRow, nullptr);
  if (!fOver) row->end();
  fOver = false;
  row->view()->setHidden(true);
  fOld.push_back(row);
  wakeAt(now());
}
void SilenceBar::wake(double) {
  if (fOver && fRow) {
    clipfx::SilenceRow* row = fRow;
    const bool whole = std::exchange(fWhole, false);
    close();
    if (fS->onInClip) fS->onInClip();  // the view goes back
    if (whole) row->openWhole();
  }
  for (clipfx::SilenceRow* q : fOld) removeChild(q->view());
  fOld.clear();
}

// ---------------------------------------------------------------------------------------------- the one bar

ModeBar::ModeBar(AppCore& app, ArrangeScreen* s, PitchBar* pitch, SliceBar* slices, SpectralBar* spectral, SilenceBar* silence, DoubleBar* doubles)
    : fApp(app), fS(s), fPitch(pitch), fSlices(slices), fSpectral(spectral), fSilence(silence), fDouble(doubles) {
  floating(this);
  auto pill = [this](Ic ic, const char* text, bool drop, const char* tip) {
    PicPill* b = add<PicPill>(ic, text, drop, nullptr);
    b->tip = tip;
    fPills.push_back(b);
    return b;
  };
  auto sep = [this] { add<PicSep>(); ++fSeps; };
  auto list = [this](View* b, std::vector<MenuItem> items) {
    const SkRect r = b->winRect();
    if (window() && !items.empty()) openMenu(*window(), std::move(items), {r.left(), r.bottom() + 4});
  };
  int i = 0;
  for (auto [n, tp] : {std::pair{"All", "Fades, warp, gain line and pitch together"}, {"Slices", "Cut the clip into slices for drum pads or the Sampler"},
                       {"Spectrum", "The clip's frequencies: take sounds out, repair, extract"}, {"Silence", "Remove or turn down pauses"},
                       {"Double", "Double a vocal, or line up other takes of it"}})
    pill(Ic::None, n, false, tp)->onClick = [this, m = (Mode)i++] { open(m, clipId()); };
  sep();
  for (int k = 0; k < kSides; ++k) {
    fSides[k] = pill(Ic::None, k ? "Audio" : "Notes", false, k ? "Show bounced audio" : "Show what it was made from. The audio stays behind it");
    fSides[k]->onClick = [this, k] { if (fS->turnClip) fS->turnClip(clipId(), k ? fFirst + k - 1 : 0); };
    fSides[k]->setHidden(true);
  }
  fSideSep = add<PicSep>();
  fSideSep->setHidden(true);
  pill(Ic::None, "Bounce", false, "Makes audio of the clip, as set with the arrow. What it was made from stays behind it")->onClick = [this] { if (fS->bounceClip) fS->bounceClip(clipId()); };
  PicPill* how = pill(Ic::None, "", true, "How Bounce sounds: with or without effects, with its tail");
  how->onClick = [this, how] { const SkRect r = how->winRect(); if (fS->bounceOptions) fS->bounceOptions(clipId(), {r.left(), r.bottom() + 4}); };
  PicPill* into = pill(Ic::None, "Turn into", true, "Notes, stems, a Sampler, or a similar sample");
  into->onClick = [this, into, list] { list(into, intoMenu()); };
  PicPill* more = pill(Ic::Dots, "", false, "Everything else for this clip");
  more->onClick = [this, more, list] {
    const std::string id = clipId();
    if (!fS->sel.count(id)) fS->select({id}, false);
    list(more, fS->clipItems(id));
  };
  sep();
  for (int k = 0; k < kTiles; ++k) {
    PicPill* b = pill(Ic::None, "Effect", false, "Click: on or off. Right-click: settings, order, remove");
    b->onClick = [this, k] { editFx("Clip FX on / off", [k](std::vector<clipfx::FxSpec>& c) { if (k < (int)c.size()) c[(size_t)k].on = !c[(size_t)k].on; }); };
    b->onRightClick = [this, b, k, list] { list(b, effectMenu(k)); };
    b->setHidden(true);
    fTiles.push_back(b);
  }
  fMore = pill(Ic::None, "+1", true, "Clip's other effects");
  fMore->onClick = [this, list] {
    std::vector<MenuItem> items;
    auto fx = clipfx::lastInstalled().lock();
    if (!fx) return;
    const auto chain = fx->model().job(fx->model().clip(clipId())).fx;
    for (int k = fShownTiles; k < (int)chain.size(); ++k) {
      MenuItem m;
      m.label = fxName(chain[(size_t)k].type);
      m.kids = effectMenu(k);
      items.push_back(m);
    }
    list(fMore, items);
  };
  fMore->setHidden(true);
  PicPill* plus = pill(Ic::None, "+ Effect", false, "An effect for this clip only");
  plus->onClick = [this, plus, list] {
    list(plus, clipfx::clipFxMenu([this](const std::string& type) { editFx("Add Clip FX", [&](std::vector<clipfx::FxSpec>& c) { c.push_back(clipfx::makeFx(type)); }); }));
  };
  sep();
  PicPill* x = pill(Ic::Close, "", false, "Close (Esc)");
  x->onClick = [this] { close(); };
  x->danger = true;
}

void ModeBar::paint(SkCanvas* c, const Ctx&) { paintPicBar(c, bounds()); }

ModeBar::Mode ModeBar::mode() const {
  if (fS->editingAudio()) return All;
  if (fS->warpBar() && !fS->warpBar()->clipId().empty()) return Warp;
  if (!fS->inClip || fS->inClip->clipId().empty()) return None;
  const InClipEdit* e = fS->inClip;
  return e == static_cast<InClipEdit*>(fSlices) ? Slices : e == static_cast<InClipEdit*>(fSpectral) ? Spectral : e == static_cast<InClipEdit*>(fSilence) ? Silence : e == static_cast<InClipEdit*>(fDouble) ? Double : Pitch;
}

std::string ModeBar::clipId() const {
  switch (mode()) {
    case None: return "";
    case All: return fS->audioBar()->clipId();
    case Warp: return fS->warpBar()->clipId();
    default: return fS->inClip->clipId();
  }
}

void ModeBar::close() {
  switch (mode()) {
    case None: return;
    case All: fS->audioBar()->close(); break;
    case Warp: fS->setTool(ArrangeScreen::Tool::Pointer); break;
    default: fS->inClip->close();
  }
  sync();
}

// ---- its lists: the entries of the clip's right-click menu, under shorter names

std::vector<MenuItem> ModeBar::intoMenu() {
  std::vector<MenuItem> items;
  auto item = [&](const char* name, const char* entry) {
    MenuItem m = entryOf(fS, clipId(), entry);
    if (m.label.empty()) return;
    m.label = name;
    items.push_back(m);
  };
  item("To notes…", "Convert to MIDI…");
  item("Stems…", "Split into stems…");
  item("To Sampler…", "Slice…");
  item("Find similar", "Find similar samples");
  return items;
}

// ---- the clip's effects

void ModeBar::editFx(const char* label, const std::function<void(std::vector<clipfx::FxSpec>&)>& f) {
  auto fx = clipfx::lastInstalled().lock();
  const std::string id = clipId();
  if (!fx || id.empty()) return;
  std::vector<clipfx::FxSpec> c = fx->model().job(fx->model().clip(id)).fx;
  f(c);
  clipfx::setCd(fx->model(), id, {{"fx", c.empty() ? fm::Value() : clipfx::fxValue(c)}}, label);
}

std::vector<MenuItem> ModeBar::effectMenu(int i) {
  std::vector<MenuItem> items;
  if (i < 0 || i >= (int)fFxIds.size()) return items;
  auto item = [&](const char* l, std::function<void()> f, bool on = true) { MenuItem m; m.label = l; m.run = std::move(f); m.disabled = !on; items.push_back(m); };
  item("Settings…", [this, id = clipId()] { if (auto fx = clipfx::lastInstalled().lock()) { fx->openPanel(id); fx->selectTab(4); } });
  item("On or off", [this, i] { editFx("Clip FX on / off", [i](auto& c) { if (i < (int)c.size()) c[(size_t)i].on = !c[(size_t)i].on; }); });
  item("Earlier", [this, i] { editFx("Move Clip FX", [i](auto& c) { if (i < (int)c.size()) std::swap(c[(size_t)i - 1], c[(size_t)i]); }); }, i > 0);
  item("Later", [this, i] { editFx("Move Clip FX", [i](auto& c) { if (i + 1 < (int)c.size()) std::swap(c[(size_t)i], c[(size_t)i + 1]); }); }, i + 1 < (int)fFxIds.size());
  items.push_back({"-"});
  item("Remove", [this, i] { editFx("Remove Clip FX", [i](auto& c) { if (i < (int)c.size()) c.erase(c.begin() + i); }); });
  items.back().danger = true;
  return items;
}

void ModeBar::syncEffects() {
  auto fx = clipfx::lastInstalled().lock();
  std::vector<clipfx::FxSpec> c;
  if (fx) if (const fm::Value v = fx->model().clip(clipId()); v.isObj()) c = fx->model().job(v).fx;
  fFxIds.clear();
  for (const auto& f : c) fFxIds.push_back(f.id);
  for (size_t k = 0; k < fTiles.size() && k < c.size(); ++k) {
    std::string n = fxName(c[k].type);
    if (n.size() > 14) n = n.substr(0, 13) + "…";
    fTiles[k]->setText(n);
    fTiles[k]->setOn(c[k].on);
  }
}

bool ModeBar::open(Mode m, const std::string& clip) {
  const std::string id = m == Double && !clip.empty() && fS->song() ? DoubleBar::leadOf(*fS->song(), clip) : clip;  // the lead with its doubles
  if (m == None || id.empty() || (m == mode() && id == clipId())) return false;
  fBusy = true;
  const Mode was = mode();
  const ArrView seen = fS->view();
  // the editor that is open puts its view back; the others have none of their own: fHome is theirs
  if (was == All) fS->audioBar()->close();
  else if (was == Warp) fS->setTool(ArrangeScreen::Tool::Pointer);
  else if (was != None) fS->inClip->close();
  song::Song* S = fS->song();
  if (was == Warp && fWarpSteps >= 0 && (int)S->history().undoSteps().size() == fWarpSteps + 1 && S->setWarp(id, false, nullptr, false)) {
    S->squashSince((size_t)fWarpSteps, "Warp");  // only looked at: the clip is not warped by that
    fS->edited();
  }
  fWarpSteps = -1;
  const ArrView home = fHome ? *fHome : fS->view();
  fHome.reset();
  bool ok = false;
  if (m == All || m == Warp) {  // these two fit the clip and go back by themselves
    fS->showView(home);
    if (m == All) ok = fS->audioBar()->open(id);
    else {
      int t, c;
      if (S->findClip(id, t, c) && !S->tracks[t].clips[c].warpOn) fWarpSteps = (int)S->history().undoSteps().size();
      fS->openWarpView(id);
      ok = true;
    }
  } else {
    ArrView v = home;
    if (was != None) { v.ppb = seen.ppb; v.x0 = seen.x0; }  // stay where the clip is now
    fS->showView(v);
    fHome = home;
    ok = m == Pitch ? fPitch->open(id) : m == Slices ? fSlices->open(id) : m == Silence ? fSilence->open(id) : m == Double ? fDouble->open(id) : fSpectral->open(id);
    if (!ok) { fHome.reset(); fS->showView(home); if (was == All) fS->audioBar()->open(id); }
  }
  fBusy = false;
  sync();
  return ok;
}

void ModeBar::laidOut() {
  View::laidOut();
  const SkRect& f = fS->timeline()->frame();
  const SkISize size = SkISize::Make((int)f.width(), (int)f.height());
  if (size == fRoom) return;
  fRoom = size;
  if (mode() != None) wakeAt(now());
}
void ModeBar::wake(double) { if (mode() != None) fS->rowsChanged(); }

void ModeBar::sync() {
  if (fBusy) return;
  const Mode m = mode();
  if (m == None) {
    if (!hidden()) setHidden(true);
    if (fHome) { const ArrView v = *fHome; fHome.reset(); fS->showView(v); }
    return;
  }
  if (m == All || m == Warp) fHome.reset();
  if (m != Warp) fWarpSteps = -1;
  const int tab = m == Warp || m == Pitch ? All : m;
  for (int i = 0; i <= Double; ++i) fPills[(size_t)i]->setOn(i == tab);
  if (m == All) if (Lanes* L = clipLanes()) L->place();
  // while Silence has the clip in parts, these would only get the first of them
  for (size_t i = Double + 1; i + 1 < fPills.size(); ++i) fPills[i]->setEnabled(m != Silence);
  syncSides();
  syncEffects();
  place();
}

// Notes | Audio on bounced notes, Editable | Bounced on a bounced audio clip; bounced more than once: every audio, the newest last
void ModeBar::syncSides() {
  const song::Song::Sides s = fS->song()->sidesOf(clipId());
  const bool on = s.levels > 1 && mode() != Silence;
  fFirst = std::max(1, s.levels - (kSides - 1));
  if (fSideSep->hidden() == on) fSideSep->setHidden(!on);
  for (int k = 0; k < kSides; ++k) {
    const int side = k ? fFirst + k - 1 : 0;
    const bool there = on && side < s.levels;
    if (fSides[k]->hidden() == there) fSides[k]->setHidden(!there);
    if (!there) continue;
    fSides[k]->setText(!k ? (s.notes ? "Notes" : "Editable") : std::string(s.notes ? "Audio" : "Bounced") + (side > 1 ? " " + std::to_string(side) : ""));
    fSides[k]->setOn(side == s.at);
  }
}

// centred right under the clip; the effects that do not fit go into a list
void ModeBar::place() {
  const Mode m = mode();
  SkRect b;
  song::Song* S = fS->song();
  int t, c;
  if (!S || !S->findClip(clipId(), t, c)) { if (!hidden()) setHidden(true); return; }
  b = fS->timeline()->clipRect(t, c);
  if (m == Warp) { float a, z; if (fS->warpBar()->span(a, z)) { b.fTop = a; b.fBottom = z; } }
  if (m == Silence) b = fSilence->home(b);
  const SkRect ar = fS->winRect(), tl = fS->timeline()->winRect();
  const bool seen = b.right() > 8 && b.left() < tl.width() - 8 && b.bottom() > 0 && b.top() < tl.height();
  if (hidden() == seen) setHidden(!seen);
  if (!seen) return;
  const int n = (int)fFxIds.size();
  float W = 0;
  for (fShownTiles = std::min(n, kTiles);; --fShownTiles) {
    for (int k = 0; k < kTiles; ++k) if (fTiles[(size_t)k]->hidden() != (k >= fShownTiles)) fTiles[(size_t)k]->setHidden(k >= fShownTiles);
    if (fMore->hidden() != (fShownTiles == n)) fMore->setHidden(fShownTiles == n);
    if (fShownTiles < n) fMore->setText("+" + std::to_string(n - fShownTiles));
    W = picBarWidth(fPills, fSeps + (fSideSep->hidden() ? 0 : 1));
    if (W <= tl.width() - 8 || !fShownTiles) break;
  }
  const float cx = (std::max(b.left(), 0.f) + std::min(b.right(), tl.width())) / 2;
  YGNodeStyleSetPosition(node(), YGEdgeLeft, tl.left() - ar.left() + std::clamp(cx - W / 2, 4.f, std::max(4.f, tl.width() - W - 4)));
  YGNodeStyleSetPosition(node(), YGEdgeTop, tl.top() - ar.top() + fS->editBarTop(b.top(), b.bottom(), 0));
  width(W);
  relayout();
}

namespace {
ModeBar* gModes = nullptr;
SliceBar* gSlices = nullptr;
}  // namespace
ModeBar* clipModes() { return gModes; }
SliceBar* sliceBar() { return gSlices; }

void installClipModes(AppCore& app, PitchBar* pitch) {
  ArrangeScreen* A = app.arrangement();
  gSlices = A->add<SliceBar>(app, A);
  auto* sp = A->add<SpectralBar>(app, A);
  auto* si = A->add<SilenceBar>(app, A);
  installClipLanes(app);
  installWarpKinds(app);
  installWarpMenu(app);
  ModeBar* M = gModes = A->add<ModeBar>(app, A, pitch, gSlices, sp, si, installDoubleBar(app, A));
  A->onInClip = [M] { M->sync(); };
}

}  // namespace fn::rest
