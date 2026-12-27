// Fortuan OS: DIM (Ilja, 27 Dec 2026: "very visible", with red, "you need to be able to find and press it quickly"). It dims in the
// moment it is pressed down; switching it off waits for the whole click, and the sound then fades up (programs/fortuan-eq.h).
#pragma once
#include <functional>

#include "core/ui/widgets.h"

namespace fn::os {

class DimButton : public ui::Button {
 public:
  explicit DimButton(std::function<void(bool on)> set, bool big);
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  std::string describe() const override { return fBig ? "DIM" : "DIM at top"; }

 private:
  std::function<void(bool)> fSet;
  bool fBig, fJust = false;
};

}  // namespace fn::os
