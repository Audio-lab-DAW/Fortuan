// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the song on the touch strip (Ilja's picks TB2, then SG3 TP2 DG2, 26 Dec 2026). The parts' names, every track's
// clips in its colour, the loop, and the playhead; what has been played is darker. The song without the playhead is one kept picture.
// While a finger is on it, the 16 bars around the finger spread over the whole width, so that a slide can aim at single beats; the
// place under the finger stays where it is. A touch goes there: at once while the song stands, else at the next bar (page.h jump).
// While recording and in Live it only shows.
#include <algorithm>
#include <cmath>
#include <utility>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/loop_hand.h"
#include "ctl/model.h"
#include "include/core/SkImage.h"
#include "include/core/SkSurface.h"
#include "touchbar/page.h"

namespace fn::tbar {
using ui::fillP;
namespace {
constexpr float kPad = 3, kSlide = 6;         // points a finger moves before it is a slide
constexpr double kSpread = 16;                // bars that show under a finger
constexpr float kNames = 11, kBeside = 34;    // the row of names; how far the words stand from the finger, which covers the glass
constexpr double kRedraw = 0.1;               // the song is drawn again this often at most while it is being edited
constexpr double kLastBit = 4;                // beats of room behind the song's end, as in the Map
constexpr SkColor kPlayed = 0x96000000, kWordsGround = 0xf0000000, kInk = 0xffffffff, kWaits = 0xffffc233, kBarLine = 0x90ffffff;  // colour: black glass in every theme

uint64_t mix(uint64_t h, uint64_t v) { return h ^ (v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2)); }
uint64_t bits(double v) { return (uint64_t)std::llround(v * 4096); }

class SongPage : public Page {
 public:
  explicit SongPage(const App& a) : A(a) {}

  SkRect changed(const SkRect& room, float scale, double now, bool fresh) override {
    fRoom = room;
    fScale = scale;
    fDue = 0;
    const song::Song* S = song();
    if (S != fSong) { fSong = S; fDrag = fDown = false; view(); }
    if (const uint64_t k = key(S, scale); k != fKey) {
      if (!fresh && !std::exchange(fNewView, false) && fPic && now >= fPicT && now - fPicT < kRedraw) fDue = fPicT + kRedraw;
      else { fPic = nullptr; fKey = k; fPicT = now; fresh = true; }
    }
    if (!S) return fresh ? room : SkRect::MakeEmpty();
    const float at = line(S, A.arr->playBeat());
    const std::string w = fDown ? words(S) : "";
    const float cue = A.cue->on() ? line(S, A.cue->to) : -1;
    if (fresh) { fAt = at; fWords = w; fFingerWas = fFinger; fCue = cue; return room; }
    SkRect r = SkRect::MakeEmpty();
    if (w != fWords || (fDown && fFinger != fFingerWas) || cue != fCue) r = room;  // the words move over the picture
    else if (at != fAt) r = SkRect::MakeLTRB(std::min(at, fAt) - 3, 0, std::max(at, fAt) + 3, room.height());
    fAt = at;
    fWords = w;
    fCue = cue;
    fFingerWas = fFinger;
    return r;
  }

  void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float scale) override {
    const song::Song* S = song();
    if (!S) return;
    if (!fPic) keep(x, S);
    if (fPic) {
      c->save();
      c->translate(room.left(), 0);
      c->scale(1 / scale, 1 / scale);
      c->drawImage(fPic, 0, 0);
      c->restore();
    }
    if (!fDown && fAt > room.left() + kPad) c->drawRect(SkRect::MakeLTRB(room.left(), 0, fAt, room.height()), fillP(kPlayed));
    c->drawRect(SkRect::MakeXYWH(fAt - 2, 0, 4, room.height()), fillP(SK_ColorBLACK));
    c->drawRect(SkRect::MakeXYWH(fAt - 1, 0, 2, room.height()), fillP(kInk));
    if (fCue >= 0) c->drawRect(SkRect::MakeXYWH(fCue - 1, 0, 2, room.height()), fillP(kWaits));
    if (!fDown) return;
    const float f = line(S, target(S));
    if (fAims) c->drawRect(SkRect::MakeXYWH(f - 1, 0, 2, room.height()), fillP(x.th.accent));
    const float w = ui::textW(x, fWords, 13) + 16;
    float px = fFinger + kBeside;
    if (px + w > room.right()) px = fFinger - kBeside - w;
    px = std::clamp(px, room.left(), std::max(room.left(), room.right() - w));
    c->drawRect(SkRect::MakeXYWH(px, 0, w, room.height()), fillP(kWordsGround));
    ui::textAt(c, x, fWords, px + 8, room.height() / 2 + 4.7f, 13, kInk);
  }

