// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Cloud window (File > Cloud…, or the cloud in a song's tab) and its place in the app. Three pages: pick a
// place, sign in, the songs.
#include <algorithm>
#include <ctime>

#include "arrange/arrange.h"
#include "cloud/cloud.h"
#include "core/app_core.h"
#include "core/ui/soon.h"
#include "rest/rest_util.h"

namespace fn {
namespace cloud {
using namespace fn::ui;
namespace {
constexpr float kWide = 440, kIn = kWide - 28;

struct Kind { const char *id, *name, *what; };
const Kind kKinds[] = {
    {"folder", "A folder", "iCloud Drive, Dropbox, OneDrive or Syncthing carries it"},
    {"nextcloud", "Nextcloud", "Sign in with your web browser"},
    {"own", "Your own server", "A small free program for a computer of yours"},
    {"dav", "NAS or WebDAV", "Address, name and password"},
};

std::string sizeText(int64_t n) {
  char b[32];
  if (n < 1000000) std::snprintf(b, sizeof b, "%d KB", (int)std::max<int64_t>(1, n / 1000));
  else std::snprintf(b, sizeof b, "%.1f MB", (double)n / 1e6);
  return b;
}
std::string whenText(double t) {
  const std::time_t x = (std::time_t)t;
  char b[32];
  std::strftime(b, sizeof b, "%d %b %H:%M", std::localtime(&x));
  return b;
}
const char* signWord(Sign s) {
  switch (s) {
    case Sign::InPlace: return "In place";
    case Sign::Sending: return "Sending";
    case Sign::Waiting: return "Not sent yet";
    case Sign::Newer: return "Newer one waits";
    default: return "";
  }
}
}  // namespace

class CloudWindow : public rest::Sheet {
 public:
  explicit CloudWindow(Cloud& c) : Sheet("Cloud", kWide), fC(c) { note->colorFn = [](const Theme& t) { return t.warn; }; }
  ~CloudWindow() override { if (!fC.on()) fC.cancel(); }

  void show(bool again = false) {
    const std::string page = fC.on() ? "songs" : fForm.empty() ? "places" : fForm;
    std::string state = page;
    if (page == "songs") {
      for (const SongLine& s : fLines = fC.keeper().songs()) state += "|" + s.name + s.path + s.on + std::to_string(s.time) + std::to_string((int)s.sign);
      state += "|" + fC.code() + (fC.last() ? "ok" : fC.last().err);
    }
    note->setText(!fC.said().empty() ? fC.said() : fC.on() && !fC.last() ? fC.last().err : "");
    if (state == fState && !again) { sync(); return; }
    fState = state;
    fGo = nullptr;
    fHead = nullptr;
    // never inside a click of a button that goes: the new page comes with the next frame
    fLater = true;
    wakeAt(window() ? window()->now() : 0);
  }
  void wake(double) override {
    if (!fLater) return;
    fLater = false;
    const View* f = window()->focused();
    bool mine = false;
    for (const View* v = f; v; v = v->parent()) mine |= v == body;
    if (mine) window()->focus(this);
    body->clearChildren();
    if (fC.on()) songs();
    else if (fForm.empty()) places();
    else form();
    sync();
    relayout();
  }
  bool canFocus() const override { return true; }
  std::string describe() const override { return "Cloud"; }

