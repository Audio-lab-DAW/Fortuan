// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the CPU meter of a device (mixer/device_load.h says what it knows): a sign and a number in the dark box of the
// corner, left of Mix and Gain, and the card of its right click: the last 30 seconds, the numbers, the heaviest devices of the song
// and what helps. The card of a plug-in's window is the same one.
#pragma once

#include "core/ui/widgets.h"
#include "mixer/device_load.h"

namespace fn::dev {

class LoadMeter : public ui::View {
 public:
  static constexpr float kW = 54;
  LoadMeter();
  void set(const ui::DeviceLoad& l);  // draws only when it looks different
  const ui::DeviceLoad& load() const { return fL; }
  std::function<void()> onOpen;       // a click or a right-click
  std::string shown() const;          // tests: what stands beside the sign
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override { invalidate(); }
  std::string hintAt(SkPoint) const override;
  std::string describe() const override { return "device cpu"; }

 private:
  ui::DeviceLoad fL;
};

class LoadCard : public ui::Box {
 public:
  struct Heavy { std::string name, where; double pct = 0; bool here = false; std::function<void()> go; };
  struct Host {
    std::string name;
    std::function<ui::DeviceLoad()> load;
    std::function<const ui::LoadBook::Trace*()> trace;
    std::function<bool(double*)> since;
    std::function<std::string()> delay;
    std::function<std::vector<Heavy>()> heaviest;
    struct Fix { std::string id, text, tip; std::function<void()> run; };
    std::function<std::vector<Fix>()> fixes;
  };
  explicit LoadCard(Host h);
  static LoadCard* open(ui::Window& w, Host h, SkRect from);  // over `from` (window points), or under it where there is no room
  void sync();                                                // new numbers
  ui::Button* button(const std::string& id) const;
  const std::string& says() const { return fSays->text(); }
  std::string describe() const override { return "device cpu card"; }

 private:
  class Graph;
  class Row;
  Host fH;
  std::vector<Host::Fix> fFixes;
  ui::Label *fWord = nullptr, *fSays = nullptr, *fSince = nullptr, *fNum[4] = {};
  Graph* fGraph = nullptr;
  std::vector<Row*> fRows;
  ui::View *fActs = nullptr, *fList = nullptr;
  std::vector<std::pair<std::string, ui::Button*>> fButtons;
};

}  // namespace fn::dev
