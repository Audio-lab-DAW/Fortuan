// Fortuan Native (task WCN): the top of a window, one design language for every window. Since 27 Dec 2026 close to the Mac
// (Ilja's picks WB1, WC1 and WT1; before, a quiet title that hid): at the left the Mac's three round buttons, always in
// colour, with their signs while the pointer is over them; beside them the name; the window's own buttons and the gear at the
// right. All of it always stays. Where the window's first row has room, this top is that row; otherwise it is a bar of its own
// over the content. Red closes. Yellow puts the window away: it folds to its top where it stands, or goes back into its button
// (the Mixer). Green, only on a window that can use the room, fills the app between the song tabs and the transport bar.
// The gear, and a right-click on the title, open the window's menu. Dragging the title moves the window, as does every empty
// place in a window and the few points around it (Window::route); a double-click on it is the green button, else the yellow.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/ui/widgets.h"

namespace fn::ui {

// a window's own button in its tab
struct TabTool {
  std::string name;                                    // describe(); its text when it has no picture
  void (*icon)(SkCanvas*, SkRect, SkColor) = nullptr;  // drawn into a square
  std::function<void()> run;
  std::string tip;
  std::function<std::string()> live;                   // a text that follows something (a preset's name): read when it is drawn
  float wide = 0;                                      // the room of such a text; what is longer ends in …
  std::function<int()> dot;                            // a red dot before that text: 0 none, 1 a ring, 2 filled (Live)
  std::function<bool()> lit;                           // shown as on while this says so
  SkColor lamp = 0;                                    // not 0: while on it is a lit button of the light engine in this colour, the same size on and off
  bool arrow = false;                                  // a text that opens a menu: a small arrow at its right end
  std::function<bool()> square;                        // a square button with only an arrow that opens something under the title:
                                                       // down while this says closed, up while it says open (the Mixer's compare bar)
  // A window too narrow for all its buttons lets go of some, one step after the other (WinTab::fit). What goes stands in the
  // menu of the title's "…" button, so nothing is out of reach. Steps count from 1, 0 = never.
  int goes = 0;                                        // from this step on it is in the "…" menu
  bool folds = false;                                  // ... or not there either: another button stands in for it
  int comes = 0;                                       // the one that stands in: shown from this step on
  int briefAt = 0;                                     // from this step on it is `brief` wide and says `briefLive`
  float brief = 0;
  std::function<std::string()> briefLive;
  std::function<bool()> there;                         // shown only while this says so (call WinTab::refit when it changes)
  std::string say;                                     // its entry in the "…" menu, where that is not its name
  std::function<std::vector<MenuItem>()> also;         // further entries under it there (what a right-click on it opens)
};
void tabIconMeters(SkCanvas* c, SkRect r, SkColor ink);
void tabIconCables(SkCanvas* c, SkRect r, SkColor ink);
void tabIconSpeaker(SkCanvas* c, SkRect r, SkColor ink);
void tabIconPower(SkCanvas* c, SkRect r, SkColor ink);
void tabIconPrev(SkCanvas* c, SkRect r, SkColor ink);
void tabIconNext(SkCanvas* c, SkRect r, SkColor ink);

// the three round buttons. Each is a Button of its own ("Close", "Put away", "Full size"), 20 points apart as on a Mac
class WinLights : public View {
 public:
  static constexpr float kDot = 12, kPitch = 20;
  Button *shut = nullptr, *away = nullptr, *full = nullptr;  // full: hidden where the window can not use the room
  WinLights(WinTab* t);
  float wide() const { return kPitch * (full->hidden() ? 2 : 3); }
  void hoverWithin(bool in) override;
  bool near01() const { return fNear; }  // the signs show
 private:
  bool fNear = false;
};

class WinTab : public View {
 public:
  // Its parts are 18 points high. kBar: a bar of its own. kInset: the gear's distance from the window's edge in a first row;
  // kEnds: from the window's sides in a bar; kSplit: between two of its groups.
  static constexpr float kH = 18, kBar = 28, kInset = 6, kEnds = 7, kSplit = 10, kMaxName = 260;
  static float corner() { return windowCorner(); }    // every window's corner radius, all four corners: the theme's
  WinTab(std::string name, std::function<void()> close, std::function<std::vector<MenuItem>()> own, bool inside);
  bool inside() const { return fInside; }
  void setName(const std::string& n);
  const std::string& name() const { return fName; }
  float nameWidth() const;                       // from its text, also before the first layout
  void leadIn(View* row);                        // inside: the round buttons and the name stand first in this row
  WinLights* lights = nullptr;                   // there, or first in the bar
  View* lead = nullptr;                          // the name there
  float leadWidth() const;                       // its text's width
  std::function<SkColor()> ground;               // the window's own ground, where that is not the theme's panel
  // Yellow and green. A window that is a layer folds and fills by itself; canFill() gives it the green button. One that is
  // not, or that has a better way, says so here: onAway instead of the fold, onFull with what isFull answers.
  WinTab* canFill();
  std::function<void()> onAway;
  std::function<void(bool on)> onFull;
  std::function<bool()> isFull;
  bool full() const;
  bool folded() const;
  void putAway();                                // the yellow button; on a folded window it opens again
  void fill();                                   // the green one; again: its own size
  float fullWidth() const;                       // with every button out
  // A bar stays inside its window's width: the buttons with a step go first, then the name gets shorter.
  // The round buttons and the gear always stay. The layout calls it; a window that sets its own width may do so at once.
  void fit(float room);
  void refit() { if (fRoom > 0) fit(fRoom); }
  float leastWidth() const;                      // with every step taken
  int step() const { return fStep; }
  int nameGoes = 0;                              // from this step on the name is not shown (0 = it only gets shorter)
  Button* more = nullptr;                        // "…": what had to go, shown only while something did
  std::vector<MenuItem> moreItems() const;
  const View* standIn(const View* tool) const { return tool && tool->hidden() && more && !more->hidden() ? more : tool; }  // where to open what a button opens
  void laidOut() override;
  Button* addTool(TabTool t);                    // the window's own piece, in the order they are added
  Button* addSideTool(TabTool t);                // in a bar: next to the name (a plug-in's on/off and presets)
  Button* addEndTool(TabTool t);                 // at the right end, after the gear (the Mixer's A, B, compare and Ref)
  std::vector<MenuItem> menu();                  // what the gear shows
  void openMenuAt(SkPoint at);
  void close() { if (auto f = fClose) f(); }     // the close function may free this view
  Button *gear = nullptr, *shut = nullptr;       // describe() "Window menu" and "Close"
  std::function<void(SkPoint at)> onGear;        // a window with its own settings pop-up in place of the menu
  void noGear();                                 // a window without settings of its own (Settings): a right-click on the title
                                                 // still opens the window's menu
  void plain();                                  // on something that is not a window (an editor inside a clip): a name and an X at the right,
                                                 // no gear, no menu, and it moves nothing
  View* rowRoom = nullptr;                       // the free place at the end of the window's first row

