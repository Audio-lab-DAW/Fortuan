#include "visuals/wall.h"

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "yoga/Yoga.h"
#include "song/knobs.h"
#include "song/song.h"

namespace fn::visuals {

namespace {
// The small picture in the lower right corner of the arrangement, so the player needs no look over the shoulder. It draws
// the same Show at most 30 times a second, and only while something moves (docs/perf/cpu-rules.md).
class Preview : public ui::View {
 public:
  static constexpr float kW = 192, kH = 108;
  Preview(Wall& wall, ui::ArrangeScreen& a) : fWall(wall), fArr(a) {
    YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(node(), YGEdgeRight, 12);
    YGNodeStyleSetPosition(node(), YGEdgeBottom, 150);  // above the transport bar and the Map
    width(kW);
    height(kH);
    outset = 0;
    tip = "Second screen preview";
    setHidden(true);
  }
  void paint(SkCanvas* c, const ui::Ctx&) override {
    fWall.draw(c, kW, kH, fAt);
    SkPaint p;
    p.setStyle(SkPaint::kStroke_Style);
    p.setColor(0x60808080);  // colour: a neutral edge in every theme
    c->drawRect(SkRect::MakeWH(kW, kH), p);
  }
  bool tick(double now) override {
    if (hidden()) return false;
    if (now - fAt >= 1 / 31.0) fAt = now, invalidate();
    return fWall.moving(now);
  }
  std::string describe() const override { return "Visuals preview"; }

 private:
  Wall& fWall;
  ui::ArrangeScreen& fArr;
  double fAt = 0;
};
}  // namespace

void Wall::install() {
  if (ui::ArrangeScreen* A = fApp.arrangement())
    A->onSeen = [this](const std::string& track, int pitch, float vel, double age) {
      if (!fOn) return;  // closed: nothing is kept and nothing is worked out
      ui::ArrangeScreen* A = fApp.arrangement();
      bool drum = false;
      if (song::Song* s = A->song())
        if (const int t = s->trackIndex(track); t >= 0 && t < (int)s->tracks.size())
          drum = song::playsAsKit(std::string(s->trackValue(t).get("inst").get("preset").str()), s->tracks[(size_t)t].name);
      if (fHeard.size() < 32) fHeard.push_back({pitch, vel, drum, age});
      poke();
    };
  frame::CommandDef d;
  d.id = "view.visuals";
  d.title = "Visuals on Second Screen";
  d.group = "View";
  d.keywords = "hdmi projector tv beamer audience stage picture video output external display";
  d.run = [this] { set(!fOn); };
  d.checked = [this] { return fOn; };
  fApp.frame().cmds.add(std::move(d));
  fApp.frame().prefs.define("visuals.preview", frame::Json(true));
  fApp.frame().prefs.define("visuals.neverAsk", frame::Json(std::string("")));  // screens, one a line
  frame::CommandDef p;
  p.id = "view.visualsPreview";
  p.title = "Visuals Preview";
  p.group = "View";
  p.keywords = "hdmi second screen small picture monitor";
  p.run = [this] { fApp.frame().prefs.set("visuals.preview", frame::Json(!fApp.frame().prefs.flag("visuals.preview"))); showPreview(); };
  p.checked = [this] { return fApp.frame().prefs.flag("visuals.preview"); };
  fApp.frame().cmds.add(std::move(p));
  if (ui::ArrangeScreen* A = fApp.arrangement()) fPreview = A->addChild(std::make_unique<Preview>(*this, *A));
  fScreen = fApp.host().wallScreenName();
}

void Wall::screensChanged() {
  const std::string now = fApp.host().wallScreenName();
  if (now == fScreen) return;
  fScreen = now;
  if (now.empty()) return fApp.ui().dropNote("visuals.screen");
  const std::string never = fApp.frame().prefs.text("visuals.neverAsk");
  if (fOn || ("\n" + never).find("\n" + now + "\n") != std::string::npos) return;
  fApp.ui().notify("visuals.screen", "Start Visuals?", 0,
                   {{"Start", [this] { set(true); }},
                    {"Not now", [] {}},
                    {"Don't ask again", [this, now, never] { fApp.frame().prefs.set("visuals.neverAsk", frame::Json(never + now + "\n")); }}},
                   20);
}

void Wall::showPreview() {
  if (!fPreview) return;
  fPreview->setHidden(!fOn || !fApp.frame().prefs.flag("visuals.preview"));
  if (!fPreview->hidden()) fPreview->animate();
}

void Wall::poke() {
  if (!fOn) return;
  fApp.host().wallWake();
  if (fPreview && !fPreview->hidden()) fPreview->animate();
}

void Wall::set(bool on) {
  if (on == fOn) return;
  if (on) {
    if (!fApp.host().wallCan()) return fApp.ui().notify("Visuals on a second screen: Mac only for now", 0);
    fOn = fApp.host().wallWindow(true);
    if (!fOn) fApp.ui().notify("No second screen: plug one in, with mirroring off", 2);
  } else {
    fApp.host().wallWindow(false);
    fOn = false;
  }
  if (!fOn) fHeard.clear();
  showPreview();
  poke();
}

bool Wall::moving(double now) const {
  const ui::ArrangeScreen* A = fApp.arrangement();
  return fOn && (!fHeard.empty() || show.moving(now, A && A->playing()));
}

bool Wall::needsFrame(double now) const { return moving(now); }

void Wall::draw(SkCanvas* c, float w, float h, double now) {
  Moment m;
  m.now = now;
  if (ui::ArrangeScreen* A = fApp.arrangement()) {
    m.beat = A->beatNow();
    m.playing = A->playing();
    if (song::Song* s = A->song()) m.part = s->sectionAt(m.beat);
  }
  for (const Heard& n : fHeard) show.hit(n.pitch, n.vel, n.drum, now - n.age);
  fHeard.clear();
  show.calm = fApp.host().dimFlashing() == 1;
  show.draw(c, w, h, m);
}

}  // namespace fn::visuals
