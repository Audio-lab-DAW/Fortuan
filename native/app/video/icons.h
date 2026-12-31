// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the pictures of music to film (docs/native-ui/video.md): steps, kinds of moments, kinds of sounds. Line drawings
// in a 24 x 24 box, made once into paths.
#pragma once
#include "include/core/SkColor.h"
#include "include/core/SkRect.h"
#include "video/score.h"
#include "video/scorer.h"

class SkCanvas;

namespace fn::video {

enum class Pic { Scissors, Tap, Eye, Lock, Plus, Riser, Curve, Tick, Bin, Film };
void drawIcon(SkCanvas* c, Step s, const SkRect& r, SkColor ink);
void drawIcon(SkCanvas* c, Kind k, const SkRect& r, SkColor ink);
void drawIcon(SkCanvas* c, Sound s, const SkRect& r, SkColor ink);
void drawIcon(SkCanvas* c, Pic p, const SkRect& r, SkColor ink);

}  // namespace fn::video
