// Fortuan Native: an audio clip opened in place (see audio_bar.h).
#include "arrange/audio_bar.h"

#include <algorithm>
#include <cmath>

#include "arrange/auto_editor.h"
#include "arrange/warp_bar.h"
#include "pianoroll/piano_roll.h"
#include "yoga/Yoga.h"

namespace fn::ui {

namespace {
constexpr float kFill = 0.8f;
}

AudioBar::AudioBar(ArrangeScreen* s) : fS(s) {
  YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
  setHidden(true);
}

void AudioBar::bounces() { fBounceFrom = !fId.empty() && fS->song() ? fS->song()->tracks.size() : 0; }

bool AudioBar::open(const std::string& id) {
  song::Song* S = fS->song();
  int t, c;
  if (!S || id == fId || !S->findClip(id, t, c)) return id == fId && !id.empty();
  if (S->tracks[t].clips[c].midi || S->tracks[t].clips[c].buf.empty()) return false;
  if (fS->autoEd) fS->autoEd->finish(true);
  if (PianoRoll* R = fS->pianoRoll(); R && R->isOpen() && R->inClip) R->close();  // one editor in a clip at a time
  if (fS->inClip) fS->inClip->close();
  if (fS->tool != ArrangeScreen::Tool::Pointer) fS->setTool(ArrangeScreen::Tool::Pointer);
  if (fId.empty()) fSaved = fS->fV;
  else { fS->fV.rowH = fSaved.rowH; fS->fV.scale = fSaved.scale; fS->fV.laneH = fSaved.laneH; }  // every fit starts from the heights from before
  fId = id;
  fTrack = t;
  fBounceFrom = 0;
  fS->lanesTools = 0;
  fS->warpPicks.clear();
  fS->select({id}, false);
  if (fS->clipLanes) fS->clipLanes->open(id);
  fit();
  sync();
  return true;
}

// the clip fills most of the width, its track most of the height; one track above stays in view
void AudioBar::fit() {
  song::Song* S = fS->song();
  int t, ci;
  if (!S->findClip(fId, t, ci)) return;
  const song::Clip& c = S->tracks[t].clips[ci];
  ArrView& v = fS->fV;
  const float W = fS->timelineWidth() > 50 ? fS->timelineWidth() : 1000;
  const float L = fS->timeline()->frame().height() > 50 ? fS->timeline()->frame().height() : 600;
  const float w = std::max(80.f, (W - 28) * kFill);
  v.ppb = std::clamp(w / std::max(0.25, c.len), 0.5, 600.0);
  v.x0 = c.start - std::max(10.f, (W - w) / 2) / v.ppb;
  fRatio = std::max(140.f, std::round((L - 2 * v.rowH - ArrangeScreen::kEditBars - 8) * kFill)) / std::max(1.f, v.rowH);
  fS->updateRows();
  const float up = t > 0 ? std::min(fS->rowTop(t) - fS->rowTop(t - 1), v.rowH * 1.5f) : 0;
  v.y0 = std::max(0.f, fS->rowTop(t) - up);
  fS->openClipLoop(c.start, c.start + c.len);  // the loop follows the clip (the song's own comes back on close)
  fS->viewChanged();
}

void AudioBar::close() {
  if (fId.empty()) return;
  fId.clear();
  fTrack = -1;
  fS->fV = fSaved;
  fS->closeClipLoop();
  if (fS->clipLanes) fS->clipLanes->open("");
  fS->warpPicks.clear();
  if (fS->fClipBar) fS->fClipBar->sync();
  if (fS->warpBar()) fS->warpBar()->sync();
  fS->updateRows();
  fS->viewChanged();
}

double AudioBar::zoom(double f) const {
  song::Song* S = fS->song();
  int t, ci;
  if (f >= 1 || !S || !S->findClip(fId, t, ci)) return f;
  const double fit = fS->timelineWidth() * 0.92 / std::max(0.25, S->tracks[t].clips[ci].len);
  const double lo = std::log(fit * 0.22), soft = std::log(fit * 0.55), p = std::log(fS->fV.ppb), d = std::log(f) / 4;
  if (p <= lo + 1e-6) return 1;
  double q = p;
  for (int i = 0; i < 4; ++i) q = std::max(lo, q + d * (q >= soft ? 1 : std::clamp((q - lo) / (soft - lo), 0.0, 1.0)));
  return std::exp(q - p);
}

void AudioBar::sync() {
  if (fId.empty() || fBusy) return;
  song::Song* S = fS->song();
  int t, ci;
  if (!S || !S->findClip(fId, t, ci)) { close(); return; }
  if (fBounceFrom && S->tracks.size() > fBounceFrom) {  // the bounce is there: go on with it (the original is muted now)
    fBounceFrom = 0;
    if (t + 1 < (int)S->tracks.size() && !S->tracks[t + 1].clips.empty() && S->tracks[t].clips[ci].mute) { open(S->tracks[t + 1].clips[0].id); return; }
  }
  fBusy = true;
  const song::Clip& c = S->tracks[t].clips[ci];
  if (fTrack != t) { fTrack = t; fS->updateRows(); fS->viewChanged(); }
  fS->followClip(c.start, c.start + c.len);
  if (fS->clipLanes) fS->clipLanes->songChanged();
  if (fS->fClipBar) fS->fClipBar->sync();
  if (fS->warpBar()) fS->warpBar()->sync();
  fBusy = false;
}

}  // namespace fn::ui
