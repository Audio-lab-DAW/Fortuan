// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the see-through analyser (the web app's Spectrum button and #anz overlay): spectrum, spectrogram, stereo
// field, scrolling waveform, loudness and correlation of the master and of tracks, floating or docked at an edge.
//   - Analysers: the open ones, the sound data they share, what 421Thalamus is asked for. One per arrangement screen.
//   - AnalyserView: one analyser. Its body is one drawn picture. Floating, that picture is all there is while the pointer is
//     away (Ilja's pick, 27 Dec 2026: RS2 HV1 BT2 TR2 GR4 NM2): half see-through, no edge, no buttons, no scale. Near it a
//     row with every button comes out above the picture, outside its rectangle, as the keyboard piano's does; the picture
//     never moves. A docked one keeps its title row.
// Drawing rules (docs/perf/cpu-rules.md): no timers and no canvases of its own. The body is redrawn when the engine
// reported (about 30 a second) and not at all 1.8 s after the sound ended; the scrolling pictures draw only new columns.
// With nothing open the engine copies nothing and sends nothing.
#pragma once
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "arrange/loudness.h"
#include "include/core/SkSurface.h"

namespace fn::ui {

struct AnaModule {
  const char *id, *name, *what;
  Icon icon;
};
const std::vector<AnaModule>& anaModules();

// what is kept of one analyser (the web app's UI.spov entry)
struct AnaState {
  std::string id = "main";
  float x = 0, y = 90, w = 460, h = 210, dh = 160, dw = 250;
  std::vector<std::string> src{"@master"};
  bool pin = false, hold = true, dk1 = false;  // pin: it opens again next time
  std::string dock = "float", col = "track", rng = "72";
  std::vector<std::pair<std::string, bool>> mods;  // every module in its order, on or off
  bool on(const std::string& m) const;
  int count() const;
};

// one source's sound, shared by every analyser that shows it
struct AnaSource {
  static constexpr int kRows = 160, kSg = 1024, kWave = 2048;
  song::LiveSpectrum last;
  double act = -10;  // when it last sounded
  struct Dots { std::vector<int8_t> v; float scale = 0; };
  std::array<Dots, 4> dots;  // the newest frames of the stereo field, newest first
  bool hasCorr = false;
  float corr = 0, corrLo = 0;
  double corrAt = 0;
  std::array<float, 3> b3{0, 0, 0};  // bass, mids, treble 0..1
  std::vector<uint8_t> sg = std::vector<uint8_t>((size_t)kRows * kSg);  // spectrogram levels, a column after the other
  uint64_t sgN = 0;
  struct Col { float mn = 0, mx = 0; std::array<float, 3> b3{0, 0, 0}; uint8_t beat = 0; int bar = 0; };  // beat: 1 = a beat, 2 = a bar
  std::vector<Col> wave = std::vector<Col>(kWave);
  uint64_t waveN = 0;
  int lastBeat = -1;
  void take(song::LiveSpectrum&& s, double now, double beat, bool playing);
};

class AnalyserView;

class Analysers {
 public:
  explicit Analysers(LoudModel& l) : loud(l) {}
  ~Analysers();
  LoudModel& loud;

  // the screen around it
  std::function<Window*()> window;
  std::function<song::Engine*()> engine;
  std::function<std::vector<std::string>()> tracks;          // the song's track ids
  std::function<std::string(const std::string&)> trackName;
  std::function<SkColor(const std::string&)> trackColor;
  std::function<void()> wakeUp;                              // step() wants to run at the next frame
  std::function<void(const song::LiveSpectrum&)> onMaster;       // the reference window: the master's reports too, with no analyser open
  std::function<void(const std::string&)> onSave;            // the pinned and docked ones, as text (AppCore: prefs)
  View *top = nullptr, *bottom = nullptr, *left = nullptr, *right = nullptr;  // where the docked ones go