  void down(float px) override {
    const song::Song* S = song();
    fDown = true;
    fDrag = false;
    fFrom = fFinger = px;
    if (!S) return;
    fAims = !blocked();
    fMoves = fAims && !A.arr->playing();
    fBack = A.arr->playBeat();
    fTap = S->sigs.nearestBar(beatAt(S, px));
    const double here = beatAt(S, px), len = A.m->barAt(here).len * kSpread;
    if (len < total(S) * .8) {
      const double part = (px - fRoom.left() - kPad) / std::max(1.f, fRoom.width() - 2 * kPad);
      view(here - part * len, len);
    }
    if (fMoves) A.arr->grabPlayhead(fTap, true);
  }
  void move(float px) override {
    fFinger = px;
    const song::Song* S = song();
    if (!S || !fDown) return;
    if (!fDrag && std::fabs(px - fFrom) < kSlide) return;
    fDrag = true;
    if (fMoves) A.arr->dragPlayhead(target(S), true);
  }
  void up() override { end(true); }
  void lost() override { end(false); }
  double due() const override { return fDue; }

 private:
  song::Song* song() const { return A.arr ? A.arr->song() : nullptr; }
  bool blocked() const { return onlyShows(A); }
  void view(double from = 0, double len = 0) { fNewView |= from != fV0 || len != fVLen; fV0 = from; fVLen = len; }
  void end(bool go) {
    if (!fDown) return;
    const song::Song* S = song();
    const double to = S ? target(S) : 0;
    fDown = false;
    view();
    if (!S) return;
    if (fMoves) { if (!go) A.arr->dragPlayhead(fBack, true); A.arr->dropPlayhead(); }
    else if (go && fAims) jump(A, to);
  }

  double total(const song::Song* S) const { return S->allEnd + kLastBit; }
  double wide(const song::Song* S) const { return fVLen > 0 ? fVLen : total(S); }  // beats that show
  float xOf(const song::Song* S, double b, float w) const { return kPad + (float)((b - fV0) / wide(S)) * (w - 2 * kPad); }
  // whole pixels: it moves only as often as it has to. What is beside the shown bars stands just out of sight
  float line(const song::Song* S, double b) const { return std::round((fRoom.left() + std::clamp(xOf(S, std::clamp(b, 0.0, total(S)), fRoom.width()), -8.f, fRoom.width() + 8)) * fScale) / fScale; }
  double beatAt(const song::Song* S, float px) const { return std::clamp(fV0 + (double)((px - fRoom.left() - kPad) / std::max(1.f, fRoom.width() - 2 * kPad)) * wide(S), 0.0, S->allEnd); }
  // where a finger points: the bar it came down at, and as soon as it slides a bar line, or a beat where beats are far enough apart to aim at
  double target(const song::Song* S) const {
    if (!fDrag) return fTap;
    const double b = beatAt(S, fFinger);
    return (fRoom.width() - 2 * kPad) / wide(S) >= 8 ? std::min(std::round(b), S->allEnd) : S->sigs.nearestBar(b);
  }
  std::string words(const song::Song* S) const {
    const double b = target(S);
    std::string s = "Bar " + (std::fabs(S->sigs.pos(b).in) > 1e-6 ? S->sigs.barBeat(b) : S->sigs.bar(b));
    for (const song::Section& q : S->sections) if (!q.side && b >= q.start - 1e-6 && b < q.start + q.len - 1e-6) { s += " \u00b7 " + q.name; break; }
    const int sec = (int)S->tempo.secOf(b);
    char t[24];
    std::snprintf(t, sizeof t, " \u00b7 %d:%02d", sec / 60, sec % 60);
    s += t;
    if (blocked()) s += isLive(A) ? " \u00b7 Live" : " \u00b7 Recording";
    return s;
  }

  uint64_t key(const song::Song* S, float scale) const {
    if (!S) return 1;
    uint64_t h = mix(S->version, bits(S->allEnd));
    h = mix(mix(h, bits(fRoom.width())), bits(scale));
    h = mix(mix(h, bits(fV0)), bits(fVLen));
    for (const song::Track& t : S->tracks) h = mix(h, t.color + (t.mute ? 1ull << 40 : 0) + ((uint64_t)t.clips.size() << 41));
    bool on = false;
    double a = 0, b = 0;
    if (A.arr->loopNow(on, a, b)) h = mix(mix(mix(h, on), bits(a)), bits(b));
    return mix(h, ui::loopCol());
  }

