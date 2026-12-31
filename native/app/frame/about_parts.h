// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The About window's parts that live in their own files (frame/about.cpp).
#pragma once
#include <functional>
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
  virtual void come() { setHidden(false); alpha = ui::Tween::instant ? 1 : 0; fT0 = -1; if (!ui::Tween::instant) animate(); }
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

// "How it works": the framework map (docs/framework-map/map.json, compiled in). It moves in three ways (about_map.cpp)
// and is still between them. Its size in points on a full window:
constexpr float kMapW = 1040, kMapH = 660;

struct MapSide : Side {
  virtual void layoutMap(float u) = 0;  // places the parts, u = the window's scale
};
MapSide* addAboutMap(ui::View& parent, const AboutInfo& info);
SkColor mapInk(const ui::Theme& t, const std::string& kind);  // the map's colours: notes, sound, song, screen, work, net

// one of the first side's pictures with its name and a line about it (about_pics.cpp)
constexpr float kPicW = 104, kPicH = 78;
struct PicView : ui::View {
  float u = 1;
  virtual void open() = 0;  // the window opened: it does once what it is about
};
PicView* addAboutPic(ui::View& parent, int order, const std::string& id, std::string name, std::string what, std::function<void()> press);

}  // namespace fn::frame
