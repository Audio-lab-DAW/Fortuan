// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: sharing what was learned (see learned.h): the window that shows it, the quiet question and the sending.
// No card in the corner and no timer: once there is something worth it, one line waits under the bell.
#include <cmath>
#include <ctime>
#include <memory>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/theme.h"
#include "core/ui/widgets.h"
#include "feedback/feedback.h"
#include "frame/frame.h"
#include "midiwin/midiwin.h"
#include "share/learned.h"

namespace fn::share {
namespace {
using namespace fn::ui;

struct State {
  AppCore* app = nullptr;
  Listener in;
  double look = 0;
  bool dirty = false, busy = false, told = false;  // told: a big one was asked about since the start
};
State gS;  // one app

double today() { return (double)(std::time(nullptr) / 86400); }
std::string sizeOf(size_t bytes) {
  char b[24];
  if (bytes < 1000 * 1000) std::snprintf(b, sizeof b, "%zu KB", (bytes + 999) / 1000);
  else std::snprintf(b, sizeof b, "%.1f MB", bytes / 1e6);
  return b;
}
bool online(AppCore& app) { return app.ai() && app.ai()->http; }
frame::Prefs& prefs(AppCore& app) { return app.frame().prefs; }

void keep(AppCore& app) {
  gS.dirty = false;
  prefs(app).set("share.learned", frame::Json(gS.in.learned.json().dump()));
}

class LearnedWindow : public Box {
 public:
  explicit LearnedWindow(AppCore& app) : Box(Box::Panel2, kWindowCorner, true), fApp(app) {
    question = true;
    outset = 12;
    width(440).padding(18).gap(12);
    add<Label>("What Fortuan learned", 4, Label::Ink, 600);
    add<Label>("It learns how people play, so it can follow them better. It never plays for you.", 2, Label::Lab)->lines(2);
    const Learned& l = gS.in.learned;
    add<Label>(inWords(l), 2, Label::Ink)->lines(6);
    // point by point, with what each one helps to improve (Ilja, 31 Dec)
    add<Label>("Upload of about " + sizeOf(bodyOf(l).size()) + ". What it helps improve:", 1, Label::Mut)->oneLine();
    for (const char* item : {"Timing on each 16th: following you in time", "How hard you play: answering your touch",
                             "Note lengths: phrasing as you do", "Steps between notes: playing along in key",
                             "Version and kind of computer: finding faults"})
      add<Label>(item, 1, Label::Lab)->oneLine();
    add<Label>("Exactly what is shared", 1, Label::Mut);
    auto* s = add<ScrollView>();
    s->height(90);
    s->content()->padding(8);
    s->content()->add<Label>(asSent(l), 1, Label::Lab)->table();
    add<Label>("Never your music, sounds or names. Nothing that says who you are.", 1, Label::Lab)->lines(2);
    View* line = add<View>();
    line->row().alignItems(1).gap(7);
    line->add<Toggle>(prefs(app).text("share.how") == "always", [this](bool on) { prefs(fApp).set("share.how", frame::Json(std::string(on ? "always" : "ask"))); });
    line->add<Label>("Share automatically from now on", 1, Label::Lab)->oneLine();
    const bool enough = l.notes >= kEnough, there = online(app);
    if (!enough || !there) add<Label>(!enough ? "Play a little more first: not enough to share yet" : "No internet: share it later", 1, Label::Mut);
    View* foot = add<View>();
    foot->row().justify(2).gap(8);
    foot->add<Button>("Not now", [this] {
      prefs(fApp).set("share.asked", frame::Json(today()));
      window()->closeLayer(this);
    });
    Button* go = foot->add<Button>("Share", [this] { AppCore& a = fApp; window()->closeLayer(this); send(a); });
    go->setOn(true);
    go->setEnabled(enough && there);
  }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.key == Key::Escape) { window()->closeLayer(this); return true; }
    return e.key != Key::Tab;
  }
  std::string describe() const override { return "What Fortuan learned"; }

 private:
  AppCore& fApp;
};
}  // namespace

Listener& listener(AppCore&) { return gS.in; }

void open(AppCore& app) { app.ui().focus(app.ui().openLayer(std::make_unique<LearnedWindow>(app), {0, 0}, true)); }

