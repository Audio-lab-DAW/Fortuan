// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See lv2_view.h: the Mac. The plug-in's window is an NSView.
#import <Cocoa/Cocoa.h>
#include "lv2_view.h"
#include <cmath>

namespace al::lv2 {
std::string viewReady(Ui::Kind) { return ""; }
void* viewPut(Ui::Kind, void* parent, void* widget, int& w, int& h) {
    NSView* v = (__bridge NSView*)widget; NSView* p = (__bridge NSView*)parent;
    if (!v) return nullptr;
    if (p && v != p && ![v isDescendantOf:p]) [p addSubview:v];
    const NSSize s = v.frame.size;
    if (s.width > 1 && s.height > 1) { w = (int)lround(s.width); h = (int)lround(s.height); }
    [v setFrameOrigin:NSZeroPoint];
    v.hidden = NO;
    return nullptr;
}
bool viewSize(Ui::Kind, void*, void* widget, int w, int h) {
    NSView* v = (__bridge NSView*)widget; if (!v) return false;
    [v setFrameSize:NSMakeSize(w, h)];
    return true;
}
void viewTake(Ui::Kind, void*, void* widget) { NSView* v = (__bridge NSView*)widget; [v removeFromSuperview]; }
void viewDrop(Ui::Kind, void*) {}
void viewTurn(Ui::Kind) {}
double viewScale(void*) { return 1; }
}  // namespace al::lv2
