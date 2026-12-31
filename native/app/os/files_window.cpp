// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the Files window, see files_window.h.
#include "os/files_window.h"

#include <filesystem>

#include "clips/clips.h"
#include "core/app_core.h"
#include "devices/drag.h"
#include "os/file_list.h"
#include "os/system.h"
#include "rest/rest_util.h"

namespace fn::os {
namespace fs = std::filesystem;
namespace {
constexpr float kPane = 404, kList = 330;

class FilesSheet : public rest::Sheet {
 public:
  explicit FilesSheet(System& s) : Sheet("Files", 2 * kPane + 84), fS(s) {
    ui::View* two = body->add<ui::View>();
    two->row().gap(8);
    fHere = two->add<FileList>(host(), FileList::Here, kPane, kList, true);
    ui::View* mid = two->add<ui::View>();
    mid->width(40).gap(8).justify(1).alignItems(1);
    fTo = mid->add<ui::FaceButton>(ui::FaceButton::Key, "", "→", [this] { copy(fHere, fThere); }, 0, "Copy to drive");
    fFrom = mid->add<ui::FaceButton>(ui::FaceButton::Key, "", "←", [this] { copy(fThere, fHere); }, 0, "Copy to this system");
    fTo->tip = "Copy to drive";
    fFrom->tip = "Copy to this system";
    fThere = two->add<FileList>(host(), FileList::Drives_, kPane, kList, true);
    ui::View* f = body->add<ui::View>();
    f->row().alignItems(1).gap(8);
    fCopy = f->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Second copy of my songs here", [this] {
      if (const Drive* d = fS.drives.of(fThere->dir())) fS.setSecond(fS.second() == d->uuid ? "" : d->uuid);
      state();
    });
    fCopy->tip = "Whenever this drive is plugged in, changed songs are copied to it. Never while Live is on";
    f->add<ui::View>()->grow();
    f->add<ui::Button>("Free plug-ins…", [this] { fS.openShelf(); });
    fShare = f->add<ui::Button>("Other Mac or phone…", [this] { fS.openShare(); });
    fHere->go(folder("songs"));
    state();
  }
  ~FilesSheet() override { drop(); }
  void changed(bool places) {
    if (places) { fThere->places(); }
    fHere->again();
    fThere->again();
    state();
  }
  void show(const std::string& path) { fThere->go(path); }
  void state() {
    const Drive* d = fS.drives.of(fThere->dir());
    fCopy->setHidden(!d || !d->write || d->shared || d->uuid.empty());
    if (d) fCopy->setOn(fS.second() == d->uuid);
    fTo->setEnabled(fThere->canWrite());
    fFrom->setEnabled(!fThere->dir().empty());
    const CopyState c = fS.copier.state();
    if (c.on) note->setText("Copying " + c.name + " · " + sizeText(c.done) + " of " + sizeText(c.all));
    else if (fTold) note->setText("");
    fTold = c.on;
    fShare->setOn(fS.sharing());
  }

