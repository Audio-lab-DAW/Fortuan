// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "devices/plug_down.h"

#include "yoga/Yoga.h"

#include "core/ui/flat.h"
#include "core/ui/materials.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"

namespace fn::dev {
using namespace ui;

PlugCover::PlugCover(std::string name, std::function<PlugDown()> down, std::function<void()> again) : fName(std::move(name)), fDown(std::move(down)) {
  YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
  clips = true;
  padding(8).gap(6).justify(1).alignItems(1);
  fHead = add<Label>("", 2, Label::Ink, 600);
  fHead->center().lines(2);
  fLine = add<Label>("", 1, Label::Lab);
  fLine->center().lines(2);
  fAgain = add<Button>("Load Again", std::move(again));
  refresh();
}

void PlugCover::refresh() {
  const PlugDown d = fDown ? fDown() : PlugDown{};
  fHead->setText(d.state == PlugDown::Loading ? fName + " is loading again" : fName + " stopped");
  fLine->setText(d.state == PlugDown::Off && d.times > 1 ? "Stopped " + std::to_string(d.times) + " times in 30 days" : "Everything else plays on");
  fAgain->setHidden(d.state != PlugDown::Off);
  relayout();
  invalidate();
}

void PlugCover::paint(SkCanvas* c, const Ctx& x) {
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(mix(x.th.mut, x.th.bg, 0.34f));
  c->drawRRect(cornered(bounds(), 6), p);
}

}  // namespace fn::dev
