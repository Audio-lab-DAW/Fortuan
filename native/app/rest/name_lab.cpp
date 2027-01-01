// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the window of Artist Name Lab. See name_lab.h; the names and what is learned are in name_bank.h.
// Two halves, artist names and song names: the same window over another bank. A song name is taken as the open song's title.
// At the left the sections, at the top the name that is up in a cartouche (the logo's ring: Egyptians drew it round a king's
// name), under it the names. Nothing leaves the computer until "Write new names" or "Look it up" is pressed.
#include "rest/name_lab.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "core/ui/win_tab.h"
#include "edits.h"
#include "frame/frame.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "rest/name_bank.h"
#include "rest/rest_util.h"

namespace fn::rest {
using fm::Value;
using ui::Button;
using ui::Label;
using ui::fillP;
using ui::lineP;
using ui::textAt;
using ui::textW;

namespace {

constexpr int kLiked = -2, kAll = -1;
constexpr int kWrite = 24;  // names the AI writes at once

class NamesWindow;

// What stays while the window is closed: the names, the marks, and an answer that is on its way
struct Lab : std::enable_shared_from_this<Lab> {
  explicit Lab(AppCore& a) : app(a) {}
  AppCore& app;
  names::Bank banks[2];  // for artists, for songs
  bool songs = false;    // which half is up
  names::Bank& bank() { return banks[songs]; }
  bool ready = false, writing = false;
  std::string about, say;  // the line at the foot
  NamesWindow* win = nullptr;

