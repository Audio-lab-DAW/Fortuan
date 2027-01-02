// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: a list of files with its places, see file_list.h.
#include "os/file_list.h"

#include <sys/stat.h>

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <thread>

#include "arrange/draw_util.h"
#include "core/ui/menu_icons.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"
#include "places/scan.h"
#include "platform/linux/main_thread.h"

namespace fn::os {
namespace fs = std::filesystem;
using ui::fillP;
using ui::textAt;
using ui::textW;
using ui::withAlpha;

std::vector<Item> itemsOf(const std::string& dir, bool& ok) {
  std::vector<Item> v;
  std::error_code ec;
  fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
  ok = !ec;
  for (; !ec && it != end && v.size() < 5000; it.increment(ec)) {
    Item i;
    i.path = it->path().string();
    i.name = it->path().filename().string();
    if (i.name.empty() || i.name[0] == '.' || i.name[0] == '$' || i.name == "System Volume Information") continue;
    if (i.name.size() > 5 && i.name.compare(i.name.size() - 5, 5, ".part") == 0) continue;  // a copy that was cut off
    struct stat s{};
    if (stat(i.path.c_str(), &s)) continue;
    const bool d = S_ISDIR(s.st_mode);
    i.kind = kindOf(i.path, d);
    i.size = d ? 0 : (uint64_t)s.st_size;
    i.at = (int64_t)s.st_mtime;
    v.push_back(std::move(i));
  }
  if (ec) ok = false;
  std::sort(v.begin(), v.end(), [](const Item& a, const Item& b) {
    const bool x = a.kind == Kind::Folder, y = b.kind == Kind::Folder;
    return x != y ? x : places::nameLess(a.name, b.name);
  });
  return v;
}

namespace {
constexpr float kRow = 24;
const char* glyphOf(Kind k) {
  return k == Kind::Folder ? "folder" : k == Kind::Song ? "tracks" : k == Kind::Sound ? "wave" : k == Kind::Plugin ? "plug" : "box";
}
std::string whenText(int64_t at) {
  const std::time_t t = (std::time_t)at;
  std::tm m{}, n{};
  const std::time_t now = std::time(nullptr);
  localtime_r(&t, &m);
  localtime_r(&now, &n);
  char b[32];
  std::strftime(b, sizeof b, m.tm_year == n.tm_year && m.tm_yday == n.tm_yday ? "%H:%M" : m.tm_year == n.tm_year ? "%e %b" : "%e %b %Y", &m);
  return b[0] == ' ' ? b + 1 : b;
}
std::string cut(const ui::Ctx& x, const std::string& s, float size, float room) {
  if (textW(x, s, size) <= room) return s;
  std::string t = s;
  while (!t.empty() && textW(x, t + "…", size) > room) {
    while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80) t.pop_back();
    if (!t.empty()) t.pop_back();
  }
  return t + "…";
}
}  // namespace

