// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Easy (easy_view.h): which dials, and the view itself.
#include "devices/easy_view.h"

#include <algorithm>
#include <map>

#include "core/ui/flat.h"
#include "devices/main_dials.h"
#include "devices/panel.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "yoga/Yoga.h"

namespace fn::dev {
using namespace fn::ui;

namespace {
struct Row { const char* type; bool inst; std::vector<std::string> dials; };
// Every device with tabs. Chosen by hand from the main dials (main_dials.inc): what makes the sound,
// what colours it, how long or how wide it is, and the level or the mix. None that shows only while a setting is on.
const Row kRows[] = {
    {"mlim", false, {"gain", "ceil", "rls"}},
    {"ech", false, {"beat", "rep", "lev", "room"}},
    {"etape", false, {"time", "rep", "blend", "warm"}},
    {"vdelay", false, {"pitch", "time", "fb", "mix"}},
    {"bhole", false, {"mass", "depth", "hor", "mix"}},
    {"voice", false, {"corr", "pitch", "fm", "mix"}},
    {"crk", false, {"spd", "ns", "len", "mix"}},
    {"fila", false, {"loss", "bright", "hard", "mix"}},
    {"rmat", false, {"mat", "damp", "hard", "mix"}},
    {"mlth", true, {"imp", "odec", "ihard", "gain"}},
    {"topo", true, {"size", "morph", "cut", "gain"}},
    {"vxsyn", true, {"str", "cut", "res", "vol"}},
    {"quasar", true, {"bin", "rng", "mass", "shift"}},
    {"acen", true, {"charge", "half", "fiss", "space"}},
    {"latt", true, {"tens", "loss", "rattle", "mix"}},
    {"starl", true, {"tog", "land", "cut", "space"}},
    {"bfly", true, {"chaos", "heat", "cut", "space"}},
    {"meldo", true, {"melt", "into", "long", "space"}},
    {"etrum", true, {"melt", "hard", "long", "gain"}},
    {"cicad", true, {"many", "tog", "chop", "depth"}},
    {"gaia", true, {"move", "ring", "cut", "space"}},
    {"gaia", false, {"res", "bright", "sun", "mix"}},
    {"thrt", true, {"front", "open", "talk", "space"}},
    {"canvs", true, {"pace", "cut", "ring", "space"}},
    {"thrt", false, {"size", "open", "talk", "mix"}},
    {"mutil", false, {"trans", "vcomp", "hum"}},
    {"bnotes", false, {"grav", "speed", "life"}},
    {"nseq", false, {"steps", "gate", "swing"}},
    {"ntide", false, {"waves", "speed", "range", "mid"}},
    {"ncan", false, {"keep", "gate", "lv2", "lv3"}},
    {"colny", false, {"len", "voices", "gate", "vel"}},
    {"nhab", false, {"habit", "rests", "range", "vel"}},
    {"nmet", false, {"trains", "chg", "vel"}},
    {"nffl", false, {"tog", "num", "diff", "vel"}},
    {"nans", false, {"free", "more", "vel"}},
    {"tide", false, {"amt", "waves", "land", "mix"}},
    {"fm6", true, {"ei", "fb", "vi", "gain"}},
    {"wtab", true, {"pos", "cut", "res", "gain"}},
    {"growl", true, {"mouth", "depth", "drive", "gain"}},
    {"psyb", true, {"cut", "res", "gt", "lv"}},
    {"crk", true, {"spd", "tone", "len", "mix"}},
    {"rmat", true, {"mat", "damp", "hard", "lv"}},
    {"fila", true, {"loss", "bright", "hard", "lv"}},
    {"sbass", true, {"shp", "drv", "pt", "gl"}},
    {"sampler", true, {"start", "cut", "res", "gain"}},
    {"bball", true, {"speed", "dec", "hard"}},
    {"emit", true, {"rate1", "life1", "frc1", "gain"}},
    {"vgrain", true, {"num", "gsz", "gst", "gain"}},
    {"vfm", true, {"idx", "rat", "cut", "gain"}},
    {"orb", true, {"idx", "rat", "cut", "gain"}},
    {"venom", true, {"ap", "fc", "fr", "rvm"}},
    {"pcard", false, {"skip", "tears", "slack", "mix"}},
    {"bsig", false, {"crush", "clock", "lost", "mix"}},
    {"move", false, {"freq", "fil", "mix"}},
    {"colib", false, {"birds", "oct", "rev", "mix"}},
    {"abac", false, {"slide", "rep", "width", "mix"}},
};
constexpr float kEasyDial = 64, kEasyCell = 88;

class EasyCard : public View {  // the same thin line as the parameters' card
 public:
  void paint(SkCanvas* c, const Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    if (!x.th.flat) { p.setColor(pageC(0xff1a1c23)); c->drawRRect(SkRRect::MakeRectXY(bounds(), 10, 10), p); }
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1);
    p.setColor(withAlpha(pageC(SK_ColorWHITE), 0.12f));
    c->drawRRect(SkRRect::MakeRectXY(bounds().makeInset(0.5f, 0.5f), 10, 10), p);
  }
  std::string describe() const override { return "easy view"; }
};
}  // namespace