  frame::Prefs& prefs() { return app.frame().prefs; }
  void load() {
    if (ready) return;
    ready = true;
    for (int i = 0; i < 2; ++i) {
      banks[i] = names::Bank::builtIn(i == 1);
      banks[i].readWritten(prefs().text(kWritten[i]));
      banks[i].readMarks(prefs().text(kMarks[i]));
      banks[i].learn();
    }
  }
  static constexpr const char* kMarks[2] = {"names.marks", "names.songMarks"};
  static constexpr const char* kWritten[2] = {"names.written", "names.songWritten"};
  // what the open song feels like; true: it is another feel than before
  bool listen() {
    names::Feel f;
    if (song::Song* s = songOf(app)) {
      const Value I = s->value().get("info"), T = I.get("tags"), K = s->value().get("prKey");
      std::string words, key;
      for (size_t i = 0; i < T.size(); ++i) if (T.at(i).isStr()) words += std::string(T.at(i).str()) + " ";
      for (auto& t : s->tracks) words += t.name + " ";
      if (I.get("key").isStr()) key = std::string(I.get("key").str());
      if (K.isObj() && K.get("scale").isStr() && K.get("scale").str() != "none" && key.empty()) key = std::string(K.get("scale").str());
      for (char& c : key) c = (char)std::tolower((unsigned char)c);
      auto in = [&](const char* w) { return key.find(w) != std::string::npos; };
      f = names::feelOf(s->bpm, in("maj") || in("lyd") || in("ionian") ? 0 : in("min") || in("aeol") || in("phry") || in("dor") ? 1 : -1, words);
    }
    if (f == banks[1].feel) return false;
    banks[1].feel = f;
    return true;
  }
  void mark(const std::string& n, char m) {
    bank().setMark(n, bank().mark(n) == m ? 0 : m);
    bank().learn();
    prefs().set(kMarks[songs], frame::Json(bank().marksText()));
  }
  std::string info(const char* k) {
    song::Song* s = songOf(app);
    const Value v = s ? s->value().get("info").get(k) : Value();
    return v.isStr() ? std::string(v.str()) : "";
  }
  std::string mine() { return songs ? info("title") : prefs().text("names.mine"); }
  void title(const std::string& to) {
    song::Song* s = songOf(app);
    if (!s) return;
    Value I = s->value().get("info");
    if (!I.isObj()) I = fm::emptyObj();
    s->setSongKey("info", fm::objWith(I, fm::key("title"), Value::str(to)));
    app.arrangement()->edited(false);
  }
  // the artist in the open song's info, only where it is empty or still says the name from here
  bool intoSong(const std::string& from, const std::string& to) {
    song::Song* s = songOf(app);
    if (!s) return false;
    Value I = s->value().get("info");
    if (!I.isObj()) I = fm::emptyObj();
    const Value was = I.get("artist");
    const std::string now = was.isStr() ? std::string(was.str()) : "";
    if (now != from && !now.empty()) return false;
    if (now == to) return !to.empty();
    s->setSongKey("info", fm::objWith(I, fm::key("artist"), Value::str(to)));
    app.arrangement()->edited(false);
    return true;
  }
  void take(const std::string& n) {
    if (songs) {
      if (mine() != took) before = mine();
      took = n;
      title(n);
      if (bank().mark(n) != 'l') mark(n, 'l');
      say = songOf(app) ? "In Song info too" : "";
      return;
    }
    const std::string was = mine();
    prefs().set("names.mine", frame::Json(n));
    if (bank().mark(n) != 'l') mark(n, 'l');
    say = intoSong(was, n) ? "Artist of this song too" : "";
  }
  std::string took, before;  // the song name taken last, and the title it took the place of
  void drop() {
    if (songs) { title(mine() == took ? before : ""); took.clear(); before.clear(); say.clear(); return; }
    intoSong(mine(), "");
    prefs().set("names.mine", frame::Json(std::string()));
    say.clear();
  }
  std::string feelText() {
    song::Song* s = songOf(app);
    return s ? "For " + std::to_string((int)std::lround(s->bpm)) + " BPM " + names::groupName(banks[1].feel.group) : "";
  }
  void write(int section);
  void changed(bool fresh = false);  // fresh: other names, the list starts anew
};
std::shared_ptr<Lab> gLab;

// words into lines no wider than w; more than `most` lines: false
bool wrapText(const Ctx& x, const std::string& s, float size, float w, int most, std::vector<std::string>& out) {
  out.assign(1, "");
  std::string word;
  for (char c : s + " ") {
    if (c != ' ') { word += c; continue; }
    if (word.empty()) continue;
    const std::string with = out.back().empty() ? word : out.back() + " " + word;
    if (textW(x, with, size) <= w) out.back() = with;
    else {
      if (textW(x, word, size) > w) return false;
      if (!out.back().empty()) out.emplace_back();
      out.back() = word;
    }
    word.clear();
  }
  return (int)out.size() <= most;
}
// a light colour as writing or a sign: darker in a light theme, or it cannot be read
SkColor inkOf(const ui::Theme& t, SkColor c) { return t.light ? ui::shade(c, -0.4f) : c; }

void heart(SkCanvas* c, SkPoint p, float r, SkColor col, bool full) {
  SkPathBuilder b;
  b.moveTo(p.x(), p.y() + r);
  b.cubicTo(p.x() - r * 1.9f, p.y() - r * 0.2f, p.x() - r * 0.9f, p.y() - r * 1.5f, p.x(), p.y() - r * 0.45f);
  b.cubicTo(p.x() + r * 0.9f, p.y() - r * 1.5f, p.x() + r * 1.9f, p.y() - r * 0.2f, p.x(), p.y() + r);
  b.close();
  c->drawPath(b.detach(), full ? fillP(col) : ui::curveP(col, 1.3f));
}
// the logo's ring round a name, with the line at its right end
void ring(SkCanvas* c, const SkRect& r, float line, SkColor col) {
  const float rad = std::min(r.height() / 2, 34.f);
  ui::frameRR(c, SkRRect::MakeRectXY(r, rad, rad), col, line);
  // as tall as the ring, its stroke and all (Ilja, 1 Jan 2027)
  ui::barOn(c, SkRect::MakeXYWH(r.right() + line * 2.2f, r.top() - line / 2, line * 1.3f, r.height() + line), line * 0.6f, col);
}

// ---------------------------------------------------------------- the sections
class Rail : public View {
 public:
  Rail(Lab& l, std::function<void(int)> pick) : fL(l), fPick(std::move(pick)) { width(172); shrink(0); cursor = Cursor::Point; }
  int at = kAll;
  std::string describe() const override { return "Sections"; }
  void paint(SkCanvas* c, const Ctx& x) override {
    float y = 0;
    fRows.clear();
    auto row = [&](int id, const std::string& n, SkColor col, int count) {
      const SkRect r = SkRect::MakeXYWH(0, y, bounds().width(), 28);
      if (at == id || (int)fRows.size() == fHot) c->drawRRect(SkRRect::MakeRectXY(r, ui::ctlCorner(6), ui::ctlCorner(6)), fillP(at == id ? ui::withAlpha(col, 0.2f) : ui::withAlpha(x.th.ink, 0.06f)));
      if (id == kLiked) heart(c, {r.left() + 15, r.centerY()}, 5, inkOf(x.th, col), true);
      else c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(r.left() + 9, r.centerY() - 5, 12, 10), 5, 5), id == kAll ? ui::curveP(x.th.lab, 1.5f) : fillP(inkOf(x.th, col)));
      textAt(c, x, n, r.left() + 30, r.centerY() + 4.5f, 13, at == id ? x.th.ink : x.th.lab, false, at == id);
      const std::string k = std::to_string(count);
      textAt(c, x, k, r.right() - 9 - textW(x, k, 11), r.centerY() + 4, 11, x.th.mut);
      fRows.push_back({id, r});
      y += 29;
    };
    auto head = [&](const char* t) { textAt(c, x, t, 9, y + 19, 11, x.th.mut); y += 27; };
    int n[names::kSections] = {}, all = 0;
    for (auto& a : fL.bank().all) if (fL.bank().mark(a.name) != 'n') { ++n[a.section]; ++all; }
    row(kLiked, "Liked", kHeart, fL.bank().liked());
    row(kAll, "All", x.th.ink, all);
    for (bool funny : {true, false}) {
      head(funny ? "Funny" : "For real");
      for (int i = 0; i < names::kSections; ++i) if (fL.bank().sec(i).funny == funny) row(i, fL.bank().sec(i).name, fL.bank().sec(i).color, n[i]);
    }
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    int hot = -1;
    for (size_t i = 0; i < fRows.size(); ++i) if (fRows[i].r.contains(p.x(), p.y())) hot = (int)i;
    if (e.kind == PointerEvent::Move && hot != fHot) { fHot = hot; invalidate(); }
    if (e.kind != PointerEvent::Down || e.button != 0) return false;
    if (hot < 0) return false;
    fPick(fRows[hot].id);
    return true;
  }
  void hoverChanged() override { if (!hovered()) fHot = -1; invalidate(); }
  static constexpr SkColor kHeart = 0xffff6f91;  // colour: liked, the same in every theme

