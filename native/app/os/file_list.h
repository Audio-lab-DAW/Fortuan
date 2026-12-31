// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: one side of the Files window, and the list in the windows that open and save (ask.h).
// The places as a row of buttons, the folder's way, what lies in it, and the room that is left. A folder is read on a thread
// of its own, so a slow drive never holds the picture.
#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/ui/face_button.h"
#include "core/ui/widgets.h"
#include "os/os.h"

namespace fn::os {

struct Item {
  Kind kind = Kind::Other;
  std::string name, path;
  uint64_t size = 0;
  int64_t at = 0;
};
std::vector<Item> itemsOf(const std::string& dir, bool& ok);  // folders first, no hidden ones

class FileList;
struct ListHost {
  Drives* drives = nullptr;
  std::function<void(const Item&)> open;                    // a double click on what is no folder
  std::function<void(const Item&)> chosen;                  // one thing is selected
  std::function<void(FileList*, SkPoint at)> menu;          // right-click
  std::function<void(FileList* from, int phase, SkPoint win)> drag;  // 1 it moves, 2 let go, 3 given up
  std::function<void(const Drive&)> eject;
  std::function<void()> moved;                              // another folder is open
  std::function<bool(const Item&)> wanted;                  // false = drawn grey: this window can't use it
};

class FileList : public ui::View {
 public:
  enum Side { Here, Drives_, Both };                        // which places its row offers
  FileList(ListHost h, Side side, float w, float listH, bool many);
  ~FileList() override;
  void go(const std::string& dir);                          // "" = no place (no drive is there)
  void again();                                             // the folder is read again; the selection stays where it can
  void places();                                            // the row of places again: a drive came or went
  const std::string& dir() const { return fDir; }
  bool canWrite() const;
  const std::vector<Item>& items() const { return fItems; }
  std::vector<Item> picked() const;
  void pick(const std::string& path);                       // selects it once it is there
  void clearPick();
  void up();
  bool atPlace() const { return fDir == fPlace; }
  SkRect listRect() const;                                  // window points: where something can be let go
  void setDrop(bool on);                                    // a frame around it while something hangs over it
  std::string describe() const override { return fSide == Here ? "this system" : "drive"; }

 private:
  class Rows;
  friend class Rows;
  void read();
  void words();
  ListHost fH;
  Side fSide;
  bool fMany;
  float fListH;
  std::string fDir, fPlace, fWant;
  std::vector<Item> fItems;
  std::set<std::string> fPick;
  bool fOk = true, fReading = false;
  ui::View* fRow = nullptr;
  ui::FaceButton *fUp = nullptr, *fEject = nullptr;
  ui::Label *fWay = nullptr, *fRoom = nullptr;
  ui::ScrollView* fScroll = nullptr;
  Rows* fRows = nullptr;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  int fAsk = 0;
};

}  // namespace fn::os