  void paint(SkCanvas* c, const Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  std::string describe() const override { return fName; }
  WinTab* asWinTab() override { return this; }
  void covers(std::vector<SkRRect>&) const override {}  // the window it stands in does
  bool titlePress(const PointerEvent& e);  // on the name: a right-click, a double-click

 private:
  struct Held { Button* b; View* seg; TabTool t; };
  void hold(Button* b, View* seg, TabTool t);
  bool out(const Held& h, int step) const;       // it shows at that step
  float needAt(int step, float name) const;
  int lastStep() const;
  std::vector<Held> fHeld;
  float fRoom = 0, fNameMost = kMaxName, fNameWas = 0;  // the width to keep, the name's most room, its width as last laid out
  int fStep = 0;
  std::string shown(float* width) const;         // the name, shortened when it is very long
  View* layer() const;
  void settings(SkPoint at);
  std::string fName;
  std::function<void()> fClose;
  std::function<std::vector<MenuItem>()> fOwn;
  bool fInside, fPlain = false, fCanFill = false;
  View *fNameRoom = nullptr, *fTools = nullptr, *fNameSeg = nullptr, *fBtnSeg = nullptr, *fSide = nullptr;
};

// A button in the title's look: only its name in the same writing, and where it opens and closes something a small
// arrow at its right end. The arrow shows the state (down = open, right = closed). While the pointer is over it, it shows
// where a click takes it: closed, it turns up; open, it stays down (the Devices button; Ilja, 23 Dec 2026).
class PillButton : public Button {
 public:
  PillButton(std::string name, std::function<void()> click, bool arrow);
  void setOpen(bool open);
  bool open() const { return fOpen; }
  void paint(SkCanvas* c, const Ctx& x) override;
  void paintOver(SkCanvas*, const Ctx&) override {}
  void hoverChanged() override;
  bool tick(double now) override;
  std::string describe() const override { return fName; }
  void onlyArrow(float w, float h);  // a small tab with the arrow alone: down = a click folds away, up = it opens

 private:
  float wide(const TextKit* text) const;
  std::string fName;
  bool fArrow, fOpen = true, fSized = false, fTab = false;
  float fTurn = 0;  // 0 = as its state says, 1 = turned to what a click does
  double fLast = 0;
};

// Puts the top on a window. addWinTab: in its first row, where that has room: the round buttons and the name become the first
// things in `row`, and the row keeps the gear's room free at its right end (null = the window leaves its first kBar points
// empty itself). addFloatPill (named after what stood there before): a bar of its
// own over the content. close = null: closes the layer.
WinTab* addWinTab(View* win, View* row, const std::string& name, std::function<void()> close = {},
                  std::function<std::vector<MenuItem>()> own = {});
WinTab* addFloatPill(View* win, const std::string& name, std::function<void()> close = {},
                     std::function<std::vector<MenuItem>()> own = {});
WinTab* winTabOf(View* win);  // the top of an open window, or null

}  // namespace fn::ui
