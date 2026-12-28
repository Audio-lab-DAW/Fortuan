// Fortuan Native: Ableton Link, the app's half. The engine holds the song to the network's beat (native/engine/mix/np_link.h); this file
// carries what is an edit or a button: a tempo that somebody else changed goes into the song, and their Play and Stop press ours.
// Off until Settings > Record and MIDI > Ableton Link is Enabled. Prefs: link.on ("on" / "off"), link.startStop, link.offsetMs.
//   Tempo   the session's tempo is the truth once somebody else is there. A tempo set here goes out at once (linkTempo), so a difference
//           that is left came from the others, or was there when we joined. A song with its own tempo changes leads instead: they go out,
//           and nobody rewrites them.
//   Play    only a change counts. Whoever joins while the others play is not started by it.
// The name: always "Ableton Link", and its state always Enabled or Disabled (Ableton's guidelines, docs/native-ui/ableton-link.md).
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "song/engine.h"
#include "../../engine/mix/np_link.h"

namespace fn::rest {

using frame::Json;

namespace {
using al::link::sameTempo;

song::Engine::LinkWant wantOf(AppCore& app) {
  frame::Prefs& P = app.frame().prefs;
  song::Engine::LinkWant w;
  w.on = P.text("link.on") == "on";
  w.startStop = P.flag("link.startStop");
  w.offsetMs = P.number("link.offsetMs");
  ui::ArrangeScreen* A = app.arrangement();
  if (song::Song* S = songOf(app)) {
    const double at = A->playing() ? A->playBeat() : 0;
    w.bpm = S->tempo.on() ? S->tempo.bpmAt(at) : S->bpm;
    w.bar = S->barBeats(at);
  }
  return w;
}

std::string others(int n) { return n == 1 ? "1 other" : std::to_string(n) + " others"; }

std::string sayState(const song::Engine::LinkNow& n, bool ownTempo) {
  if (!n.can) return "Needs Fortuan's own sound engine";
  if (!n.on) return "Disabled";
  if (!n.peers) return "Enabled. Nobody else on this network yet";
  char t[32];
  snprintf(t, sizeof t, "%.2f BPM", n.bpm);
  std::string s = "Enabled. " + others(n.peers) + ", " + t;
  if (n.waitBeats > 0) s += ". Waits for the bar";
  else if (ownTempo) s += ". This song's tempo changes lead";
  return s;
}

// What the last look at the others found. The looks come from Host::callLater, so they draw no frame: 4 a second alone, 12 with others,
// 50 while they turn the tempo. The beat needs none of this, the engine keeps it
class LinkPump : public View {
 public:
  explicit LinkPump(AppCore& app) : fApp(app) { width(0).height(0); setHidden(true); }
  ~LinkPump() override;
  void next(double now) { due = now + (run ? 0.02 : others ? 0.08 : 0.25); fApp.host().callLater(due - now); }
  bool hitSelf(SkPoint) const override { return false; }

  // what was there at the last step
  const song::Song* song = nullptr;
  double mine = 0, tried = 0, followedAt = -10, movedAt = -10, offSince = -1;
  double due = -1;  // -1: no look is asked for
  bool joined = false, run = false, plays = false, theirs = false, pending = false;
  int leads = 0, others = 0;
  song::Engine::LinkWant sent;

