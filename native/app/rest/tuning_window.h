// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Tuning window (tuning_window.cpp), made from an arrangement screen alone, so that tests and lessons open it too.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "rest/rest_util.h"

namespace fn::ui {
class ArrangeScreen;
}
namespace fn::song {
struct Tuning;
}
namespace fn::rest {

// what the menus need from the app's settings; without it (a lesson) there are no own presets
struct TuningKeep {
  std::function<std::string(const char* id)> get;
  std::function<void(const char* id, const std::string&)> set;
  std::function<void(const std::string&)> say;
};
TuningKeep tuningKeep(AppCore& app);
// tuning_menu.cpp: ready-made tunings in groups, your own, concert pitch. after: something was chosen
void addTunings(std::vector<ui::MenuItem>& to, ui::ArrangeScreen* a, const TuningKeep& keep, std::function<void()> after = {});
void addPitches(std::vector<ui::MenuItem>& to, ui::ArrangeScreen* a, const TuningKeep& keep, std::function<void()> after = {});
std::string tunedKey(const song::Tuning& t, int key);     // "C4 = 528 Hz"
fm::Value withNewTuning(AppCore& app, fm::Value song);    // a new song in the tuning picked for new songs
void installTuningMenus(AppCore& app, Reg& C);

struct TuningHooks {
  TuningKeep keep;
  std::function<void()> load, save;                    // the file dialogs
  std::function<void(const std::string&)> say;
};
class TuningWindow : public Sheet {
 public:
  using Sheet::Sheet;
  virtual void changed() = 0;                          // the song changed: Undo, another song
  virtual bool loadFile(const std::string& path) = 0;  // a Scala file
  virtual bool saveFile(const std::string& path) = 0;
};
std::unique_ptr<TuningWindow> tuningWindow(ui::ArrangeScreen* a, TuningHooks h = {});
void openTuning(AppCore& app, const std::string& scalaFile = {});  // with a file: that one is loaded

}  // namespace fn::rest
