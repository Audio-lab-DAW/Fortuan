// Fortuan OS: the first start (os/first.h).
#include "os/first.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/app_core.h"
#include "core/ui/face_button.h"
#include "core/ui/widgets.h"
#include "frame/settings.h"
#include "frame/settings_backup.h"
#include "os/radio.h"
#include "os/system.h"
#include "rest/rest_util.h"

namespace fn::os {
using frame::Json;

namespace {
std::string whole(const std::string& file) { std::ifstream f(file, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
std::string nameOf(const std::string& list, const std::string& value) {  // "ch:fr_mac" → "French (Switzerland, Macintosh)"
  for (const std::string& c : frame::settingChoices()[list]) if (c.rfind(value + "|", 0) == 0) return c.substr(value.size() + 1);
  return value;
}
bool there(const std::string& list, const std::string& value) { return nameOf(list, value) != value; }
}  // namespace

Guess guessFrom(const std::string& s) {
  // Apple's numbers for its keyboards (AppleKeyboardLayouts, the ones a MacBook is sold with), X's name, the country
  static const struct { int id; const char *layout, *land; } K[] = {
      {0, "us", ""}, {252, "us", ""}, {15000, "us:intl", ""}, {2, "gb:mac", "GB"}, {250, "gb", "GB"}, {50, "ie", "IE"}, {1, "fr:mac", "FR"}, {1111, "fr:mac", "FR"}, {251, "fr:mac", ""},
      {3, "de:mac", "DE"}, {253, "de:mac", ""}, {92, "at:mac", "AT"}, {6, "be", "BE"}, {18, "ch:fr_mac", "CH"}, {19, "ch:de_mac", "CH"}, {26, "nl:mac", "NL"}, {4, "it:mac", "IT"},
      {223, "it:mac", "IT"}, {8, "es", "ES"}, {87, "es", "ES"}, {10, "pt:mac", "PT"}, {72, "br", "BR"}, {128, "br", "BR"}, {9, "dk:mac", "DK"}, {12, "no:mac", "NO"}, {7, "se:mac", "SE"},
      {224, "se:mac", "SE"}, {17, "fi:mac", "FI"}, {29, "us", "CA"}, {80, "ca", "CA"}, {15, "us", "AU"}};
  Guess g;
  const size_t c = s.rfind(':');
  if (c == std::string::npos || c + 1 >= s.size() || s.find_first_not_of("-0123456789", c + 1) != std::string::npos) return g;
  const int id = std::atoi(s.c_str() + c + 1);
  std::string land;
  for (const auto& k : K) if (k.id == id) { g.layout = k.layout; land = k.land; }
  // not "en-GB": that is macOS's English in every country, and a Mac in Brussels got London's time (Ilja, 28 Dec 2026)
  if (const size_t d = s.find_first_of("-_"); s.rfind("en-GB", 0) != 0 && s.rfind("en_GB", 0) != 0 && d != std::string::npos && d + 3 <= c && std::isupper((unsigned char)s[d + 1]) && std::isupper((unsigned char)s[d + 2]) && d + 3 == c) land = s.substr(d + 1, 2);
  if (land.empty() || land == "US" || land == "CA" || land == "AU" || land == "BR") return g;  // several time zones: it does not guess
  std::ifstream f("/usr/share/zoneinfo/zone.tab");
  for (std::string l; std::getline(f, l);) {
    std::istringstream in(l);
    std::string a, where, zone;
    in >> a >> where >> zone;
    if (a == land) { g.zone = zone; break; }  // the first of a country is its capital's
  }
  return g;
}
std::string rememberedKeyboard() {
  const char* d = std::getenv("FORTUAN_OS_EFI");
  std::string s = whole(std::string(d && *d ? d : "/sys/firmware/efi/efivars") + "/prev-lang:kbd-7c436110-ab2a-4bbb-a880-fe41995c9f82");
  s = s.size() > 4 ? s.substr(4) : "";  // four bytes of its own before every value
  return s.substr(0, s.find('\0'));
}

std::vector<Gear> readGear(const std::string& inputs, const std::string& cards, const std::function<bool(int)>& sounds) {
  std::vector<Gear> v;
  auto add = [&v](std::string name, const std::string& kind) {
    if (std::none_of(v.begin(), v.end(), [&](const Gear& g) { return g.name == name && g.kind == kind; })) v.push_back({std::move(name), kind});
  };
  std::istringstream in(inputs + "\n\n");
  std::string name, hand, ev, prop, l;
  auto quoted = [](const std::string& s) { const size_t a = s.find('"'), b = s.rfind('"'); return a != std::string::npos && b > a ? s.substr(a + 1, b - a - 1) : std::string(); };
  while (std::getline(in, l)) {
    if (l.rfind("N: ", 0) == 0) name = quoted(l);
    else if (l.rfind("H: ", 0) == 0) hand = l;
    else if (l.rfind("B: EV=", 0) == 0) ev = l.substr(6);
    else if (l.rfind("B: PROP=", 0) == 0) prop = l.substr(8);
    else if (l.empty()) {
      const unsigned long e = std::strtoul(ev.c_str(), nullptr, 16), p = std::strtoul(prop.c_str(), nullptr, 16);
      if (hand.find("mouse") != std::string::npos) add(name, p & 1 ? "Trackpad" : "Mouse");
      else if (hand.find("kbd") != std::string::npos && (e & 0x120002) == 0x120002 && !(p & 1)) add(name, "Keyboard");  // keys that repeat, and lamps: not a power button
      name = hand = ev = prop = "";
    }
  }
  std::istringstream c(cards);  // " 1 [Audio          ]: USB-Audio - Scarlett 2i2 USB"
  while (std::getline(c, l)) if (const size_t b = l.find("]: "); b != std::string::npos) if (const size_t d = l.find(" - ", b); d != std::string::npos) add(l.substr(d + 3), !sounds || sounds(std::atoi(l.c_str())) ? "Sound" : "Controller");
  return v;
}
std::vector<Gear> gear() {
  const char* t = std::getenv("FORTUAN_OS_GEAR");
  const std::string snd = t && *t ? std::string(t) + "/asound" : "/proc/asound";
  return readGear(whole(t && *t ? std::string(t) + "/input" : "/proc/bus/input/devices"), whole(snd + "/cards"), [&](int n) {  // one that has only MIDI plays nothing
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(snd + "/card" + std::to_string(n), ec)) if (e.path().filename().string().rfind("pcm", 0) == 0) return true;
    return false;
  });
}

namespace {
class FirstSheet : public rest::Sheet {
 public:
  explicit FirstSheet(System& s) : Sheet("Is this right?", 460), fS(s), fP(s.app.frame().prefs) {
    fRows = body->add<ui::View>();
    fRows->gap(10);
    body->add<ui::Label>("Type something to try your keyboard", 1, ui::Label::Mut)->oneLine();
    body->add<ui::TextField>("", "é ? @ ;", 420);
    fGear = body->add<ui::View>();
    fGear->gap(4);
    ui::View* foot = body->add<ui::View>();
    foot->row().alignItems(1).gap(8);
    foot->add<ui::View>()->grow();
    foot->add<ui::FaceButton>(ui::FaceButton::Main, "", "All right", [this] { close(); });
    fObs = fP.observe([this](const std::string& id) { if (id == "sys.layout" || id == "sys.zone" || id == "sys.padSpeed" || id == "sys.mousePace") show(); });
    show();
  }
  ~FirstSheet() override { fP.unobserve(fObs); }

