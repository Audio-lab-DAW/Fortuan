// The About window's parts that live in their own files (frame/about.cpp).
#pragma once
#include <string>
#include <vector>

#include "core/ui/anim.h"
#include "core/ui/view.h"
#include "frame/panels.h"

namespace fn::frame {

// one of the window's sides: it fades in when it comes
class Side : public ui::View {
 public:
  bool hitSelf(SkPoint) const override { return false; }
  void come() { setHidden(false); alpha = ui::Tween::instant ? 1 : 0; fT0 = -1; if (!ui::Tween::instant) animate(); }
  bool tick(double now) override {
    if (fT0 < 0) { fT0 = now; fIn.start(0, 1, now, 0.18); }
    alpha = fIn.at(now);
    invalidate();
    return fIn.running(now);
  }

 private:
  ui::Tween fIn;
  double fT0 = -1;
};

// "How it works": the framework map (docs/framework-map/map.json, compiled in), drawn still. Its size in points on a full window:
constexpr float kMapW = 1040, kMapH = 660;

struct MapSide : Side {
  virtual void layoutMap(float u) = 0;  // places the parts, u = the window's scale
};
MapSide* addAboutMap(ui::View& parent, const AboutInfo& info);

}  // namespace fn::frame
