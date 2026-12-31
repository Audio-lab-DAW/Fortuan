// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Live's clip dials (Ilja's picks PL3 and WH3, 31 Dec 2026; docs/native-ui/live-clip-dials.md): beside each track's Hold
// button, always in the same place, four dials for the clip that plays there. Every clip has its own four: which knobs they
// are is kept with the clip ("dials": four knob ids), the knobs themselves are the song's (song/knobs.h), so a turn does what
// it does on the device. Right of them the clip's envelopes as small pictures; one can be dragged onto another track's clip.
#pragma once
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "song/knobs.h"

namespace fn::ui {
class ArrangeScreen;

class ClipDials : public View {
 public:
  static constexpr int kDials = 4;
  static constexpr float kSlot = 48, kPad = 3, kEnvW = 42, kLeast = 52;  // a lower row has no room for a dial with its name
  explicit ClipDials(ArrangeScreen* s);
  float wide() const;             // how wide it stands in Live; 0 = switched off
  void sync(bool all = true);                    // the song, the parts or the rows changed, or the view was scrolled
  void beatTo(double beat);       // the playhead moved: another clip may play
  void follow(bool all);          // the dials go where their knobs are; all = also those nothing moves
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  bool hitSelf(SkPoint) const override { return false; }
  void covers(std::vector<SkRRect>& out) const override;
  bool tick(double now) override;

  // the four knobs of a clip, as they show: its own, or the standard ones of its track
  std::vector<std::string> dialsOf(int track, const std::string& clip) const;
  bool setDial(const std::string& clip, int slot, const std::string& pid);
  bool setDials(const std::vector<std::string>& clips, const std::vector<std::string>& pids, const char* label);  // no pids: standard again
  void dialMenu(const std::string& clip, int slot, SkPoint at);

  // for the tests, and for the plane that draws them
  struct Row {
    std::string track, clip;
    int t = -1;
    double a = 0, b = -1;         // no other clip shows while the playhead is in here
    uint64_t ver = 0;             // the song it was read from
    std::vector<std::string> pids, envs;
    std::vector<Dial*> dials;
    float top = 0, h = 0, size = 0;
  };
  const std::vector<Row>& rows() const { return fRows; }
  SkRect card(const Row& r) const;            // in the plane, scrolled
  SkRect envRect(const Row& r, int i) const;
  View* plane() const;

 private:
  class Plane;
  friend class Plane;
  void clipAt(Row& r) const;
  std::vector<std::string> standard(int track) const;
  void fill(Row& r);
  void drop(Row& r);
  ArrangeScreen* fS;
  Plane* fPlane;
  std::vector<Row> fRows;
  bool fSyncing = false, fMoving = false;
  double fLookT = 0;
};

}  // namespace fn::ui
