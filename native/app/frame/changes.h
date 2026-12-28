// Fortuan Native: what is new in a version (Ilja, 28 Dec 2026): the lines of native/app/res/update-notes.txt and the list the
// update window makes of them. The big changes stand on top as cards with a picture, the others as short names under the part
// of the app they belong to, the repairs folded into one line. How a line is written: docs/design/change-notes.md.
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
};
std::vector<NoteLine> parseUpdateNotes(const std::string& text);  // newest version first
std::string embeddedUpdateNotes();                                // native/app/res/update-notes.txt as compiled in
// only the lines newer than `since` and no newer than `upTo` (either may be empty: no limit)
std::vector<NoteLine> notesBetween(const std::vector<NoteLine>& all, const std::string& since, const std::string& upTo);

struct ChangeGroup {
  std::string area;
  std::vector<const NoteLine*> lines;
};
// what the list shows, in its order: the part with the most new things first, new before better
struct ChangeOrder {
  std::vector<const NoteLine*> big;
  std::vector<ChangeGroup> groups;
  std::vector<const NoteLine*> fixed;
};
ChangeOrder orderChanges(const std::vector<NoteLine>& lines);

void fillChanges(ui::View* into, std::vector<NoteLine> lines);           // clears `into` first
void addEarlier(ui::View* into, const std::vector<NoteLine>& all, const std::string& before);  // a folded line per older version

// a button without a box: faint words that get clear under the pointer
class QuietButton : public ui::Button {
 public:
  QuietButton(std::string text, std::function<void()> onClick);
  void paint(SkCanvas*, const ui::Ctx&) override {}
  void hoverChanged() override;
};

}  // namespace fn::frame
