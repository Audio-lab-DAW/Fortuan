#include "frame/changes.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <sstream>

#include "core/ui/flat.h"
#include "core/ui/materials.h"
#include "core/ui/resources.h"
#include "frame/settings_look.h"
#include "frame/updater.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "yoga/Yoga.h"

namespace fn::frame {
using namespace ui;

namespace {

// a line without a sign: its first sentence is the name, where that is short enough to be one
void nameOf(NoteLine& n) {
  const size_t end = n.text.find(". ");
  std::string first = n.text.substr(0, end);
  while (!first.empty() && first.back() == '.') first.pop_back();
  if (n.kind != NoteLine::Plain || first.size() <= 90) {
    n.title = first;
    if (end != std::string::npos) n.detail = n.text.substr(end + 2);
    return;
  }
  size_t k = std::string::npos;
  for (const char* stop : {": ", "; ", ", "}) if (const size_t p = first.rfind(stop, 90); p != std::string::npos && p > 24) { k = p; break; }
  if (k == std::string::npos) k = first.rfind(' ', 88);
  if (k == std::string::npos) k = first.size();
  n.title = first.substr(0, k) + (k < first.size() ? "…" : "");
  n.detail = n.text;
}

// "[new! Mixer] Volume from the button." -> kind, size, part of the app; false = the line has no sign
bool readSign(NoteLine& n) {
  if (n.text.empty() || n.text[0] != '[') return false;
  const size_t gap = n.text.find(' '), end = n.text.find(']');
  if (end == std::string::npos || gap == std::string::npos || gap > end) return false;
  std::string kind = n.text.substr(1, gap - 1);
  if (!kind.empty() && kind.back() == '!') { n.big = true; kind.pop_back(); }
  if (kind == "new") n.kind = NoteLine::New;
  else if (kind == "better") n.kind = NoteLine::Better;
  else if (kind == "fixed") n.kind = NoteLine::Fixed;
  else { n.big = false; return false; }
  n.area = n.text.substr(gap + 1, end - gap - 1);
  size_t k = end + 1;
  while (k < n.text.size() && n.text[k] == ' ') ++k;
  n.text = n.text.substr(k);
  return true;
}

// the parts of the app a line can name, and their pictures (frame/settings_pics.cpp). The same list is in
// tools/native-app/check_notes.py and docs/design/change-notes.md.
const std::map<std::string, const char*>& areaPictures() {
  static const std::map<std::string, const char*> m = {
      {"Tracks", "tracks.width"}, {"Clips", "arrange.edgeFades"}, {"Notes", "look.middleC"}, {"Automation", "automation.simplify"},
      {"Mixer", "mixer.faderPx"}, {"Instruments", "midi.mpe"}, {"Effects", "audio.tone"}, {"Browser", "browser.listen"},
      {"Map", "layout.map"}, {"Live", "live.zoom"}, {"Playing", "arrange.follow"}, {"Sound", "audio.fadeIn"},
      {"Controllers", "ctl.mappings"}, {"Plug-ins", "plugins.everyFormat"}, {"Files", "project.saveCopy"}, {"Export", "file.export"},
      {"Look", "look.follow"}, {"Mouse and keys", "look.gridCross"}, {"Help", "general.tourButton"}, {"Speed", "performance.hud"},
      {"Updates", "general.autoUpdate"}, {"Fortuan OS", "layout.mapSeveral"}};
  return m;
}

SkColor kindInk(const Theme& t, NoteLine::Kind k) {
  return k == NoteLine::New ? t.accent : k == NoteLine::Better ? t.ok : k == NoteLine::Fixed ? t.unit : t.mut;
}
const char* kindWord(NoteLine::Kind k) {
  return k == NoteLine::New ? "New" : k == NoteLine::Better ? "Better" : k == NoteLine::Fixed ? "Fixed" : "";
}

class AreaPicture : public View {
 public:
  explicit AreaPicture(const std::string& area) {
    if (auto it = areaPictures().find(area); it != areaPictures().end()) fKey = it->second;
    width(48).height(30).shrink(0);
  }
  bool hitSelf(SkPoint) const override { return false; }
  void paint(SkCanvas* c, const Ctx& x) override { if (*fKey) drawSettingPic(c, x, fKey, bounds(), true); }

