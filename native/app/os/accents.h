// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: a letter held in a text field offers its relatives, e: é è ê ë, as on a Mac (Ilja's pick KB2, 27 Dec 2026). Only
// where text is typed: everywhere else held keys play notes. The number under one, the arrows with Enter, or a click takes it.
#pragma once
#include <string>
#include <vector>

#include "core/ui/view.h"

namespace fn::os {

const std::vector<std::string>& relatives(const std::string& letter);  // empty = the key repeats as ever

class Accents {
 public:
  explicit Accents(ui::Window& w) : fW(w) {}
  ~Accents() { close(); }
  bool key(const KeyEvent& e);           // before the app: true = used up
  bool text(const std::string& typed);   // the same; comes after its key
  void take(size_t i);
  bool open() const { return fBar && fW.hasLayer(fBar); }
  void close();

 private:
  void show(const std::string& letter);
  ui::Window& fW;
  ui::View *fBar = nullptr, *fField = nullptr;
  std::vector<std::string> fList;
  int fAt = -1;
  bool fHeld = false, fSwallow = false;
};

}  // namespace fn::os
