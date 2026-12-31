// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Take to Fortuan OS (Ilja's pick TL3 TF2 TW2 TG2, 27 Dec 2026). Every plug-in of this computer, or only the open
// song's, and how it comes along; what was got for it and the song go into a folder both systems open (plugins/os_bag.h). Fortuan OS
// finds that folder and asks. Nothing is fetched here: "Get" opens the maker's page.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>

#include "arrange/arrange.h"
#include "copies/copies.h"
#include "core/ui/face_button.h"
#include "plugins/os_bag.h"
#include "plugins/os_ways.h"
#include "plugins/plugins.h"
#include "rest/rest_util.h"

namespace fn::rest {
using plug::Way;
using ui::Label;

namespace {
constexpr const char *kId = "take-os", *kPlace = "take.place";

std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
std::string lastOf(const std::string& p) {
  size_t e = p.find_last_not_of("/\\");
  if (e == std::string::npos) return p;
  const size_t a = p.find_last_of("/\\", e);
  return a == std::string::npos ? p.substr(0, e + 1) : p.substr(a + 1, e - a);
}
bool isFolder(const std::string& p) { std::error_code ec; return !p.empty() && std::filesystem::is_directory(std::filesystem::path(std::u8string(p.begin(), p.end())), ec); }

// files on their way, beside the app: the window may close meanwhile
struct Work {
  std::vector<std::string> files, why;
  std::string place;
  bool song = false;
  std::atomic<bool> done{false};
};

class TakeSheet : public Sheet {
 public:
  TakeSheet(AppCore& app, bool song) : Sheet("Take to Fortuan OS", 560), fA(app), fSong(song) {
    body->gap(8);
    View* top = body->add<View>();
    top->row().alignItems(1).gap(6);
    fAllB = top->add<ui::FaceButton>(ui::FaceButton::Choice, "", "All plug-ins", [this] { fSong = false; list(); });
    fSongB = top->add<ui::FaceButton>(ui::FaceButton::Choice, "", "This song", [this] { fSong = true; list(); });
    top->add<View>()->grow();
    fSum = top->add<Label>("", 1, Label::Mut);
    fSum->oneLine();
    fRows = body->add<ui::ScrollView>();
    fRows->height(330);
    View* to = body->add<View>();
    to->row().alignItems(1).gap(8);
    fTo = to->add<Label>("", 2, Label::Ink);
    fTo->oneLine().grow().shrink(1);
    to->add<ui::Button>("Choose place…", [this] { choose(); })->tip = "The shared part of the disk, a USB stick, or a folder on another computer";
    View* act = body->add<View>();
    act->row().alignItems(1).gap(8);
    fAdd = act->add<ui::Button>("Add plug-in files…", [this] { add(); });
    fAdd->tip = "Linux or Windows versions you downloaded: .vst3, .clap or an archive";
    fTake = act->add<ui::Button>("Take song", [this] { takeSong(); });
    fTake->tip = "Copies the open song, with the recordings of its plug-in tracks";
    fPlace = app.frame().prefs.text(kPlace);
    if (!isFolder(fPlace)) fPlace = plug::sharedPart();
    read();
    list();
  }
  std::string describe() const override { return "Take to Fortuan OS window"; }
  void wake(double t) override {
    if (!fWork) return;
    if (!fWork->done) { wakeAt(t + .1); return; }
    const std::shared_ptr<Work> w = std::exchange(fWork, nullptr);
    std::string bad;
    size_t went = 0;
    for (size_t i = 0; i < w->files.size(); ++i) {
      if (w->why[i].empty()) ++went;
      else if (bad.empty()) bad = lastOf(w->files[i]) + ": " + w->why[i];
    }
    sign->setHidden(true);
    note->setText(!bad.empty() ? bad : w->song ? "Song is there. Fortuan OS asks at its next start" : std::to_string(went) + (went == 1 ? " plug-in is there" : " plug-ins are there"));
    read();
    list();
  }

 private:
  struct Row { std::string name, maker, path; plug::OsWay way; bool linux_ = false; };
  static int rank(const Row& r) { return r.linux_ ? 0 : 1 + (int)r.way.way; }

