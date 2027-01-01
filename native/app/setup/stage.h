// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the moving picture at the top of a question (Ilja, 31 Dec 2026): what the pointed or chosen answer does,
// drawn large with its parts named. Hovering plays it here; the app itself changes only on a click.
#pragma once
#include <string>

#include "core/ui/anim.h"
#include "core/ui/view.h"
#include "setup/items.h"

namespace fn::setup {

class Stage : public ui::View {
 public:
  static constexpr float kHigh = 164;
  explicit Stage(AppCore& app);
  void show(const std::string& item, const std::string& value);  // plays from what it shows now to this
  const std::string& item() const { return fItem; }
  const std::string& value() const { return fValue; }
  bool tick(double now) override;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool hitSelf(SkPoint) const override { return false; }
  std::string describe() const override { return "preview " + fItem; }

 private:
  void draw(SkCanvas* c, const ui::Ctx& x, float p) const;
  AppCore& fApp;
  std::string fItem, fValue, fFrom;
  ui::Glide fPlay;  // 0 = as it was, 1 = as the answer makes it
  float fP = 1;
};

}  // namespace fn::setup