class FileList::Rows : public ui::View {
 public:
  explicit Rows(FileList& l) : fL(l) { outset = 0; }
  std::string describe() const override { return "files"; }
  bool canFocus() const override { return true; }
  int at(SkPoint p) const { const int i = (int)(p.y() / kRow); return p.y() >= 0 && i < (int)fL.fItems.size() ? i : -1; }
  void sync() {
    const float h = std::max(fL.fListH, (float)fL.fItems.size() * kRow + 4);
    if (h != fHigh) { fHigh = h; height(h); relayout(); }
    fAt = std::min(fAt, (int)fL.fItems.size() - 1);
    invalidate();
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const ui::Theme& th = x.th;
    const float w = bounds().width();
    if (fL.fItems.empty()) {
      const std::string say = fL.fReading ? "" : fL.fDir.empty() ? "Plug in a drive. ExFAT and FAT can be written, Mac drives only read" : !fL.fOk ? "This folder can't be read" : fL.canWrite() ? "Empty. Drag something here" : "Empty";
      ui::emptyLine(c, x, say, bounds(), fL.fListH / 2);
      return;
    }
    const SkRect clip = c->getLocalClipBounds();
    for (int i = std::max(0, (int)(clip.top() / kRow)); i < (int)fL.fItems.size() && (float)i * kRow < clip.bottom(); ++i) {
      const Item& f = fL.fItems[(size_t)i];
      const SkRect r = SkRect::MakeXYWH(2, (float)i * kRow, w - 4, kRow);
      const bool on = fL.fPick.count(f.path) > 0, use = !fL.fH.wanted || f.kind == Kind::Folder || fL.fH.wanted(f);
      if (on || i == fHot) c->drawRRect(SkRRect::MakeRectXY(r, ui::ctlCorner(4), ui::ctlCorner(4)), fillP(on ? withAlpha(th.accent, 0.32f) : withAlpha(th.ink, 0.06f)));
      const SkColor ink = use ? th.ink : th.dis, dim = use ? th.lab : th.dis;
      ui::drawGlyph(c, ui::glyphNamed(glyphOf(f.kind)), {r.left() + 13, r.centerY()}, f.kind == Kind::Song && use ? th.accent : dim, 14);
      const float base = r.centerY() + 4;
      const std::string when = whenText(f.at), size = f.size ? sizeText(f.size) : "";
      const float a = r.right() - 8 - textW(x, when, 11), b = r.right() - 78 - textW(x, size, 11);
      textAt(c, x, when, a, base, 11, dim);
      if (!size.empty()) textAt(c, x, size, b, base, 11, dim);
      textAt(c, x, cut(x, f.name, 12, r.right() - 140 - r.left() - 28), r.left() + 28, base, 12, ink);
    }
  }
  void hoverChanged() override { if (!hovered()) hot(-1); }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    const int i = at(p);
    if (e.kind == PointerEvent::Move && fDown < 0) { hot(i); return false; }
    if (e.kind == PointerEvent::Move) {
      if (!fDrag && fL.fH.drag && std::hypot(e.x - fFrom.x(), e.y - fFrom.y()) > 5 && !fL.fPick.empty()) fDrag = true;
      if (fDrag) fL.fH.drag(&fL, 1, win(p));
      return true;
    }
    if (e.kind == PointerEvent::Down && e.button == 1) {
      focus();
      if (i >= 0 && !fL.fPick.count(fL.fItems[(size_t)i].path)) only(i);
      if (i < 0) fL.clearPick();
      if (fL.fH.menu) fL.fH.menu(&fL, win(p));
      return true;
    }
    if (e.kind == PointerEvent::Down && e.button == 0) {
      focus();
      fLate = false;
      if (i < 0) { fL.clearPick(); return true; }
      const Item f = fL.fItems[(size_t)i];
      if (e.clicks == 2) { enter(f); return true; }
      if (fL.fMany && (e.mods & kShift) && fAt >= 0) {
        fL.fPick.clear();
        for (int k = std::min(fAt, i); k <= std::max(fAt, i); ++k) fL.fPick.insert(fL.fItems[(size_t)k].path);
      } else if (fL.fMany && (e.mods & kPrimary)) {
        if (!fL.fPick.erase(f.path)) fL.fPick.insert(f.path);
        fAt = i;
      } else if (fL.fPick.count(f.path) && fL.fPick.size() > 1) fLate = true;  // it may be the start of a drag of all of them
      else only(i);
      fDown = i;
      fFrom = {e.x, e.y};
      invalidate();
      return true;
    }
    if (e.kind == PointerEvent::Up && fDown >= 0) {
      const int was = fDown;
      fDown = -1;
      if (std::exchange(fDrag, false)) fL.fH.drag(&fL, 2, win(p));
      else if (fLate && was < (int)fL.fItems.size()) only(was);
      return true;
    }
    return false;
  }
  bool key(const KeyEvent& e) override {
    if (!e.down) return false;
    if (e.key == Key::Escape && fDrag) { fDrag = false; fDown = -1; fL.fH.drag(&fL, 3, {}); return true; }
    if (e.key == Key::Up || e.key == Key::Down) {
      if (!fL.fItems.empty()) only(std::clamp(fAt + (e.key == Key::Down ? 1 : -1), 0, (int)fL.fItems.size() - 1));
      return true;
    }
    if (e.key == Key::Backspace) { fL.up(); return true; }
    if (e.key == Key::Enter && fL.fPick.size() == 1) { for (const Item& f : fL.fItems) if (fL.fPick.count(f.path)) { const Item g = f; enter(g); break; } return true; }
    return false;
  }

 private:
  SkPoint win(SkPoint p) const { const SkRect r = winRect(); const float s = winScale(); return {r.left() + p.x() * s, r.top() + p.y() * s}; }
  void enter(const Item& f) { if (f.kind == Kind::Folder) fL.go(f.path); else if (fL.fH.open && (!fL.fH.wanted || fL.fH.wanted(f))) fL.fH.open(f); }
  void only(int i) {
    fAt = i;
    fL.fPick = {fL.fItems[(size_t)i].path};
    const float y = (float)i * kRow, o = fL.fScroll->offset();
    if (y < o) fL.fScroll->scrollTo(y);
    else if (y + kRow > o + fL.fListH) fL.fScroll->scrollTo(y + kRow - fL.fListH);
    invalidate();
    const Item f = fL.fItems[(size_t)i];
    if (fL.fH.chosen) fL.fH.chosen(f);
  }
  void hot(int i) { if (i != fHot) { fHot = i; invalidate(); } }
  FileList& fL;
  int fHot = -1, fAt = -1, fDown = -1;
  bool fDrag = false, fLate = false;
  SkPoint fFrom{};
  float fHigh = -1;
};

