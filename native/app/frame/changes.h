// Fortuan Native: what is new in a version (Ilja, 28 Dec 2026): the lines of native/app/res/update-notes.txt and the list the
// update window makes of them. The big changes stand on top as cards with a picture, the others as short names in three
// columns, New, Better and Fixed; the sentence about one comes under the pointer (Ilja's pick, 28 Dec 2026: WY1 LO1 BI1 SM2 KI3
// SE3 AU2). How a line is written: docs/design/change-notes.md.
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

// what the list shows, in its order: in each column the part of the app with the most new things first, its lines together
struct ChangeOrder {
  std::vector<const NoteLine*> big, added, better, fixed, plain;  // plain = lines without a sign
};
ChangeOrder orderChanges(const std::vector<NoteLine>& lines);

void fillChanges(ui::View* into, std::vector<NoteLine> lines);           // clears `into` first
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
