// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: hands the toolkit test screens (widget gallery, shapes test, materials demo) to AppCore. This file and
// gallery.cpp / materials_demo.cpp are built only into the test programs, the headless check and the browser check build
// (CMake object library fn_testscreens): the app itself has no code that can show them (Ilja, 21 Dec 2026).
#include "core/app_core.h"
#include "core/ui/gallery.h"

namespace {
struct Install {
  Install() { fn::AppCore::testScreens = &fn::ui::buildGallery; }
} gInstall;
}  // namespace