  void keep(const ui::Ctx& x, const song::Song* S) {
    const float W = fRoom.width(), H = fRoom.height();
    auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul((int)std::ceil(W * fScale), (int)std::ceil(H * fScale), SkColorSpace::MakeSRGB()));
    if (!surf) return;
    SkCanvas* c = surf->getCanvas();
    c->clear(SK_ColorBLACK);
    c->scale(fScale, fScale);
    bool on = false;
    double la = 0, lb = 0;
    const bool loop = A.arr->loopNow(on, la, lb) && on && lb > la;
    const bool parts = std::any_of(S->sections.begin(), S->sections.end(), [](const song::Section& q) { return !q.side; });
    const float top = parts ? kNames : 1, foot = H - 3.5f;
    for (const song::Section& q : S->sections) {
      if (q.side) continue;
      const float a = std::max(kPad, xOf(S, q.start, W)), z = std::min(W - kPad, xOf(S, q.start + q.len, W));
      if (z <= a) continue;
      c->drawRect(SkRect::MakeLTRB(a + 0.5f, kNames - 2, std::max(a + 1.5f, z - 0.5f), kNames - 0.5f), fillP(q.color));
      if (ui::textW(x, q.name, 8.5f) < z - a - 3) ui::textAt(c, x, q.name, a + 1, kNames - 3.6f, 8.5f, 0xffd8dbe1);  // colour: black glass
    }
    int rows = 0;
    for (const song::Track& t : S->tracks) if (!t.bus && !t.clips.empty()) ++rows;  // a track without clips takes no room here
    const float rh = (foot - top) / (float)std::max(1, rows);
    float y = top;
    for (const song::Track& t : S->tracks) {
      if (t.bus || t.clips.empty()) continue;
      for (const song::Clip& k : t.clips) {
        const float a = xOf(S, k.start, W), z = std::max(a + 0.5f, xOf(S, k.start + k.len, W) - 0.5f);
        if (z < 0 || a > W) continue;
        c->drawRect(SkRect::MakeLTRB(a, y + rh * 0.08f, z, y + std::max(0.5f, rh * 0.9f)), fillP(t.mute || k.mute ? 0xff4a4d55 : t.color));  // colour: a muted clip on black glass
      }
      y += rh;
    }
    if (fVLen > 0)  // the bars and their numbers, now that there is room
      for (double b = A.m->barAt(std::max(0.0, fV0)).start; b < std::min(fV0 + fVLen, S->allEnd + 1e-6);) {
        const ctl::Model::BarPos p = A.m->barAt(b + 1e-6);
        const float px = xOf(S, p.start, W);
        c->drawRect(SkRect::MakeXYWH(px, top, 0.5f, foot - top), fillP(kBarLine));
        ui::textAt(c, x, std::to_string(p.bar + 1), px + 3, foot - 2, 8.5f, kInk);
        b = p.start + std::max(1.0, p.len);
      }
    if (loop) c->drawRect(SkRect::MakeLTRB(xOf(S, la, W), H - 2.5f, std::min(W - kPad, std::max(xOf(S, la, W) + 1, xOf(S, lb, W))), H - 0.5f), fillP(ui::loopCol()));
    fPic = surf->makeImageSnapshot();
  }

  const App A;
  const void* fSong = nullptr;
  sk_sp<SkImage> fPic;
  uint64_t fKey = 0;
  double fPicT = -1, fDue = 0;
  SkRect fRoom = SkRect::MakeEmpty();
  float fScale = 2, fAt = -1, fFinger = 0, fFingerWas = 0, fFrom = 0, fCue = -1;
  double fV0 = 0, fVLen = 0;         // the beats that show; length 0 = the whole song
  double fTap = 0, fBack = 0;        // the bar the finger came down at; where the playhead was
  bool fDown = false, fDrag = false; // a finger is there; it slid
  bool fAims = false, fMoves = false, fNewView = false;  // it may go there; the playhead goes with it, for the song stands
  std::string fWords;
};
}  // namespace

std::unique_ptr<Page> songPage(const App& a) { return std::make_unique<SongPage>(a); }

}  // namespace fn::tbar