 private:
  AppCore& fApp;
};
LinkPump* gPump = nullptr;
LinkPump::~LinkPump() { if (gPump == this) gPump = nullptr; }

void showState(AppCore& app, const song::Engine::LinkNow& n) {
  song::Song* S = songOf(app);
  if (ui::ArrangeScreen* A = app.arrangement()) A->linkShow(n.on, n.peers, n.waitBeats > 0);
  if (Sheet* sh = findSheet("abletonlink")) {
    const std::string t = sayState(n, S && S->tempo.on());
    if (sh->note->text() != t) sh->note->setText(t);
  }
}

void fillLink(AppCore& app, Sheet* sh) {
  AppCore* ap = &app;
  frame::Prefs& P = app.frame().prefs;
  sh->body->clearChildren();
  {
    View* r = sh->body->add<View>();
    r->row().alignItems(1).gap(8);
    r->add<ui::Label>("Ableton Link", 2, ui::Label::Ink)->grow();
    for (const char* v : {"off", "on"}) {
      const std::string k = v;
      auto* b = r->add<ui::Button>(k == "on" ? "Enabled" : "Disabled", [ap, k, sh] { ap->frame().prefs.set("link.on", Json(k)); fillLink(*ap, sh); });
      b->toggles().setOn(P.text("link.on") == k);
    }
  }
  {
    View* r = sh->body->add<View>();
    r->row().alignItems(1).gap(8);
    r->add<ui::Label>("Start and stop together", 2, ui::Label::Ink)->grow();
    r->add<ui::Toggle>(P.flag("link.startStop"), [ap](bool on) { ap->frame().prefs.set("link.startStop", Json(on)); });
  }
  {
    View* r = sh->body->add<View>();
    r->row().alignItems(1).gap(6);
    r->add<ui::Label>("Play earlier (your speakers' delay)", 2, ui::Label::Ink)->grow();
    auto* f = r->add<ui::NumberField>(P.number("link.offsetMs"), -100, 300, "ms", 1);
    f->width(80);
    f->onChange = [ap](double v) { ap->frame().prefs.set("link.offsetMs", Json(v)); };
  }
}
}  // namespace

bool linkStep(AppCore& app, double now) {
  ui::ArrangeScreen* A = app.arrangement();
  LinkPump* p = gPump;
  if (!A || !p) return false;
  song::Engine& E = A->engine();
  const song::Engine::LinkWant w = wantOf(app);
  if (w.on != p->sent.on || w.startStop != p->sent.startStop || w.bar != p->sent.bar || w.offsetMs != p->sent.offsetMs) E.linkSet(p->sent = w);
  song::Engine::LinkNow n = E.linkNow();
  if (!n.on) { p->joined = p->run = p->pending = false; p->song = nullptr; showState(app, n); return false; }
  p->others = n.peers;
  song::Song* S = songOf(app);
  if (!S) { showState(app, n); return true; }

  // ---- the tempo
  if (S != p->song) {  // another song: the others keep their tempo, and it comes along
    if (p->song) E.linkFresh();
    p->song = S;
    p->mine = S->bpm;
    p->tried = 0;
    p->run = false;
    if (!n.peers && !S->tempo.on() && !sameTempo(n.bpm, S->bpm)) { E.linkFollowed(S->bpm); E.linkTempo(S->bpm); n.bpm = S->bpm; }
  }
  if (S->tempo.on()) {
    p->mine = S->bpm;
    const bool off = A->playing() && n.peers && std::fabs(n.bpm - w.bpm) > 0.005 * w.bpm;
    if (!A->playing()) p->leads = 0;
    if (!off) p->offSince = -1;
    else if (p->offSince < 0) p->offSince = now;
    else if (now - p->offSince > 0.5 && p->leads < 3) { ++p->leads; p->offSince = -1; E.linkTempo(w.bpm); }  // not for ever: two such songs would fight
  } else {
    if (S->bpm != p->mine) {  // set here: a drag, a tap, undo
      p->mine = S->bpm;
      p->tried = 0;
      p->run = false;
      E.linkFollowed(S->bpm);  // it is out already: the engine need not send it again when it arrives there
      E.linkTempo(S->bpm);
    } else if (n.peers && n.bpm != p->tried && !sameTempo(n.bpm, S->bpm)) {
      p->tried = n.bpm;
      const double round = std::round(n.bpm * 1000) / 1000, v = std::clamp(sameTempo(round, n.bpm) ? round : n.bpm, 20.0, 999.0);
      E.linkFollowed(v);
      if (!p->run) S->endGesture();  // one undo step for the whole move
      S->setBpm(v, true);
      A->edited(true);
      p->mine = S->bpm;
      p->run = true;
      p->followedAt = now;
    }
    if (p->run && now - p->followedAt > 0.5) { p->run = false; S->endGesture(); }
  }

  // ---- Play and Stop
  if (A->playing() != p->plays) { p->plays = A->playing(); p->movedAt = now; }
  if (!p->joined) { p->joined = true; p->theirs = n.playing; }
  if (n.playing != p->theirs) { p->theirs = n.playing; p->pending = w.startStop; }
  if (p->pending && now - p->movedAt > 0.3) {  // a button pressed here a moment ago may still be on its way to the others
    p->pending = false;
    if (n.playing != A->playing()) {
      if (n.playing) { E.linkJoinStart(); A->togglePlay(); } else A->pressStop();
      p->plays = A->playing();
      p->movedAt = now;
    }
  }
  showState(app, n);
  return true;
}

void linkApply(AppCore& app) {
  ui::ArrangeScreen* A = app.arrangement();
  if (!A) return;
  const bool on = app.frame().prefs.text("link.on") == "on";
  if (!on && !gPump) return;  // never used: nothing of it is made
  if (!gPump || gPump->window() != &app.ui()) gPump = app.ui().root()->add<LinkPump>(app);
  gPump->due = 0;
  app.host().callLater(0.01);
}

void linkTimeUp(AppCore& app, double now) {
  LinkPump* p = gPump;
  if (!p || p->due < 0 || now < p->due - 0.003) return;  // somebody else's time
  p->due = -1;
  if (linkStep(app, now) && gPump == p) p->next(now);
}

void installLink(AppCore& app, Reg& C) {
#ifndef __EMSCRIPTEN__  // a page in a browser cannot reach the network this way
  AppCore* ap = &app;
  frame::Prefs& P = app.frame().prefs;
  P.define("link.on", Json(std::string("off")));
  P.define("link.startStop", Json(true));
  P.define("link.offsetMs", Json(0.0));
  linkApply(app);
  C("link.panel", "Ableton Link\u2026", "Transport", "ableton link sync tempo beat network wifi jam together", [ap] {
    Sheet* sh = openSheet(*ap, "abletonlink", std::make_unique<Sheet>("Ableton Link", 420));
    fillLink(*ap, sh);
    showState(*ap, ap->arrangement()->engine().linkNow());
  }, [ap] { return ap->frame().prefs.text("link.on") == "on"; });
#else
  (void)app; (void)C;
#endif
}

}  // namespace fn::rest
