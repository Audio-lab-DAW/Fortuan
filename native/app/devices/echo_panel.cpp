// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo's own controls in its panel (echo_cells.h): what each does to the settings.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/ui/view.h"
#include "devices/echo_cells.h"
#include "devices/echo_song.h"
#include "devices/panel.h"

namespace fn::dev {

namespace {
const char* const kUse[] = {"slap", "groove", "throw", "wide", "dub"};  // presets of the catalog (tools/native-lab/echo_device.py)
const char* const kPads[] = {"Clean", "Reel", "Worn", "Bucket", "Phone", "Oil"};
constexpr struct { double beat, swing; } kGroove[] = {{.5, 0}, {.75, 0}, {2. / 3, 0}, {.5, 60}};
std::string hz(double v) { char b[32]; std::snprintf(b, sizeof b, v < 1000 ? "%.0f Hz" : "%.1f kHz", v < 1000 ? v : v / 1000); return b; }
}  // namespace

void DevicePanel::addEchoCell(ui::View* to, const std::string& k) {
  auto turned = [this](std::vector<std::string> keys) {
    fS.preset.clear();
    sync();
    for (auto& q : keys) emit(q);
  };
  if (catchCell(k)) { addCatchCell(to, k); return; }
  if (k == "@use") {
    fEchoUse = to->add<EchoStrip>("Start with", std::vector<EchoStrip::Cell>{{"", "Slap", "one short echo that thickens a voice"}, {"", "Groove", "a dotted echo that dances around the notes"},
        {"", "Throw", "only the end of a phrase echoes"}, {"", "Wide", "a short echo to both sides"}, {"", "Dub", "long, dark echoes from the end of a phrase"}}, 5, fD.color);
    fEchoUse->onPick = [this](int i) {
      for (size_t n = 0; n < fD.presets.size(); ++n) if (fD.presets[n].id == kUse[i]) applyPreset((int)n);
    };
  } else if (k == "@pads") {
    fEchoPads = to->add<EchoStrip>("Character", std::vector<EchoStrip::Cell>{{"Clean", "Clean", "nothing added"}, {"Reel", "Reel", "a good tape machine: soft and warm"}, {"Worn", "Worn", "an old tape that wobbles"},
        {"Bucket", "Bucket", "dark analogue echo"}, {"Phone", "Phone", "small and thin"}, {"Oil", "Oil", "an oil can: dark, it swims"}, {"more", "More", "ten other machines", 2}}, 4, fD.color);
    auto menu = [this](SkPoint at) { if (const ChoiceDef* ch = fD.choice("mach")) choiceMenu(ch, at); };
    fEchoPads->onMenu = menu;
    fEchoPads->onPick = [this, menu, turned](int i) {
      if (i > 5) { const SkRect w = fEchoPads->winRect(), r = fEchoPads->cell(i); menu({w.left() + r.left(), w.top() + r.bottom() + 2}); return; }
      if (fS.s["mach"] == kPads[i]) return;
      fS.s["mach"] = kPads[i];
      turned({"c:mach"});
    };
  } else if (k == "@groove") {
    fEchoGroove = to->add<EchoStrip>("Rhythm", std::vector<EchoStrip::Cell>{{"", "Straight", "every 1/8"}, {"", "Dotted", "every 1/8 dotted: between the beats"}, {"", "Triplet", "every 1/4 triplet"}, {"", "Gallop", "every 1/8, each second one late"}}, 4, fD.color);
    fEchoGroove->onPick = [this, turned](int i) {
      fS.v["beat"] = kGroove[i].beat;
      fS.v["swing"] = kGroove[i].swing;
      fS.nl.erase("beat");
      turned({"beat", "swing"});
    };
  } else if (k == "@throw") {
    auto* b = to->add<HoldButton>("Throw", fD.color);
    b->tip = "Hold while the song plays: what plays now echoes, and its notes light up";
    b->onHold = [this](bool down) { echoHeld(down); };
  } else if (k == "@lamps") {
    fEchoLamps = to->add<EchoLamps>();
    fEchoLamps->onFix = [this](int i, float v) { echoFix(i, v); };
  }
}

void DevicePanel::syncEcho() {
  if (fEchoUse) {
    int at = -1;
    for (int i = 0; i < 5; ++i) if (fS.preset == kUse[i]) at = i;
    fEchoUse->set(at);
  }
  if (fEchoPads) {
    const auto it = fS.s.find("mach");
    const std::string m = it == fS.s.end() || it->second.empty() ? "Reel" : it->second;
    int at = 6;
    for (int i = 0; i < 6; ++i) if (m == kPads[i]) at = i;
    fEchoPads->set(at);
    fEchoPads->rename(6, at == 6 ? m : "More");
  }
  if (fEchoGroove) {
    int at = -1;
    for (int i = 0; i < 4; ++i) if (std::fabs(fS.get(fD, "beat") / kGroove[i].beat - 1) < 1e-3 && std::fabs(fS.get(fD, "swing") - kGroove[i].swing) < .5) at = i;
    fEchoGroove->set(at);
  }
  if (fHost && fHost->echoLook && !fEchoHeld) fHost->echoLook(fS.id, -1);
}

void DevicePanel::echoLook() {
  if (!fHost || !fHost->echoLook || fEchoHeld) return;
  fHost->echoLook(fS.id, -1);
  fPic->invalidate();
}

void DevicePanel::echoTold(const std::vector<float>& r) { if (fEchoLamps && r.size() >= 5) fEchoLamps->set(&r[2]); }

// while Throw is held the way into the echo is open; the notes that sounded then are picked when it is let go
void DevicePanel::echoHeld(bool down) {
  if (!fHost || down == fEchoHeld) return;
  const auto feed = fS.s.find("feed");
  if (down) {
    if (fHost->echoHold) fHost->echoHold(fS.id, true);
    if (fHost->echoThrow && (feed == fS.s.end() || feed->second.empty() || feed->second == "all")) fHost->echoThrow(fS.id, "none");  // from here on only what is thrown
    if (fHost->echoLook) fHost->echoLook(fS.id, -1);
    fEchoSpans.clear();
    fEchoHeld = true;
    return;
  }
  fEchoHeld = false;
  if (fHost->echoHold) fHost->echoHold(fS.id, false);
  const auto spans = std::move(fEchoSpans);
  fEchoSpans.clear();
  for (auto& [a, z] : spans) {
    char b[80];
    std::snprintf(b, sizeof b, "span|%.6f|%.6f", a, z);
    if (z - a > .02 && fHost->echoThrow) fHost->echoThrow(fS.id, b);
  }
  echoLook();
}

void DevicePanel::echoBeat(double beat) {
  if (fEchoHeld) {
    if (fEchoSpans.empty() || beat < fEchoAt - 1e-6) fEchoSpans.push_back({beat, beat});  // it begins; the loop went round
    else fEchoSpans.back().second = beat;
    if (const EchoSong* e = echoSong(fS.id); e && fEchoSpans.back().second > fEchoSpans.back().first) {  // the notes light up as they are caught
      const auto [a, z] = fEchoSpans.back();
      EchoSong n = *e;
      bool any = false;
      for (auto& q : n.chips) if (!q.own && q.e > a && q.b < z) q.own = any = true;
      if (any) { setEchoSong(fS.id, std::move(n)); fPic->invalidate(); }
    }
  } else if (fHost && fHost->echoLook) {
    const EchoSong* e = echoSong(fS.id);
    if (!e || beat < e->from || beat >= e->from + EchoSong::kLen) { fHost->echoLook(fS.id, beat); fPic->invalidate(); }
  }
  fEchoAt = beat;
}

// the smallest change that takes the fault away, by how far the lamp stands over its line (dev_echo.h drRead). One that is still lit
// afterwards can be clicked again
void DevicePanel::echoFix(int lamp, float v) {
  std::vector<std::string> keys;
  std::string says;
  auto down = [&](double dB) {
    const double was = fS.get(fD, "lev"), to = std::max(-30.0, was - std::max(1.0, std::ceil(dB)));
    if (to == was) return;
    fS.v["lev"] = to;
    keys.push_back("lev");
    char b[64];
    std::snprintf(b, sizeof b, "Echo volume %.0f to %.0f dB", was, to);
    says += (says.empty() ? "" : ", ") + std::string(b);
  };
  if (lamp == 0) {  // too much under 200 Hz: a higher Low cut, 12 dB an octave
    double over = (v - .9) * 10;
    const double was = fS.get(fD, "lowc"), to = std::clamp(was * std::pow(2, over / 12), was, std::max(was, 400.0));
    if (to > was * 1.01) { fS.v["lowc"] = std::round(to); keys.push_back("lowc"); says = "Low cut " + hz(was) + " to " + hz(to); over -= 12 * std::log2(to / was); }
    if (over > 1) down(over);
  } else if (lamp == 1) {  // loud while the melody plays: Duck is up to 20 dB
    double over = (v - .9) * 9;
    const double was = fS.get(fD, "room"), to = std::min(100.0, std::ceil(was + over * 5));
    if (to > was) { fS.v["room"] = to; keys.push_back("room"); char b[64]; std::snprintf(b, sizeof b, "Duck %.0f to %.0f %%", was, to); says = b; over -= (to - was) / 5; }
    if (over > 1) down(over);
  } else {  // left and right take each other away
    const double was = fS.get(fD, "width"), to = std::floor(was * std::clamp(.85 / v, .3, .95));
    fS.v["width"] = to;
    keys.push_back("width");
    char b[64];
    std::snprintf(b, sizeof b, "Stereo width %.0f to %.0f %%", was, to);
    says = b;
  }
  if (keys.empty()) return;
  static const char* const kName[3] = {"Mud", "Crowded", "Mono"};
  fS.preset.clear();
  sync();
  for (auto& k : keys) emit(k);
  if (window()) window()->notify(std::string(kName[lamp]) + " repaired: " + says, 1);
}

}  // namespace fn::dev
