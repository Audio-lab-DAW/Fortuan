// Fortuan Native: the song on the touch strip (Ilja's pick TB2, 26 Dec 2026). The parts' names, every track's clips in its colour,
// the loop, and the playhead; what has been played is darker. The song without the playhead is one kept picture.
// A finger that rests shows where in the song it is and moves nothing; a drag moves the playhead. While the song plays, the
// drag only carries a line and the music goes on until the finger is lifted: then it jumps there. So nothing goes quiet on
// stage, and a hand that brushes the strip without sliding does nothing. While recording and in Live it only shows.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/loop_hand.h"
#include "include/core/SkImage.h"
#include "include/core/SkSurface.h"
#include "touchbar/page.h"

namespace fn::tbar {
using ui::fillP;
namespace {
constexpr float kPad = 3, kSlide = 8;         // points a finger moves before it is a drag
constexpr float kNames = 11, kBeside = 34;    // the row of names; how far the words stand from the finger, which covers the glass
constexpr double kRedraw = 0.1;               // the song is drawn again this often at most while it is being edited
constexpr double kLastBit = 4;                // beats of room behind the song's end, as in the Map
constexpr SkColor kPlayed = 0x96000000, kWordsGround = 0xf0000000, kInk = 0xffffffff;  // colour: black glass in every theme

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
    if (S != fSong) { fSong = S; fDrag = fDown = false; }
    if (const uint64_t k = key(S, scale); k != fKey) {
      if (!fresh && fPic && now >= fPicT && now - fPicT < kRedraw) fDue = fPicT + kRedraw;
      else { fPic = nullptr; fKey = k; fPicT = now; fresh = true; }
    }
    if (!S) return fresh ? room : SkRect::MakeEmpty();
    if (fDrag && blocked()) fDrag = false;    // a recording began under the finger
    const float at = line(S, A.arr->playBeat());
    const std::string w = fDown ? words(S) : "";
    if (fresh) { fAt = at; fWords = w; fFingerWas = fFinger; return room; }
    SkRect r = SkRect::MakeEmpty();
    if (w != fWords || (fDown && fFinger != fFingerWas)) r = room;  // the words move over the picture
    else if (at != fAt) r = SkRect::MakeLTRB(std::min(at, fAt) - 3, 0, std::max(at, fAt) + 3, room.height());
    fAt = at;
    fWords = w;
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
    if (fAt > room.left() + kPad) c->drawRect(SkRect::MakeLTRB(room.left(), 0, fAt, room.height()), fillP(kPlayed));
    c->drawRect(SkRect::MakeXYWH(fAt - 2, 0, 4, room.height()), fillP(SK_ColorBLACK));
    c->drawRect(SkRect::MakeXYWH(fAt - 1, 0, 2, room.height()), fillP(kInk));
    if (!fDown) return;
    const float f = line(S, target(S));
    if (fDrag) c->drawRect(SkRect::MakeXYWH(f - 1, 0, 2, room.height()), fillP(x.th.accent));
    const float w = ui::textW(x, fWords, 13) + 16;
    float px = fFinger + kBeside;
    if (px + w > room.right()) px = fFinger - kBeside - w;
    px = std::clamp(px, room.left(), std::max(room.left(), room.right() - w));
    c->drawRect(SkRect::MakeXYWH(px, 0, w, room.height()), fillP(kWordsGround));
    ui::textAt(c, x, fWords, px + 8, room.height() / 2 + 4.7f, 13, kInk);
  }

  void down(float px) override {
    fDown = true;
    fDrag = false;
    fFrom = fFinger = px;
  }
  void move(float px) override {
    fFinger = px;
    song::Song* S = song();
    if (!S || !fDown) return;
    if (!fDrag) {
      if (std::fabs(px - fFrom) < kSlide || blocked()) return;
      fDrag = true;
      fLive = A.arr->playing();
      if (!fLive) A.arr->grabPlayhead(target(S), true);
    } else if (!fLive) A.arr->dragPlayhead(target(S), true);
  }
  void up() override { end(true); }
  void lost() override { end(false); }
  double due() const override { return fDue; }

 private:
  song::Song* song() const { return A.arr ? A.arr->song() : nullptr; }
  bool blocked() const { const song::Song* S = song(); return !S || S->liveOn || (A.recording && A.recording()); }
  void end(bool go) {
    const bool was = fDrag;
    fDrag = fDown = false;
    if (!was || !song()) return;
    if (!fLive) A.arr->dropPlayhead();
    else if (go && !blocked()) A.arr->locate(target(song()));
  }

  double total(const song::Song* S) const { return S->allEnd + kLastBit; }
  float xOf(const song::Song* S, double b, float wide) const { return kPad + (float)(b / total(S)) * (wide - 2 * kPad); }
  float line(const song::Song* S, double b) const { return std::round((fRoom.left() + xOf(S, std::clamp(b, 0.0, total(S)), fRoom.width())) * fScale) / fScale; }  // whole pixels: it moves only as often as it has to
  // where a finger points: a bar line, or a beat where beats are far enough apart to aim at
  double target(const song::Song* S) const {
    const float w = fRoom.width() - 2 * kPad;
    const double b = std::clamp((double)((fFinger - fRoom.left() - kPad) / std::max(1.f, w)) * total(S), 0.0, S->allEnd);
    return w / total(S) >= 16 ? std::round(b) : S->sigs.nearestBar(b);
  }
  std::string words(const song::Song* S) const {
    const double b = target(S);
    std::string s = "Bar " + (std::fabs(S->sigs.pos(b).in) > 1e-6 ? S->sigs.barBeat(b) : S->sigs.bar(b));
    for (const song::Section& q : S->sections) if (!q.side && b >= q.start - 1e-6 && b < q.start + q.len - 1e-6) { s += " \u00b7 " + q.name; break; }
    const int sec = (int)S->tempo.secOf(b);
    char t[24];
    std::snprintf(t, sizeof t, " \u00b7 %d:%02d", sec / 60, sec % 60);
    s += t;
    if (blocked()) s += S->liveOn ? " \u00b7 Live" : " \u00b7 Recording";
    return s;
  }

  uint64_t key(const song::Song* S, float scale) const {
    if (!S) return 1;
    uint64_t h = mix(S->version, bits(S->allEnd));
    h = mix(mix(h, bits(fRoom.width())), bits(scale));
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
      const float a = xOf(S, q.start, W), z = std::min(W - kPad, xOf(S, q.start + q.len, W));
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
        c->drawRect(SkRect::MakeLTRB(a, y + rh * 0.08f, z, y + std::max(0.5f, rh * 0.9f)), fillP(t.mute || k.mute ? 0xff4a4d55 : t.color));  // colour: a muted clip on black glass
      }
      y += rh;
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
  float fScale = 2, fAt = -1, fFinger = 0, fFingerWas = 0, fFrom = 0;
  bool fDown = false, fDrag = false, fLive = false;
  std::string fWords;
};
}  // namespace

std::unique_ptr<Page> songPage(const App& a) { return std::make_unique<SongPage>(a); }

}  // namespace fn::tbar
