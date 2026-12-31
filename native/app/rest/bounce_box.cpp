// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how Bounce works, the small box behind its arrow (Ilja's pick BO1, 27 Dec 2026): Sound, Tail, and Bounce for
// what is selected. Bounce itself asks nothing and works as it was set here last. Docs: docs/native-ui/clip-editing.md, "Bounce".
#include <array>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "rest/clip_menu.h"
#include "rest/rest_util.h"

namespace fn::rest {
using namespace fn::ui;

namespace {
View* gBox = nullptr;

class BounceBox : public Box {
 public:
  explicit BounceBox(AppCore& app, bool notes) : Box(Box::Panel, 8, true), fApp(app), fHow(bounceHow(app)) {
    padding(12).gap(8);
    question = true;
    row("Sound", [&](View* r) {
      r->gap(3);
      for (int i = 0; i < 3; ++i) {
        fSound[(size_t)i] = r->add<Button>(bounceSound(i, notes), [this, i] { fHow.sound = i; sync(); });
        fSound[(size_t)i]->tip = i == 2 ? "The track's effects, its fader and its pan are in the audio" : i == 1 ? "Track's effects are in audio" : "Track's effects stay live";
      }
    });
    row("Tail", [&](View* r) {
      r->gap(7);
      r->add<Toggle>(fHow.tail, [this](bool on) { fHow.tail = on; sync(); });
      r->add<Label>("Let it ring out", 1);
    });
    View* foot = add<View>();
    foot->row().justify(2);
    foot->add<Button>("Bounce", [this] { go(); })->setOn(true);
    sync();
  }
  ~BounceBox() override { if (gBox == this) gBox = nullptr; }
  bool key(const KeyEvent& e) override {
    if (!e.down || (e.key != Key::Escape && e.key != Key::Enter)) return false;
    if (e.key == Key::Enter) go(); else if (window()) window()->closeLayer(this);
    return true;
  }
  std::string describe() const override { return "Bounce options"; }

 private:
  template <class F> void row(const char* name, F&& fill) {
    View* r = add<View>();
    r->row().alignItems(1).gap(10);
    r->add<Label>(name, 1, Label::Lab)->width(42);
    View* in = r->add<View>();
    in->row().alignItems(1);
    fill(in);
  }
  void sync() {
    for (int i = 0; i < 3; ++i) fSound[(size_t)i]->setOn(fHow.sound == i);
    setBounceHow(fApp, fHow);  // Bounce uses it from now on, also when this box is only closed
  }
  void go() {
    AppCore* ap = &fApp;
    if (window()) window()->closeLayer(this);
    bounceSelected(*ap);
  }
  AppCore& fApp;
  BounceHow fHow;
  std::array<Button*, 3> fSound{};
};
}  // namespace

void openBounceBox(AppCore& app, std::optional<SkPoint> at) {
  song::Song* S = songOf(app);
  if (!S) { needSong(app); return; }
  if (gBox && app.ui().hasLayer(gBox)) app.ui().closeLayer(gBox);
  bool notes = true;
  int t, c;
  if (const auto sel = app.arrangement()->selected(); !sel.empty() && S->findClip(sel[0], t, c)) notes = S->tracks[(size_t)t].clips[(size_t)c].midi;
  gBox = app.ui().openLayer(std::make_unique<BounceBox>(app, notes), at ? *at : app.ui().pointerPos(), false, true);
}

}  // namespace fn::rest
