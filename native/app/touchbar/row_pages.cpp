// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Launch and Presets on the touch strip (Ilja's picks LA1 and PR1, 26 Dec 2026): names side by side, a finger
// slides through them, a tap picks one.
// Launch: the song's parts. The song goes on there at the next bar; the part blinks until then. In Live it is the same as a click
// on the part in the row over the tracks. Presets: those of the device the Device page would show first.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "ctl/model.h"
#include "touchbar/cells.h"

namespace fn::tbar {
namespace {
Cell none(const SkRect& room, const char* words) {
  Cell k;
  k.look = Cell::Words;
  k.r = room;
  k.name = words;
  k.dim = true;
  return k;
}

class Launch : public SlidePage {
 public:
  using SlidePage::SlidePage;

 protected:
  void build(std::vector<Cell>& out, double) override {
    const double b = A.m->beat();
    const bool blink = b - std::floor(b) < .5;
    const ctl::CLive L = A.m->live();
    fLive = L.on;
    fStarts.clear();
    struct One { std::string name; uint32_t rgb; bool on, waits; double through; };
    std::vector<One> v;
    if (L.on) {
      const song::LivePlay& P = A.arr->livePlay();
      const double len = P.partEnd() - P.partStart();
      for (int i = 0; i < (int)L.parts.size(); ++i)
        v.push_back({L.parts[(size_t)i].name, L.parts[(size_t)i].rgb, i == L.part, i == L.wait, len > 0 ? (b - P.partStart()) / len : 0});
    } else {
      for (const ctl::CSection& s : A.m->sections()) {
        v.push_back({s.name, s.rgb, b >= s.start - 1e-6 && b < s.start + s.len - 1e-6, A.cue->on() && std::fabs(A.cue->to - s.start) < 1e-6, (b - s.start) / std::max(1e-6, s.len)});
        fStarts.push_back(s.start);
      }
    }
    if (v.empty()) { fWide = 0; out.push_back(none(fRoom, "This song has no parts yet")); return; }
    const float n = (float)v.size(), w = std::max(84.f, (fRoom.width() - (n - 1) * kGap) / n);
    fWide = n * (w + kGap) - kGap;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].on && (int)i != fAt) { fAt = (int)i; toView((float)i * (w + kGap), w); }
    for (size_t i = 0; i < v.size(); ++i) {
      Cell k;
      k.id = (int)i;
      k.r = SkRect::MakeXYWH(fRoom.left() + (float)i * (w + kGap) - slide(), 0, w, fRoom.height());
      k.name = v[i].name;
      k.col = v[i].rgb | 0xff000000;
      k.lit = v[i].on || (v[i].waits && blink);
      k.v = v[i].on ? whole((float)v[i].through, w) : -1;
      k.down = fHeld == k.id;
      out.push_back(k);
    }
  }
  bool moving() const override { return A.m->playing(); }
  void picked(int id) override {
    if (fLive) { A.m->livePart(id); return; }
    if (id < (int)fStarts.size() && !onlyShows(A)) jump(A, fStarts[(size_t)id]);
  }

 private:
  std::vector<double> fStarts;
  bool fLive = false;
  int fAt = -1;
};

class Presets : public SlidePage {
 public:
  using SlidePage::SlidePage;

 protected:
  void build(std::vector<Cell>& out, double) override {
    const song::Song* S = A.arr->song();
    const int t = A.m->selectedTrack();
    if (S != fSong || (S && S->version != fVersion) || t != fTrack) {  // the list is made again only when the song changed
      const bool other = S != fSong || t != fTrack;
      fSong = S;
      fVersion = S ? S->version : 0;
      fTrack = t;
      read(other);
    }
    if (fAll.empty()) { fWide = 0; out.push_back(none(fRoom, S && t >= 0 ? "No presets for this track" : "No track selected")); return; }
    fWide = fAll.back().x + fAll.back().w;
    if (fShow) { fShow = false; const One& p = fAll[(size_t)std::max(0, fNow)]; toView(p.x, p.w); }
    for (int i = 0; i < (int)fAll.size(); ++i) {
      const float x = fRoom.left() + fAll[(size_t)i].x - slide(), w = fAll[(size_t)i].w;
      if (x + w <= fRoom.left()) continue;
      if (x >= fRoom.right()) break;
      Cell k;
      k.id = i;
      k.r = SkRect::MakeXYWH(x, 0, w, fRoom.height());
      k.name = fAll[(size_t)i].name;
      k.lit = i == fNow;
      k.col = k.lit ? 0xff64d2a0 : 0;  // colour: the preset that plays, on black glass
      k.down = fHeld == i;
      out.push_back(k);
    }
  }
  void picked(int id) override {
    if (id >= (int)fAll.size()) return;
    const One& p = fAll[(size_t)id];
    A.m->browseAdd(2, {p.group, fRow, p.at});
    fNow = id;
  }

 private:
  struct One { std::string name; int group = 0, at = 0; float x = 0, w = 0; };
  void read(bool other) {
    fAll.clear();
    const std::vector<int> s = A.m->browseStart(2, 0, 0);
    fRow = s.size() > 1 ? s[1] : 0;
    const int was = fNow;
    fNow = -1;
    const int groups = (int)A.m->browse(2, 0, s).items.size();
    for (int g = 0; g < groups; ++g) {
      const ctl::CList l = A.m->browse(2, 2, {g, fRow, 0});
      for (int i = 0; i < (int)l.items.size(); ++i) {
        if (s.size() > 2 && g == s[0] && i == s[2]) fNow = (int)fAll.size();
        const float x = fAll.empty() ? 0 : fAll.back().x + fAll.back().w + kGap;
        const std::string& n = l.items[(size_t)i];
        const auto letters = std::count_if(n.begin(), n.end(), [](char c) { return ((unsigned char)c & 0xc0) != 0x80; });
        fAll.push_back({n, g, i, x, std::clamp(20 + 7.4f * (float)letters, 72.f, 190.f)});
      }
    }
    fShow = other || fNow != was;
  }
  std::vector<One> fAll;
  const void* fSong = nullptr;
  uint64_t fVersion = 0;
  int fTrack = -2, fRow = 0, fNow = -1;
  bool fShow = false;
};
}  // namespace

std::unique_ptr<Page> launchPage(const App& a) { return std::make_unique<Launch>(a); }
std::unique_ptr<Page> presetsPage(const App& a) { return std::make_unique<Presets>(a); }

}  // namespace fn::tbar
