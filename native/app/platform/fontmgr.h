// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 3): the platform's system font manager (Core Text, DirectWrite, fontconfig). In the
// browser build (Emscripten) there are no system fonts: the fonts bundled into the page (/fonts) are used instead.
#pragma once
#include <string>

#include "include/core/SkFontMgr.h"

namespace fn {
sk_sp<SkFontMgr> makeSystemFontMgr();
void setFontDir(const std::string& dir);  // browser/WASM builds only: where the bundled .ttf/.otf files are (default /fonts)
}  // namespace fn