  void toggle(const std::string& track);  // the Spectrum button: the master (and `track`, "" = none), or close it
  void show();                            // the master, if nothing is open
  void showOf(const std::vector<std::string>& src);  // these sources (a click on a level); once more: it closes
  bool isOpen() const { return !fList.empty(); }
  // It comes with a Pro EQ and leaves with it, but only while it is the EQ's: opened, moved or changed by hand it stays
  void come(const std::string& track);
  void leave();
  SkPoint home() const;                   // where it opens the first time
  void byHand() { fSelf = false; }
  bool byItself() const { return fSelf; }
  void closeAll();
  void restore(const std::string& saved);
  void songChanged();                     // sources that are gone leave; pictures start again
  void settle() { if (fPlace) place(); }  // opened, closed and moved ones, before the frame is drawn
  bool step(double now, double beat, bool playing);  // the screen's frame; true = still something moving

  std::string name(const std::string& src) const;
  SkColor color(const std::string& src) const;
  AnaSource& source(const std::string& src) { return fSrc[src]; }
  void close(const std::string& id);
  void setDock(AnaState& s, const std::string& where);
  void changed(bool rebuild);  // a state changed: keep it; rebuild = make the views again at the next frame
  void save();
  const std::vector<std::shared_ptr<AnaState>>& list() const { return fList; }
  AnalyserView* view(const std::string& id) const;
  std::function<void()> opened;  // it opened or closed: its buttons show that
  std::function<void(const song::LiveSpectrum&, double now)> onVisual;  // the Visualizer: set = the master is measured too
  bool sounding(const std::string& src, double now) const;
  std::function<bool()> miniShown;  // the small picture in the transport bar can be seen: the master is measured for it
  std::function<void()> onMini;     // ... and has something new to draw

 private:
  friend class AnalyserView;
  void place();
  void ask(double now);
  std::vector<std::shared_ptr<AnaState>> fList;
  std::vector<AnalyserView*> fViews;  // alive ones; each takes itself out when it is freed
  std::map<std::string, AnaSource> fSrc;
  std::string fAsked;
  double fAskAt = -10, fNow = 0;
  bool fPlace = false, fWasActive = false, fMini = false;
  bool fSelf = false;                 // it came by itself
  bool fFresh = false;                // opened by hand just now: its row shows for a moment
  std::shared_ptr<AnaState> fLast;    // the one closed last: it opens again with its size, pictures and colours
  void open(std::vector<std::string> src, bool self);
  bool wantsMini() const { return miniShown && miniShown(); }
};

// a scrolling picture kept on a surface as a ring: only new columns are drawn, one point each, the newest at the right
class RingPicture {
 public:
  // cols(canvas, first, count, x0, k, height): draw columns first.. into the surface at x0 (device pixels, k per column)
  using Draw = std::function<void(SkCanvas*, uint64_t, int, float, float, float)>;
  void paint(SkCanvas* c, const SkRect& r, uint64_t have, int keep, const std::string& key, const Draw& cols);
  uint64_t drawnColumns = 0;

