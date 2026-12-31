// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Stage and Notes on the touch strip (Ilja's picks SM3 and NT1, 26 Dec 2026).
// Stage only shows, for a look from a distance: the part, how many bars of it are left, what comes next. Notes is a piano of two
// octaves that plays the selected track, with as many fingers as there are; a finger that slides goes from key to key.
#include <algorithm>
#include <cmath>
#include <map>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "core/note_name.h"
#include "ctl/model.h"
#include "touchbar/cells.h"

namespace fn::tbar {
using ui::fillP;
namespace {
constexpr SkColor kInk = 0xffe9ebef, kQuiet = 0xff8b9099, kEmpty = 0xff121317;  // colour: black glass in every theme

class Stage : public Page {
 public:
  explicit Stage(const App& a) : A(a) {}
  SkRect changed(const SkRect& room, float scale, double, bool fresh) override {
    Look n = look(room, scale);
    if (!fresh && n == fL) return SkRect::MakeEmpty();
    SkRect r = room;
    if (!fresh && n.name == fL.name && n.left == fL.left && n.then == fL.then && n.col == fL.col)  // only the bar grew
      r = SkRect::MakeLTRB(std::min(n.at, fL.at) - 1, 0, std::max(n.at, fL.at) + 1, room.height());
    fL = n;
    return r;
  }
  void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float) override {
    const float H = room.height();
    ui::textAt(c, x, fL.name, room.left() + 4, H / 2 + 7, 19, fL.col);
    c->drawRect(SkRect::MakeLTRB(barL(room), H / 2 - 4, barR(room), H / 2 + 4), fillP(kEmpty));
    c->drawRect(SkRect::MakeLTRB(barL(room), H / 2 - 4, fL.at, H / 2 + 4), fillP(fL.col));
    ui::textAt(c, x, fL.left, barR(room) + 14, H / 2 + 7, 19, kInk);
    ui::textAt(c, x, fL.then, room.right() - 4 - ui::textW(x, fL.then, 15), H / 2 + 5.4f, 15, fL.waits ? kInk : kQuiet);
  }

 private:
  struct Look { std::string name, left, then; SkColor col = kInk; float at = 0; bool waits = false; bool operator==(const Look&) const = default; };
  static float barL(const SkRect& r) { return r.left() + 130; }
  static float barR(const SkRect& r) { return std::max(barL(r) + 40, r.right() - 260); }
  Look look(const SkRect& room, float scale) const {
    Look n;
    const double b = A.m->beat();
    double from = 0, to = std::max(1.0, A.m->songBeats());
    n.name = "Song";
    const ctl::CLive L = A.m->live();
    if (L.on) {
      const song::LivePlay& P = A.arr->livePlay();
      from = P.partStart();
      to = P.partEnd();
      if (L.part >= 0) { n.name = L.parts[(size_t)L.part].name; n.col = L.parts[(size_t)L.part].rgb | 0xff000000; }
      n.waits = L.wait >= 0 || L.songWaits;
      const int next = L.wait >= 0 ? L.wait : L.next;
      n.then = L.songWaits ? "next " + L.song : next >= 0 ? "next " + L.parts[(size_t)next].name : L.stops ? "then it stops" : "goes round";
    } else {
      const std::vector<ctl::CSection> v = A.m->sections();
      n.then = "then the end";
      for (size_t i = 0; i < v.size(); ++i) {
        if (b >= v[i].start - 1e-6 && b < v[i].start + v[i].len - 1e-6) {
          n.name = v[i].name;
          n.col = v[i].rgb | 0xff000000;
          from = v[i].start;
          to = v[i].start + v[i].len;
          if (i + 1 < v.size()) n.then = "then " + v[i + 1].name;
          break;
        }
        if (v[i].start > b) { from = i ? v[i - 1].start + v[i - 1].len : 0; to = v[i].start; n.then = "then " + v[i].name; break; }  // between two parts
      }
      if (A.cue->on()) for (const ctl::CSection& s : v) if (std::fabs(s.start - A.cue->to) < 1e-6) { n.then = "next " + s.name; n.waits = true; }
    }
    if (to > from) {
      const int bars = barsLeft(A, to);
      n.left = std::to_string(bars) + (bars == 1 ? " bar" : " bars");
      const float w = barR(room) - barL(room);
      n.at = std::round((barL(room) + w * (float)std::clamp((b - from) / (to - from), 0.0, 1.0)) * scale) / scale;
    } else n.at = barL(room);
    return n;
  }
  const App A;
  Look fL;
};

class Notes : public Page {
 public:
  explicit Notes(const App& a) : A(a) {}
  ~Notes() override { quiet(); }
  bool many() const override { return true; }
  SkRect changed(const SkRect& room, float, double, bool fresh) override {
    const int t = A.m->selectedTrack();
    if (t != fTrack) { quiet(); fTrack = t; fresh = true; }
    const song::Song* S = A.arr->song();
    const uint64_t v = S ? S->version : 0;
    if (S != fSong || v != fVersion) { fSong = S; fVersion = v; const bool was = fPlays; look(S, t); fresh |= was != fPlays; }
    fRoom = room;
    if (!fresh && !fAgain) return SkRect::MakeEmpty();
    fAgain = false;
    return room;
  }
  void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float) override {
    const float H = room.height();
    if (!fPlays) { ui::textAt(c, x, "Select an instrument track to play it here", room.left() + 4, H / 2 + 4.7f, 13, kQuiet); return; }
    for (int s = 0; s < 2; ++s) {
      const SkRect r = step(s);
      face(c, r, held(s ? 1001 : 1000));
      word(c, x, s ? "+" : "\u2212", r.centerX(), H, 15, kInk);
    }
    const float w = keyW();
    for (int i = 0; i < kWhites; ++i) {
      const float l = keys().left() + (float)i * w;
      const int p = white(i);
      c->drawRect(SkRect::MakeXYWH(l, 0, w - 2, H), fillP(held(p) ? x.th.accent : 0xffd9dbe0));  // colour: a piano's white keys
      if (i % 7 == 0) word2(c, x, noteName(p), l + (w - 2) / 2, H - 3.5f);
    }
    for (int i = 0; i + 1 < kWhites; ++i)
      if (hasBlack(i)) c->drawRect(black(i), fillP(held(white(i) + 1) ? x.th.accent : 0xff15161a));  // colour: a piano's black keys
  }
  void touch(int id, float px, float y, Phase p) override {
    if (p == Up || p == Lost) { release(id); return; }
    if (!fPlays) return;
    const int n = p == Move && fOn.count(id) && fOn[id] >= 1000 ? fOn[id] : noteAt(px, y);
    if (p == Move && n >= 1000 && !(fOn.count(id) && fOn[id] >= 1000)) return;  // a finger that slides past the keys' end
    if (fOn.count(id) && fOn[id] == n) return;
    release(id);
    if (n < 0) return;
    fOn[id] = n;
    fAgain = true;
    if (n >= 1000) { quietBut(id); fLow = std::clamp(fLow + (n == 1000 ? -12 : 12), 12, 96); }
    else if (++fSounds[n] == 1) A.m->note(fTrack, true, n, .8f);
  }