bool send(AppCore& app) {
  if (gS.busy || gS.in.learned.notes < kEnough || !online(app)) return false;
  ai::HttpRequest r;
  r.method = "POST";
  r.url = feedback::server + "/api/lessons";
  r.body = bodyOf(gS.in.learned);
  r.timeoutS = 15;
  r.headers = {{"Content-Type", "application/json"}};
  // taken out now, so that what is played while it travels is not lost or sent twice; back if it did not arrive
  const Learned going = gS.in.learned;
  gS.in.learned = {};
  gS.busy = true;
  app.ai()->work([http = app.ai()->http.get(), r, going](ai::Jobs::Cancel) -> std::function<void()> {
    const bool ok = http->send(r).status / 100 == 2;
    return [ok, going] {
      gS.busy = false;
      AppCore& a = *gS.app;
      prefs(a).set("share.asked", frame::Json(today()));
      if (!ok) {
        frame::Json now = gS.in.learned.json(), was = going.json();
        for (auto& [key, v] : now.o) {
          const frame::Json* w = was.find(key);
          if (!w) continue;
          if (v.type == frame::Json::Arr) for (size_t i = 0; i < v.a.size() && i < w->a.size(); ++i) v.a[i] = frame::Json(v.a[i].num() + w->a[i].num());
          else v = frame::Json(v.num() + w->num());
        }
        gS.in.learned = Learned::read(now);
      }
      keep(a);
      a.frame().notices.post(ok ? "Shared what Fortuan learned. Thank you" : "Could not share yet. It is kept for later", ok ? 1 : 0, frame::Notices::Quiet);
    };
  });
  return true;
}

void install(AppCore& app) {
  gS = State{};
  gS.app = &app;
  frame::Prefs& p = prefs(app);
  p.define("share.learned", frame::Json(std::string()));
  p.define("share.asked", frame::Json(0.0));
  p.define("share.chosen", frame::Json(false));
  gS.in.learned = Learned::read(frame::Json::parse(p.text("share.learned")));
  midiwin::hub().heard = [](const std::string& track, int pitch, float vel, bool on, double beat) {
    midiwin::Hub& h = midiwin::hub();
    if (prefs(*gS.app).text("share.how") == "never") return;
    gS.in.note(track, pitch, vel, on, beat, h.sink ? h.sink->bpm() : 0, h.now());
    gS.dirty = true;
  };
  frame::CommandDef c;
  c.id = "help.learned";
  c.title = "What Fortuan learned…";
  c.group = "Help";
  c.keywords = "share learn privacy send playing data neural";
  c.run = [a = &app] { open(*a); };
  app.frame().cmds.add(std::move(c));
}

void frame(AppCore& app) {
  const double now = app.ui().now();
  if (now < gS.look) return;
  gS.look = now + 2;
  if (prefs(app).text("share.how") == "never" && gS.in.learned.notes) { gS.in.forget(); gS.dirty = true; }
  ArrangeScreen* A = app.arrangement();
  if (!A || A->playing() || app.ui().dialogOpen()) return;  // never in the way of playing
  if (gS.dirty) keep(app);
  const std::string how = prefs(app).text("share.how");
  const double since = today() - prefs(app).number("share.asked");
  const int n = gS.in.learned.notes;
  const bool itself = how == "always" && bodyOf(gS.in.learned).size() < kSmall;  // Ilja: by itself unless it is big
  if (itself) { if (n >= kSend && since >= 1) send(app); }
  else if (how == "always" && n >= kSend && !gS.told && online(app)) {
    // a big one never goes by itself: a line under the bell that stays, again after each start, until it is answered
    gS.told = true;
    app.frame().notices.offer("Fortuan wants to share " + sizeOf(bodyOf(gS.in.learned).size()) + ". See what", [a = &app] { open(*a); });
  } else if (how == "ask" && n >= kAsk && since >= 7 && online(app)) {
    prefs(app).set("share.asked", frame::Json(today()));
    app.frame().notices.offer("Fortuan learned from your playing. Look and share", [a = &app] { open(*a); });
  }
}

}  // namespace fn::share
