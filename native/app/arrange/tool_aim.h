// The line and the words of a tool in the hand (core/pointers.h, ToolAim), for the arrangement and the note editor.
#pragma once
#include "core/pointers.h"
#include "core/ui/view.h"

namespace fn::ui {
SkRect toolAimArea(const ToolAim& a, const SkRect& room);  // what drawToolAim paints
void drawToolAim(SkCanvas* c, const Ctx& x, const View* v, const ToolAim& a, const SkRect& room);
}  // namespace fn::ui
