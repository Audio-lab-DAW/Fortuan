// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how something that is planned but not built yet looks, the same everywhere: a dashed line around it, a little
// grey, and the word "Soon" at its right end. It cannot be clicked, dragged or picked with the keys. Where it is used and when
// something may get it: docs/native-ui/soon.md.
#pragma once
#include <string>

#include "core/ui/view.h"

namespace fn::ui {

inline constexpr const char* kSoon = "Soon";
inline constexpr float kSoonPicture = 0.45f;  // how strongly its picture is drawn

void drawSoonLine(SkCanvas* c, const Theme& t, const SkRect& r, float radius);
float drawSoonWord(SkCanvas* c, const Ctx& x, float right, float cy);  // returns the room it takes, with a gap before it

// a row of a window: a name, a line about it
class SoonRow : public View {
 public:
  SoonRow(const std::string& name, const std::string& what);
  void paint(SkCanvas* c, const Ctx& x) override;
  std::string describe() const override { return fName + " (soon)"; }

 private:
  std::string fName;
};

}  // namespace fn::ui
