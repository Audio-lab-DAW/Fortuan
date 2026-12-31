// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Match and Dry in the Limiter's listening strip (listen_keys.h), and the dock's side of it.
#include "devices/listen_keys.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/ui/theme.h"
#include "core/ui/widgets.h"
#include "devices/dock.h"
#include "devices/panel.h"
#include "devices/song_link.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "json.h"
#include "scene.h"

namespace fn::dev {

// the line between Dry and its =: blue while they belong together, and running empty while the song is held down
class ListenKeys::Line : public ui::View {
 public:
  Line() { width(12).height(20).shrink(0); }
  void set(bool tied, float full) {
    if (tied == fTied && std::fabs(full - fFull) < .01f) return;
    fTied = tied; fFull = full;
    invalidate();
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const float y = bounds().centerY() - 1, w = bounds().width();
    SkPaint p;
    p.setColor(x.th.line);
    if (!fTied) {  // broken
      c->drawRect(SkRect::MakeXYWH(0, y, 3, 2), p);
      c->drawRect(SkRect::MakeXYWH(w - 3, y, 3, 2), p);
      return;
    }
    p.setColor(ui::mix(x.th.lab, x.th.line, .4f));
    c->drawRect(SkRect::MakeXYWH(0, y, w, 2), p);
    p.setColor(x.th.accent);
    c->drawRect(SkRect::MakeXYWH(0, y, w * fFull, 2), p);
  }
  bool hitSelf(SkPoint) const override { return false; }

 private:
  bool fTied = true;
  float fFull = 0;
};

// Dry: a click switches it, a longer hold is a quick look
class ListenKeys::HoldKey : public ui::FaceButton {
 public:
  HoldKey(ListenKeys* k) : FaceButton(Key, "dry", "Dry", [] {}), fK(k) {}
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.kind == PointerEvent::Down && e.button == 0) { fWas = fK->fS.dry; fAt = now(); if (!fWas) fK->fPress(Dry); }
    const bool r = FaceButton::pointer(e, p);
    if (e.kind == PointerEvent::Up && fAt > 0) {
      const bool held = now() - fAt > .4;
      fAt = 0;
      if ((fWas || held) && fK->fS.dry) fK->fPress(Dry);
    }
    return r;
  }

 private:
  ListenKeys* fK;
  bool fWas = false;
  double fAt = 0;
};

ListenKeys::ListenKeys(std::function<void(Press)> press) : fPress(std::move(press)) {
  row().alignItems(1).shrink(0);
  match = add<ui::FaceButton>(ui::FaceButton::Key, "equals", "Match", [this] { fPress(Match); });
  match->tip = "Match: hear it as loud as song without it, so you judge sound, not loudness. Never exported";
  match->height(20);
  match->minWidth(84);
  add<ui::View>()->width(6).height(20).shrink(0);
  dry = add<HoldKey>(this);
  dry->tip = "Dry: song without the Limiter. Hold for a quick look. Never exported";
  dry->height(20);
  fLine = add<Line>();
  tie = add<ui::FaceButton>(ui::FaceButton::Key, "", "=", [this] { fPress(Tie); });
  tie->tip = "Fair Dry: when Dry goes off, limited song stays as quiet for 2 seconds. Click to break the line";
  tie->height(20);
}

void ListenKeys::says() {
  char t[24] = "Match";
  if (fS.match) std::snprintf(t, sizeof t, "%s%.1f dB", fDb < -.05f ? "\xE2\x88\x92" : fDb > .05f ? "+" : "", std::fabs(fDb));
  if (match->label()->text() != t) match->label()->setText(t);
}

void ListenKeys::set(const EarState& s) {
  fS = s;
  const double t = now();
  match->setOn(s.match);
  dry->setOn(s.dry);
  tie->setOn(s.tie && (s.dry || t < s.until));
  fLine->set(s.tie, s.dry ? 1.f : t < s.until ? (float)((s.until - t) / EarState::kHold) : 0.f);
  says();
  if (t < s.until) { animate(); due(); }
}

void ListenKeys::told(const std::vector<float>& r) {
  if (r.size() < 10 || std::fabs(r[9] - fDb) < .15f) return;
  fDb = r[9];
  if (fS.match) says();
}

void ListenKeys::due() {
  double t = 0;
  for (double q : {fAgain, fS.until}) if (q > now() && (t == 0 || q < t)) t = q;
  if (t > 0) wakeAt(t);
}

