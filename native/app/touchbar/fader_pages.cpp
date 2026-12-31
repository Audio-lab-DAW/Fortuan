// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Volumes and Device on the touch strip (Ilja's picks VL1 and DV1, 26 Dec 2026). A cell is a small fader: it moves
// by as much as the finger slides, from where it stood, so a touch never makes it jump. On Volumes a tap mutes the track.
#include <algorithm>
#include <cmath>
#include <map>

#include "arrange/arrange.h"
#include "ctl/model.h"
#include "touchbar/cells.h"

namespace fn::tbar {
namespace {
constexpr float kGap = 5, kStep = 30, kLeast = 84;  // between cells; an arrow; the narrowest fader
constexpr float kSlid = 5;
enum { Before = 1000, After, Next };                // the ids of the buttons beside the faders

class FaderPage : public CellPage {
 public:
  using CellPage::CellPage;
  void down(float px) override {
    const Cell* k = at(px);
    fOn = k ? k->id : -1;
    fTouched = true;
    if (fOn < 0 || fOn >= Before) return;
    fPid = pidOf(fOn);
    fFrom = px;
    fWide = k->r.width();
    fMoved = false;
    fV = fPid.empty() ? 0 : A.m->param(fPid).norm;
  }
  void move(float px) override {
    if (fOn < 0 || fOn >= Before || fPid.empty()) return;
    if (!fMoved) {
      if (std::fabs(px - fFrom) < kSlid) return;
      fMoved = true;
      fFrom = px;  // it starts from here: no step at the moment it lets loose
      A.m->gestureBegin(fPid);
    }
    A.m->setParam(fPid, std::clamp(fV + (px - fFrom) / std::max(1.f, fWide), 0.0, 1.0));
    fKnown.erase(fPid);
    fTouched = true;
  }
  void up() override {
    const int on = fOn;
    const bool moved = fMoved;
    lost();
    if (on >= 0 && !moved) tapped(on);
  }
  void lost() override {
    if (fMoved) A.m->gestureEnd(fPid);
    fMoved = false;
    fOn = -1;
    fTouched = true;
  }

 protected:
  virtual std::string pidOf(int id) = 0;
  virtual void tapped(int id) = 0;
  struct Known { double norm = 0; std::string text, name; double t = -1; };
  const Known& known(const std::string& pid, double now) {  // a knob's place, asked for ten times a second at most
    Known& k = fKnown[pid];
    if (k.t < 0 || now < k.t || now - k.t > .1) { const ctl::CParam p = A.m->param(pid); k = {p.valid() ? p.norm : -1, p.text, p.name, now}; }
    return k;
  }
  void forgetKnobs() { fKnown.clear(); }
  int fOn = -1;

 private:
  std::map<std::string, Known> fKnown;
  std::string fPid;
  float fFrom = 0, fWide = 1;
  double fV = 0;
  bool fMoved = false;
};

// how many cells of at least kLeast there is room for
int fitting(float w, int most) { return std::clamp((int)((w + kGap) / (kLeast + kGap)), 1, most); }
Cell button(int id, float x, float w, float h, const char* name, bool down, bool dim) {
  Cell k;
  k.id = id;
  k.r = SkRect::MakeXYWH(x, 0, w, h);
  k.name = name;
  k.down = down;
  k.dim = dim;
  return k;
}

class Volumes : public FaderPage {
 public:
  using FaderPage::FaderPage;

