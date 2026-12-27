// Fortuan Native: an audio clip opened in place (task AED, a double-click): the arrangement zooms to the clip, its track grows and
// the clip loops. This holds the view; what is on the clip and under it are its lanes (rest/clip_lanes) and the one bar of its
// editor (ModeBar, rest/clip_modes). Only the bar's X or Escape leaves; the view and the loop go back.
#pragma once
#include <string>

#include "arrange/arrange.h"

namespace fn::ui {

class AudioBar : public View {
 public:
  explicit AudioBar(ArrangeScreen* s);
  bool open(const std::string& clipId);  // or go on to another clip
  void close();
  void sync();   // the song or the clip changed
  const std::string& clipId() const { return fId; }  // "" = closed
  int track() const { return fId.empty() ? -1 : fTrack; }
  float rowH() const { return std::max(24.f, std::round(fRatio * fS->view().rowH * fS->view().scale / fSaved.scale)); }  // the clip's track: keeps its share when the tracks zoom
  double zoom(double f) const;           // zooming out slows down and stops a little beyond the fit
  void bounces();                        // Bounce in place was pressed: the editor goes on to the new clip

 private:
  void fit();
  ArrangeScreen* fS;
  std::string fId;
  int fTrack = -1;
  size_t fBounceFrom = 0;  // how many tracks there were then
  float fRatio = 1;
  ArrView fSaved;
  bool fBusy = false;
};

}  // namespace fn::ui