 private:
  struct Row { int id; SkRect r; };
  Lab& fL;
  std::function<void(int)> fPick;
  std::vector<Row> fRows;
  int fHot = -1;
};

// ---------------------------------------------------------------- the name that is up
class Hero : public View {
 public:
  explicit Hero(Lab& l) : fL(l) { height(132); shrink(0); }
  int at = -1;
  bool mine = false;
  std::string describe() const override { return at < 0 ? "No name" : fL.bank().all[at].name; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect r = bounds();
    c->drawRRect(SkRRect::MakeRectXY(r, ui::cardCorner(8), ui::cardCorner(8)), fillP(x.th.well));
    if (at < 0) return;
    const names::Name& n = fL.bank().all[at];
    const SkColor col = inkOf(x.th, fL.bank().sec(n.section).color);
    const float room = r.width() - 110;
    std::vector<std::string> lines;
    float size = 38;
    while (size > 15 && !wrapText(x, n.name, size, room, size > 26 ? 1 : 2, lines)) size -= 1;
    if (lines.size() == 2)  // two lines of about the same length, never one word alone under the rest
      for (float r2 = room - 12; r2 > 80; r2 -= 12) {
        std::vector<std::string> even;
        if (!wrapText(x, n.name, size, r2, 2, even)) break;
        lines = std::move(even);
      }
    float w = 0;
    for (auto& l : lines) w = std::max(w, textW(x, l, size));
    const float lh = size * 1.22f, h = lh * lines.size() + 22, cy = n.idea.empty() ? r.centerY() : r.centerY() - 11;
    ring(c, SkRect::MakeXYWH(r.centerX() - w / 2 - 26, cy - h / 2, w + 52, h), mine ? 4.f : 2.f, col);
    float y = cy - lh * lines.size() / 2 + size * 0.95f;
    for (auto& l : lines) { textAt(c, x, l, r.centerX() - textW(x, l, size) / 2, y, size, x.th.ink, false, true); y += lh; }
    if (!n.idea.empty()) textAt(c, x, n.idea, r.centerX() - textW(x, n.idea, 13) / 2, r.bottom() - 13, 13, x.th.lab);
  }

