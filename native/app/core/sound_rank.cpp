// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the main device by rank (core/sound_rank.h) and its box in Settings > Audio.
#include "core/sound_rank.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <sstream>

#include "arrange/draw_util.h"
#include "core/device_profiles.h"
#include "core/sound_page.h"
#include "core/ui/face_button.h"
#include "core/ui/widgets.h"
#include "frame/settings.h"

namespace fn {

std::vector<RankedDevice> parseRanks(const std::string& text) {  // a line each: 1 or 0, tab, uid, tab, name
  std::vector<RankedDevice> list;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) {
    const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
    if (b == std::string::npos) continue;
    list.push_back({l.substr(a + 1, b - a - 1), l.substr(b + 1), l.substr(0, a) == "1"});
  }
  return list;
}

std::string ranksText(const std::vector<RankedDevice>& list) {
  std::string t;
  for (auto& d : list) t += std::string(d.on ? "1" : "0") + "\t" + d.uid + "\t" + d.name + "\n";
  return t;
}

int deviceScore(const std::string& name, const std::string& transport, int ins, int outs, bool out, bool systemDefault) {
  using K = DeviceKind;
  DeviceProfile p;
  const K k = deviceKind(name, transport, ins, outs, deviceProfile(name, "", p) ? &p : nullptr);
  std::string l;
  for (char c : name) l += (char)std::tolower((unsigned char)c);
  auto has = [&](const char* w) { return l.find(w) != std::string::npos; };
  const bool camera = has("webcam") || has("camera");
  // a USB microphone with a headphone socket is not where the speakers are
  if (out && (camera || has("microphone") || has("yeti"))) return 35;
  switch (k) {
    case K::Interface: return 100;
    case K::Dac: return out ? 90 : 30;
    case K::Usb: return camera ? 35 : 80;
    case K::Headphones: return 60 + (systemDefault ? 15 : 0);
    case K::BuiltIn: return 50 + (systemDefault ? 15 : 0);
    case K::Display: return 30 + (systemDefault ? 35 : 0);
    // music through a Bluetooth microphone puts the headset in call mode: never by itself
    case K::Bluetooth: return out ? 25 + (systemDefault ? 30 : 0) : 10;
    case K::Virtual: return 5;
    default: return 40 + (systemDefault ? 15 : 0);
  }
}

void mergeRanks(std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here) {
  const bool had = !list.empty();
  auto isHere = [&](const std::string& uid) { return std::any_of(here.begin(), here.end(), [&](const PresentDevice& p) { return p.uid == uid; }); };
  for (auto& p : here) {
    auto same = std::find_if(list.begin(), list.end(), [&](const RankedDevice& d) { return d.uid == p.uid; });
    if (same != list.end()) { same->name = p.name; continue; }
    auto moved = std::find_if(list.begin(), list.end(), [&](const RankedDevice& d) { return d.name == p.name && !isHere(d.uid); });
    if (moved != list.end()) { moved->uid = p.uid; continue; }
    auto at = list.end();
    if (had && p.on && p.score >= 70)
      at = std::find_if(list.begin(), list.end(), [&](const RankedDevice& d) {
        return std::any_of(here.begin(), here.end(), [&](const PresentDevice& q) { return q.uid == d.uid && q.score <= 65; });
      });
    list.insert(at, {p.uid, p.name, p.on});
  }
}

std::string bestRank(const std::vector<RankedDevice>& list, const std::vector<PresentDevice>& here) {
  for (auto& d : list)
    if (d.on) for (auto& p : here) if (p.uid == d.uid) return d.uid;
  return "";
}

namespace {
std::vector<std::string> words(const std::string& s) {
  std::vector<std::string> w(1);
  for (unsigned char c : s) {
    if (std::isalnum(c) || c > 127) w.back() += (char)std::tolower(c);
    else if (!w.back().empty()) w.emplace_back();
  }
  return w;
}
}  // namespace

bool passesAsioOn(const std::string& name) {
  std::string l;
  for (auto& w : words(name)) l += w + " ";
  for (const char* k : {"asio4all", "flexasio", "fl studio", "generic low latency", "built in asio", "steinberg", "jack", "voicemeeter", "koordasio", "asio2wasapi", "wasapi", "realtek", "dvs", "link asio"})
    if (l.find(k) != std::string::npos) return true;
  return false;
}

