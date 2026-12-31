// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what stands on an audio clip that is open in its editor (stage 2 of the audio editing brief, Ilja's picks LY3 and
// IN3, 27 Dec 2026). From the top: the wave with its fades, gain handle and warp markers (the arrangement draws and moves those), a
// lane with the gain line, a lane with the notes that are sung or played, and at the foot the clip's values. All of it is there at
// once; what was touched last has its tools in the row under the editor's bar. The border over a lane is dragged to make it taller.
#pragma once
#include <memory>
#include <string>

#include "arrange/arrange.h"
#include "core/ui/widgets.h"
#include "rest/clip_modes.h"

namespace fn { class AppCore; }

namespace fn::rest {

class PitchBar;

// the gain lane's tools
class GainBar : public ui::View {
 public:
  GainBar(AppCore& app, ui::ArrangeScreen* s);
  void place();
  void paint(SkCanvas* c, const ui::Ctx& x) override;

 private:
  AppCore& fApp;
  ui::ArrangeScreen* fS;
  std::vector<ui::PicPill*> fPills;
};

class Lanes : public ui::ClipLanes {
 public:
  Lanes(AppCore& app, ui::ArrangeScreen* s);
  void open(const std::string& clipId) override;
  void songChanged() override;
  float soundBottom(const SkRect& clip) const override;
  void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& clip) override;
  bool press(int phase, SkPoint p, const SkRect& clip, const PointerEvent& e) override;
  bool cursor(SkPoint p, const SkRect& clip, Cursor& c) const override;
  std::string hint(SkPoint p, const SkRect& clip) const override;
  bool wheel(SkPoint p, const SkRect& clip, float dy) override;
  void place();                       // the view moved: the tools follow

  enum Part { None, Wave, GainTop, Gain, PitchTop, Pitch, Foot };
  struct Room { SkRect wave, gain, pitch, foot; bool lanes = false; };
  static Room room(const SkRect& clip);
  Part partAt(SkPoint p, const SkRect& clip) const;
  // the values at the foot
  enum Value { VGain, VPitch, VStretch, VReverse, VNorm, kValues };
  SkRect valueRect(int v, const SkRect& clip) const;  // empty = no room for it
  std::string valueText(int v) const;
  PitchBar* pitch() const { return fPitch; }
  GainBar* gain() const { return fGain; }

 private:
  void tools(int which);
  int valueAt(SkPoint p, const SkRect& clip) const;
  void dragValue(SkPoint p, uint32_t mods, bool last);
  void click(int v, bool right, const SkRect& at);
  void stretchMenu(SkPoint at);
  const song::Clip* clip() const;
  AppCore& fApp;
  ui::ArrangeScreen* fS;
  PitchBar* fPitch;
  GainBar* fGain;
  std::string fId;
  Part fHeld = None;
  int fValue = -1;
  bool fMoved = false;
  SkPoint fAt{0, 0};
  double fV0 = 0;                     // the value, or the border's place, when it was taken
};

Lanes* clipLanes();                   // the installed one
void installClipLanes(AppCore& app);
// runs the entry with this label of the clip's right-click menu (a label of a list in it: kid); false = it is not there or is off
bool runEntry(ui::ArrangeScreen* s, const std::string& id, const std::string& label, int kid = -1);
ui::MenuItem entryOf(ui::ArrangeScreen* s, const std::string& id, const std::string& label);  // its label is empty when it is not there

}  // namespace fn::rest