 private:
  Lab& fL;
};

// ---------------------------------------------------------------- the names
class NameGrid : public View {
 public:
  NameGrid(Lab& l, std::function<void(int)> pick, std::function<void(int)> like) : fL(l), fPick(std::move(pick)), fLike(std::move(like)) { cursor = Cursor::Point; }
  std::vector<int> list;
  int sel = -1;
  static constexpr int kCols = 2;
  static constexpr float kRow = 46, kGap = 6;
  std::string describe() const override { return "Names"; }
  void set(std::vector<int> l) {
    list = std::move(l);
    fHot = -1;
    height(std::max(kRow, std::ceil((float)list.size() / kCols) * (kRow + kGap) - kGap));
    relayout();
    invalidate();
  }
  SkRect cell(int i) const {
    const float w = (bounds().width() - kGap * (kCols - 1)) / kCols;
    return SkRect::MakeXYWH((i % kCols) * (w + kGap), (i / kCols) * (kRow + kGap), w, kRow);
  }
  SkRect heartAt(int i) const { const SkRect r = cell(i); return SkRect::MakeLTRB(r.right() - 34, r.top(), r.right(), r.bottom()); }
  void paint(SkCanvas* c, const Ctx& x) override {
    if (list.empty()) { textAt(c, x, "Names you like come here", 4, 26, 13, x.th.mut); return; }
    const SkRect clip = c->getLocalClipBounds();
    const std::string mine = fL.mine();
    for (int i = 0; i < (int)list.size(); ++i) {
      const SkRect r = cell(i);
      if (!SkRect::Intersects(r, clip)) continue;
      const names::Name& n = fL.bank().all[list[i]];
      const SkColor col = fL.bank().sec(n.section).color;
      const bool on = list[i] == sel, hot = i == fHot, liked = fL.bank().mark(n.name) == 'l';
      const SkRRect rr = SkRRect::MakeRectXY(r, ui::cardCorner(6), ui::cardCorner(6));
      c->drawRRect(rr, fillP(on ? ui::mix(col, x.th.panel, 0.22f) : hot ? ui::mix(x.th.ink, x.th.panel, 0.08f) : ui::mix(x.th.ink, x.th.panel, 0.035f)));
      c->save();
      c->clipRRect(rr, true);
      c->drawRect(SkRect::MakeXYWH(r.left(), r.top(), 4, r.height()), fillP(inkOf(x.th, col)));
      c->restore();
      std::vector<std::string> lines;
      float size = 14;
      while (size > 9 && !wrapText(x, n.name, size, r.width() - 54, 2, lines)) size -= 0.5f;
      const float lh = size * 1.2f;
      float y = r.centerY() - lh * lines.size() / 2 + size * 0.95f;
      for (auto& l : lines) { textAt(c, x, l, r.left() + 16, y, size, x.th.ink, false, n.name == mine); y += lh; }
      if (liked || hot || on) heart(c, heartAt(i).center(), 5.5f, liked ? inkOf(x.th, Rail::kHeart) : x.th.mut, liked);
    }
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    int hot = -1;
    for (int i = 0; i < (int)list.size(); ++i) if (cell(i).contains(p.x(), p.y())) { hot = i; break; }
    if (e.kind == PointerEvent::Move && hot != fHot) {
      for (int i : {fHot, hot}) if (i >= 0 && i < (int)list.size()) invalidate(cell(i));
      fHot = hot;
    }
    if (e.kind != PointerEvent::Down || e.button != 0 || hot < 0) return false;
    if (heartAt(hot).contains(p.x(), p.y())) fLike(list[hot]);
    else fPick(list[hot]);
    return true;
  }
  void hoverChanged() override { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }

