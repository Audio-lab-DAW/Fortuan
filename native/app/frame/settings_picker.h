// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Settings > Shortcuts > Tool Picker (picker/picker.h). One picture for each picker, as it opens, and under them
// what can be set for the chosen one: its button or key (pressed on the field), its shape, names, look and size as small drawings.
// The slots are changed where the picker opens (picker/edit.h), by "Edit slots", not in a list here.
#pragma once
#include <functional>
#include <string>

#include "core/ui/view.h"
#include "frame/settings.h"

namespace fn::frame {

std::function<void()> addPickerPage(ui::View* page, Prefs& p);  // call the answer once the page stands in a window
// Settings, open on that page
ui::View* openPickerSettings(ui::Window& w, Prefs& p, std::function<void(const std::string&)> run = {});

// for tests, window points: a picker's picture ("" = the +), one drawing of a choice ("shape" "grid")
SkRect pickerCardRect(ui::View* page, const std::string& id);
SkRect pickerChoiceRect(ui::View* page, const std::string& of, const std::string& value);
std::string& pickerChosen();  // the picker the page shows, by id

}  // namespace fn::frame