const std::vector<std::string>& easyDials(const DeviceDef& d) {
  static const std::vector<std::string> none;
  for (const Row& r : kRows) if (r.inst == d.inst && d.type == r.type) return r.dials;
  if (!d.designed || d.tabs.size() < 2) return none;
  static std::map<std::string, std::vector<std::string>> made;  // a new device that has no row yet: its two main dials and its level or mix
  auto [it, first] = made.try_emplace((d.inst ? "i:" : "f:") + d.type);
  if (first) {
    const MainDials& m = mainDials(d);
    for (const std::string& k : {m.a, m.b, std::string("mix"), std::string("gain")}) if (!k.empty() && d.param(k) && std::find(it->second.begin(), it->second.end(), k) == it->second.end()) it->second.push_back(k);
  }
  return it->second;
}

void DevicePanel::buildEasy() {
  fEasy = fBody->add<EasyCard>();
  fEasy->alignItems(0).gap(8).padding(6, 8);
  View* head = fEasy->add<View>();
  head->row().alignItems(1).gap(6);
  View* pill = head->add<View>();
  pill->row().alignItems(1).gap(1);
  pill->add<IconButton>(IconButton::Prev, [this] { stepPreset(-1); }, "Previous preset");
  auto* pb = pill->add<PresetButton>(presetText());
  pb->typed();
  pb->onStep = [this](int d) { stepPreset(d); };
  pb->tip = "Presets: click, then play them live with arrow keys (scroll: step, right-click: list)";
  pb->width(160).shrink(0);
  pb->label()->shrink(1);
  pb->label()->scrolls = 4;
  pb->onClick = [this, pb] { pb->focus(); openPresets(pb->winRect()); };
  pb->onArrow = [this, pb](Key k) {
    openPresets(pb->winRect());
    if (View* w = window() ? window()->topLayer() : nullptr) { KeyEvent e; e.key = k; w->key(e); }
  };
  pb->onRightClick = [this, pb] { const SkRect r = pb->winRect(); openMenu(*window(), presetMenu(), {r.left(), r.bottom() + 2}); };
  fEasyPreset = pb->label();
  pill->add<IconButton>(IconButton::Next, [this] { stepPreset(1); }, "Next preset");
  head->add<View>()->grow(1);
  auto* all = head->add<Button>("All dials", [this] { showEasy(false); });
  all->shrink(0);
  all->tip = "Show the whole device: its picture and every dial";
  DialRow* row = fEasy->add<DialRow>();
  row->row().padding(12, 6).gap(4);
  for (const std::string& key : easyDials(fD)) {
    const ParamDef* q = fD.param(key);
    if (!q) continue;
    Dial* d = standIn(row, key, q, kEasyDial);
    d->capPic = capPicOf(fD, *q);  // the living picture in its cap, as on the full panel
    d->width(kEasyCell);
    d->tip = q->label;
    d->onMenu = [this, key](SkPoint at) {
      if (Dial* o = dial(key)) { if (o->onMenu) o->onMenu(at); }
      else if (Slider* s = slider(key); s && s->onMenu) s->onMenu(at);
    };
    fEasyDials.push_back({key, d});
  }
  fEasy->setHidden(true);
}

void DevicePanel::showEasy(bool on) {
  if (!fEasy || on == fEasyOn) return;
  if (fMotion != Still) endSlide();
  fEasyOn = on;
  if (on) { mapRemote(-1); fShowPar = true; }
  keepShown();
  applyShown();
  sync();
  updateLooks(false);
}

void DevicePanel::syncEasy() {
  if (!fEasyOn) return;
  if (fEasyPreset) fEasyPreset->setText(presetText());
  for (auto& [key, d] : fEasyDials) {
    const ValueView* o = dial(key);
    if (!o) o = slider(key);
    if (o) { d->setValue(o->value()); d->refresh(); }
  }
}

}  // namespace fn::dev
