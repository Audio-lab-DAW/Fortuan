// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a picture of Fortuan's own window for the feedback (Ilja, 28 Dec 2026: "press on a button that's called
// screenshot, and then you can draw a box, like a selection, like on Mac"). Only what Fortuan draws itself: the system is not
// asked, so it needs no right to record the screen, and other programs and the windows of plug-ins are not in it.
#pragma once
#include <functional>
#include <string>

#include "include/core/SkBitmap.h"

namespace fn::ui {
class Window;
}

namespace fn::feedback {

// The window stands still and grows dim; the box that is drawn stays bright and has handles. "Take screenshot" (or Enter)
// takes it, without a box all of the window; Escape none (an empty bitmap). Pixels as the screen has them. Whatever should not
// be in the picture is closed before.
void pickScreenshot(ui::Window& w, std::function<void(SkBitmap)> done);

// JPEG as the server takes it: small enough, and still easy to read. "" = it did not work
std::string jpegOf(const SkBitmap& b);

}  // namespace fn::feedback