  void read() { fBag = fPlace.empty() ? plug::Bag{} : plug::readBag(fPlace); }
  std::vector<Row> rows() const {
    std::vector<Row> v;
    auto put = [&v](const std::string& name, const std::string& maker, const std::string& path) {
      for (Row& r : v) if (lower(r.name) == lower(name)) { r.linux_ |= plug::holdsLinux(path); return; }  // the same one in another format
      v.push_back({name, maker, path, plug::osWayOf(name, maker), !path.empty() && plug::holdsLinux(path)});
    };
    const auto& all = fA.plugins().list().plugins;
    if (!fSong) for (const auto& p : all) put(p.name, p.vendor, p.path);
    else if (const song::Song* S = songOf(fA))
      for (const std::string& n : S->plugNames()) {
        const auto it = std::find_if(all.begin(), all.end(), [&](const plug::Found& p) { return lower(p.name) == lower(n); });
        put(n, it == all.end() ? "" : it->vendor, it == all.end() ? "" : it->path);
      }
    std::stable_sort(v.begin(), v.end(), [](const Row& a, const Row& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : lower(a.name) < lower(b.name); });
    return v;
  }
  bool taken(const std::string& id) const { return std::any_of(fBag.free.begin(), fBag.free.end(), [&](const plug::BagFree& f) { return f.id == id; }); }

