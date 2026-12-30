// Fortuan Native: what a tutorial puts on the screen: a ring around the thing the step is about, the result in green (notes to
// place, the part of a dial, the number to reach), a hand while it shows or does the step, and the box that stands beside that
// thing and never covers it. Box and arrow are one shape with one line around it, and it slides to the next thing: the arrow
// goes first, the box follows (Ilja's pick of 28 Dec 2026). A layer over the whole window that lets every press through except on its box.
#pragma once
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "lessons/runner.h"

namespace fn::lessons {

class Guide : public ui::View {
 public:
  explicit Guide(Runner& r);
  ~Guide() override;
  static void open(Runner& r);  // opens it, or brings it in front of a window that was opened over it

  void refresh();               // the words, the marks and the place of the box as they are now
  const Place& marks() const { return fPlace; }
  SkRect boxRect() const { return fBox->winRect(); }
  char side() const { return fSide; }  // where the box stands to the thing: b(elow) a(bove) r(ight) l(eft), 0 = free
  bool slides() const { return fSlides; }
  SkPoint tip() const { return fAt.tip; }  // where the arrow points now
  enum Do { None, Skip, Show, DoIt, Close, Stop, Keep, Take, Next, List };
  void act(Do a) { fDo = a; wakeAt(window()->now()); }  // on the next frame, never inside a button's own click
  void jumpTo(int step) { fJump = step; wakeAt(window()->now()); }

  void fitTo(SkSize s) override { if (s != fFit) { fFit = s; width(s.width()).height(s.height()); } }  // a size asks for a layout: said again in every layout, the window would draw for ever
  bool hitSelf(SkPoint) const override { return false; }
  bool key(const KeyEvent& e) override;
  bool text(const TextEvent& e) override;
  bool ownsSpace() const override;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  void paintOver(SkCanvas* c, const ui::Ctx& x) override;
  bool tick(double now) override;
  void wake(double now) override;
  std::string describe() const override { return "Tutorial"; }

 private:
  SkSize fFit{0, 0};
  ui::View* below() const;      // the window under it: it still gets its keys
  void build();
  void words();
  void stand();                 // the box beside the thing
  SkRect reach() const;         // what the marks cover
  SkRect chipRect() const;
  SkRect handRect() const;
  // what slides: the box, the point of its arrow (inside the box = no arrow) and the ring
  struct Look {
    SkRect box = SkRect::MakeEmpty(), ring = SkRect::MakeEmpty();
    SkPoint tip{0, 0};
    bool operator==(const Look& o) const { return box == o.box && ring == o.ring && tip == o.tip; }
  };
  SkPoint grip() const;         // the spot of the thing to press
  SkPoint tipAt(const SkRect& box) const;
  void aim(bool jump);          // to where stand() put it
  bool glide(double now);       // the next picture of a slide; false = it stands
  void show(const Look& l);
  float slid() const;           // 0 to 1
  SkRect shape() const;         // what box and arrow cover
  Runner& R;
  ui::Box* fBox;
  ui::View *fSteps, *fRow;
  ui::Label *fName, *fTick, *fTitle, *fHow, *fLive;
  ui::Button *fSkip, *fShow, *fDoIt, *fNext, *fStop, *fKeep, *fTake, *fMore, *fList;
  const LessonDef* fFor = nullptr;
  Place fPlace;
  std::string fChip;
  SkRect fStands = SkRect::MakeEmpty(), fHandWas = SkRect::MakeEmpty();
  SkSize fSized{0, 0};
  char fSide = 0;
  Look fAt, fFrom, fTo;
  SkRect fDrew = SkRect::MakeEmpty();
  SkSize fWas{0, 0};            // the window it stood in
  bool fSeen = false, fSlides = false;
  int fStep = -1;               // the step it stands at
  double fGo = -1, fNow = 0, fSecs = 0;
  double fFresh = 0;            // something moved then: it looks at every frame for a moment
  Do fDo = None;
  int fJump = -1;
};

}  // namespace fn::lessons
