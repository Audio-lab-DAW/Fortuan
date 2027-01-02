// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include <cmath>
#include <random>

#include "arrange/arrange.h"
#include "include/core/SkCanvas.h"
#include "mixer/mixer.h"
#include "mixer/strip_draw.h"

namespace fn::ui {

class BlindCover final : public View {
 public:
  explicit BlindCover(MixerPanel& mixer) : fMixer(mixer) {
    grow().alignItems(1).justify(1).gap(1);
    View* controls = add<View>();
    controls->row().gap(4);
    fPlay = controls->add<Button>("Play X", [&mixer] { mixer.playBlindX(); });
    fPlay->tip = "Listen to the same passage in both mixes with Match loudness on.";
    fGuess[0] = controls->add<Button>("X is 1", [&mixer] { mixer.guessBlindX(0); });
    fGuess[1] = controls->add<Button>("X is 2", [&mixer] { mixer.guessBlindX(1); });
    for (Button* button : {fPlay, fGuess[0], fGuess[1]}) button->height(23);
    fScore = add<Label>("", 1, Label::Lab);
    fScore->center().oneLine().widthPct(100);
  }

  std::string describe() const override { return "Blind test"; }
  bool hitSelf(SkPoint) const override { return true; }
  void paint(SkCanvas* c, const Ctx&) override { c->drawRect(bounds(), strip::fillP(pageC(strip::kSlate))); }

  void sync(bool ready, bool force) {
    const bool playing = fMixer.fS->playing();
    if (!force && ready == fReady && playing == fPlaying) return;
    fReady = ready;
    fPlaying = playing;
    const bool answered = fMixer.fBlindAnswered;
    fPlay->setEnabled(ready && playing);
    fPlay->setText(answered ? "Next X" : "Play X");
    fPlay->setOn(fMixer.fBlindXPlaying && !answered);
    for (Button* button : fGuess) button->setEnabled(ready && fMixer.fBlindAnswer >= 0 && !answered);
    std::string score = std::to_string(fMixer.fBlindCorrect) + "/" + std::to_string(fMixer.fBlindTrials) + " correct";
    if (!ready) score += " · Matching needed";
    else if (answered) score += fMixer.fBlindAnswer == 0 ? " · X was 1" : " · X was 2";
    else if (!playing) score += " · Start playback";
    else if (fMixer.fBlindAnswer < 0) score += " · Play X to start";
    fScore->setText(score);
  }

 private:
  MixerPanel& fMixer;
  Button* fPlay;
  Button* fGuess[2];
  Label* fScore;
  bool fReady = false, fPlaying = false;
};

void MixerPanel::addBlindCover() {
  fBlindView = add<BlindCover>(*this);
  showBlindCover(false);
}

View* MixerPanel::blindCover() const { return fBlindView; }

void MixerPanel::showBlindCover(bool show) {
  if (!show && window()) {
    // A hidden child must not keep keyboard focus after the test closes.
    for (View* v = window()->focused(); v; v = v->parent()) {
      if (v == fBlindView) { window()->focus(nullptr); break; }
    }
  }
  fBlindView->setHidden(!show);
}

void MixerPanel::resetBlindScore() {
  fBlindAnswer = -1;
  fBlindTrials = fBlindCorrect = 0;
  fBlindXPlaying = fBlindAnswered = false;
}

bool MixerPanel::blindMatchReady() const {
  if (!fBlind || !song() || !matchOn() || !matchCan() || fRefShown) return false;
  if (fS->pref && fS->pref("audio.bitPerfect") == "1") return false;
  return fMixW[0] > 0 && fMixW[1] > 0 && std::fabs(mixLufs(0) - mixLufs(1)) <= 12;
}

void MixerPanel::syncBlindScore(bool force) {
  if (!fBlind || !fBlindView) return;
  const bool ready = blindMatchReady();
  if (!ready && !fBlindAnswered) fBlindAnswer = -1;
  if (fBlindXPlaying && (fBlindAnswer < 0 || fBlindAnswered)) {
    fBlindXPlaying = false;
    for (Button* button : fMixBtn) if (button) button->invalidate();
    force = true;
  }
  fBlindView->sync(ready, force);
}

void MixerPanel::playBlindX() {
  if (!blindMatchReady() || !fS->playing()) return;
  if (fBlindAnswer < 0 || fBlindAnswered) {
    static std::mt19937 rng{std::random_device{}()};
    fBlindAnswer = std::uniform_int_distribution<int>(0, 1)(rng);
    fBlindAnswered = false;
  }
  fBlindXPlaying = true;
  doSwitch(blindMix(fBlindAnswer));
}

void MixerPanel::guessBlindX(int pos) {
  if (!blindMatchReady() || fBlindAnswer < 0 || fBlindAnswered) return;
  ++fBlindTrials;
  if (pos == fBlindAnswer) ++fBlindCorrect;
  fBlindAnswered = true;
  syncBlindScore();
}

}  // namespace fn::ui
