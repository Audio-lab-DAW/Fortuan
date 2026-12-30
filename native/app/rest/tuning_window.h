// Fortuan Native: the Tuning window (tuning_window.cpp), made from an arrangement screen alone, so that tests and lessons open it too.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "rest/rest_util.h"

namespace fn::ui {
class ArrangeScreen;
}
namespace fn::rest {

struct TuningHooks {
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
