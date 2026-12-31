// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: when the Detail devices of the song render. The engine does the work (engine/thalamus/parts/detail.inc): it records
// what reaches a device while the song stands, then renders from the playhead on. This part says when it may record, and
// tells the devices' pictures how far it is (devices/detail_state.h). It sleeps while the song has no Detail.
#pragma once
#include <memory>
#include <string>

#include "core/ui/view.h"

namespace fn {
class AppCore;
}

namespace fn::rest {

class DetailRun : public ui::View {  // a hidden view of the window's root, as AutoFreeze is
 public:
  static constexpr double kQuietSec = .6;   // this long after the last thing somebody did
  static constexpr int kMemoryMB = 1024;
  explicit DetailRun(AppCore& app);
  ~DetailRun() override;
  void look();                              // somebody pressed Stop, edited, turned a dial
  void turned(const std::string& id);       // a dial moved: the engine renders already, the picture says so
  bool resting() const { return !fPending && !fRunning && !fWatch; }
  void wake(double now) override;

 private:
  bool any() const;                         // the song has a Detail that is on
  void clock(double in);
  void step();
  void answer(const std::string& a);
  void ask();                               // how far is every device
  void heard(const std::string& a);
  AppCore& fApp;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  bool fPending = false, fRunning = false, fSceneAsked = false, fWatch = false, fAsking = false;
  int fBusy = 0;
  double fQuietAt = 0;
};

}  // namespace fn::rest