 private:
  sk_sp<SkSurface> fSurf;
  std::string fKey;
  uint64_t fAt = 0;
};

class AnalyserView : public View {
 public:
  AnalyserView(Analysers& a, std::shared_ptr<AnaState> s);
  ~AnalyserView() override;
  const std::string& id() const { return fId; }
  SkRect body() const;
  SkRect moduleRect(const std::string& m) const;  // empty = not shown
  void report(double dt);  // new sound data, or it ended
  void build();            // the buttons again (sources, modules, switches)
  void paint(SkCanvas* c, const Ctx& x) override;
  void paintOver(SkCanvas* c, const Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  void pointerAt(SkPoint win) override;
  void wake(double now) override;
  bool tick(double now) override;
  void stilled() override;
  void covers(std::vector<SkRRect>& out) const override;
  Cursor cursorAt(SkPoint local, uint32_t mods) const override;
  std::string hintAt(SkPoint local) const override;
  std::string describe() const override { return "Analyser"; }
  uint64_t frames = 0;
  void toggleModule(const std::string& m);
  void moveModule(const std::string& m, const std::string& to);
  void take(const std::string& src, bool in);  // a source comes in or goes out
  std::vector<MenuItem> menu(), viewMenu(), dockMenu(), addMenu(), moreMenu();
  // the row of the floating one: 1 = out, 0 = away
  View* row() const { return fRow; }
  float shown01() const { return fShow; }
  float eased() const { return fShow * fShow * (3 - 2 * fShow); }
  void comeOut(double sec);   // shows the row for so long, longer while the pointer is there
  bool floating() const { return fS.dock == "float"; }
  static constexpr float kRowH = 32, kRowGap = 6, kNear = 16;

 private:
  bool column() const { return fS.dock == "left" || fS.dock == "right" || (floating() && fS.w < fS.h * 1.25f); }
  std::vector<std::pair<std::string, SkRect>> layout() const;
  SkRect sizer() const;  // the corner or the edge that resizes it
  void buildRow();
  void placeRow(const SkRect& at);   // over the picture that stands there (window points), or under it at the window's top
  void again();                      // the state changed from outside: the same view, new buttons, size and place
  bool nearIt(SkPoint win) const;
  bool inUse() const;
  void open(bool out);
  void setShow(float s);
  SkColor scale(float a) const;      // a line or a number of the scale: only while the pointer is there
  float legend(SkCanvas*, const Ctx&) const;
  void spec(SkCanvas*, const Ctx&, const SkRect&, bool);
  void sgram(SkCanvas*, const Ctx&, const SkRect&, bool);
  void stereo(SkCanvas*, const Ctx&, const SkRect&, bool);
  void wave(SkCanvas*, const Ctx&, const SkRect&, bool);
  void loudness(SkCanvas*, const Ctx&, const SkRect&, bool);
  void corr(SkCanvas*, const Ctx&, const SkRect&, bool);
  friend class Analysers;
  Analysers& fA;
  std::shared_ptr<AnaState> fKeep;  // a view may outlive its place in the list by a frame
  AnaState& fS;
  bool fGone = false;              // no longer one of fA's (fA may be freed already)
  std::string fId, fDock;          // fDock: where it was built to sit
  View* fHead = nullptr;           // docked: the title row
  View* fRow = nullptr;            // floating: the row outside the picture
  float fRowW = 0;
  SkRect fRowFor = SkRect::MakeEmpty();
  bool fRowUnder = false;
  float fShow = 0, fWant = 0;
  double fLast = 0, fAwayAt = -1;  // the last step of the slide; when the row goes, -1 = it stays
  bool fActive = false, fBuild = false;
  float fClear = 0;                            // the names of the sources take this much of the picture's top
  std::map<std::string, std::vector<float>> fPeak;  // the peak line, dB with the tilt
  float fTop = -1000, fLow = 0;                // the slow automatic scale
  RingPicture fSg, fWave;
  enum Drag { None, MoveIt, Size, Module } fDrag = None;
  bool fMoved = false;
  SkPoint fGrab{0, 0};
  SkRect fFrom = SkRect::MakeEmpty();
  std::string fDragMod;
};

// A small live picture of the master's spectrum in the transport bar (Ilja's pick OPb, 27 Dec 2026). A click opens the
// analyser, which grows out of it, another one closes it. It is one more reader of the reports Analysers gets: painted
// when one came while there is sound, never at rest, and nothing is measured for it while it is hidden or folded away.
class AnaMini : public Button {
 public:
  static constexpr float kW = 56, kH = 28;
  AnaMini(Analysers& a, std::function<void()> f);
  bool seen() const;   // it is on the screen
  uint64_t frames = 0;
  void paint(SkCanvas* c, const Ctx& x) override;
  std::string describe() const override { return "Small spectrum"; }

 private:
  Analysers& fA;
};

}  // namespace fn::ui