 protected:
  void build(std::vector<Cell>& out, double now) override {
    const song::Song* S = A.arr->song();
    const int n = S ? (int)S->tracks.size() : 0;
    fLoud = false;
    if (S != fSong) { fSong = S; fFirst = 0; fSel = -2; forgetKnobs(); }
    if (!n) { Cell k; k.look = Cell::Words; k.r = fRoom; k.name = "No tracks yet"; k.dim = true; out.push_back(k); return; }
    float l = fRoom.left(), r = fRoom.right();
    int c = fitting(r - l, 10);
    const bool more = n > c;
    if (more) { l += kStep + kGap; r -= kStep + kGap; c = fitting(r - l, 10); }
    c = std::min(c, n);
    fShown = c;
    if (A.arr->selTrack != fSel) {  // another track was selected: it is one of those that show
      fSel = A.arr->selTrack;
      if (fOn < 0 && fSel >= 0 && (fSel < fFirst || fSel >= fFirst + c)) fFirst = fSel - c / 2;
    }
    fFirst = std::clamp(fFirst, 0, n - c);
    if (more) out.push_back(button(Before, fRoom.left(), kStep, fRoom.height(), "\u2039", fOn == Before, fFirst == 0));
    const float w = (r - l - (float)(c - 1) * kGap) / (float)c;
    for (int i = 0; i < c; ++i) {
      const int t = fFirst + i;
      const song::Track& T = S->tracks[(size_t)t];
      const Known& k = known("hd:" + T.id, now);
      Cell q;
      q.look = Cell::Fader;
      q.id = t;
      q.r = SkRect::MakeXYWH(l + (float)i * (w + kGap), 0, w, fRoom.height());
      q.name = T.name;
      q.value = T.mute ? "Muted" : k.text;
      q.col = T.color | 0xff000000;
      q.v = k.norm < 0 ? -1 : whole((float)k.norm, w);
      const float dB = A.m->levelDb(t);
      q.level = T.mute || dB < -59 ? 0 : whole((dB + 60) / 66, w);
      q.dim = T.mute;
      q.down = fOn == t;
      fLoud |= q.level > 0;
      out.push_back(q);
    }
    if (more) out.push_back(button(After, r + kGap, kStep, fRoom.height(), "\u203a", fOn == After, fFirst + c >= n));
  }
  bool moving() const override { return fLoud || A.m->playing(); }
  std::string pidOf(int t) override {
    const song::Song* S = A.arr->song();
    return S && t < (int)S->tracks.size() ? "hd:" + S->tracks[(size_t)t].id : "";
  }
  void tapped(int id) override {
    const song::Song* S = A.arr->song();
    if (id == Before) fFirst -= fShown;
    else if (id == After) fFirst += fShown;
    else if (S && id < (int)S->tracks.size()) A.m->setMute(id, !S->tracks[(size_t)id].mute);
  }

 private:
  const void* fSong = nullptr;
  int fFirst = 0, fShown = 1, fSel = -2;
  bool fLoud = false;
};

class Device : public FaderPage {
 public:
  using FaderPage::FaderPage;

 protected:
  void build(std::vector<Cell>& out, double now) override {
    const int t = A.m->selectedTrack();
    const song::Song* S = A.arr->song();
    const std::string track = S && t >= 0 && t < (int)S->tracks.size() ? S->tracks[(size_t)t].id : "";
    fDevs = A.m->devices(t);
    if (track != fTrack) { fTrack = track; fDev = fDevs.size() > 1 ? 1 : 0; forgetKnobs(); }  // its instrument, or its first effect
    if (const std::string& k = A.arr->lastKnob(); k != fKnob) {  // the dial that was turned last says which device is meant
      fKnob = k;
      for (size_t i = 1; fOn < 0 && i < fDevs.size(); ++i)
        if (std::find(fDevs[i].params.begin(), fDevs[i].params.end(), k) != fDevs[i].params.end()) fDev = (int)i;
    }
    if (fDevs.empty()) { Cell k; k.look = Cell::Words; k.r = fRoom; k.name = "No track selected"; k.dim = true; out.push_back(k); return; }
    fDev = std::clamp(fDev, 0, (int)fDevs.size() - 1);
    const ctl::CDevice& d = fDevs[(size_t)fDev];
    constexpr float kName = 92;
    Cell b = button(Next, fRoom.left(), kName, fRoom.height(), "", fOn == Next, false);  // which device; a tap: the next one
    b.name = d.track && S ? S->tracks[(size_t)t].name : d.name;
    if (S) b.col = S->tracks[(size_t)t].color | 0xff000000;
    out.push_back(b);
    const float l = fRoom.left() + kName + kGap, W = fRoom.right() - l;
    const int c = std::min(fitting(W, 8), (int)d.params.size());
    const float w = std::min(150.f, (W - (float)(c - 1) * kGap) / (float)std::max(1, c));
    for (int i = 0; i < c; ++i) {
      const Known& k = known(d.params[(size_t)i], now);
      Cell q;
      q.look = Cell::Fader;
      q.id = i;
      q.r = SkRect::MakeXYWH(l + (float)i * (w + kGap), 0, w, fRoom.height());
      q.name = k.name;
      q.value = k.text;
      q.col = 0xff5ac8fa;  // colour: a device's dials on black glass
      q.v = k.norm < 0 ? -1 : whole((float)k.norm, w);
      q.down = fOn == i;
      out.push_back(q);
    }
  }
  bool moving() const override { return A.m->playing(); }  // automation
  std::string pidOf(int i) override { return fDev < (int)fDevs.size() && i < (int)fDevs[(size_t)fDev].params.size() ? fDevs[(size_t)fDev].params[(size_t)i] : ""; }
  void tapped(int id) override { if (id == Next && !fDevs.empty()) fDev = (fDev + 1) % (int)fDevs.size(); }

 private:
  std::vector<ctl::CDevice> fDevs;
  std::string fTrack, fKnob;
  int fDev = 0;
};
}  // namespace

std::unique_ptr<Page> volumesPage(const App& a) { return std::make_unique<Volumes>(a); }
std::unique_ptr<Page> devicePage(const App& a) { return std::make_unique<Device>(a); }

}  // namespace fn::tbar
