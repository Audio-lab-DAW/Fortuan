// Fortuan Native: the Tool Picker (Ilja, 28 Dec 2026: "hold middle click or any other modifier, and then all your tools appear
// above your cursor in like a circle around it"). What is kept of it: several pickers, each with its own button or key, shape
// and slots, in ONE setting ("picker.sets"). The Tool Bar (left, right and added mouse tools) stays and works beside it.
//   model.h    what is kept, its text, the pickers it comes with
//   layout.h   where every slot stands and what a point means: sums only
//   actions.h  what a slot shows and does
//   control_at.h  which control is under a point, for the Map cable, and pressing it later
//   layer.h    how it is drawn and how it moves
//   picker.h   the gesture: a button goes down, comes up, a flick, a click
//   edit.h     changing its slots right where it stands: drag, the tray, the Map cable, the question
#pragma once
#include <string>
#include <vector>

#include "arrange/mouse_tools.h"
#include "frame/json.h"

namespace fn::picker {

// Slots are counted from the left, clockwise: slot 0 points left, in the half circle and in the circle. So a half circle that
// becomes a circle keeps the direction of every tool, and the hand does not learn again
enum class Shape : uint8_t { Half, Circle, Fan, Grid, Column, Row, Rings, Honey, Compass };
enum class Labels : uint8_t { Mix, Icons, Text, Both };  // Mix: a name only where the picture does not say it
enum class Look : uint8_t { Boxes, Joined };             // every slot a box of its own, or one panel cut into slots

// What a slot does, as a short text. The words of the macro keys (decks/actions.h) and a few more:
//   tool:<id>        a mouse tool                     cmd:<id>     a command of the registry
//   turn:<id>        what a macro dial turns: vol pan master tempo zoom ...
//   knob:<pid>       a knob of the song (song/knobs.h)
//   smart:solo mute arm    the tracks as a second picker (how: which track)
//   smart:track part snap color    choices as a second picker; color = the selected track's
//   smart:last       the tool before this one         picker:<id>  another picker, at the same place
//   bar: spot: ui:   a button that has no command, pressed where it stands (picker/control_at.h)
struct Slot {
  std::string id;     // "" = empty
  std::string label;  // the user's own name, "" = its usual one
  std::string icon;   // a picture of core/ui/menu_icons.h by name, "" = its usual one
  std::string how;    // "" = the first of hows(): "choose", "this:<track id>", "selected", "slide", "reset", "next", "held"
  bool empty() const { return id.empty(); }
  bool operator==(const Slot&) const = default;
};

struct Picker {
  std::string id;    // "tools"; stays when the name changes, so that a slot can open it
  std::string name;  // "Tools"
  ui::MouseTrigger on = noTrigger();
  Shape shape = Shape::Half;
  Labels labels = Labels::Mix;
  Look look = Look::Joined;
  float size = 1;    // 0.75 .. 1.6
  double delay = 0;  // seconds until it is drawn; the flick works from the first moment
  std::vector<Slot> slots;

  static ui::MouseTrigger noTrigger() { return {0, -1}; }
  bool hasTrigger() const { return on.button >= 0; }
  bool operator==(const Picker&) const = default;
};

struct Sets {
  std::vector<Picker> all;
  const Picker* find(const std::string& id) const;
  bool operator==(const Sets&) const = default;
};

constexpr const char* kPref = "picker.sets";    // the pickers
constexpr const char* kWheel = "picker.wheel";  // the middle button moved at once: "picker" or "move" (the view goes along)
constexpr int kMostSlots = 40, kMostPickers = 12;

struct ShapeInfo {
  Shape shape;
  const char *id, *name;
  int usual;  // slots a new one has
  int first;  // as many fit in its first ring, row or column
};
const std::vector<ShapeInfo>& shapes();
const ShapeInfo& shapeInfo(Shape s);

Sets defaults();
// Another shape: every slot keeps its place in the list. Going to a bigger one adds empty places up to its usual number, going to
// a smaller one takes empty places off the end, never a slot that does something
void setShape(Picker& p, Shape s);
std::string newId(const Sets& s);  // an id no picker has

frame::Json toJson(const Sets& s);
// Never fails: what it does not know becomes the usual value, a slot of a newer version is kept as it is, and text that is no
// list of pickers at all gives the pickers the app comes with
Sets fromJson(const frame::Json& j);

}  // namespace fn::picker
