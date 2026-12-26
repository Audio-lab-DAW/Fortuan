// Fortuan Native: what stands on the touch strip above the keyboard (Ilja, 26 Dec 2026, pick TB2: "the Touch Bar shows the song,
// drag to move the playhead"). From left to right: Esc, the page, a button that opens volume and brightness over the page's right
// end. While Fn is held F1 to F12 stand there, as on every Touch Bar. The pages are touchbar/page.h, the way to the glass is
// touchbar/strip.h. docs/native-ui/touch-bar.md
// Drawing rules (docs/perf/cpu-rules.md): no loop and no timer of its own. frame() runs with the app's own frames, compares, and
// draws only the part that changed, 60 times a second at most; while nothing changes nothing is drawn or sent.
#pragma once
#include <map>
#include <memory>
#include <vector>

#include "include/core/SkSurface.h"
#include "touchbar/page.h"
#include "touchbar/strip.h"

namespace fn::tbar {

class Bar {
 public:
  Bar(ui::Window& w, App a, std::unique_ptr<Strip> s, std::function<void()> wakeFromThread);
  ~Bar();
  void frame();  // UI thread, with the app's frames and after every wake
  void pump();   // UI thread: the strip said something (Host::wakeFromThread)

  static constexpr float kHigh = 30, kEscW = 60, kMoreW = 44, kGap = 6, kPanelW = 420;
  bool panelOpen() const { return fPanel; }
  const SkSurface* picture() const { return fSurf.get(); }  // tests

 private:
  class Wake;
  enum What : uint8_t { None, Esc, More, Shut, Dim, Bright, KeysDim, KeysBright, Volume, ThePage, F1 };  // F1 + 0..11
  struct Button { int what; SkRect r; };
  std::vector<Button> buttons() const;
  SkRect room() const;
  void put(const Input& in);
  void press(int what, float px);
  void hold(double now);
  void forget();                 // every finger, without what lifting would do
  void draw(const SkRect& what);
  void button(SkCanvas* c, const ui::Ctx& x, const Button& b);
  void later(double t);
  double now() const;

  ui::Window& fWin;
  App fApp;
  std::unique_ptr<Strip> fStrip;
  std::unique_ptr<Page> fPage;
  std::unique_ptr<Wake> fWake;
  sk_sp<SkSurface> fSurf;
  struct Touch { int what = None; float x = 0; };
  std::map<int, Touch> fOn;      // the fingers on the glass and what each came down on
  int fCount = 0, fMs = 0;
  float fScale = 2, fWide = 0;
  bool fFn = false, fPanel = false, fDark = false, fToldDark = false, fAll = true, fAgain = false, fSwallow = false;
  double fDrawn = -1, fUsed = -100, fPanelT = 0, fRepeat = 0, fVol = -1, fWakeAt = 0;
  int fHeld = None;
};

}  // namespace fn::tbar