  void list() {
    fAllB->setOn(!fSong);
    fSongB->setOn(fSong);
    const bool song = songOf(fA) != nullptr;
    View* in = fRows->content();
    in->clearChildren();
    const std::vector<Row> v = rows();
    int lin = 0, win = 0;
    for (const Row& r : v) {
      const Way w = r.way.way;
      const bool there = r.linux_ || w == Way::Free || w == Way::Linux;
      lin += there;
      win += !there && w == Way::Windows;
      View* l = in->add<View>();
      l->row().alignItems(1).gap(10).padding(4, 6);
      View* t = l->add<View>();
      t->grow().shrink(1).gap(1);
      t->add<Label>(r.name, 2, Label::Ink, 600)->typed().oneLine();
      std::string s = r.linux_ ? "Comes along as it is" : plug::wayWords(w);
      if (!there && fSong) s += ". Its recording plays";
      auto* say = t->add<Label>((r.maker.empty() ? "" : r.maker + " · ") + s, 1, Label::Custom);
      say->oneLine();
      say->colorFn = [there, w](const ui::Theme& th) { return there ? th.ok : w == Way::Windows ? th.meter[2] : th.mut; };
      if (r.linux_) l->add<ui::Button>("Take", [this, p = r.path] { copy({p}, false); })->tip = "Copies this plug-in";
      else if (w == Way::Free) {
        auto* b = l->add<ui::FaceButton>(ui::FaceButton::Tick, "", "On list", [this, r] { tick(r); }, 0, r.name + " on the list");
        b->tip = "Fortuan OS asks before it gets it, once that is switched on there";
        b->setOn(taken(r.way.id));
      } else if (!r.way.page.empty() && w != Way::None) {
        l->add<ui::Button>("Get", [this, p = r.way.page] { if (!fA.host().openUrl(p)) note->setText(p); })->tip = r.way.page + (w == Way::Linux ? "" : "\nIts Windows version. A test: some don't open");
      }
    }
    if (v.empty()) in->add<Label>(!fSong ? "No plug-ins found yet" : song ? "This song has no plug-ins" : "Open a song first", 2, Label::Mut);
    fSum->setText(v.empty() ? "" : std::to_string(v.size()) + " · " + std::to_string(lin) + " for Linux · " + std::to_string(win) + " for Windows");
    if (fPlace.empty()) fTo->setText("No place yet");
    else {
      std::string s = "To " + lastOf(fPlace);
      if (const size_t n = fBag.plugins.size() + fBag.free.size(), m = fBag.songs.size(); n + m)
        s += " · " + std::to_string(n) + (n == 1 ? " plug-in" : " plug-ins") + ", " + std::to_string(m) + (m == 1 ? " song" : " songs");
      fTo->setText(s);
    }
    fAdd->setEnabled(!fWork);
    fTake->setEnabled(song && !fWork);
    relayout();
  }
  // f runs with a place; without one the system's window asks for it first
  void withPlace(std::function<void(TakeSheet*)> f) {
    if (isFolder(fPlace)) { f(this); return; }
    choose(std::move(f));
  }
  void choose(std::function<void(TakeSheet*)> then = {}) {
    fA.host().openFolderDialog([a = &fA, then = std::move(then)](std::string d) {
      auto* me = static_cast<TakeSheet*>(findSheet(kId));  // it may be closed by now
      if (d.empty() || !me) return;
      me->fPlace = d;
      a->frame().prefs.set(kPlace, frame::Json(d));
      me->read();
      me->list();
      if (then) then(me);
    });
  }
  void tick(const Row& r) {
    withPlace([id = r.way.id, name = r.name](TakeSheet* me) {
      auto f = me->fBag.free;
      const auto it = std::find_if(f.begin(), f.end(), [&](const plug::BagFree& x) { return x.id == id; });
      if (it != f.end()) f.erase(it);
      else f.push_back({id, name});
      me->note->setText(plug::writeFree(me->fPlace, f) ? "" : "This place can't be written");
      me->read();
      me->list();
    });
    list();  // the tick stays as the folder has it
  }
  void add() {
    withPlace([](TakeSheet* me) {
      me->fA.host().openFileDialog([](std::vector<std::string> v) {
        auto* me = static_cast<TakeSheet*>(findSheet(kId));
        if (!me || v.empty()) return;
        std::vector<std::string> go;
        std::string bad;
        for (const std::string& f : v) {
          std::string why;
          if (plug::canTake(f, why)) go.push_back(f);
          else if (bad.empty()) bad = lastOf(f) + " " + why;
        }
        if (!bad.empty()) me->note->setText(bad);
        if (!go.empty()) me->copy(go, false);
      });
    });
  }
  void takeSong() {
    const song::Song* S = songOf(fA);
    if (!S) return;
    if (S->path.empty() || S->dirty()) { note->setText("Save song first"); return; }
    copy({S->path}, true);
  }
  void copy(std::vector<std::string> files, bool song) {
    withPlace([files = std::move(files), song](TakeSheet* me) {
      if (me->fWork) return;
      auto w = std::make_shared<Work>();
      w->files = files;
      w->place = me->fPlace;
      w->song = song;
      me->fWork = w;
      me->note->setText("Copying…");
      std::thread([w] {
        for (const std::string& f : w->files) w->why.push_back(plug::putInBag(w->place, f, w->song));
        w->done = true;
      }).detach();
      me->list();
      me->wakeAt(me->now() + .05);
    });
  }

  AppCore& fA;
  bool fSong;
  std::string fPlace;
  plug::Bag fBag;
  std::shared_ptr<Work> fWork;
  ui::FaceButton *fAllB, *fSongB;
  Label *fSum, *fTo;
  ui::ScrollView* fRows;
  ui::Button *fAdd, *fTake;
};
}  // namespace

void installTake(AppCore& app, Reg& C) {
#ifdef __EMSCRIPTEN__
  return;  // no plug-ins and no folders in the browser
#endif
  C("plugins.copies", "Copies for missing plug-ins…", "File", "vst plug-in copy other computer fortuan os collaborate producer", [&app] { copies::openAll(app); });
  if (std::getenv("FORTUAN_SYSTEM")) return;  // it is Fortuan OS
  app.frame().prefs.define(kPlace, frame::Json(std::string()));
  AppCore* ap = &app;
  const auto open = [ap] {
    openSheet(*ap, kId, std::make_unique<TakeSheet>(*ap, songOf(*ap) && !songOf(*ap)->plugNames().empty()));
  };
  app.plugins().take = open;
  C("plugins.take", "Take to Fortuan OS…", "File", "vst plug-in linux macbook move copy usb stick", open);
}

}  // namespace fn::rest
