// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what is new in a version (Ilja, 28 Dec 2026): the lines of native/app/res/update-notes.txt and the list the
// update window makes of them. The big changes stand on top as cards with a picture, the others as names in three
// columns, New, Better and Fixed (Ilja's pick, 28 Dec 2026: WY1 LO1 BI1 SM2 KI3 SE3 AU2), each with its first sentence (31 Dec
// 2026); what else there is to say comes under the pointer. Lines for another system stay out. How a line is written: docs/design/change-notes.md.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/ui/widgets.h"

namespace fn::frame {

struct NoteLine {
  enum Kind { Plain, New, Better, Fixed };
  std::string version, text;  // "1.787", the whole line in plain words, without its sign
  Kind kind = Plain;          // Plain = a line from before 1.863, without a sign
  bool big = false;
  std::string area, title, detail;
  std::string system;  // "Windows", "Mac", "Linux" or "Fortuan OS": only those see it; "" = everybody
};
std::vector<NoteLine> parseUpdateNotes(const std::string& text);  // newest version first
std::string embeddedUpdateNotes();                                // native/app/res/update-notes.txt as compiled in
// only the lines newer than `since` and no newer than `upTo` (either may be empty: no limit)
std::vector<NoteLine> notesBetween(const std::vector<NoteLine>& all, const std::string& since, const std::string& upTo);

bool forThisSystem(const NoteLine& n);
std::vector<NoteLine> forThisSystem(const std::vector<NoteLine>& all);

// what the list shows, in its order: in each column the part of the app with the most new things first, its lines together
struct ChangeOrder {
  std::vector<const NoteLine*> big, added, better, fixed, plain;  // plain = lines without a sign
};
ChangeOrder orderChanges(const std::vector<NoteLine>& lines);

// How a big change works (native/app/res/update-guides.txt, Ilja 28 Dec 2026: "explains new features, how they work and what
// changed, with simple visuals"): 2 to 4 steps, each a sign for what the hand does and a few words. Every big change has
// one, tools/native-app/check_notes.py fails without it.
struct ChangeGuide {
  std::string title;  // the note's name, without its full stop
  std::string show;   // what "Show me" runs: a command, or "settings:<tab>" ("" = no button)
  std::vector<std::pair<std::string, std::string>> steps;  // sign, words
};
std::vector<ChangeGuide> parseUpdateGuides(const std::string& text);
const ChangeGuide* guideFor(const std::string& title);  // of the guides compiled in
std::function<void(const std::string&)>& changeRunner();  // runs a guide's "Show me"

void fillChanges(ui::View* into, std::vector<NoteLine> lines);           // clears `into` first
// The first page of the news (Ilja, 31 Dec 2026: calm, like the About page): the big changes alone, two beside each other, no
// boxes. `open` is called with the one that was pressed; its steps stand on their own page (fillFeature).
void fillHighlights(ui::View* into, const std::vector<NoteLine>& lines, std::function<void(const NoteLine&)> open);
void fillFeature(ui::View* into, const NoteLine& n);  // one big change with all its words and steps
void addEarlier(ui::View* into, const std::vector<NoteLine>& all, const std::string& before);  // a folded line per older version

// a small tick box and faint words, without a button's box; both get clear under the pointer
class QuietButton : public ui::Button {
 public:
  QuietButton(std::string text, std::function<void()> onClick);
  void setTicked(bool on) { if (on != fTicked) { fTicked = on; invalidate(); } }
  bool ticked() const { return fTicked; }
  void paint(SkCanvas*, const ui::Ctx&) override;
  void hoverChanged() override;

 private:
  bool fTicked = false;
};

}  // namespace fn::frame