 private:
  const char* fKey = "";
};

// what kind of change it is: a plus (new), an arrow up (better), a tick (fixed), a dot (an old line)
class KindMark : public View {
 public:
  explicit KindMark(NoteLine::Kind k) : fKind(k) { width(12).height(16).shrink(0); }
  bool hitSelf(SkPoint) const override { return false; }
  void paint(SkCanvas* c, const Ctx& x) override {
    const float X = bounds().centerX(), Y = bounds().centerY();
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(kindInk(x.th, fKind));
    if (fKind == NoteLine::Plain) { c->drawCircle(X, Y, 1.8f, p); return; }
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.8f);
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeJoin(SkPaint::kRound_Join);
    SkPathBuilder b;
    if (fKind == NoteLine::New) b.moveTo(X - 4, Y).lineTo(X + 4, Y).moveTo(X, Y - 4).lineTo(X, Y + 4);
    else if (fKind == NoteLine::Better) b.moveTo(X, Y + 4).lineTo(X, Y - 4).moveTo(X - 3.5f, Y - 0.5f).lineTo(X, Y - 4).lineTo(X + 3.5f, Y - 0.5f);
    else b.moveTo(X - 4, Y).lineTo(X - 1, Y + 3).lineTo(X + 4, Y - 3.5f);
    c->drawPath(b.detach(), p);
  }

 private:
  NoteLine::Kind fKind;
};

// a line that opens and closes what is under it; what is under it is made at its first opening
class FoldLine : public View {
 public:
  explicit FoldLine(std::function<void(View*)> fill) : fFill(std::move(fill)) {
    fHead = add<Head>(this);
    fBody = add<View>();
    fBody->setHidden(true);
  }
  View* head() const { return fHead; }
  bool open() const { return fOpen; }
  void turn() {
    if (!fFill) return;
    fOpen = !fOpen;
    if (fOpen && fBody->children().empty()) fFill(fBody);
    fBody->setHidden(!fOpen);
    relayout();
    invalidate();
  }

 private:
  class Head : public View {
   public:
    explicit Head(FoldLine* f) : fF(f) {
      row().gap(8).padding(3, 6);
      YGNodeStyleSetPadding(node(), YGEdgeRight, 22);
      if (f->fFill) cursor = Cursor::Point;
    }
    bool pointer(const PointerEvent& e, SkPoint p) override {
      if (!fF->fFill || e.button != 0) return false;
      if (e.kind == PointerEvent::Up && bounds().contains(p.x(), p.y())) fF->turn();
      return e.kind == PointerEvent::Down || e.kind == PointerEvent::Up;
    }
    void paint(SkCanvas* c, const Ctx& x) override {
      if (!fF->fFill) return;
      SkPaint p;
      p.setAntiAlias(true);
      p.setColor(quietFace(x.th));
      if (hovered()) c->drawRRect(SkRRect::MakeRectXY(bounds(), ctlCorner(4), ctlCorner(4)), p);
      const float X = bounds().right() - 11, Y = std::min(bounds().centerY(), 12.f);
      SkAutoCanvasRestore keep(c, true);
      if (fF->fOpen) c->rotate(180, X, Y);
      drawListArrow(c, {X, Y}, hovered() ? x.th.ink : x.th.dis);
    }

