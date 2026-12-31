// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: opening and saving, see ask.h.
#include "os/ask.h"

#include <algorithm>
#include <filesystem>

#include "clips/clips.h"
#include "core/app_core.h"
#include "core/ui/win_tab.h"
#include "os/file_list.h"

namespace fn::os {
namespace fs = std::filesystem;
namespace {
std::string gLast;  // the folder something was opened from last

// a name a FAT drive takes too
std::string clean(std::string n) {
  for (char& c : n) if ((unsigned char)c < 32 || std::string("/\\:*?\"<>|").find(c) != std::string::npos) c = '-';
  while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back();
  while (!n.empty() && (n[0] == '.' || n[0] == ' ')) n.erase(0, 1);
  return n;
}

class PlaceAsk : public ui::Box {
 public:
  PlaceAsk(AppCore& a, Drives& d, Ask what, const std::string& suggested, std::function<void(std::vector<std::string>)> done)
      : Box(Box::Panel, ui::kWindowCorner, true), fA(a), fWhat(what), fDone(std::move(done)) {
    width(560).padding(14).gap(10);
    outset = 14;
    fs::path want = suggested;
    fExt = want.extension().string();
    ui::View* top = add<ui::View>();
    top->row().alignItems(1).gap(8);
    ui::addWinTab(this, top, what == Ask::Save ? "Save" : what == Ask::Folder ? "Choose a folder" : "Open", [this] { finish({}); });
    if (what == Ask::Save) {
      fName = add<ui::TextField>(want.stem().string(), "Name", 532);
      fName->onEnter = [this](const std::string&) { go(); };
      fName->onChange = [this](const std::string&) { state(); };
    }
    ListHost h;
    h.drives = &d;
    h.open = [this](const Item& i) { if (fWhat == Ask::Save) { fName->setValue(fs::path(i.name).stem().string()); go(); } else if (fWhat == Ask::Open) finish({i.path}); };
    h.chosen = [this](const Item& i) { if (fWhat == Ask::Save && i.kind != Kind::Folder) fName->setValue(fs::path(i.name).stem().string()); state(); };
    h.moved = [this] { if (fList) state(); };
    if (what == Ask::Save) h.wanted = [e = fExt](const Item& i) { return fs::path(i.name).extension() == e; };
    if (what == Ask::Folder) h.wanted = [](const Item&) { return false; };
    fList = add<FileList>(std::move(h), FileList::Both, 532.f, 264.f, what == Ask::Open);
    ui::View* foot = add<ui::View>();
    foot->row().alignItems(1).gap(8);
    if (what != Ask::Open) foot->add<ui::Button>("New folder…", [this] { newFolder(); });
    foot->add<ui::View>()->grow();
    foot->add<ui::Button>("Cancel", [this] { finish({}); });
    fGo = foot->add<ui::Button>(what == Ask::Save ? "Save" : what == Ask::Folder ? "Choose" : "Open", [this] { go(); });
    std::error_code ec;
    std::string at = want.has_parent_path() && fs::is_directory(want.parent_path(), ec) ? want.parent_path().string() : "";
    if (what == Ask::Save) {
      const Kind k = kindOf(suggested, false);
      if (k == Kind::Song) { if (at.empty()) at = folder("songs"); }
      else if (at.empty() || at.compare(0, folder("songs").size(), folder("songs")) == 0) at = folder("exports");  // a mix does not go between the songs
    } else if (at.empty()) at = fs::is_directory(gLast, ec) ? gLast : folder("songs");
    const bool known = d.of(at) || std::any_of(folders().begin(), folders().end(), [&](const Folder& f) { return at.compare(0, f.path.size(), f.path) == 0; });
    fList->go(known ? at : folder("songs"));
    state();
  }
  std::string describe() const override { return "file question"; }
  bool key(const KeyEvent& e) override {
    if (!e.down) return false;
    if (e.key == Key::Escape) { finish({}); return true; }
    if (e.key == Key::Enter) { go(); return true; }
    return false;
  }
  void ready() { if (fName) { fName->focus(); fName->selectAll(); } }
  FileList* list() const { return fList; }

 private:
  void state() {
    const auto p = fList->picked();
    if (fWhat == Ask::Save) fGo->setEnabled(fList->canWrite() && !clean(fName->value()).empty());
    else if (fWhat == Ask::Open) fGo->setEnabled(!p.empty());
    else fGo->setEnabled(!fList->dir().empty());
  }
  void newFolder() {
    if (!fList->canWrite()) return;
    const std::string dir = fList->dir();
    ui::askText(fA.ui(), "New folder", "", [this, dir, alive = fAlive](const std::string& n) {
      const std::string name = clean(n);
      std::error_code ec;
      if (*alive && !name.empty() && (fs::create_directory(fs::path(dir) / name, ec) || !ec)) fList->go((fs::path(dir) / name).string());
    });
  }
  void go() {
    if (!fGo->enabled()) return;
    const auto p = fList->picked();
    if (fWhat == Ask::Folder) return finish({p.size() == 1 && p[0].kind == Kind::Folder ? p[0].path : fList->dir()});
    if (fWhat == Ask::Open) {
      if (p.size() == 1 && p[0].kind == Kind::Folder) return fList->go(p[0].path);
      std::vector<std::string> v;
      for (const Item& i : p) if (i.kind != Kind::Folder) v.push_back(i.path);
      gLast = fList->dir();
      return finish(std::move(v));
    }
    std::string name = clean(fName->value());
    if (!fExt.empty() && fs::path(name).extension() != fExt) name += fExt;
    const std::string to = (fs::path(fList->dir()) / name).string();
    std::error_code ec;
    if (!fs::exists(to, ec)) return finish({to});
    ui::openDialog(fA.ui(), "Replace “" + name + "”?", "The file that is there now is gone then", {"Cancel", "Replace"}, [this, to, alive = fAlive](int i) { if (i == 1 && *alive) finish({to}); });
  }
  void finish(std::vector<std::string> v) {
    auto d = std::move(fDone);
    fDone = nullptr;
    AppCore& a = fA;
    a.ui().closeLayer(this);  // freed at the next frame
    if (d) d(std::move(v));
  }

 public:
  ~PlaceAsk() override { *fAlive = false; }

 private:
  AppCore& fA;
  Ask fWhat;
  std::function<void(std::vector<std::string>)> fDone;
  std::string fExt;
  ui::TextField* fName = nullptr;
  FileList* fList = nullptr;
  ui::Button* fGo = nullptr;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
};
}  // namespace

ui::View* askPlace(AppCore& app, Drives& drives, Ask what, const std::string& suggested, std::function<void(std::vector<std::string>)> done) {
  auto v = std::make_unique<PlaceAsk>(app, drives, what, suggested, std::move(done));
  PlaceAsk* p = v.get();
  app.ui().openLayer(std::move(v), {0, 0}, true);
  p->ready();
  return p;
}

}  // namespace fn::os