 private:
  Lab& fL;
  std::function<void(int)> fPick, fLike;
  int fHot = -1;
};

// ---------------------------------------------------------------- the window
class NamesWindow : public ui::Box {
 public:
  explicit NamesWindow(std::shared_ptr<Lab> l) : Box(Panel2, ui::kWindowCorner, true), fL(std::move(l)) {
    winId = "view.nameLab";
    setGlass("namelab");
    outset = 14;
    width(860).height(600).padding(14).gap(10);
    ui::addFloatPill(this, "Artist Name Lab");
    View* mid = add<View>();
    mid->row().gap(14).grow().shrink(1);
    mid->minWidth(0);
    View* left = mid->add<View>();
    left->gap(10).width(172);
    left->shrink(0);
    View* half = left->add<View>();
    half->row().gap(4);
    for (int i = 0; i < 2; ++i) {
      fHalf[i] = half->add<Button>(i ? "Songs" : "Artists", [this, i] { later([this, i] { songs(i == 1); }); });
      fHalf[i]->tip = i ? "Names for this song" : "Names for you";
      fHalf[i]->grow();
    }
    fRail = left->add<Rail>(*fL, [this](int s) { section(s); });
    View* right = mid->add<View>();
    right->gap(10).grow().shrink(1);
    fHero = right->add<Hero>(*fL);
    fActs = right->add<View>();
    fActs->row().alignItems(1).gap(6).height(28);
    fActs->shrink(0);
    fScroll = right->add<ui::ScrollView>();
    fScroll->grow().shrink(1);
    fScroll->height(100);
    fGrid = fScroll->content()->add<NameGrid>(*fL, [this](int i) { pick(i); }, [this](int i) { pick(i); like(); });
    View* foot = add<View>();
    foot->row().alignItems(1).gap(8);
    foot->shrink(0);
    fAbout = foot->add<ui::TextField>(fL->about, "About you: a food, your town, your genre", 290);
    fAbout->onChange = [this](const std::string& t) { fL->about = t; };
    fAbout->onEnter = [this](const std::string&) { fL->write(std::max(fSection, kAll)); };
    fWrite = foot->add<Button>("Write new names", [this] { fL->write(std::max(fSection, kAll)); });
    fWrite->tip = "Your assistant's AI writes names in your taste. It gets your marks and this line";
    fWrite->shrink(0);
    fSet = foot->add<Button>("Set up AI", [this] { if (auto* a = fL->app.ai()) a->openAssistant(); });
    fSet->shrink(0);
    fSay = foot->add<Label>("", 1, Label::Lab);
    fSay->oneLine().grow().shrink(1);
    fSection = kAll;
    fRail->grow();
    fRail->at = fSection;
    list();
    own();
    sync();
  }
  // the other half of the window
  void songs(bool on) {
    if (on) fL->listen();
    fL->songs = on;
    fL->say.clear();
    fUp = fGone = -1;
    section(kAll);
    own();
    sync();
  }
  ~NamesWindow() override { if (fL->win == this) fL->win = nullptr; }
  std::string describe() const override { return "Artist Name Lab"; }
  bool canFocus() const override { return true; }

