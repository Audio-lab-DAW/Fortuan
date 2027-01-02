// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the setup asks (Ilja's picks, 28 Dec 2026: docs/native-ui/setup.md). Every question is a setting the app
// has anyway: an option is the values it writes, so an answer and a change in Settings are the same thing. New question = a row
// in items.cpp and a drawing in pics.inc.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/ui/theme.h"
#include "frame/json.h"

class SkCanvas;

namespace fn {
class AppCore;
class TextKit;
}

namespace fn::setup {

struct Option {
  std::string value, label;
  std::vector<std::pair<std::string, frame::Json>> writes;  // settings and what they become; empty for an item with its own way
};

struct Item {
  std::string id, name;
  std::vector<Option> options;  // the first ones stand side by side, the others behind "All…" (`shown`)
  std::string def;              // the option of a new app
  std::string later;            // where it is changed afterwards, in words
  std::string spot;             // and the button that does it (ArrangeScreen::findControl); "" = the Settings button
  std::string when;             // only while another item has that answer: "tools=half"
  int shown = 9;
};

struct Chapter { std::string id, name; std::vector<std::string> items; };

struct Step {
  std::string id, name, ask, group;
  std::vector<std::string> items;
  std::vector<std::string> more;  // chapters behind "More"
};

struct Group { std::string id, name; };

const std::vector<Step>& steps();
const std::vector<Chapter>& chapterList();  // what "More choices" opens, a group at a time
const std::vector<Group>& groups();  // You, Song, Sound: what "Set up again" keeps or puts back
const Item& item(const std::string& id);
bool counts(AppCore& app, const Item& i);                // its `when` is met
std::vector<Option> optionsOf(AppCore& app, const Item& i);  // with what only the running app knows (sound cards)
std::string valueOf(AppCore& app, const Item& i);        // "" = none of its options: the user's own
std::string labelOf(AppCore& app, const Item& i, const std::string& value);
void choose(AppCore& app, const Item& i, const std::string& value);
void putBack(AppCore& app, const Item& i);               // its settings as in a new app
bool changed(AppCore& app, const Item& i);
std::string defOf(const Item& i);                        // its answer in a new app, for this mouse or trackpad
std::vector<std::string> moreOf(AppCore& app, const Step& s);        // items behind "More"
std::vector<std::string> itemsOf(const std::string& group);          // every item of a group
std::vector<std::string> differing(AppCore& app);    // the items that are not as in a new app, in the order of the groups
std::string lookOf(const std::string& program);          // the theme that goes with a program's shortcuts, "" = none

// the small drawing of an option, 32 x 22 points at k = 1 in the middle of (cx, cy)
bool hasPic(const std::string& item, const std::string& value);
void drawPic(SkCanvas* c, const ui::Theme& t, const TextKit& text, const std::string& item, const std::string& value, float cx, float cy, SkColor ink, float k = 1);

}  // namespace fn::setup