 private:
  static constexpr int kWhites = 15;
  static constexpr float kStepW = 34, kGap = 5;
  static int white(int i, int low) { static constexpr int k[7] = {0, 2, 4, 5, 7, 9, 11}; return low + i / 7 * 12 + k[i % 7]; }
  int white(int i) const { return white(i, fLow); }
  static bool hasBlack(int i) { return i % 7 != 2 && i % 7 != 6; }
  SkRect keys() const { return SkRect::MakeLTRB(fRoom.left() + 2 * (kStepW + kGap), 0, fRoom.right(), fRoom.height()); }
  SkRect step(int s) const { return SkRect::MakeXYWH(fRoom.left() + (float)s * (kStepW + kGap), 0, kStepW, fRoom.height()); }
  float keyW() const { return keys().width() / kWhites; }
  SkRect black(int i) const { const float w = keyW(); return SkRect::MakeXYWH(keys().left() + (float)(i + 1) * w - 1 - w * .3f, 0, w * .6f, fRoom.height() * .6f); }
  static void word2(SkCanvas* c, const ui::Ctx& x, const std::string& s, float mid, float base) { ui::textAt(c, x, s, mid - ui::textW(x, s, 8.5f) / 2, base, 8.5f, 0xff55585f); }  // colour: on a white key
  int noteAt(float px, float y) const {
    if (px < keys().left()) return px < step(1).left() - kGap / 2 ? 1000 : 1001;
    const float at = (px - keys().left()) / keyW();
    const int i = std::clamp((int)at, 0, kWhites - 1);
    if (y < .65f) for (int k : {i - 1, i}) if (k >= 0 && k + 1 < kWhites && hasBlack(k) && px >= black(k).left() && px < black(k).right()) return white(k) + 1;
    return white(i);
  }
  bool held(int n) const { return std::any_of(fOn.begin(), fOn.end(), [n](auto& f) { return f.second == n; }); }
  void release(int id) {
    const auto it = fOn.find(id);
    if (it == fOn.end()) return;
    const int n = it->second;
    fOn.erase(it);
    fAgain = true;
    if (n < 1000 && fSounds[n] > 0 && --fSounds[n] == 0) A.m->note(fTrack, false, n, 0);
  }
  void quiet() { while (!fOn.empty()) release(fOn.begin()->first); }
  void quietBut(int id) { std::vector<int> v; for (auto& [k, n] : fOn) if (k != id) v.push_back(k); for (int k : v) release(k); }
  void look(const song::Song* S, int t) {
    const std::vector<ctl::CTrack> v = A.m->tracks();
    fPlays = S && t >= 0 && t < (int)v.size() && v[(size_t)t].inst;
  }
  const App A;
  const void* fSong = nullptr;
  uint64_t fVersion = ~0ull;
  SkRect fRoom = SkRect::MakeEmpty();
  std::map<int, int> fOn, fSounds;   // finger -> its key (1000, 1001: an octave down, up); key -> how many fingers
  int fTrack = -2, fLow = 48;
  bool fPlays = false, fAgain = false;
};
}  // namespace

std::unique_ptr<Page> stagePage(const App& a) { return std::make_unique<Stage>(a); }
std::unique_ptr<Page> notesPage(const App& a) { return std::make_unique<Notes>(a); }

}  // namespace fn::tbar