bool sameMaker(const std::string& a, const std::string& b) {
  static const std::vector<std::string> common = {"usb", "audio", "asio", "driver", "device", "speakers", "speaker", "headphones", "headset", "output", "input", "line", "out", "analog", "analogue", "digital",
                                                  "playback", "recording", "microphone", "mic", "interface", "high", "definition", "windows", "main", "monitor", "default", "sound", "card", "wdm", "the", "and", "for", "series", "pro"};
  const std::vector<std::string> in = words(b);
  for (auto& w : words(a))
    if (w.size() > 2 && !std::isdigit((unsigned char)w[0]) && std::find(common.begin(), common.end(), w) == common.end() && std::find(in.begin(), in.end(), w) != in.end()) return true;
  return false;
}

namespace {

const char* const kExplain =
    "Main device connects by itself, so there is no menu to open again.\n"
    "Rank devices: number 1 is your main one. Plug it in and Fortuan switches to it.\n"
    "Unplug it, switch it off or untick it, and Fortuan goes to the next one, and keeps playing.\n"
    "Output and input each have their own list. A new interface goes above built-in and Bluetooth ones.\n"
    "A device picked by hand stays until a higher one comes or it goes. Picked twice, it moves up.";

void rankList(ui::View* to, SoundPage& sound, bool out, const char* title) {
  SoundPage* const s = &sound;
  to->add<ui::Label>(title, 1, ui::Label::Mut);
  const std::vector<SoundPage::RankRow> rows = s->ranks(out);
  if (rows.empty()) to->add<ui::Label>("None connected", 1, ui::Label::Mut);
  for (size_t i = 0; i < rows.size(); ++i) {
    const SoundPage::RankRow& r = rows[i];
    ui::View* v = to->add<ui::View>();
    v->row().alignItems(1).gap(8).height(26);
    v->add<ui::Label>(std::to_string(i + 1), 2, ui::Label::Mut)->width(18);
    const std::string uid = r.uid;
    auto* tick = v->add<ui::FaceButton>(ui::FaceButton::Tick, "", r.name, [s, out, uid, on = r.on] { s->rankOn(out, uid, !on); });
    tick->setOn(r.on);
    tick->shrink(1);
    v->add<ui::View>()->grow();
    if (r.now || !r.here) v->add<ui::Label>(r.now ? "In use" : "Not connected", 1, r.now ? ui::Label::Accent : ui::Label::Mut);
    auto* up = v->add<ui::FaceButton>(ui::FaceButton::Key, "rankup", "", [s, out, uid] { s->rankMove(out, uid, -1); }, 0, "Rank " + r.name + " higher");
    up->tip = "Rank higher";
    up->setEnabled(i > 0);
    auto* down = v->add<ui::FaceButton>(ui::FaceButton::Key, "rankdown", "", [s, out, uid] { s->rankMove(out, uid, 1); }, 0, "Rank " + r.name + " lower");
    down->tip = "Rank lower";
    down->setEnabled(i + 1 < rows.size());
  }
}

class Explain : public ui::Label {
 public:
  Explain() : ui::Label("?", 3, ui::Label::Mut, 700) { tip = kExplain; tipAlways = true; hitPad = 6; }
  bool hitSelf(SkPoint) const override { return true; }  // words are clear to the pointer; this one explains
};

class RankBox : public ui::Box {
 public:
  explicit RankBox(SoundPage& s) : ui::Box(ui::Box::Panel, 8, true), fS(s) {
    padding(8, 12).gap(4).shrink(0);
    ui::View* head = add<ui::View>();
    head->row().alignItems(1).gap(10).height(26);
    fOn = head->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Connect main device by itself", [this] { fS.setByRank(!fS.byRank()); });
    head->add<ui::View>()->grow();
    head->add<Explain>();
    fLists = add<ui::View>();
    fLists->gap(2);
    // never rebuilt inside a click: a change asks for the next frame
    fS.watchRanks([this, alive = std::weak_ptr<int>(fAlive)] {
      if (alive.expired()) return false;
      if (window()) wakeAt(window()->now());
      return true;
    });
    build();
  }
  void wake(double) override { build(); }