   private:
    FoldLine* fF;
  };
  friend class Head;
  std::function<void(View*)> fFill;
  View *fHead, *fBody;
  bool fOpen = false;
};

Label* wide(View* to, const std::string& t, int size, Label::Role role, int weight, int lines) {
  Label* l = to->add<Label>(t, size, role, weight);
  l->lines(lines).grow().shrink(1);
  l->width(0);
  return l;
}

void addLine(View* to, const NoteLine& n) {
  std::function<void(View*)> more;
  if (!n.detail.empty())
    more = [detail = n.detail](View* b) {
      YGNodeStyleSetPadding(b->node(), YGEdgeLeft, 26);
      YGNodeStyleSetPadding(b->node(), YGEdgeRight, 22);
      YGNodeStyleSetPadding(b->node(), YGEdgeBottom, 5);
      b->add<Label>(detail, 2, Label::Mut)->lines(12);
    };
  View* h = to->add<FoldLine>(std::move(more))->head();
  h->tip = kindWord(n.kind);
  h->add<KindMark>(n.kind);
  wide(h, n.title, 2, Label::Ink, 400, 2);
}

// a big change: its picture, its name large, and the sentence about it
void addCard(View* to, const NoteLine& n) {
  View* card = to->add<Box>(Box::Panel, 7, true);  // a grey outline: the standard for a group
  card->grow().shrink(1).gap(7).padding(11, 12);
  card->width(0);
  View* top = card->add<View>();
  top->row().gap(12).alignItems(1);
  top->add<AreaPicture>(n.area);
  View* words = top->add<View>();
  words->grow().shrink(1).gap(2);
  words->width(0);
  View* kind = words->add<View>();
  kind->row().gap(6).alignItems(1);
  Label* k = kind->add<Label>(kindWord(n.kind), 1, Label::Custom, 600);
  k->colorFn = [kind = n.kind](const Theme& t) { return kindInk(t, kind); };
  kind->add<Label>(n.area, 1, Label::Mut)->oneLine();
  words->add<Label>(n.title, 3, Label::Ink, 600)->lines(3);
  if (!n.detail.empty()) card->add<Label>(n.detail, 2, Label::Lab)->lines(5);
}

std::string count(size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

}  // namespace

// ---------------------------------------------------------------- the lines

std::vector<NoteLine> parseUpdateNotes(const std::string& text) {
  std::vector<NoteLine> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty()) continue;
    const size_t i = (line[0] == 'v' || line[0] == 'V') ? 1 : 0;
    size_t j = i;
    while (j < line.size() && (std::isdigit((unsigned char)line[j]) || line[j] == '.')) ++j;
    if (j == i) continue;  // not a release line
    NoteLine n;
    n.version = line.substr(i, j - i);
    size_t k = j;
    if (k < line.size() && line[k] == ':') ++k;
    while (k < line.size() && line[k] == ' ') ++k;
    n.text = line.substr(k);
    readSign(n);
    nameOf(n);
    out.push_back(std::move(n));
  }
  std::stable_sort(out.begin(), out.end(), [](const NoteLine& a, const NoteLine& b) { return compareVersions(a.version, b.version) > 0; });
  return out;
}

std::string embeddedUpdateNotes() {
  const res::Blob* b = res::find("notes/update-notes.txt");
  return b ? std::string((const char*)b->data, b->size) : std::string();
}

std::vector<NoteLine> notesBetween(const std::vector<NoteLine>& all, const std::string& since, const std::string& upTo) {
  std::vector<NoteLine> r;
  for (auto& n : all)
    if ((since.empty() || compareVersions(n.version, since) > 0) && (upTo.empty() || compareVersions(n.version, upTo) <= 0)) r.push_back(n);
  return r;
}

