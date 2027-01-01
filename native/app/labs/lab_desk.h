// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: one open Lab (Settings > Developer): what its page asks for and what it is told. The platform's window only
// carries text both ways (platform/mac/labs_mac.mm); everything else is here and runs in a test without a window.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "labs/lab_folder.h"
#include "labs/lab_mixer.h"

namespace fn::labs {

using Render = std::function<void(float* L, float* R, int n)>;

// The way to the sound output, given by the app (core/sound_page.h, takeOutput). take() may answer later and may be called again
// while it is held, for another rate; `real` is the rate the output truly runs at, 0 = there is no output.
// ended: it was given back by itself (the song plays, the device is gone).
struct LabOutput {
  std::function<void(double rate, Render render, std::function<void(double real)> done, std::function<void()> ended)> take;
  std::function<void()> give;  // after it returns, render is not called any more
};

// From one rate to another where the output has no way to run at the page's: a long windowed sinc, 100 dB clean.
class RateFeed {
 public:
  RateFeed();
  void set(double from, double to);                  // sound thread
  void render(LabMixer& m, float* L, float* R, int n);
  static constexpr int kHalf = 32, kPhases = 512, kPull = 256;
 private:
  std::vector<float> fUp, fDown, fL, fR;
  double fFrom = 0, fTo = 0, fPos = 0, fStep = 1;
  int fHave = 0;
};

class LabDesk {
 public:
  LabDesk(const std::string& settingsDir, const std::string& id, bool sound, LabOutput out);
  ~LabDesk();
  LabFolder& folder() { return fFolder; }
  void message(const std::string& json);      // from the page
  std::function<void(const std::string&)> onPut;  // a pick the page kept
  std::vector<std::string> tick();            // about 30 times a second: script lines for the page
  bool sounding() const { return fHeld; }
  void lost();                                // the output was taken away (the song plays, the device is gone)
  void front();                               // the window is used again: takes the output back
  static std::string before(double outputRate, bool sound);  // what is put in before the page's own scripts

 private:
  void hear(int ctx);
  void render(float* L, float* R, int n);
  std::string all();
  LabFolder fFolder;
  LabOutput fOut;
  bool fSound, fHello = false, fHeld = false;
  int fActive = 0, fTicks = 0;
  double fHeldRate = 0;
  std::map<int, std::unique_ptr<LabMixer>> fMix;
  std::vector<std::pair<uint64_t, std::unique_ptr<LabMixer>>> fGrave;
  std::atomic<LabMixer*> fNow{nullptr};
  std::atomic<double> fReal{0};
  std::atomic<uint64_t> fRenders{0};
  RateFeed fFeed;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
};

}  // namespace fn::labs