 private:
  void line(const std::string& k, const std::string& v, const std::string& word, int page) {
    ui::View* r = fRows->add<ui::View>();
    r->row().alignItems(1).gap(8);
    ui::Label* l = r->add<ui::Label>(k, 2, ui::Label::Lab);
    l->oneLine().width(92);
    r->add<ui::Label>(v, 2, ui::Label::Ink, 600)->oneLine().grow().shrink(1);
    if (page >= 0) r->add<ui::FaceButton>(ui::FaceButton::Key, "", word, [this, page] { settings(page); });
  }
  void settings(int page) {
    const auto& tabs = frame::settingsSchema();
    for (size_t i = 0; i < tabs.size(); ++i) if (tabs[i].id == "system") fP.run["settings.page." + std::to_string(i)] = page;
    frame::openSettings(fS.app.ui(), fP, [this](const std::string& c) { fS.app.frame().cmds.run(c); }, "system");
  }
  void show() {  // only from a setting that changed: never from a button of its own rows
    fRows->clearChildren();
    line("Keyboard", nameOf("sys.layout", fP.text("sys.layout")), "Another…", 2);
    const std::time_t t = std::time(nullptr);
    std::tm m{};
    localtime_r(&t, &m);
    char at[8];
    std::strftime(at, sizeof at, "%H:%M", &m);
    line("Place", nameOf("sys.zone", fP.text("sys.zone")) + ", " + at, "Another…", 4);
    // the speed of what is there: a trackpad and a mouse each have their own (Ilja, 28 Dec 2026: the number did not move)
    const std::vector<Gear> found = gear();
    auto has = [&](const char* kind) { return std::any_of(found.begin(), found.end(), [&](const Gear& g) { return g.kind == kind; }); };
    auto speed = [&](const char* id) { return std::to_string((int)fP.number(id)); };
    const std::string pointer = !has("Mouse") ? "Speed " + speed("sys.padSpeed")
                              : !has("Trackpad") ? "Speed " + speed("sys.mousePace")
                                                 : "Trackpad " + speed("sys.padSpeed") + " · Mouse " + speed("sys.mousePace");
    line("Pointer", pointer, "Change…", 0);
    line("Wi-Fi", "Off until you switch it on", "Choose…", 3);
    fGear->clearChildren();
    fGear->add<ui::Label>("Found and ready", 1, ui::Label::Mut)->oneLine();
    for (const Gear& g : found) {
      ui::View* r = fGear->add<ui::View>();
      r->row().alignItems(1).gap(8);
      r->add<ui::Label>(g.kind, 2, ui::Label::Lab)->oneLine().width(92);
      r->add<ui::Label>(g.name, 2, ui::Label::Ink)->oneLine().grow().shrink(1);
    }
  }
  System& fS;
  frame::Prefs& fP;
  ui::View *fRows = nullptr, *fGear = nullptr;
  int fObs = 0;
};
}  // namespace

First::First(System& s) : fSys(s) {
  frame::Prefs& P = s.app.frame().prefs;
  P.define("os.asked", Json(false));
  fDue = !P.flag("os.asked");
  frame::CommandDef c;
  c.group = "Settings";
  c.id = "sys.first";
  c.title = "Questions of first start…";
  c.keywords = "keyboard found gear peripherals setup welcome";
  c.run = [this] { open(); };
  s.app.frame().cmds.add(c);
  c.id = "sys.fresh";
  c.title = "Start fresh…";
  c.keywords = "reset factory erase settings";
  c.run = [this] { fresh(); };
  s.app.frame().cmds.add(c);
  s.app.frame().cmds.install(s.app.ui());
}
First::~First() = default;

void First::look() { if (fDue && !fSys.onStage()) open(); }

void First::open() {
  frame::Prefs& P = fSys.app.frame().prefs;
  if (std::exchange(fDue, false)) {
    P.set("os.asked", Json(true));
    const Guess g = guessFrom(rememberedKeyboard());
    // only over what the system came with: a line somebody chose or wrote stays
    if (P.text("sys.layout") == "us" && !g.layout.empty() && there("sys.layout", g.layout)) P.set("sys.layout", Json(g.layout));
    if (P.text("sys.zone") == "Europe/Brussels" && !g.zone.empty() && there("sys.zone", g.zone)) P.set("sys.zone", Json(g.zone));
  }
  rest::openSheet(fSys.app, "first", std::make_unique<FirstSheet>(fSys));
}

void First::fresh() {
  fSys.app.ui().notify("fresh", "Every setting as it came, networks and Bluetooth devices forgotten? Songs, sounds and plug-ins stay. The computer restarts.", 2,
                       {{"Start fresh", [this] {
                           frame::Prefs& P = fSys.app.frame().prefs;
                           runTool({systemTool("settings"), "fresh"}, true, [this, &P, alive = std::weak_ptr<int>(fHere)](bool ok, std::string why) {
                             if (alive.expired()) return;
                             if (!ok) { fSys.app.ui().notify("Nothing was changed: " + (why.empty() ? "no answer" : why), 3); return; }
                             const auto& info = fSys.app.frame().info;
                             frame::SettingsBackups b(P, info.product.empty() ? info.version : info.product);
                             b.keep("Before starting fresh", (long long)std::time(nullptr));
                             b.resetAll(true);
                             P.reset("os.asked");
                             P.reset("os.screen");
                             P.save();
                             runTool({"systemctl", "reboot"}, false, nullptr);
                           });
                         }},
                        {"Cancel", [] {}}});
}

}  // namespace fn::os