 private:
  void build() {
    fOn->setOn(fS.byRank());
    fLists->clearChildren();
    if (fS.byRank()) addRankLists(fLists, fS);
    relayout();
  }
  SoundPage& fS;
  ui::FaceButton* fOn = nullptr;
  ui::View* fLists = nullptr;
  std::shared_ptr<int> fAlive = std::make_shared<int>(0);
};

// ASIO: the card maker's own driver. In use: its window. Installed, but the card plays through Windows: one press changes that.
class AsioBox : public ui::Box {
 public:
  explicit AsioBox(SoundPage& s) : ui::Box(ui::Box::Panel, 8, true), fS(s) {
    padding(8, 12).gap(4).shrink(0);
    show();
  }
  void wake(double) override { show(); }
  void laidOut() override { if (fNow.any) wakeAt(now() + 1); }

 private:
  void show() {
    const SoundPage::Asio a = fS.asio();
    if (a.text != fNow.text || a.button != fNow.button) {
      fNow = a;
      clearChildren();
      ui::View* head = add<ui::View>();
      head->row().alignItems(1).gap(10).height(26);
      head->add<ui::Label>(a.text, 2)->shrink(1);
      head->add<ui::View>()->grow();
      if (!a.button.empty()) head->add<ui::FaceButton>(ui::FaceButton::Key, "", a.button, [this] { later(); });
      add<ui::Label>("ASIO is a registered trademark of Steinberg Media Technologies GmbH", 1, ui::Label::Mut);
      relayout();
    }
    setHidden(!a.any);
    fNow.any = a.any;
    if (a.any && window()) wakeAt(now() + 1);
  }
  void later() {
    fS.asioGo();
    if (window()) wakeAt(now() + 0.05);  // not now: the press still stands on the button this would replace
  }
  SoundPage& fS;
  SoundPage::Asio fNow;
};

class BigDelay : public ui::View {
 public:
  BigDelay() { width(20).height(38).shrink(0); }
  bool hitSelf(SkPoint) const override { return false; }
  std::string describe() const override { return fText; }
  void set(const std::string& t) { if (t != fText) { fText = t; fW = 0; invalidate(); } }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const float w = std::ceil(ui::textW(x, fText, 32)) + 1;
    if (w != fW) { fW = w; width(w); relayout(); }
    ui::textAt(c, x, fText, 0, 31, 32, x.th.ink);
  }

 private:
  std::string fText;
  float fW = 0;
};

// The delay between a note and the ear, big enough to read while playing a buffer size against it (Ilja, 31 Dec 2026)
class DelayBox : public ui::Box {
 public:
  DelayBox() : ui::Box(ui::Box::Panel, 8, true) {
    row().alignItems(1).gap(14).padding(10, 14).shrink(0);
    fMs = add<BigDelay>();
    ui::View* words = add<ui::View>();
    words->grow().shrink(1).gap(2);
    words->add<ui::Label>("Delay to your ears", 2, ui::Label::Ink);
    fHow = words->add<ui::Label>("", 1, ui::Label::Mut);
    fHow->lines(2);
    show();
  }
  std::string describe() const override { return "delay now"; }
  void wake(double) override {
    for (const ui::View* v = this; v; v = v->parent()) if (v->hidden()) return;  // another page is open: laidOut() begins again
    show();
    wakeAt(now() + 0.5);  // with the page's own read-outs
  }
  void laidOut() override { wakeAt(now() + 0.5); }

 private:
  void show() {
    auto live = [](const char* id) { auto& l = frame::settingLive()[id]; return l.value ? l.value() : std::string("–"); };
    fMs->set(live("audio.nowDelay"));
    fHow->setText(live("audio.nowRate"));
  }
  BigDelay* fMs;
  ui::Label* fHow;
};

}  // namespace

void addDelayBox(ui::View* page) { page->add<DelayBox>(); }
void addRankLists(ui::View* to, SoundPage& sound) { rankList(to, sound, true, "Output"); rankList(to, sound, false, "Input"); }

void addAsioBox(ui::View* page, SoundPage& sound) { page->add<AsioBox>(sound); }

void addRankBox(ui::View* page, SoundPage& sound) { page->add<RankBox>(sound); }

}  // namespace fn