 private:
  void sync() {
    if (fGo) fGo->setEnabled(!fC.busy());
    if (!fHead) return;
    std::string t = fC.setup().name();
    const std::string going = fC.keeper().sending();
    if (!going.empty()) t += "  ·  Sending " + std::to_string((int)(fC.keeper().progress() * 100)) + " %";
    fHead->setText(t);
  }
  void places() {
    body->add<Label>("Songs on all your computers", 3, Label::Ink, 600);
    body->add<Label>("In a place of yours. No account, no email.", 1, Label::Mut);
    // one big button; the three that need a server or an account wait behind More
    Button* big = body->add<Button>("Use a Folder You Already Have", [this] { fC.fA.host().openFolderDialog([c = &fC](std::string p) { c->connectFolder(p); }); });
    big->setOn(true);
    big->height(44);
    body->add<Label>(kKinds[0].what, 1, Label::Mut)->oneLine();
    body->add<Button>(fMore ? "Less ▴" : "More ▾", [this] { fMore = !fMore; show(true); });
    if (!fMore) return;
    for (const Kind& k : kKinds) {
      if (std::string(k.id) == "folder") continue;
      View* r = body->add<View>();
      r->row().alignItems(1).gap(10).padding(4);
      View* t = r->add<View>();
      t->grow().shrink(1).gap(1);
      t->add<Label>(k.name, 2, Label::Ink, 600)->oneLine();
      t->add<Label>(k.what, 1, Label::Mut)->oneLine();
      r->add<Button>("Sign in", [this, id = std::string(k.id)] {
        fForm = id;
        fC.fSaid.clear();
        show();
      })->shrink(0);
    }
    body->add<SoonRow>("Google Drive, Dropbox, OneDrive", "Straight from Fortuan, without their apps");
    body->add<SoonRow>("Fortuan account", "Sign in with an email link or Google");
  }
  void form() {
    const bool next = fForm == "nextcloud", own = fForm == "own";
    body->add<Label>(next ? "Nextcloud" : own ? "Your own server" : "NAS or WebDAV", 3, Label::Ink, 600);
    if (own) body->add<Label>("Start fortuan-server.py there: it shows both", 1, Label::Mut);
    auto field = [&](const char* hint) { TextField* f = body->add<TextField>("", hint, kIn); f->onEnter = [this](const std::string&) { go(); }; return f; };
    fUrl = field(next ? "cloud.example.com" : own ? "Address" : "Address of its WebDAV folder");
    fUser = next || own ? nullptr : field("Name");
    fKey = next ? nullptr : field(own ? "Code" : "Password");
    if (!next && !own) body->add<Label>("Password is kept by this computer, never in a song", 1, Label::Mut);
    View* r = body->add<View>();
    r->row().gap(6);
    r->add<Button>("Back", [this] { fC.cancel(); fC.fSaid.clear(); fForm.clear(); show(); });
    fGo = r->add<Button>("Connect", [this] { go(); });
    fGo->setOn(true);
    window()->focus(fUrl);
  }
  void go() {
    if (fC.busy()) return;
    // a press that does nothing says nothing: an empty field is named and gets the caret
    auto need = [this](TextField* f, const char* say) {
      if (!f || f->value().find_first_not_of(" \t") != std::string::npos) return false;
      fC.fSaid = say;
      window()->focus(f);
      show();
      return true;
    };
    if (need(fUrl, "Type address first") || (fForm == "own" && need(fKey, "Type code your server shows"))) return;
    if (fForm == "nextcloud") fC.signInNextcloud(fUrl->value());
    else if (fForm == "own") fC.joinOwn(fUrl->value(), fKey->value());
    else {
      const std::string a = cleanAddress(fUrl->value(), fC.fSaid);
      if (a.empty()) { show(); return; }
      fC.connect({"dav", a, fUser->value()}, fKey->value());
    }
  }
  void songs() {
    fForm.clear();
    fHead = body->add<Label>("", 3, Label::Ink, 600);
    fHead->oneLine();
    if (fLines.empty()) body->add<Label>(fC.last() ? "Save a song and it goes here" : "Songs show once it answers", 1, Label::Mut);
    View* list = body;
    if (fLines.size() > 7) {
      auto* sv = body->add<ScrollView>();
      sv->height(330);
      list = sv->content()->add<View>();
      list->gap(2);
    }
    for (const SongLine& s : fLines) {
      View* r = list->add<View>();
      r->row().alignItems(1).gap(8).padding(3);
      View* t = r->add<View>();
      t->grow().shrink(1).gap(1);
      t->add<Label>(s.name, 2, Label::Ink, 600)->oneLine();
      const std::string where = s.path.empty() ? "Not on this computer" : signWord(s.sign);
      t->add<Label>(where + (s.on.empty() ? "" : "  ·  " + s.on + ", " + whenText(s.time)) + "  ·  " + sizeText(s.size), 1, Label::Mut)->oneLine();
      if (s.path.empty()) r->add<Button>("Get", [c = &fC, id = s.song] { c->get(id); })->tip = "Get it to this computer and open it";
      else r->add<Button>("Open", [c = &fC, p = s.path] { c->openSong(p); });
      Button* more = r->add<Button>("…");
      more->tip = "More";
      more->onClick = [this, more, s] {
        std::vector<ui::MenuItem> m;
        if (!s.path.empty()) m.push_back({"Send now", [c = &fC, p = s.path] { c->add({p}); }});
        ui::MenuItem out{"Take out of cloud…", [this, s] {
          openDialog(*window(), "Take “" + s.name + "” out of your cloud?", "It stays on the computers that have it", {"Cancel", "Take out"}, [c = &fC, id = s.song](int a) { if (a == 1) c->takeOut(id); });
        }};
        out.danger = true;
        out.disabled = s.song.empty();
        m.push_back(std::move(out));
        const SkRect b = more->winRect();
        openMenu(*window(), std::move(m), {b.left(), b.bottom() + 2}, this);
      };
    }
    if (!fC.code().empty()) {
      body->add<Label>("Code for next computer:  " + fC.code(), 3, Label::Accent, 600);
      body->add<Label>("For one computer, 10 minutes. Address: " + fC.setup().url.substr(0, fC.setup().url.rfind('/')), 1, Label::Mut)->lines(2);
    }
    View* me = body->add<View>();
    me->row().alignItems(1).gap(8);
    me->add<Label>("This computer", 1, Label::Lab);
    auto* name = me->add<TextField>(fC.keeper().computer(), "Name", 170);
    name->onChange = [c = &fC](const std::string& t) { c->rename(t); };
    View* r = body->add<View>();
    r->row().wrap().gap(6);
    r->add<Button>("Add songs…", [c = &fC] { c->fA.host().openFileDialog([c](std::vector<std::string> p) { c->add(p); }); })->tip = "Songs you save go by themselves";
    if (fC.setup().kind == "own") fGo = r->add<Button>("Add a computer", [c = &fC] { c->addComputer(); });
    r->add<Button>("Look again", [c = &fC] { c->look(true); });
    Button* off = r->add<Button>("Disconnect", [c = &fC] { c->disconnect(); });
    off->quiet = true;
    off->tip = "Songs stay here and in your cloud";
  }