  NamesState state() const {
    NamesState s;
    s.open = true; s.asking = fAsk; s.writing = fL->writing; s.section = fSection;
    s.shown = (int)fGrid->list.size(); s.liked = fL->bank().liked(); s.total = (int)fL->bank().all.size();
    s.at = fUp < 0 ? "" : fL->bank().all[fUp].name; s.taken = fL->mine(); s.say = fL->say; s.songs = fL->songs;
    return s;
  }
  void section(int s) {
    fSection = s;
    fRail->at = s;
    list();
    if (!fGrid->list.empty()) fUp = fGrid->list.front();
    fAsk = false;
    fScroll->scrollTo(0);
    sync();
  }
  void fresh() {
    if (fSection == kLiked) { fSection = kAll; fRail->at = kAll; }
    list();
    if (!fGrid->list.empty()) fUp = fGrid->list.front();
    fScroll->scrollTo(0);
    sync();
  }
  void sync() {
    for (int i = 0; i < 2; ++i) fHalf[i]->setOn(fL->songs == (i == 1));
    fAbout->setPlaceholder(fL->songs ? "About this song: a place, a mood, a memory" : "About you: a food, your town, your genre");
    fHero->at = fUp;
    fHero->mine = fUp >= 0 && fL->bank().all[fUp].name == fL->mine();
    fGrid->sel = fUp;
    fHero->invalidate();
    fGrid->invalidate();
    fRail->invalidate();
    fWrite->setText(fL->writing ? "Writing…" : "Write new names");
    fWrite->setEnabled(!fL->writing);
    ai::AiServices* a = fL->app.ai();
    fSet->setHidden(!a || !a->http || a->assistant.hasKey());
    fSay->setText(fL->say);
    acts();
  }
  bool key(const KeyEvent& e) override {
    if (!e.down || (e.mods & (kPrimary | kAlt))) return false;
    // an open window gets every key first: while the line at the foot is written in, its keys are its own
    if (const View* f = window()->focused(); f && f != this && e.key != Key::Escape && (f->typing() || (e.key == Key::Enter && window()->keyFocus && f->enterPresses()))) return false;
    auto& l = fGrid->list;
    const int i = (int)(std::find(l.begin(), l.end(), fUp) - l.begin());
    int to = -1;
    switch (e.key) {
      case Key::Escape:
        if (fAsk) { fAsk = false; later([this] { sync(); }); }
        else window()->closeLayer(this);
        return true;
      case Key::Left: to = i - 1; break;
      case Key::Right: to = i + 1; break;
      case Key::Up: to = i - NameGrid::kCols; break;
      case Key::Down: to = i + NameGrid::kCols; break;
      case Key::Enter:
        if (fUp < 0 || fHero->mine) return true;
        later([this] { if (fAsk) yes(); else { fAsk = true; sync(); } });
        return true;
      case Key::L: if (!e.repeat) like(); return true;
      case Key::Backspace: case Key::Delete: if (!e.repeat) later([this] { no(); }); return true;
      default: return false;
    }
    if (i == (int)l.size()) to = 0;
    if (to >= 0 && to < (int)l.size()) {
      pick(l[to]);
      const SkRect r = fGrid->cell(to);
      const float top = fScroll->offset(), h = fScroll->bounds().height();
      if (r.top() < top) fScroll->scrollTo(r.top());
      else if (r.bottom() > top + h) fScroll->scrollTo(r.bottom() - h);
    }
    return true;
  }
  void wake(double) override {
    if (!fThen) return;
    auto f = std::move(fThen);
    fThen = nullptr;
    f();
  }