FileList::FileList(ListHost h, Side side, float w, float listH, bool many) : fH(std::move(h)), fSide(side), fMany(many), fListH(listH) {
  width(w).gap(6);
  fRow = add<ui::View>();
  fRow->row().alignItems(1).gap(4).wrap();
  ui::View* way = add<ui::View>();
  way->row().alignItems(1).gap(6).height(22);
  fUp = way->add<ui::FaceButton>(ui::FaceButton::Key, "back", "", [this] { up(); }, 0, "Folder above");
  fUp->tip = "Folder above";
  fWay = way->add<ui::Label>("", 2, ui::Label::Lab);
  fWay->oneLine().grow().shrink(1);
  fEject = way->add<ui::FaceButton>(ui::FaceButton::Key, "export", "Eject", [this] {
    if (const Drive* d = fH.drives ? fH.drives->of(fDir) : nullptr; d && fH.eject) { const Drive g = *d; fH.eject(g); }
  });
  fEject->tip = "Everything is written, then the drive can be pulled out";
  ui::Box* well = add<ui::Box>(ui::Box::Display, 6, true);
  well->clips = true;
  fScroll = well->add<ui::ScrollView>();
  fScroll->height(listH);
  fRows = fScroll->content()->add<Rows>(*this);
  fRoom = add<ui::Label>("", 1, ui::Label::Mut);
  fRoom->oneLine();
  places();
}
FileList::~FileList() { *fAlive = false; }

SkRect FileList::listRect() const { return fScroll->winRect(); }
void FileList::setDrop(bool on) { fScroll->setMark(on ? ui::View::MarkOn : 0); }

bool FileList::canWrite() const {
  if (fDir.empty()) return false;
  const Drive* d = fH.drives ? fH.drives->of(fDir) : nullptr;
  return !d || d->write;
}