bool ListenKeys::tick(double t) {
  const bool on = !fS.dry && t < fS.until;
  fLine->set(fS.tie, fS.dry ? 1.f : on ? (float)((fS.until - t) / EarState::kHold) : 0.f);
  if (!on) tie->setOn(fS.tie && fS.dry);
  return on;
}

void ListenKeys::wake(double t) {
  const bool over = fS.until > 0 && t >= fS.until - 1e-6, more = fAgain > 0 && t >= fAgain - 1e-6;
  if (over) fS.until = 0;
  if (more) fAgain = 0;
  if (over || more) fPress(Again);
  due();
}

// ---- the dock: one Limiter at a time is listened to. It ends as Difference does (difference.cpp)
EarState DevicesDock::earOf(const std::string& track, const std::string& fx) const {
  if (track == fEarTrack && fx == fEarFx) return fEar;
  EarState none;
  none.tie = fEar.tie;
  return none;
}

bool DevicesDock::sendEar(int mode) {
  const int at = slotIn(fEarTrack, fEarFx);
  if (at < 0 || !params) return false;
  params("[{\"n\":" + fm::json::toText(fm::Value::str(fEarTrack)) + ",\"k\":\"fx\",\"i\":" + std::to_string(at) + ",\"p\":{\"ear\":" + std::to_string(mode) + "}}]");
  return true;
}

void DevicesDock::pressEar(const std::string& id, ListenKeys::Press k) {
  if (cur() < 0 || !window()) return;
  const std::string tid = trackId();
  const double t = window()->now();
  if (k == ListenKeys::Again) {
    if (tid == fEarTrack && id == fEarFx) { if (t >= fEar.until) fEar.until = 0; sendEar(fEar.mode(t)); }
    return;
  }
  if (k != ListenKeys::Tie && (tid != fEarTrack || id != fEarFx)) {
    endEar();
    if (slotIn(tid, id) < 0) { window()->notify("The Limiter is off. Switch it on to compare.", 0); return; }
    fEarTrack = tid;
    fEarFx = id;
  }
  if (k == ListenKeys::Match) fEar.match = !fEar.match;
  else if (k == ListenKeys::Dry) {
    fEar.dry = !fEar.dry;
    fEar.until = !fEar.dry && fEar.tie && !fEar.match ? t + EarState::kHold : 0;
  } else {
    fEar.tie = !fEar.tie;
    fEar.until = 0;
  }
  if (!fEarFx.empty()) sendEar(fEar.mode(t));
  earLooks();
}

void DevicesDock::endEar() {
  if (fEarFx.empty()) return;
  if (fEar.on(window() ? window()->now() : 0)) sendEar(0);
  const bool tie = fEar.tie;
  fEar = {};
  fEar.tie = tie;
  fEarTrack.clear();
  fEarFx.clear();
  earLooks();
}

// after a change of the song or of what shows. The engine may have made the device new, so it hears once more what is on
void DevicesDock::syncEar() {
  if (fEarFx.empty() || !window() || !fEar.on(window()->now())) return;
  const bool inDock = !hidden() && !fFolded && !fClipOn && cur() >= 0 && trackId() == fEarTrack && !diffFolded(fEarTrack, fEarFx);
  if ((!inDock && !floatOf(fEarTrack, fEarFx)) || slotIn(fEarTrack, fEarFx) < 0) { endEar(); return; }
  sendEar(fEar.mode(window()->now()));
  earLooks();
  for (DevicePanel* p : fChain->panels()) if (p->state().id == fEarFx && p->listenKeys()) p->listenKeys()->again(.6);
}

void DevicesDock::earLooks() {
  for (DevicePanel* p : fChain->panels()) if (p->listenKeys() && cur() >= 0) p->listenKeys()->set(earOf(trackId(), p->state().id));
  eachFloat([this](int t, DevicePanel& p) { if (p.listenKeys() && t >= 0) p.listenKeys()->set(earOf(std::string(fTracks.at((size_t)t).get("id").str()), p.state().id)); });
}

// the Limiter's picture has something new of the song (limiter_song.h)
void DevicesDock::limiterLooks() {
  flush();
  setTracks(fm::Value(fTracks));
  limiterDraw();
}
void DevicesDock::pictureNews(const char* type) {
  auto draw = [type](DevicePanel& p) { if (p.state().type == type && p.picture()) p.picture()->invalidate(); };
  for (DevicePanel* p : fChain->panels()) draw(*p);
  eachFloat([&](int, DevicePanel& p) { draw(p); });
}

}  // namespace fn::dev