ChangeOrder orderChanges(const std::vector<NoteLine>& lines) {
  ChangeOrder o;
  for (auto& n : lines) {
    if (n.big) { o.big.push_back(&n); continue; }
    if (n.kind == NoteLine::Fixed) { o.fixed.push_back(&n); continue; }
    auto g = std::find_if(o.groups.begin(), o.groups.end(), [&](const ChangeGroup& q) { return q.area == n.area; });
    if (g == o.groups.end()) g = o.groups.insert(o.groups.end(), ChangeGroup{n.area, {}});
    g->lines.push_back(&n);
  }
  auto weight = [](const ChangeGroup& g) {  // lines without a part of the app come last, before them the system few people run
    int w = 0;
    if (g.area == "Fortuan OS") return 0;
    for (auto* n : g.lines) w += n->kind == NoteLine::New ? 3 : 1;
    return g.area.empty() ? -1 : w;
  };
  std::stable_sort(o.groups.begin(), o.groups.end(), [&](const ChangeGroup& a, const ChangeGroup& b) { return weight(a) > weight(b); });
  for (auto& g : o.groups) std::stable_sort(g.lines.begin(), g.lines.end(), [](const NoteLine* a, const NoteLine* b) { return a->kind == NoteLine::New && b->kind != NoteLine::New; });
  return o;
}

// ---------------------------------------------------------------- the list

void fillChanges(View* c, std::vector<NoteLine> given) {
  c->clearChildren();
  c->gap(8);
  if (given.empty()) { c->add<Label>("No notes for this version.", 2, Label::Mut); return; }
  const auto lines = std::make_shared<std::vector<NoteLine>>(std::move(given));
  const ChangeOrder o = orderChanges(*lines);
  View* pair = nullptr;  // two beside each other; a last one alone takes the whole width
  for (size_t i = 0; i < o.big.size(); ++i) {
    if (i % 2 == 0) { pair = c->add<View>(); pair->row().gap(8); }
    addCard(pair, *o.big[i]);
  }
  for (auto& g : o.groups) {
    View* r = c->add<View>();
    r->row().gap(10);
    if (!g.area.empty()) {
      View* head = r->add<View>();
      head->width(96).shrink(0);
      head->alignItems(1).gap(2).padding(3, 0);
      head->add<AreaPicture>(g.area);
      head->add<Label>(g.area, 1, Label::Mut, 600)->oneLine().center();
    }
    View* rows = r->add<View>();
    rows->grow().shrink(1);
    rows->width(0);
    rows->justify(1);
    for (auto* n : g.lines) addLine(rows, *n);
  }
  if (!o.fixed.empty()) {
    View* h = c->add<FoldLine>([lines, fixed = o.fixed](View* b) {
      YGNodeStyleSetPadding(b->node(), YGEdgeLeft, 20);
      for (auto* n : fixed) addLine(b, *n);
    })->head();
    h->add<KindMark>(NoteLine::Fixed);
    wide(h, count(o.fixed.size(), "fix", "fixes"), 2, Label::Lab, 600, 1);
  }
}

void addEarlier(View* c, const std::vector<NoteLine>& all, const std::string& before) {
  bool first = true;
  for (size_t i = 0; i < all.size();) {
    size_t k = i;
    while (k < all.size() && all[k].version == all[i].version) ++k;
    if (compareVersions(all[i].version, before) < 0) {
      if (std::exchange(first, false)) c->add<Label>("Earlier", 2, Label::Mut, 600);
      std::vector<NoteLine> own(all.begin() + i, all.begin() + k);
      const std::string v = own[0].version, n = count(own.size(), "change", "changes");
      View* h = c->add<FoldLine>([own](View* b) { b->padding(4, 6); fillChanges(b, own); })->head();
      Label* num = h->add<Label>(v, 2, Label::Ink, 600);
      num->oneLine().width(46);
      wide(h, n, 2, Label::Mut, 400, 1);
    }
    i = k;
  }
}

// ---------------------------------------------------------------- a button without a box

QuietButton::QuietButton(std::string text, std::function<void()> click) : Button(std::move(text), std::move(click)) {
  glows = false;
  padding(3, 0);
  label()->colorFn = [this](const Theme& t) { return hovered() ? t.ink : t.dis; };
}

void QuietButton::hoverChanged() {
  label()->refresh();
  invalidate();
}

}  // namespace fn::frame
