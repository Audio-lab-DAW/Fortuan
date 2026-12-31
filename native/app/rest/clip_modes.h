// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the editor of an audio clip opened in place (Ilja's picks ED1 LY3 IN3 AC2 FX1, 27 Dec 2026). One bar under the
// clip: the tabs All, Slices, Spectrum, Silence and Double, Bounce, Turn into, everything else, and the clip's own effects at the right.
// Under it stand the tools of the tab. All is the clip with its lanes (arrange/audio_bar, rest/clip_lanes); Slices, Spectrum,
// Silence and Double (rest/double_bar) take the whole picture. The large warp view (arrange/warp_bar, the Warp tool) and the Pitch tool
// (rest/pitch_bar) belong to All. The view stays on the clip and goes back when the editor is left.
#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "arrange/arrange.h"
#include "core/ui/widgets.h"
#include "rest/slice_cuts.h"

namespace fn { class AppCore; }
namespace fn::ui { class PicPill; }
namespace fn::spectral { class SpectralEditor; }
namespace fn::clipfx { class SilenceRow; struct FxSpec; }

namespace fn::rest {

// a round bar under an open clip whose track is tall: what Slices and Spectral share
class InClipBar : public ui::View, public ui::InClipEdit {
 public:
  InClipBar(AppCore& app, ui::ArrangeScreen* s);
  virtual bool open(const std::string& clipId);
  void close() override;
  ui::View* bar() override { return this; }
  const std::string& clipId() const override { return fId; }
  int track() const override { return fId.empty() ? -1 : fTrack; }
  float rowH() const override;
  float fScale0 = 1;  // the tracks' height when it opened: the clip's track keeps its share while the view zooms
  void place() override;
  void sync() override;
  bool escape() override { if (fId.empty()) return false; close(); return true; }
  bool wheel(SkPoint, float) override { return false; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;

 protected:
  virtual bool opened() = 0;       // the clip is there: read it; false = it cannot be opened
  virtual void changed() {}        // the song changed
  virtual void closed() {}
  virtual void placed(const SkRect& body) {}  // the clip's body moved (in the timeline's points)
  const song::Clip* clip(int* track = nullptr) const;
  bool body(SkRect& r) const;
  double fFrom = 0, fTo = -1;      // song beats the clip had when it opened, for one that falls apart (Silence); to < from: as it is
  ui::PicPill* pill(const char* text, bool drop, const char* tip, std::function<void()> run);
  void sep();
  float extra = 0;                 // the width of what is not a pill or a separator
  AppCore& fApp;
  ui::ArrangeScreen* fS;
  std::string fId;
  int fTrack = -1;

 private:
  std::vector<ui::PicPill*> fPills;
  int fSeps = 0;
};

class SliceBar : public InClipBar {
 public:
  SliceBar(AppCore& app, ui::ArrangeScreen* s);
  void paintClip(SkCanvas* c, const ui::Ctx& x) override;
  bool press(int phase, SkPoint p, uint32_t mods, int clicks) override;
  const SliceCuts& cuts() const { return fK; }

 protected:
  bool opened() override;
  void changed() override;
  void closed() override;

 private:
  void find();
  void show();
  float xOf(double sec) const;
  double secAt(float x) const;
  int cutAt(float x) const;
  SliceCuts fK;
  int fSel = -1, fDrag = -1, fJob = 0;
  bool fBusy = false, fClipToo = true;
  ui::PicPill *fBy, *fEvery, *fPlay;
  ui::Label* fCount;
};

class SpectralBar : public InClipBar {
 public:
  SpectralBar(AppCore& app, ui::ArrangeScreen* s);
  void paintClip(SkCanvas*, const ui::Ctx&) override {}
  bool press(int, SkPoint, uint32_t, int) override { return true; }

 protected:
  bool opened() override;
  void closed() override;
  void placed(const SkRect& body) override;
  void wake(double t) override;

 private:
  void sel();
  spectral::SpectralEditor* fE = nullptr;
  std::vector<ui::View*> fOld;  // closed pictures: taken out at the next frame, never from inside their own key or click
  std::vector<std::pair<std::string, ui::PicPill*>> fTools;
};

// Remove silence in the clip: the threshold and the parts on it, one row of controls (clipfx/silence_win.cpp)
class SilenceBar : public InClipBar {
 public:
  SilenceBar(AppCore& app, ui::ArrangeScreen* s);
  void paintClip(SkCanvas*, const ui::Ctx&) override {}
  bool press(int, SkPoint, uint32_t, int) override { return true; }
  SkRect home(SkRect clip) const;  // where the whole clip was, whatever is left of it

 protected:
  bool opened() override;
  void closed() override;
  void wake(double t) override;

 private:
  clipfx::SilenceRow* fRow = nullptr;
  std::vector<clipfx::SilenceRow*> fOld;  // taken out at the next frame, never from inside their own click
  bool fWhole = false, fOver = false;     // go on in the window; it is over by itself
};

class PitchBar;
class DoubleBar;  // rest/double_bar.h

class ModeBar : public ui::View {
 public:
  enum Mode { None = -1, All, Slices, Spectral, Silence, Double, Warp, Pitch };  // the last two: the large views of All
  ModeBar(AppCore& app, ui::ArrangeScreen* s, PitchBar* pitch, SliceBar* slices, SpectralBar* spectral, SilenceBar* silence, DoubleBar* doubles);
  Mode mode() const;
  std::string clipId() const;
  bool open(Mode m, const std::string& clipId);
  void close();
  void sync();  // an editor opened, closed or moved
  void laidOut() override;       // the window got another size: the tall row and the bars follow at the next frame
  void wake(double t) override;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  std::vector<ui::MenuItem> intoMenu();
  std::vector<ui::MenuItem> effectMenu(int i);  // of the clip's effect i
  int effects() const { return (int)fFxIds.size(); }

 private:
  void place();
  void syncEffects();
  void syncSides();
  void editFx(const char* label, const std::function<void(std::vector<clipfx::FxSpec>&)>& f);
  AppCore& fApp;
  ui::ArrangeScreen* fS;
  PitchBar* fPitch;
  SliceBar* fSlices;
  SpectralBar* fSpectral;
  SilenceBar* fSilence;
  DoubleBar* fDouble;
  std::vector<ui::PicPill*> fPills, fTiles;  // all of them; the clip's effects
  static constexpr int kSides = 4;
  ui::PicPill* fSides[kSides] = {};          // what is behind the clip and its audio, only on a bounced one
  int fFirst = 0;                            // the side the second of them shows
  ui::View* fSideSep = nullptr;
  static constexpr int kTiles = 6;
  ui::PicPill *fMore = nullptr;              // the effects that have no room
  std::vector<std::string> fFxIds;
  int fSeps = 0, fShownTiles = 0;
  std::optional<ui::ArrView> fHome;  // the view to go back to after Pitch, Slices, Spectrum or Silence
  int fWarpSteps = -1;               // Warp turned the clip's warp on: how many undo steps there were
  bool fBusy = false;
  SkISize fRoom{0, 0};               // the timeline's size when the bars were placed
};

ModeBar* clipModes();  // the installed one
SliceBar* sliceBar();
void installClipModes(AppCore& app, PitchBar* pitch);

}  // namespace fn::rest