 private:
  ListHost host() {
    ListHost h;
    h.drives = &fS.drives;
    h.open = [this](const Item& i) { fS.openItem(i); };
    h.menu = [this](FileList* l, SkPoint at) { menu(l, at); };
    h.drag = [this](FileList* l, int phase, SkPoint at) { drag(l, phase, at); };
    h.eject = [this](const Drive& d) { fS.eject(d); };
    h.moved = [this] { if (fShare) state(); };
    return h;
  }
  void copy(FileList* from, FileList* to) {
    std::vector<Item> v = from->picked();
    if (v.empty()) { note->setText("Select something to copy"); return; }
    fS.copyItems(v, to->dir(), to == fHere, [this, to](const std::vector<std::string>& made) { if (made.size() == 1) to->pick(made[0]); });
  }
  void drop() {
    if (fMark) fS.app.ui().closeLayer(fMark);
    fMark = nullptr;
  }
  void drag(FileList* from, int phase, SkPoint at) {
    FileList* to = from == fHere ? fThere : fHere;
    const bool over = phase != 3 && to->listRect().contains(at.x(), at.y()) && to->canWrite();
    to->setDrop(over && phase == 1);
    const std::vector<Item> v = from->picked();
    if (phase == 1 && !v.empty()) {
      ui::Window& w = fS.app.ui();
      if (!fMark) {
        auto m = std::make_unique<dev::DragMark>();
        m->width(w.size().width() - 2 * dev::DragMark::kEdge).height(w.size().height() - 2 * dev::DragMark::kEdge);
        fMark = static_cast<dev::DragMark*>(w.openLayer(std::move(m), {0, 0}, false, false));
      }
      fMark->show(at, SkRect::MakeEmpty(), false, ui::pageTheme().accent, v.size() == 1 ? v[0].name : std::to_string(v.size()) + " files");
      return;
    }
    drop();
    if (phase == 2 && over) copy(from, to);
  }
  void menu(FileList* l, SkPoint at) {
    const std::vector<Item> v = l->picked();
    std::vector<ui::MenuItem> m;
    if (v.size() == 1) {
      const Item i = v[0];
      if (i.kind == Kind::Song) m.push_back({"Open song", [this, i] { fS.openItem(i); }});
      if (i.kind == Kind::Sound) {
        m.push_back({"Listen", [this, i] { fS.app.hearFile(i.path); }});
        m.push_back({"Add to song", [this, i] { fS.addSound(i.path); }});
      }
    }
    if (!v.empty()) m.push_back({l == fHere ? "Copy to drive" : "Copy to this system", [this, l] { copy(l, l == fHere ? fThere : fHere); }});
    if (l->canWrite()) {
      if (!m.empty()) m.push_back({"-"});
      if (v.size() == 1) m.push_back({"Rename…", [this, l, i = v[0]] { rename(l, i); }});
      m.push_back({"New folder…", [this, l] {
        ui::askText(fS.app.ui(), "New folder", "", [this, l, dir = l->dir(), alive = fAlive](const std::string& n) {
          std::error_code ec;
          if (n.empty() || n.find('/') != std::string::npos || !*alive) return;
          fs::create_directory(fs::path(dir) / n, ec);
          if (ec) note->setText("Folder could not be made: " + ec.message());
          else l->pick((fs::path(dir) / n).string());
        });
      }});
      if (!v.empty()) {
        ui::MenuItem d{l == fHere ? "Move to trash" : "Delete…", [this, l, v] { remove(l, v); }};
        d.danger = true;
        m.push_back(std::move(d));
      }
    }
    if (!m.empty()) ui::openMenu(fS.app.ui(), std::move(m), at, this);
  }
  void rename(FileList* l, const Item& i) {
    const bool dir = i.kind == Kind::Folder;
    const fs::path p = i.path;
    ui::askText(fS.app.ui(), "Rename", dir ? i.name : p.stem().string(), [this, l, p, dir, alive = fAlive](const std::string& n) {
      if (n.empty() || n.find('/') != std::string::npos || !*alive) return;
      const fs::path to = p.parent_path() / (dir ? n : n + p.extension().string());
      std::error_code ec;
      if (to == p) return;
      if (fs::exists(to, ec)) { note->setText("This name is taken"); return; }
      fs::rename(p, to, ec);
      if (ec) note->setText("It could not be renamed: " + ec.message());
      else l->pick(to.string());
    });
  }
  void remove(FileList* l, const std::vector<Item>& v) {
    const std::string what = v.size() == 1 ? "“" + v[0].name + "”" : std::to_string(v.size()) + " files";
    if (l == fHere) {
      int no = 0;
      bool plugs = false;
      for (const Item& i : v) { no += !fS.app.host().moveToTrash(i.path); plugs |= i.kind == Kind::Plugin; }
      if (no) note->setText("Not everything could go to trash");
      if (plugs) fS.plugsChanged();
      l->again();
      return;
    }
    ui::openDialog(fS.app.ui(), "Delete " + what + "?", "It is gone from the drive for good", {"Cancel", "Delete"}, [this, l, v, alive = fAlive](int i) {
      if (i != 1 || !*alive) return;
      for (const Item& x : v) { std::error_code ec; fs::remove_all(x.path, ec); if (ec) note->setText("It could not be deleted: " + ec.message()); }
      l->again();
    });
  }
  System& fS;
  FileList *fHere = nullptr, *fThere = nullptr;
  ui::FaceButton *fTo = nullptr, *fFrom = nullptr, *fCopy = nullptr;
  ui::Button* fShare = nullptr;
  dev::DragMark* fMark = nullptr;
  bool fTold = false;
  struct Alive { std::shared_ptr<bool> b = std::make_shared<bool>(true); ~Alive() { *b = false; } operator std::shared_ptr<bool>() const { return b; } } fAliveNow;
  std::shared_ptr<bool> fAlive = fAliveNow;
};
FilesSheet* sheet() { return static_cast<FilesSheet*>(rest::findSheet("files")); }
}  // namespace

void openFiles(System& s, const std::string& drive) {
  FilesSheet* f = sheet();
  if (f && drive.empty()) { f->close(); return; }
  if (!f) f = static_cast<FilesSheet*>(rest::openSheet(s.app, "files", std::make_unique<FilesSheet>(s)));
  else s.app.ui().raise(f);
  if (!drive.empty()) f->show(drive);
}
void filesChanged(System&, bool places) { if (FilesSheet* f = sheet()) { if (places) f->changed(true); else f->state(); } }

}  // namespace fn::os
