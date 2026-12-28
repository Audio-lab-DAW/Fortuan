// Fortuan Native: the Tool Picker, how it is drawn and how it moves. One layer over the whole window that takes no pointer
// of its own: the gesture (picker/picker.h) tells it what is pointed at. Hits count from where things end up, never from where
// a motion has them. It asks for frames only while a spring moves, and redraws only the slots that change.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/ui/anim.h"
#include "core/ui/view.h"
#include "picker/actions.h"
#include "picker/layout.h"

namespace fn::picker {

// Every number of the look in one place (points, seconds)
struct Style {
  Metrics place;
  // slots, in the middle size
  float side = 44, icon = 18, text = 10.5f;
  float low = 28;                             // a slot of names alone, a row of a column
  float mostText = 92;
  float corner = 3;
  float mark = 5;                             // the corner mark of a slot that opens more
  float compass = 0.72f;                      // the slots between its four main ones
  float held = 0.09f;                         // the tool in the hand: its slot so much lighter
  // the name beside the pointed slot
  float tagH = 18, tagText = 11, tagPad = 6, tagGap = 7;
  // the second picker
  float listMin = 134, listMost = 280, listRow = 24, listHead = 28, listBar = 3, listGap = 9, swatch = 24;
  float edge = 24, run = 420;                 // held at its end it scrolls: how close, points a second
  // the slide
  float slideW = 46, slideH = 150;
  // motion: a spring's response in seconds and its damping
  float from = 0.6f, scaleFrom = 0.85f, bright = 1.8f;  // where the slots come from; how fast they are seen
  float open = 0.18f, openDamp = 0.86f, light = 0.11f, second = 0.16f;
  double pick = 0.11, others = 0.075, gone = 0.08;
  float shrink = 0.45f;                       // the picked slot on its way into the pointer
  float aside = 0.6f;                        // the first picker while the second one is open
  double twitch = 0.15;                       // a press shorter than this, moved less than a flick, is a tap
};
const Style& style();

float widthOf(const TextKit& t, const std::string& s, float size);
std::string fitted(const TextKit& t, const std::string& s, float size, float room);  // with … where it has no room

// One picker laid out: what the layer draws, and the picture of a picker in the settings
struct Board {
  Picker p;
  std::vector<Face> faces;
  std::vector<Kind> kinds;
  Layout L;

  struct Pose {
    float open = 1;                // 0 .. 1
    int hover = -1;
    const std::vector<float>* heat = nullptr;  // how lit each slot is, 0 .. 1; null: the hover, at once
    int only = -1, but = -1;       // one slot alone; all but one
    int sel = -1;                  // the slot that is worked on: a line around it
    bool marks = true;             // the arrows, corners and lamps
    bool hub = true;               // the dot in the middle
  };
  Board() = default;
  Board(const Picker& p, Actions& a, const ui::Theme& th, const TextKit& text, SkPoint at, SkSize room);
  void refresh(Actions& a, const TextKit& text);  // what is on changed: the slots stay where they are
  bool named(int i) const;         // its name stands on it
  void paint(SkCanvas* c, const ui::Ctx& x, const Pose& pose) const;
  // the name of a slot that does not say it, with what it is now and its key: beside it, over no other slot
  void tag(SkCanvas* c, const ui::Ctx& x, int i) const;
  SkRect tagRect(int i) const { return i >= 0 && i < (int)tags.size() ? tags[(size_t)i] : SkRect::MakeEmpty(); }
  SkRect area(int i) const { return L.area(i).makeOutset(3, 3); }
  // a place for something of this size next to a slot: on its way out, over no slot, on the screen. `without`: what else to keep clear of
  SkRect beside(int i, SkSize z, float gap = 7, const SkRect& without = SkRect::MakeEmpty()) const;

 private:
  std::vector<SkRect> tags;
  SkSize fRoom{0, 0};
  void slot(SkCanvas* c, const ui::Ctx& x, int i, const Pose& pose, float heat) const;
};

void drawShape(SkCanvas* c, const SkRect& r, Shape s, bool joined, SkColor col);  // a small drawing of a shape (settings)

// The second picker
struct ListBox {
  static constexpr int kNone = -1, kClear = -2;
  List list;
  int slot = -1;
  SkRect r = SkRect::MakeEmpty(), from = SkRect::MakeEmpty();  // the panel; what it stands beside
  float scroll = 0, most = 0;
  bool left = false;  // it stands to the left of its slot
  void build(List l, int slot, SkRect from, bool leftward, const ui::Theme& th, const TextKit& text, SkSize room);
  SkRect rows() const;
  SkRect row(int i) const;
  SkRect clear() const;
  int at(SkPoint p) const;        // a row, kClear, kNone
  bool holds(SkPoint p) const;    // on it, or on the way to it
  void paint(SkCanvas* c, const ui::Ctx& x, int hover) const;
};

class Layer : public ui::View {
 public:
  Layer(const Picker& p, Actions& a, ui::Window& w, SkPoint at, std::shared_ptr<Layer*> cell);
  ~Layer() override;

  const Board& board() const { return fB; }
  const ListBox* list() const { return fListOn ? &fBox : nullptr; }
  int hover() const { return fHover; }
  int row() const { return fRow; }
  bool drawn() const { return fDrawn; }        // it has been on the screen
  bool leaving() const { return fLeaving; }
  bool moving() const { return fMoves; }

  void point(int slot);                        // -1 = none
  void openList(int slot, List l, SkPoint pointer);
  void closeList();
  void pointRow(int row);
  void renewList(List l);                      // what is on changed
  bool wheel(float dy);
  void edgeRun(float speed);                   // the pointer is held at an end of the list: points a second, 0 = no
  void slide(int slot, bool on);               // the slider beside a slot
  int slider() const { return fSlide; }        // whose it is, -1 = none
  bool onSlider(SkPoint p) const { return fSlide >= 0 && slideArea().makeOutset(8, 8).contains(p.x(), p.y()); }
  void renew();                                // what a slot shows changed
  SkSize room() const { return fRoom; }        // the window it was laid out for
  void wakeUp();                               // it moves until everything stands
  void leave(int chosen, SkPoint pointer);     // picked (or -1: closed), it goes by itself

  void fitTo(SkSize s) override;
  bool hitSelf(SkPoint) const override { return false; }
  std::string describe() const override { return "Tool Picker"; }
  bool tick(double now) override;
  void paint(SkCanvas* c, const ui::Ctx& x) override;

 private:
  SkRect all() const;
  SkRect slideArea() const;
  void paintSlide(SkCanvas* c, const ui::Ctx& x) const;
  Actions& A;
  Board fB;
  std::shared_ptr<Layer*> fCell;
  SkSize fRoom;
  SkSize fFit{-1, -1};
  int fHover = -1, fRow = ListBox::kNone, fSlide = -1, fChosen = -1;
  std::vector<ui::Spring> fHeat;
  std::vector<float> fHeatNow;
  ui::Spring fOpen, fSecond;
  ui::Glide fGone;
  bool fListOn = false, fDrawn = false, fLeaving = false, fMoves = false;
  float fRun = 0;
  double fRunAt = -1;
  ListBox fBox;
  SkPoint fTo{0, 0};
};

}  // namespace fn::picker
