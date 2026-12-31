// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the logo, drawn live (docs/brand/README.md): the cartouche, a solid pill with a wave cut out of it and an
// end line on its right. The wave doubles its pitch at each third and gets quieter as it rises. With `dots` it is the
// version for inside the software: four dots, two dots and one gold dot under the cartouche.
// One function for every place that shows the logo (the Settings button, the update window, About …), so that they all
// draw the same thing. Its measures are those of tools/native-app/make_logo.py: ONE line width for the wave and the end
// line (Ilja, 30 Dec 2026), and the end line is always gold (31 Dec 2026). It keeps Ilja's rule: centred by eye, the pair
// of dots sits exactly on the middle line and the cartouche with its end line a little to the left of it.
#pragma once
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPath.h"
#include "include/core/SkRect.h"

namespace fn::ui {

struct LogoLook {
  SkColor pill = 0xfff4f6ff;  // the pill
  SkColor bar = 0xfff5c84c;   // the end line: always gold, see logoGold
  SkColor cut = 0xff17191c;   // the wave: the colour of what the logo stands on
  bool punch = false;         // the wave is cut through instead (clears what is there: draw into a layer of your own)
  SkColor dot = 0xfff4f6ff;   // the four and the two dots
  SkColor one = 0xfff5c84c;   // the single dot
  bool dots = false;          // four, two, one under the cartouche
  float drawn = 1;            // how much of the wave is drawn, from its left end (0 to 1)
  float run = 0;              // the wave runs like sound instead of standing (0 to 1), and how far it has run
  float phase = 0;
  // the logo on its way to the version Ilja kept for later (0 = the logo, 1 = that one): the pill opens to an outline and
  // the wave turns gold, as tall at its end as at its start; `phase` moves that wave along. Its curve is wave() in
  // fortuan_logo.cpp, the one place for every part of the app that morphs
  float other = 0;
  SkColor otherWave = 0xfff5c84c;  // colour: the logo's gold, the same in every theme
  float barOut = 0;           // the end line moved out to the right, in the logo's own units (the pill is 642 wide)
  float room = 0;             // room kept on the right for barOut, so that the logo's size does not change while it moves
  float scale = 1;            // times the size that fits
  float unit = 0;             // above 0: points per logo unit (the pill is 390 tall) instead of the size that fits
  float line = 32.5f;         // how thick the wave and the end line are, both the same (the pill's height / 12); small pictures take more (42)
  float mid = 474;            // the logo's x that sits on the middle of the box (474 = by eye; 499 = pill and line measured)
};

// the end line's gold on this surface: deep on a light one, so that it can be read there
SkColor logoGold(SkColor surface);

// the page's colours for a dark surface (pageC), `cut` = that surface
LogoLook logoLook(SkColor surface, bool dots = false);

// draws the logo as large as fits into `box`, around the box's centre
void drawFortuanLogo(SkCanvas* c, const SkRect& box, const LogoLook& look);

// the wave alone, in the logo's own units (the pill: 131 to 773 across, 317 to 707 down). `run`, `phase` and `other` as above;
// the Settings button turns its wave into the kept one without opening the pill
SkPath logoWave(float run, float phase, float other);

}  // namespace fn::ui
