// Fortuan Native: the window of the player (Shapeshift for now): a Push in 3D that shows what the real one shows, and the shapes
// you play. Ilja's picks of 30 Dec 2026 (docs/native-ui/controllers.md, "Play a song"): straight from above, a drag turns it gently
// and never mirrored, four dimmed tilts; a found shape draws its line round itself, then its gaps fill up and it rises. The older
// Push window stays as it is. Nothing here has a clock of its own: it draws when the Push's lights change, and ticks only while
// something moves.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "include/core/SkM44.h"

namespace fn::ctl {

class Controllers;
class Hub;
struct PushControl;

struct ShapeshiftCamera { float tilt = 0, turn = 0; };  // degrees: 0, 0 is straight from above

class ShapeshiftScene : public ui::View {
 public:
  explicit ShapeshiftScene(Controllers& c, float scale);
  ~ShapeshiftScene() override;
  std::string describe() const override { return "3D Push"; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  bool tick(double now) override;
  bool dragsLayer(SkPoint) const override { return false; }  // a drag here turns the Push

  ShapeshiftCamera camera() const { return fCam; }
  void look(int preset);                                  // one of the four tilts, gliding there
  SkPoint where(float x, float y, float z = 0) const;     // a place on the Push (mm), in this view's points
  SkRect presetRect(int i) const;

 private:
  SkM44 matrix(ShapeshiftCamera cam) const;
  const PushControl* hit(SkPoint p) const;
  void drawPush(SkCanvas* c, const ui::Ctx& x, ShapeshiftCamera cam, bool thumb);
  Hub& hub() const;
  Controllers& fC;
  float fK;
  ShapeshiftCamera fCam, fGoal;
  bool fGlide = false, fTurning = false;
  const PushControl* fDown = nullptr;
  SkPoint fAt{0, 0};
  float fWheel = 0;
  struct Seen { double since = 0; };
  std::map<int, Seen> fSeen;  // by shape: when it was first drawn
  double fNow = 0, fLast = 0;
  bool fMoving = false;
};

class ShapeshiftView : public ui::Box {
 public:
  explicit ShapeshiftView(Controllers& c);
  ~ShapeshiftView() override;
  std::string describe() const override { return "Shapeshift window"; }
  ShapeshiftScene* scene() const { return fScene; }

 private:
  Controllers& fC;
  ShapeshiftScene* fScene = nullptr;
  bool fPractised = false, fShowed = false;  // what this window switched on goes off with it
};

ShapeshiftView* openShapeshift(Controllers& c);

}  // namespace fn::ctl