  Cloud& fC;
  std::string fForm, fState;
  bool fMore = false;  // the ways that need a server or an account
  std::vector<SongLine> fLines;
  bool fLater = false;
  Label* fHead = nullptr;
  TextField *fUrl = nullptr, *fUser = nullptr, *fKey = nullptr;
  Button* fGo = nullptr;
};

void Cloud::open() {
  if (rest::Sheet* s = rest::findSheet("cloud")) { s->close(); return; }
  if (!fTrying) fSaid.clear();
  auto w = std::make_unique<CloudWindow>(*this);
  CloudWindow* W = w.get();
  rest::openSheet(fA, "cloud", std::move(w));
  W->show(true);
  if (on()) look(true);
}

void Cloud::changed() {
  if (fThen && (!fKeeper.unsent() || (!fRuns && !fLast))) return letGo();
  fA.showTabs();
  if (auto* w = static_cast<CloudWindow*>(rest::findSheet("cloud"))) w->show();
}

}  // namespace cloud

void AppCore::wireCloud() {
#ifndef __EMSCRIPTEN__  // the browser build has no folders and no network of its own
  fCloud = std::make_unique<cloud::Cloud>(*this);
  auto C = [&](const char* id, const char* title, const char* kw, std::function<void()> run, std::function<bool()> checked = nullptr) {
    frame::CommandDef d;
    d.id = id; d.title = title; d.group = "File"; d.keywords = kw; d.run = std::move(run); d.checked = std::move(checked);
    fFrame->cmds.add(std::move(d));
  };
  auto file = [this] { const song::Song* s = fNoSong ? nullptr : fArr->song(); return s ? s->path : std::string(); };
  C("cloud.open", "Cloud…", "sync share computers folder dropbox icloud onedrive nextcloud webdav nas server account", [this] { fCloud->open(); });
  C("cloud.sendNow", "Send to cloud now", "sync upload push", [this, file] {
    if (!fCloud->on()) return fCloud->open();
    if (file().empty() || fArr->song()->dirty()) { fUi.notify("Save song first", 0); return; }
    fCloud->add({file()});
  });
  C("cloud.keepOut", "Keep song out of cloud", "sync private only here", [this, file] {
    const std::string p = file();
    if (p.empty()) { fUi.notify("Save song first", 0); return; }
    const bool out = !fCloud->keeper().isOut(p);
    fCloud->keeper().keepOut(p, out);
    if (!out) fCloud->look(true);
    showTabs();
  }, [this, file] { return fCloud && fCloud->keeper().isOut(file()); });
#endif
}
void AppCore::dropCloud() { fCloud.reset(); }
void AppCore::cloudPump() { if (fCloud) fCloud->pump(); }
void AppCore::cloudTouched() { if (fCloud) fCloud->touched(); }
void AppCore::cloudTimeUp() { if (fCloud) fCloud->timeUp(); }
void AppCore::cloudShown(bool front) { if (fCloud) fCloud->shown(front); }
bool AppCore::cloudHolds(std::function<void()> then) { return fCloud && fCloud->holdsQuit(std::move(then)); }

}  // namespace fn
