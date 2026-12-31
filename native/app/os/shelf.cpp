// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: free plug-ins (Ilja's pick PG3, 26 Dec 2026). The list and the fetching are the system's tool
// "plugins": straight from each maker's page, checked against the checksum published there. Under it the switch for Windows
// plug-ins, a test (VK2): yellow, and off until it is switched on.
#include <map>

#include "core/app_core.h"
#include "os/files_window.h"
#include "os/system.h"
#include "rest/rest_util.h"

namespace fn::os {
using frame::Json;
namespace {
constexpr float kWide = 520;
std::string gBusy;  // what is being fetched: goes on when the window is closed

class ShelfSheet : public rest::Sheet {
 public:
  explicit ShelfSheet(System& s) : Sheet("Free plug-ins", kWide), fS(s) {
    fRows = body->add<ui::View>();
    fRows->gap(2);
    body->add<ui::Label>("From their makers' pages. Wi-Fi has to be on.", 1, ui::Label::Mut)->lines(1);
    ui::View* w = body->add<ui::View>();
    w->row().alignItems(1).gap(8);
    fWin = w->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Windows plug-ins", [this] { windows(); });
    fWin->tip = "Fetches 200 MB. A test: some don't open, some lose clicks";
    ui::Label* t = w->add<ui::Label>("Test", 1, ui::Label::Custom, 600);
    t->colorFn = [](const ui::Theme& th) { return th.meter[2]; };
    fWin->setOn(s.windowsPlugins());
    fFree = body->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Offer free ones from my Mac", [this] {
      frame::Prefs& P = fS.app.frame().prefs;
      P.set(System::kFreeAsk, Json(!P.flag(System::kFreeAsk)));
      fFree->setOn(P.flag(System::kFreeAsk));
      if (P.flag(System::kFreeAsk)) fS.bags();
    });
    fFree->tip = "Those you put on the list in Take to Fortuan OS. It asks before it gets one";
    fFree->alignSelf(0);
    fFree->setOn(s.app.frame().prefs.flag(System::kFreeAsk));
    list();
    busy();
  }
  void list() {
    runTool({systemTool("plugins"), "shelf"}, false, [&s = fS](bool, std::string out) {
      if (auto* me = static_cast<ShelfSheet*>(rest::findSheet("shelf"))) me->fill(out);
      (void)s;
    });
  }
  void busy() {
    for (auto& [id, b] : fGet) { b->setEnabled(gBusy.empty()); if (id == gBusy) b->setText("Fetching…"); }
    fWin->setEnabled(gBusy.empty());
    if (!gBusy.empty()) note->setText(gBusy == "windows" ? "Getting Windows plug-ins ready. This takes minutes" : "");
  }

 private:
  void fill(const std::string& out) {
    bool ok = false;
    const Json j = Json::parse(out, &ok);
    fRows->clearChildren();
    fGet.clear();
    if (!ok) { note->setText("List can't be read"); return; }
    for (const Json& p : j.a) {
      const std::string id = p.get("id"), name = p.get("name");
      ui::View* r = fRows->add<ui::View>();
      r->row().alignItems(1).gap(10).padding(4);
      ui::View* t = r->add<ui::View>();
      t->grow().gap(1);
      t->add<ui::Label>(name, 2, ui::Label::Ink, 600)->oneLine();
      t->add<ui::Label>(p.get("what") + " · " + p.get("maker") + " · " + p.get("licence"), 1, ui::Label::Mut)->oneLine();
      ui::Button* b = r->add<ui::Button>(p.find("here") && p.find("here")->boolean() ? "Get again" : "Get", [this, id, name] { get(id, name); });
      fGet[id] = b;
    }
    busy();
  }
  void get(const std::string& id, const std::string& name) { start(id, {systemTool("plugins"), "get", id}, name); }
  void windows() {
    const bool on = !fS.windowsPlugins();
    start("windows", {systemTool("plugins"), "windows", on ? "on" : "off"}, "");
  }
  void start(const std::string& what, const std::vector<std::string>& a, const std::string& name) {
    if (!gBusy.empty()) return;
    if (fS.onStage()) { note->setText("Not while Live is on"); return; }
    gBusy = what;
    note->setText("");
    busy();
    runTool(a, false, [&s = fS, name](bool, std::string out) {
      gBusy.clear();
      const Added r = readAdded(out);
      auto* me = static_cast<ShelfSheet*>(rest::findSheet("shelf"));
      if (!r.why.empty()) { if (me) me->note->setText(r.why); else s.app.ui().notify(r.why, 2); }
      else if (!name.empty()) s.app.ui().notify(name + " is here now", 1);
      s.windowsWords();
      s.plugsChanged();
      filesChanged(s, true);
      if (me) { me->fWin->setOn(s.windowsPlugins()); if (r.why.empty()) me->note->setText(""); me->list(); me->busy(); }
    });
  }
  System& fS;
  ui::View* fRows = nullptr;
  ui::FaceButton *fWin = nullptr, *fFree = nullptr;
  std::map<std::string, ui::Button*> fGet;
};
}  // namespace

void System::openShelf() {
  if (rest::Sheet* s = rest::findSheet("shelf")) { s->close(); return; }
  rest::openSheet(app, "shelf", std::make_unique<ShelfSheet>(*this));
}

}  // namespace fn::os
