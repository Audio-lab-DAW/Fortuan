// SPDX-License-Identifier: GPL-3.0-or-later
// "Upsample and add detail": a finished audio file in, a new file out. The file is never changed.
// al_hqsrc.h does the sample rate, al_detail.h the detail, audio.cpp writes. Off the UI thread.
#pragma once
#include "files/audio.h"
#include "frame/store.h"
#include "../../dsp/al_detail.h"
#include "../../dsp/al_hqsrc.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace fn::files {

struct ImproveSettings {
  std::string rate = "x2";  // "keep" | "x2" | "x4" | a rate in Hz
  al::dsp::HqPreset filter = al::dsp::HqPreset::reference;
  al::dsp::DetailSettings detail;
  int bits = 24;            // 16 | 24 | 32 (float)
  std::string dither = "tpdf";
  Format format = Format::Wav;
  static ImproveSettings fromPrefs(const frame::Prefs& p);
  int targetRate(int from) const;  // Hz, never above 768000
  bool detailOn() const { return detail.clarity > 0 || detail.sharpen > 0 || detail.air > 0 || detail.texture > 0 || detail.warmth > 0 || detail.crunch > 0; }
};
// a picked detail preset into the five sliders (custom = they stay)
void applyDetailPreset(frame::Prefs& p, const std::string& id);

// The sound itself: upsampled, detail added, turned down if a whole-number file would clip. note: what was done, in words.
// progress gets 0..1 and answers false to stop (then pcm is not whole and the answer is false, err empty).
bool improvePcm(Pcm& pcm, const ImproveSettings& s, std::string& note, std::string& err, const std::function<bool(double)>& progress = {});
// reads `in`, improves, writes `out` (empty = improvedName, which is then put there)
bool improveFile(const std::string& in, std::string& out, const ImproveSettings& s, std::string& note, std::string& err,
                 const std::function<bool(double)>& progress = {});
// "Song.wav" -> "Song (96k).wav" beside it, never a file that is there already
std::string improvedName(const std::string& in, const ImproveSettings& s, int fromRate);

// One file at a time on a thread of its own. The UI reads progress() and done().
class Improver {
 public:
  ~Improver() { stop(); }
  void start(const std::string& in, const ImproveSettings& s);
  void cancel() { fCancel = true; }  // done() comes true soon after; does not wait
  void stop();                       // cancels and waits
  bool busy() const { return fThread.joinable() && !fDone.load(); }
  bool done() const { return fDone.load(); }
  double progress() const { return fAt.load(); }
  bool ok() const { return fDone.load() && fOk; }
  const std::string& note() const { return fNote; }  // after done(): what was made, or what went wrong

 private:
  std::thread fThread;
  std::atomic<bool> fDone{false}, fCancel{false};
  std::atomic<double> fAt{0};
  bool fOk = false;
  std::string fNote;
};

}  // namespace fn::files
