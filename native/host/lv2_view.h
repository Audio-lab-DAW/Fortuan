// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What each system needs to put an LV2 plug-in's own window into Fortuan's (lv2_view.cpp, lv2_view_mac.mm on the Mac).
#pragma once
#include "lv2_world.h"
#include <string>

namespace al::lv2 {
// before a window of this kind is made: "" or why it can not be
std::string viewReady(Ui::Kind k);
// the window's widget into the parent; w and h: its size, when it says one. Returns what viewDrop and viewSize take (null: nothing to keep)
void* viewPut(Ui::Kind k, void* parent, void* widget, int& w, int& h);
bool viewSize(Ui::Kind k, void* kept, void* widget, int w, int h);
void viewTake(Ui::Kind k, void* kept, void* widget);   // before the plug-in ends its window
void viewDrop(Ui::Kind k, void* kept);                  // after it
void viewTurn(Ui::Kind k);                              // some 30 times a second while one is open
double viewScale(void* parent);                         // Windows: the screen's; 1 elsewhere
}  // namespace al::lv2
