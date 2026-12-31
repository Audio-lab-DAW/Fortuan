// Your own setups (Ilja's pick of 31 Dec 2026): a name of your own for an output, an input, a sample rate and a buffer,
// one click each, beside Listening and Recording on Settings > Audio > Setups.
#include <algorithm>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "clips/clips.h"
#include "core/sound_page.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "frame/settings.h"

namespace fn {
namespace {

constexpr const char* kList = "state.audio.own";  // the names, one a line
std::string mode(const std::string& name) { return "own:" + name; }
std::string tidy(std::string n) {
  n.erase(std::remove_if(n.begin(), n.end(), [](char c) { return c == '\n' || c == '|'; }), n.end());
  while (!n.empty() && n.back() == ' ') n.pop_back();
  while (!n.empty() && n.front() == ' ') n.erase(n.begin());
  return n.size() > 24 ? n.substr(0, 24) : n;
}

}  // namespace

std::vector<std::string> SoundPage::ownSetups() const {
  std::vector<std::string> v;
  std::istringstream in(fFrame.prefs.text(kList));
  for (std::string line; std::getline(in, line);) if (!line.empty()) v.push_back(line);
  return v;
}

static void keepNames(frame::Prefs& p, const std::vector<std::string>& names) {
  std::string t;
  for (const std::string& n : names) t += n + "\n";
  p.set(kList, frame::Json(t));
}

// what plays now goes into the setup of that name (a new name joins the row), and it is the one in use
void SoundPage::saveOwn(const std::string& wanted) {
  const std::string name = tidy(wanted);
  if (name.empty()) return;
  auto& p = fFrame.prefs;
  std::vector<std::string> names = ownSetups();
  if (std::find(names.begin(), names.end(), name) == names.end()) { names.push_back(name); keepNames(p, names); }
  p.set("state.audio." + mode(name), frame::Json(p.text("audio.output") + "|" + p.text("audio.input")));
  keepFormat(mode(name));
  if (fSetup != mode(name)) setup(mode(name), false, false);
  fUi.notify(name + " setup saved", 1);
}

void SoundPage::removeOwn(const std::string& name) {
  auto& p = fFrame.prefs;
  if (fSetup == mode(name)) setup("listen", false, false);
  std::vector<std::string> names = ownSetups();
  names.erase(std::remove(names.begin(), names.end(), name), names.end());
  keepNames(p, names);
  p.set("state.audio." + mode(name), frame::Json(std::string()));
  p.set("state.audio.fmt." + mode(name), frame::Json(std::string()));
  if (p.text("state.audio.back") == mode(name)) p.set("state.audio.back", frame::Json(std::string()));
}

void SoundPage::renameOwn(const std::string& from, const std::string& wanted) {
  const std::string to = tidy(wanted);
  auto& p = fFrame.prefs;
  std::vector<std::string> names = ownSetups();
  if (to.empty() || std::find(names.begin(), names.end(), to) != names.end()) return;
  std::replace(names.begin(), names.end(), from, to);
  for (const char* key : {"state.audio.", "state.audio.fmt."}) {
    p.set(key + mode(to), frame::Json(p.text(key + mode(from))));
    p.set(key + mode(from), frame::Json(std::string()));
  }
  keepNames(p, names);
  if (p.text("state.audio.back") == mode(from)) p.set("state.audio.back", frame::Json(mode(to)));
  if (fSetup == mode(from)) { fSetup = mode(to); p.set("audio.setup", frame::Json(fSetup)); }
}

void SoundPage::keepFormat(const std::string& which) {
  auto& p = fFrame.prefs;
  p.set("state.audio.fmt." + which, frame::Json(p.text("audio.sampleRate") + "|" + p.text("audio.buffer")));
}

void SoundPage::useFormat(const std::string& which) {
  auto& p = fFrame.prefs;
  const std::string t = p.text("state.audio.fmt." + which);
  const size_t bar = t.find('|');
  if (bar == std::string::npos) return;
  if (p.text("audio.sampleRate") != t.substr(0, bar)) p.set("audio.sampleRate", frame::Json(t.substr(0, bar)));
  if (p.text("audio.buffer") != t.substr(bar + 1)) p.set("audio.buffer", frame::Json(t.substr(bar + 1)));
}

namespace {

class OwnBox : public ui::Box {
 public:
  explicit OwnBox(SoundPage& s) : ui::Box(ui::Box::Panel, 8, true), fS(s) {
    padding(8, 12).gap(6).shrink(0);
    add<ui::Label>("Your setups: outputs, inputs, sample rate and buffer", 1, ui::Label::Mut);
    fRow = add<ui::View>();
    fRow->row().wrap().alignItems(1).gap(6);
    build();
  }
  void wake(double) override { build(); }

 private:
  // never rebuilt inside a click: the press still stands on the button that would be replaced
  void later() { if (window()) wakeAt(now() + 0.05); }
  void chip(const std::string& title, const std::string& id, const std::string& own) {
    auto* b = fRow->add<ui::Button>(title, [this, id] { fS.useSetup(id); later(); });
    b->setOn(fS.setupInUse() == id);
    if (own.empty()) return;
    b->tip = "Right-click: save, rename, remove";
    b->onRightClick = [this, b, own] {
      ui::openMenu(*window(), {{"Save Current Sound Here", [this, own] { fS.saveOwn(own); later(); }},
                               {"Rename…", [this, own] {
                                  ui::askText(*window(), "Rename setup", own, [this, own, alive = std::weak_ptr<int>(fAlive)](const std::string& n) {
                                    if (!alive.expired()) { fS.renameOwn(own, n); later(); }
                                  });
                                }},
                               {"Remove", [this, own] { fS.removeOwn(own); later(); }}},
                   {b->winRect().left(), b->winRect().bottom() + 2});
    };
  }
  void build() {
    fRow->clearChildren();
    chip("Listening", "listen", "");
    chip("Recording", "rec", "");
    for (const std::string& n : fS.ownSetups()) chip(n, "own:" + n, n);
    auto* add = fRow->add<ui::Button>("New setup…", [this] {
      ui::askText(*window(), "Name sound as it is now", "Live", [this, alive = std::weak_ptr<int>(fAlive)](const std::string& n) {
        if (!alive.expired()) { fS.saveOwn(n); later(); }
      });
    });
    add->tip = "Saves outputs, inputs, sample rate and buffer as they are now";
    relayout();
  }
  SoundPage& fS;
  ui::View* fRow = nullptr;
  std::shared_ptr<int> fAlive = std::make_shared<int>(0);
};

}  // namespace

void addOwnSetups(ui::View* page, SoundPage& sound) { page->add<OwnBox>(sound); }

}  // namespace fn
