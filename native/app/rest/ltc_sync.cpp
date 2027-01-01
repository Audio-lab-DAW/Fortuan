// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: audio time code, LTC (Ilja, 31 Dec 2026). The window, its settings, and following: when time code arrives the
// song goes to that place and plays, a jump in it moves the song, and when it ends the song stops. 421Thalamus makes and reads
// the signal and takes up the small drift between the two clocks itself (engine/thalamus/parts/ltc.inc).
// Prefs: ltc.send, .out, .rate, .level, .start, .sendLateMs, .follow, .in, .followLateMs, .freewheelMs. The input is the one in
// Settings > Audio.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "song/engine.h"
#include "../../engine/mix/np_ltc.h"

namespace fn::rest {

using frame::Json;
namespace ltc = al::ltc;

// "hh:mm:ss:ff" (also with ; . or spaces; fewer parts count from the right: "90:00" = 90 s). false: not a time
bool ltcParse(const std::string& s, int rate, double& seconds) {
  int v[4] = {0, 0, 0, 0}, n = 0; bool digit = false;
  for (char c : s) {
    if (c >= '0' && c <= '9') { if (!digit) { if (n == 4) return false; ++n; digit = true; } v[n - 1] = v[n - 1] * 10 + (c - '0'); if (v[n - 1] > 999) return false; }
    else if (c == ':' || c == ';' || c == '.' || c == ' ') digit = false;
    else return false;
  }
  if (!n) return false;
  int f[4] = {0, 0, 0, 0};
  for (int i = 0; i < n; ++i) f[4 - n + i] = v[i];
  if (f[0] > 23 || f[1] > 59 || f[2] > 59 || f[3] >= ltc::countOf(rate)) return false;
  seconds = ltc::secondsOf({f[0], f[1], f[2], f[3]}, rate);
  return true;
}
std::string ltcText(double seconds, int rate) {
  const ltc::Tc t = ltc::tcOf((long long)std::floor(std::max(0.0, seconds) * ltc::fpsOf(rate) + 1e-6), rate);
  char b[16]; std::snprintf(b, sizeof b, "%02d:%02d:%02d%c%02d", t.hh, t.mm, t.ss, rate == ltc::k2997df ? ';' : ':', t.ff);
  return b;
}

namespace {

double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// what following has done: it only stops a song it started itself, and a Stop pressed by hand holds until the time code ends
struct Follow {
  bool ours = false, held = false; double jumped = -1e9, ahead = 0.02;   // ahead: how far past the time code a jump aims, learned
  bool measure = false; std::string input; double asked = -1e9;
} gF;

song::Engine::LtcWant wantOf(AppCore& app) {
  frame::Prefs& P = app.frame().prefs;
  song::Engine::LtcWant w;
  w.send = P.flag("ltc.send"); w.out = (int)P.number("ltc.out"); w.rate = ltc::clampRate((int)P.number("ltc.rate"));
  w.levelDb = P.number("ltc.level"); w.sendLateMs = P.number("ltc.sendLateMs"); w.followLateMs = P.number("ltc.followLateMs");
  if (!ltcParse(P.text("ltc.start"), w.rate, w.startSec)) w.startSec = 0;
  w.follow = P.flag("ltc.follow"); w.in = (int)P.number("ltc.in"); w.freewheelMs = P.number("ltc.freewheelMs");
  w.inUid = P.text("audio.input");
  return w;
}

class LtcPump;
LtcPump* gPump = nullptr;
void apply(AppCore& app);
std::string statusLine(AppCore& app);

class LtcPump : public View {
 public:
  explicit LtcPump(AppCore& app) : fApp(app) { width(0).height(0); setHidden(true); }
  ~LtcPump() override { if (gPump == this) gPump = nullptr; }
  void wake(double now) override {
    frame::Prefs& P = fApp.frame().prefs;
    const bool follow = P.flag("ltc.follow");
    Sheet* sh = findSheet("ltc");
    if (follow) ltcFollowApply(fApp, nowSec());
    if (sh) sh->note->setText(statusLine(fApp));
    if (follow || sh) wakeAt(now + (follow ? 0.02 : 0.1));
  }
  bool hitSelf(SkPoint) const override { return false; }
 private:
  AppCore& fApp;
};

void apply(AppCore& app) {
  ui::ArrangeScreen* A = app.arrangement();
  if (!A) return;
  const song::Engine::LtcWant w = wantOf(app);
  gF.input = w.inUid; gF.asked = nowSec();
  A->engine().ltcSet(w);
  if (!w.follow) { gF.ours = gF.held = false; }
  if (!gPump || gPump->window() != &app.ui()) gPump = app.ui().root()->add<LtcPump>(app);
  gPump->wakeAt(0);
}

std::string statusLine(AppCore& app) {
  ui::ArrangeScreen* A = app.arrangement();
  if (!A) return "";
  const song::Engine::LtcWant w = wantOf(app);
  const song::Engine::LtcNow n = A->engine().ltcNow();
  std::string s;
  if (w.follow) {
    if (!n.inputOpen) s = n.why.empty() ? "Opening input." : "No input: " + n.why + ".";
    else if (w.in >= n.inChannels && n.inChannels > 0) s = "That input has " + std::to_string(n.inChannels) + " channels.";
    else if (!n.locked) s = n.inPeak > 0.01f ? "Sound on input " + std::to_string(w.in + 1) + ", no time code in it." : "Waiting for time code on input " + std::to_string(w.in + 1) + ".";
    else {
      char b[96]; std::snprintf(b, sizeof b, "Following %s at %s fps", ltcText(n.heardSec, n.heardRate).c_str(), ltc::nameOf(n.heardRate));
      s = b;
      if (gF.held) s += ". Stopped by hand, waits for next start";
      else if (A->playing()) { std::snprintf(b, sizeof b, ", %.1f ms apart", std::fabs(n.errMs)); s += b; }
      s += ".";
    }
  }
  if (w.send) {
    if (!s.empty()) s += " ";
    if (n.outChannels > 0 && w.out >= n.outChannels) s += "Output device has " + std::to_string(n.outChannels) + " outputs.";
    else s += n.sendSec >= 0 ? "Sending " + ltcText(n.sendSec, w.rate) + "." : "Sends while song plays.";
  }
  return s.empty() ? "Time code is a sound: run a cable from that output to other gear." : s;
}

void fill(AppCore& app, Sheet* sh) {
  AppCore* ap = &app;
  frame::Prefs& P = app.frame().prefs;
  sh->body->clearChildren();
  const song::Engine::LtcNow now = app.arrangement() ? app.arrangement()->engine().ltcNow() : song::Engine::LtcNow();
  auto row = [&](const char* label) {
    View* r = sh->body->add<View>();
    r->row().alignItems(1).gap(6);
    r->add<ui::Label>(label, 2, ui::Label::Ink)->grow();
    return r;
  };
  auto set = [ap, sh](const char* key, Json v) { ap->frame().prefs.set(key, v); apply(*ap); fill(*ap, sh); };
  auto toggle = [&](const char* key, const char* label) {
    std::string k = key;
    row(label)->add<ui::Toggle>(P.flag(key), [set, k](bool on) { set(k.c_str(), Json(on)); });
  };
  auto channels = [&](const char* key, const char* label, int count) {
    View* r = row(label);
    const int cur = (int)P.number(key); const std::string k = key;
    for (int i = 0; i < std::min(16, std::max({2, count, cur + 1})); ++i) {
      auto* b = r->add<ui::Button>(std::to_string(i + 1), [set, k, i] { set(k.c_str(), Json((double)i)); });
      b->toggles().setOn(cur == i);
    }
  };
  auto number = [&](const char* key, const char* label, double lo, double hi, const char* unit) {
    auto* f = row(label)->add<ui::NumberField>(P.number(key), lo, hi, unit, 0);
    f->width(80); f->step = 1;
    const std::string k = key;
    f->onChange = [ap, k](double v) { ap->frame().prefs.set(k, Json(v)); apply(*ap); };
  };
  {
    View* r = row("Frames a second");
    const int cur = (int)P.number("ltc.rate");
    for (int i = 0; i < ltc::kRates; ++i) {
      auto* b = r->add<ui::Button>(ltc::nameOf(i), [set, i] { set("ltc.rate", Json((double)i)); });
      b->toggles().setOn(cur == i);
    }
  }
  {
    auto* f = row("Song starts at")->add<ui::TextField>(P.text("ltc.start"), "00:00:00:00", 120);
    f->onEnter = [ap, set](const std::string& t) {
      double s = 0; const int rate = (int)ap->frame().prefs.number("ltc.rate");
      set("ltc.start", Json(ltcParse(t, rate, s) ? ltcText(s, rate) : ap->frame().prefs.text("ltc.start")));
    };
  }
  toggle("ltc.send", "Send time code");
  channels("ltc.out", "On output (carries nothing else)", now.outChannels);
  number("ltc.level", "Level", -40, 0, "dB");
  number("ltc.sendLateMs", "Send later by", -500, 500, "ms");
  toggle("ltc.follow", "Follow time code");
  channels("ltc.in", "From input", now.inChannels);
  number("ltc.followLateMs", "Follow later by", -500, 500, "ms");
  number("ltc.freewheelMs", "Keep going after lost signal", 0, 5000, "ms");
  sh->note->setText(statusLine(app));
}
}  // namespace

// one look at the time code: start, move or stop the song. now: a steady clock in seconds
void ltcFollowApply(AppCore& app, double now) {
  ui::ArrangeScreen* A = app.arrangement();
  song::Song* S = songOf(app);
  if (!A || !S || !app.frame().prefs.flag("ltc.follow")) return;
  const song::Engine::LtcWant w = wantOf(app);
  const song::Engine::LtcNow n = A->engine().ltcNow();
  // the input in Settings changed, or it could not be opened: ask again
  if (w.inUid != gF.input || (!n.inputOpen && now - gF.asked > 2)) { gF.input = w.inUid; gF.asked = now; A->engine().ltcSet(w); return; }
  const bool playing = A->playing();
  if (!n.locked) {
    if (gF.ours && playing) A->stop();
    gF.ours = gF.held = false;
    return;
  }
  if (gF.ours && !playing && now - gF.jumped > 0.3) { gF.ours = false; gF.held = true; }   // stopped by hand
  if (gF.held) return;
  const double song = n.heardSec - w.startSec - w.followLateMs * 1e-3;
  if (song < 0) return;   // the time code is not at the song yet
  if (now - gF.jumped < 0.6) return;   // the last jump settles
  if (playing) {
    if (gF.measure) { gF.measure = false; gF.ahead = std::max(0.0, std::min(0.5, gF.ahead + n.errMs * 1e-3)); }
    if (std::fabs(n.errMs) <= 80) { gF.ours = true; return; }
  }
  const double beat = S->tempo.beatOf(song + gF.ahead);
  A->locate(beat);
  if (!playing) A->play(beat);
  gF.ours = true; gF.jumped = now; gF.measure = true;
}

void installLtc(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  frame::Prefs& P = app.frame().prefs;
  P.define("ltc.send", Json(false));
  P.define("ltc.out", Json(1.0));
  P.define("ltc.rate", Json((double)ltc::k25));
  P.define("ltc.level", Json(-12.0));
  P.define("ltc.start", Json(std::string("00:00:00:00")));
  P.define("ltc.sendLateMs", Json(0.0));
  P.define("ltc.follow", Json(false));
  P.define("ltc.in", Json(0.0));
  P.define("ltc.followLateMs", Json(0.0));
  P.define("ltc.freewheelMs", Json(500.0));
  gF = Follow();
  if (P.flag("ltc.send") || P.flag("ltc.follow")) apply(app);
  C("ltc.sync", "Audio time code\u2026", "Transport", "ltc smpte timecode time code sync chase lock video lights tape", [ap] {
    apply(*ap);
    fill(*ap, openSheet(*ap, "ltc", std::make_unique<Sheet>("Audio time code", 560)));
    if (gPump) gPump->wakeAt(0);
  }, [ap] { return ap->frame().prefs.flag("ltc.send") || ap->frame().prefs.flag("ltc.follow"); });
}

}  // namespace fn::rest