 private:
  void own() { if (const int m = fL->mine().empty() ? -1 : fL->bank().find(fL->mine()); m >= 0) fUp = m; }
  void later(std::function<void()> f) { fThen = std::move(f); wakeAt(window()->now()); }  // never inside a button's own click
  void list() {
    if (fSection == kLiked) {
      std::vector<int> v;
      for (size_t i = fL->bank().order.size(); i-- > 0;)
        if (const std::string& n = fL->bank().order[i]; fL->bank().mark(n) == 'l') if (const int at = fL->bank().find(n); at >= 0) v.push_back(at);
      fGrid->set(std::move(v));
    } else fGrid->set(fL->bank().sorted(fSection, fSeed));
    if (fUp < 0 && !fGrid->list.empty()) fUp = fGrid->list.front();
  }
  void pick(int i) {
    fUp = i;
    fAsk = false;
    fL->say.clear();
    if (window()) window()->focus(this);
    if (window()) later([this] { sync(); });
  }
  void like() {
    if (fUp < 0) return;
    fL->mark(fL->bank().all[fUp].name, 'l');
    later([this] { sync(); });
  }
  // not for me: it leaves the list and the next one comes up
  void no() {
    if (fUp < 0 || fHero->mine) return;
    auto l = fGrid->list;
    const std::string n = fL->bank().all[fUp].name;
    if (fL->bank().mark(n) != 'n') fL->mark(n, 'n');
    const auto it = std::find(l.begin(), l.end(), fUp);
    const size_t at = (size_t)(it - l.begin());
    fGone = fUp;
    if (it != l.end()) l.erase(it);
    fUp = l.empty() ? -1 : l[std::min(at, l.size() - 1)];
    fGrid->set(std::move(l));
    fAsk = false;
    sync();
  }
  void bringBack() {
    if (fGone < 0) return;
    fL->mark(fL->bank().all[fGone].name, 'n');  // the same mark again takes it away
    fUp = fGone;
    fGone = -1;
    list();
    sync();
  }
  void yes() {
    fL->take(fL->bank().all[fUp].name);
    fAsk = false;
    sync();
  }
  void acts() {
    fActs->clearChildren();
    if (fUp < 0) { relayout(); return; }
    const names::Name& n = fL->bank().all[fUp];
    auto btn = [&](const std::string& t, std::function<void()> f, const std::string& tip = "") {
      Button* b = fActs->add<Button>(t, [this, f] { later(f); });
      b->tip = tip;
      b->shrink(0);
      return b;
    };
    auto words = [&](const std::string& t, Label::Role r) { Label* l = fActs->add<Label>(t, 2, r); l->oneLine().shrink(1); return l; };
    if (fHero->mine) {
      words(fL->songs ? "Name of this song" : "Your artist name", Label::Ink)->setWeight(600);
      btn("Copy", [this] { window()->host().setClipboardText(fL->mine()); });
      btn("Give it back", [this] { fL->drop(); sync(); }, "Pick another whenever you like");
    } else if (fAsk) {
      words(fL->songs ? "Use it as title of this song?" : "Use this as your artist name?", Label::Ink)->setWeight(600);
      btn("Yes, take it", [this] { yes(); }, fL->songs ? "It goes into Song info. Your file keeps its name" : "New songs get it as Artist")->setOn(true);
      btn("Keep looking", [this] { fAsk = false; sync(); });
    } else {
      btn("Take this name", [this] { fAsk = true; sync(); }, "Enter")->setOn(true);
      btn(fL->bank().mark(n.name) == 'l' ? "Liked" : "Like", [this] { like(); }, "L. Names like it come first");
      btn("Not for me", [this] { no(); }, "Backspace. It goes away");
      if (fGone >= 0) btn("Bring back", [this] { bringBack(); }, fL->bank().all[fGone].name);
    }
    View* room = fActs->add<View>();
    room->grow();
    if (fL->songs) words(fL->feelText(), Label::Mut);
    else words(n.free ? "No artist found with this name" : "Not looked up yet", Label::Mut);
    btn("Look it up", [this] { look(); }, fL->songs ? "Opens songs with this name in your browser" : "Opens artists with this name in your browser");
    relayout();
  }
  void look() {
    static const char* hex = "0123456789ABCDEF";
    std::string u = "https://open.spotify.com/search/";
    for (unsigned char c : fL->bank().all[fUp].name)
      if (std::isalnum(c)) u += (char)c;
      else { u += '%'; u += hex[c >> 4]; u += hex[c & 15]; }
    window()->host().openUrl(u + (fL->songs ? "/tracks" : "/artists"));
  }
  std::shared_ptr<Lab> fL;
  Rail* fRail = nullptr;
  Hero* fHero = nullptr;
  NameGrid* fGrid = nullptr;
  View* fActs = nullptr;
  Button* fHalf[2] = {};
  ui::ScrollView* fScroll = nullptr;
  ui::TextField* fAbout = nullptr;
  Button *fWrite = nullptr, *fSet = nullptr;
  Label* fSay = nullptr;
  std::function<void()> fThen;
  int fSection = kAll, fUp = -1, fGone = -1;
  bool fAsk = false;
  unsigned fSeed = std::random_device{}();
};

