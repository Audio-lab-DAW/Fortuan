// Fortuan Native: how a singer of a Vocal is named and coloured, the same in the Vocal window and in the Mixer.
#pragma once
#include <string>

#include "core/ui/theme.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRect.h"

namespace fn::vocal {
const char* singerName(const std::string& kind);                     // "Lead", "Double", "Higher" ...
SkColor singerColor(const ui::Theme& t, const std::string& kind);
void micIcon(SkCanvas* c, const SkRect& r, SkColor col);
}  // namespace fn::vocal