void FileList::places() {
  fRow->clearChildren();
  std::vector<std::pair<std::string, std::string>> P;  // name, path
  std::vector<std::string> no;
  if (fSide != Drives_) for (const Folder& f : folders()) P.push_back({f.name, f.path});
  if (fSide != Here && fH.drives) for (const Drive& d : fH.drives->list()) { if (d.open()) P.push_back({d.name, d.path}); else no.push_back(d.name + ": " + d.why); }
  fPlace.clear();
  for (const auto& [n, p] : P) if (fDir.compare(0, p.size(), p) == 0 && (fDir.size() == p.size() || fDir[p.size()] == '/')) fPlace = p;
  for (const auto& [n, p] : P) {
    auto* b = fRow->add<ui::FaceButton>(ui::FaceButton::Choice, "", n, [this, p = p] { go(p); });
    b->setOn(p == fPlace);
  }
  for (const std::string& s : no) fRow->add<ui::Label>(s, 1, ui::Label::Mut);
  if (P.empty() && no.empty()) fRow->add<ui::Label>("No drive", 2, ui::Label::Mut);
  if (fPlace.empty() && !fDir.empty()) go(P.empty() ? "" : P[0].second);
  else if (fDir.empty() && !P.empty()) go(P[0].second);
  relayout();
}

void FileList::go(const std::string& dir) {
  fDir = dir;
  fPick.clear();
  fItems.clear();
  fScroll->scrollTo(0);
  fPlace.clear();
  auto in = [&](const std::string& p) { return !p.empty() && fDir.compare(0, p.size(), p) == 0 && (fDir.size() == p.size() || fDir[p.size()] == '/'); };
  if (fSide != Drives_) for (const Folder& f : folders()) if (in(f.path)) fPlace = f.path;
  if (fH.drives) if (const Drive* d = fH.drives->of(fDir)) fPlace = d->path;
  size_t i = 0;
  std::vector<std::string> P;
  if (fSide != Drives_) for (const Folder& f : folders()) P.push_back(f.path);
  if (fSide != Here && fH.drives) for (const Drive& d : fH.drives->list()) if (d.open()) P.push_back(d.path);
  for (const auto& k : fRow->children()) if (i < P.size()) static_cast<ui::FaceButton*>(k.get())->setOn(P[i++] == fPlace);
  words();
  read();
  if (fH.moved) fH.moved();
}
void FileList::up() { if (!fDir.empty() && !atPlace()) { const std::string was = fDir; go(fs::path(fDir).parent_path().string()); fWant = was; } }
void FileList::again() { if (!fDir.empty()) { words(); read(); } }
void FileList::pick(const std::string& path) { fWant = path; again(); }
void FileList::clearPick() { fPick.clear(); fRows->invalidate(); }
std::vector<Item> FileList::picked() const {
  std::vector<Item> v;
  for (const Item& i : fItems) if (fPick.count(i.path)) v.push_back(i);
  return v;
}

void FileList::words() {
  const Drive* d = fH.drives ? fH.drives->of(fDir) : nullptr;
  std::string way;
  if (!fPlace.empty()) way = fs::path(fPlace).filename().string() + fDir.substr(std::min(fDir.size(), fPlace.size()));
  for (size_t p = 0; (p = way.find('/', p)) != std::string::npos; p += 5) way.replace(p, 1, "  ›  ");
  fWay->setText(way);
  fUp->setEnabled(!fDir.empty() && !atPlace());
  fEject->setHidden(!d || d->shared || !fH.eject);
  std::string room;
  if (!fDir.empty()) if (const Room r = roomOf(fDir); r.all) room = sizeText(r.free) + " free" + (d ? " · " + d->kind + (d->write ? "" : ", can only be read") : "");
  fRoom->setText(room);
}

void FileList::read() {
  const int ask = ++fAsk;
  fRows->sync();
  if (fDir.empty()) { fReading = false; fOk = true; return; }
  fReading = true;
  std::thread([this, ask, dir = fDir, alive = fAlive] {
    bool ok = true;
    auto v = std::make_shared<std::vector<Item>>(itemsOf(dir, ok));
    platform::onMain([this, ask, ok, v, alive] {
      if (!*alive || ask != fAsk) return;
      fReading = false;
      fOk = ok;
      fItems = std::move(*v);
      std::set<std::string> still;
      for (const Item& i : fItems) if (fWant.empty() ? fPick.count(i.path) > 0 : i.path == fWant) still.insert(i.path);
      fPick = std::move(still);
      fWant.clear();
      fRows->sync();
    });
  }).detach();
}

}  // namespace fn::os