void Lab::changed(bool fresh) {
  if (!win) return;
  if (fresh) win->fresh();
  else win->sync();
}
void Lab::write(int section) {
  if (writing) return;
  ai::AiServices* a = app.ai();
  if (!a) return;
  writing = true;
  say.clear();
  if (songs) listen();
  a->assistant.ask(bank().brief(about, section, kWrite), [me = shared_from_this(), half = songs](std::string text, std::string err) {
    me->writing = false;
    int n = 0;
    if (err.empty()) {
      // the newest stand first in their section: nothing says yet that they are worse than the rest
      names::Bank& b = me->banks[half];  // the user may look at the other half by now
      for (auto& x : b.readAnswer(text)) n += b.add(std::move(x));
      me->say = n ? std::to_string(n) + (n == 1 ? " new name" : " new names") : "No usable names came back. Try again";
      if (n) me->prefs().set(kWritten[half], frame::Json(b.writtenText()));
    } else me->say = err;
    me->changed(n > 0 && half == me->songs);
  });
  a->kick();
  changed();
}

}  // namespace

NamesState namesState() { return gLab && gLab->win ? gLab->win->state() : NamesState{}; }
std::string artistName(AppCore& app) { return app.frame().prefs.text("names.mine"); }

void openNames(AppCore& app, bool songs) {
  if (!gLab || &gLab->app != &app) gLab = std::make_shared<Lab>(app);
  gLab->load();
  ui::Window& w = app.ui();
  if (auto& labs = app.frame().labs; labs && !(gLab->win && w.hasLayer(gLab->win))) labs->note("view.nameLab", "opened");
  if (gLab->win && w.hasLayer(gLab->win)) {
    if (songs || gLab->songs) gLab->win->songs(songs);
    w.bringBack(gLab->win);
    w.focus(gLab->win);
    return;
  }
  gLab->say.clear();
  gLab->songs = songs;
  gLab->listen();
  auto v = std::make_unique<NamesWindow>(gLab);
  gLab->win = v.get();
  const SkSize s = w.size();
  w.openLayer(std::move(v), {std::max(8.f, (s.width() - 860) / 2), std::max(48.f, (s.height() - 640) / 2)}, false, false);
  w.focus(gLab->win);
}

void installNames(AppCore& app, Reg& C) {
  auto& p = app.frame().prefs;
  for (const char* k : {"names.marks", "names.written", "names.mine", "names.songMarks", "names.songWritten"}) p.define(k, frame::Json(std::string()));
  AppCore* ap = &app;
  C("view.nameLab", "Artist Name Lab", "Developer", "dj name stage name band alias pseudonym funny generator find idea artist", [ap] { openNames(*ap); });
  C("view.songNames", "Song Name Ideas", "View", "title track name suggest suggestion generator find idea what to call this song", [ap] { openNames(*ap, true); });
}

}  // namespace fn::rest
