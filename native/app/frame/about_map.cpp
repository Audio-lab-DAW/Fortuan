// The About window's "How it works" (Ilja, 29 and 30 Dec 2026): the simple framework map, from the hands to the ears. The parts,
// their names and what is coming come from docs/framework-map/map.json, compiled in, so the map changes with the program.
// The plan is fixed, so that no lines cross (as on the map's pages): what you play, the engine and what you hear on one line;
// your files, the song and the screen under it; the background and online work at the foot. Nothing here moves.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "arrange/frame_bars.h"
#include "core/safe_text.h"
#include "core/ui/resources.h"
#include "core/ui/soon.h"
#include "core/ui/theme.h"
#include "frame/about_parts.h"
#include "frame/json.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "yoga/Yoga.h"

namespace fn::frame {
using namespace ui;

namespace {

// the map's pictures, 24 x 24 (the same as on the map's pages, docs/framework-map/page.html)
const Icon& mapIcon(const std::string& name) {
  static const std::vector<std::pair<std::string, Icon>> all = [] {
    static const char* d[][2] = {
        {"keys", "M3 5h18v14H3zM9 13v6M15 13v6M8 5v8h2V5M14 5v8h2V5"}, {"mouse", "M12 3a6 6 0 0 1 6 6v6a6 6 0 0 1-12 0V9a6 6 0 0 1 6-6zM12 3v7"},
        {"mic", "M9 6a3 3 0 0 1 6 0v5a3 3 0 0 1-6 0zM6 11a6 6 0 0 0 12 0M12 17v4"}, {"file", "M6 3h8l4 4v14H6zM14 3v4h4M9 13c1.5-3 2.5 3 4 0s1.5 0 2 0"},
        {"screen", "M3 4h18v13H3zM8 21h8M12 17v4M6 8h8M9 11h9M7 14h6"}, {"song", "M4 6h16M4 12h16M4 18h10M8 4v4M15 10v4"},
        {"piano", "M9 17a3 2.5 0 1 1-1-2V5l11-2v12a3 2.5 0 1 1-1-2"}, {"fx", "M5 4v16M12 4v16M19 4v16M3 9h4M10 15h4M17 7h4"},
        {"mod", "M3 12c3-9 6-9 9 0s6 9 9 0"}, {"mix", "M6 3v18M12 3v18M18 3v18M4 14h4M10 8h4M16 12h4"},
        {"rec", "M12 5a7 7 0 1 0 .1 0M12 9a3 3 0 1 0 .1 0"}, {"plug", "M9 3v5M15 3v5M6 8h12v3a6 6 0 0 1-12 0zM12 17v4"},
        {"out", "M4 9h4l5-5v16l-5-5H4zM16 9a4 4 0 0 1 0 6M19 6a8 8 0 0 1 0 12"}, {"split", "M3 12h6l5-6h7M9 12l5 6h7M14 12h7"},
        {"check", "M4 4h16v16H4zM8 12l3 3 5-6"}, {"ear", "M7 9a5 5 0 0 1 10 0c0 4-4 4-4 8a3 3 0 0 1-6 0M10 10a2 2 0 0 1 4 0"},
        {"chat", "M4 5h16v11H10l-5 4v-4H4z"}, {"down", "M12 4v11M7 11l5 5 5-5M4 20h16"},
        {"net", "M12 3a9 9 0 1 0 .1 0M3 12h18M12 3c5 5 5 13 0 18M12 3c-5 5-5 13 0 18"}};
    std::vector<std::pair<std::string, Icon>> v;
    for (auto& e : d) v.push_back({e[0], Icon{24, {{e[1], 1.7f}}}});
    return v;
  }();
  for (auto& e : all) if (e.first == name) return e.second;
  return all[7].second;  // fx
}

// what a colour says: the kind of thing that flows. A light and a dark set, as on the map's pages.
SkColor kindInk(const Theme& t, const std::string& kind) {
  const bool light = SkColorGetR(t.panel) + SkColorGetG(t.panel) + SkColorGetB(t.panel) > 384;
  if (kind == "sound") return light ? 0xff0b8a78 : 0xff2fd0b5;   // colour: the map's sound
  if (kind == "notes") return light ? 0xff6a47d6 : 0xffb39bff;   // colour: the map's notes and dials
  if (kind == "song") return light ? 0xff1d6fc4 : 0xff6fb2ff;    // colour: the map's song
  if (kind == "screen") return light ? 0xffc23a6c : 0xffff9fc0;  // colour: the map's screen
  if (kind == "work") return light ? 0xff9a6600 : 0xfff2bd57;    // colour: the map's background work
  return light ? 0xff5d6775 : 0xff9aa4b2;                        // colour: the map's online
}

SkPaint fill(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
SkPaint stroke(SkColor c, float w) { SkPaint p = fill(c); p.setStroke(true); p.setStrokeWidth(w); p.setStrokeCap(SkPaint::kRound_Cap); return p; }

// words broken into lines no wider than w
std::vector<std::string> lines(const SkFont& f, const std::string& s, float w) {
  std::vector<std::string> out;
  std::string line;
  for (size_t at = 0; at < s.size();) {
    const size_t end = std::min(s.find(' ', at), s.size());
    const std::string word = s.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && utf8::width(f, line + " " + word) > w) { out.push_back(line); line.clear(); }
    line += (line.empty() ? "" : " ") + word;
  }
  if (!line.empty()) out.push_back(line);
  return out;
}

struct Part {
  std::string id, kind, icon, name, sub, tip;
  bool soon = false;
};

void place(View* v, float x, float y, float w, float h) {
  YGNodeStyleSetPositionType(v->node(), YGPositionTypeAbsolute);
  YGNodeStyleSetPosition(v->node(), YGEdgeLeft, x);
  YGNodeStyleSetPosition(v->node(), YGEdgeTop, y);
  v->width(w).height(h);
}

// one part: its picture, its name and a line about it. Tall: the picture above the words (the engine's chain). Small: the name only.
class PartView : public View {
 public:
  enum Shape { Row, Tall, Small };
  explicit PartView(Part p) : fP(std::move(p)) { tip = fP.tip; }
  Shape shape = Row;
  float u = 1;
  std::string describe() const override { return fP.name + (fP.soon ? " (soon)" : ""); }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect r = bounds();
    const SkColor ink = kindInk(x.th, fP.kind);
    if (hovered() && !tip.empty()) c->drawRRect(SkRRect::MakeRectXY(r, ctlCorner(5), ctlCorner(5)), fill(withAlpha(ink, 0.12f)));
    if (fP.soon) drawSoonLine(c, x.th, r, ctlCorner(5));
    const float is = (shape == Small ? 16 : 22) * u;
    const SkFont nf = x.text.inter(600, (shape == Row ? 12.5f : 11.5f) * u), sf = x.text.inter(400, (shape == Row ? 11.f : 10.5f) * u);
    const std::string sub = shape == Small ? "" : fP.soon ? std::string(kSoon) + ". " + fP.sub : fP.sub;
    const float left = shape == Tall ? 3 * u : is + 14 * u, room = r.width() - left - 3 * u;
    const auto names = lines(nf, fP.name, room), subs = lines(sf, sub, room);
    const float lh = 14 * u, sh = 13 * u, words = lh * float(names.size()) + sh * float(subs.size());
    const SkRect pic = shape == Tall ? SkRect::MakeXYWH(r.centerX() - is / 2, 8 * u, is, is) : SkRect::MakeXYWH(6 * u, r.centerY() - is / 2, is, is);
    drawIcon(c, mapIcon(fP.icon), pic, fP.soon ? withAlpha(ink, kSoonPicture) : ink);
    float y = shape == Tall ? 36 * u : r.centerY() - words / 2;
    const auto put = [&](const std::vector<std::string>& rows, const SkFont& f, float h, SkColor col) {
      for (const std::string& s : rows) {
        utf8::draw(c, s, shape == Tall ? r.centerX() - utf8::width(f, s) / 2 : left, y + h * 0.76f, f, fill(col));
        y += h;
      }
    };
    put(names, nf, lh, fP.soon ? x.th.mut : x.th.ink);
    put(subs, sf, sh, x.th.lab);
  }

 private:
  Part fP;
};

struct Group { std::string title; std::vector<Part> parts; };

class Map : public MapSide {
 public:
  explicit Map(const AboutInfo& info) {
    const res::Blob* b = res::find("map/framework.json");
    const Json j = b ? Json::parse(std::string(reinterpret_cast<const char*>(b->data), b->size)) : Json();
    fPlatforms = j.get("platforms");
    for (const char* key : {"columns", "rows"}) {
      const Json* list = j.find(key);
      if (!list) continue;
      for (const Json& g : list->a) {
        Group out{g.get("title"), {}};
        const Json* items = g.find("items");
        for (size_t i = 0; items && i < items->a.size(); ++i) {
          const Json& n = items->a[i];
          if (const Json* a = n.find("about"); a && !a->boolean(true)) continue;
          Part p{n.get("id"), n.get("kind"), n.get("icon"), n.get("name"), n.get("sub"), "", n.get("status", "built") != "built"};
          if (const Json* l = n.find("list"))
            for (const Json& s : l->a) p.tip += (p.tip.empty() ? "" : ", ") + s.str();
          // the app counts its own devices: the same numbers as on the other side of the window
          if (p.id == "instruments" && info.instruments > 0) p.sub = std::to_string(info.instruments) + " built in";
          if (p.id == "effects" && info.effects > 0) p.sub = std::to_string(info.effects) + " built in";
          out.parts.push_back(std::move(p));
        }
        (std::string(key) == "columns" ? fColumns : fRows).push_back(std::move(out));
      }
    }
    fColumns.resize(4);
    fRows.resize(2);
    const auto make = [this](const Part& p, PartView::Shape s) {
      PartView* v = add<PartView>(p);
      v->shape = s;
      return v;
    };
    // you play (and your files, on the second line)
    for (const Part& p : fColumns[0].parts) (p.id == "files" ? fFiles : fYou.emplace_back()) = make(p, PartView::Row);
    // the screen and the song
    for (const Part& p : fColumns[1].parts) (p.id == "screen" ? fScreen : fSong) = make(p, PartView::Row);
    // the engine: the sound's way through it, and what stands beside that way
    for (const char* id : {"playback", "instruments", "effects", "plugins", "mixgraph"})
      for (const Part& p : fColumns[2].parts) if (p.id == id) fChain.push_back(make(p, PartView::Tall));
    for (const Part& p : fColumns[2].parts)
      if (p.id != "playback" && p.id != "instruments" && p.id != "effects" && p.id != "plugins" && p.id != "mixgraph") fSide.push_back(make(p, PartView::Row));
    for (const Part& p : fColumns[3].parts) fHear.push_back(make(p, PartView::Row));
    for (size_t k = 0; k < 2; ++k)
      for (const Part& p : fRows[k].parts) fFoot[k].push_back(make(p, PartView::Small));
  }
  std::string describe() const override { return "How it works"; }

  void layoutMap(float u) override {
    fU = u;
    const auto put = [u](PartView* v, float x, float y, float w, float h) {
      if (!v) return;
      v->u = u;
      place(v, x * u, y * u, w * u, h * u);
    };
    const auto column = [&](const std::vector<PartView*>& l, float x) {
      const float h = std::min(70.f, 218.f / float(std::max<size_t>(1, l.size())));
      for (size_t i = 0; i < l.size(); ++i) put(l[i], x + 8, 128 + h * float(i), 174, h - 6);
    };
    column(fYou, 24);
    column(fHear, 826);
    const float cw = (484 - 10.f * float(std::max<size_t>(1, fChain.size()) - 1)) / float(std::max<size_t>(1, fChain.size()));
    for (size_t i = 0; i < fChain.size(); ++i) put(fChain[i], 278 + (cw + 10) * float(i), 128, cw, 136);
    const float sw = 484 / float(std::max<size_t>(1, fSide.size()));
    for (size_t i = 0; i < fSide.size(); ++i) put(fSide[i], 278 + sw * float(i), 288, sw - 8, 48);
    put(fFiles, 32, 402, 174, 58);
    put(fSong, 278, 402, 184, 58);
    put(fScreen, 578, 402, 184, 58);
    for (size_t k = 0; k < 2; ++k)
      for (size_t i = 0; i < fFoot[k].size(); ++i)
        put(fFoot[k][i], 32 + 506 * float(k) + 157 * float(i % 3), 522 + 34 * float(i / 3), 152, 30);
  }

  void paint(SkCanvas* c, const Ctx& x) override {
    const float u = fU;
    const auto rect = [u](float l, float t, float w, float h) { return SkRect::MakeXYWH(l * u, t * u, w * u, h * u); };
    const auto text = [&](const std::string& s, float tx, float base, int weight, float size, SkColor col, float anchor = 0) {
      const SkFont f = x.text.inter(weight, size * u);
      utf8::draw(c, s, tx * u - utf8::width(f, s) * anchor, base * u, f, fill(col));
    };
    const auto box = [&](const SkRect& r, const std::string& title) {
      c->drawRRect(SkRRect::MakeRectXY(r, winCorner(8), winCorner(8)), fill(x.th.panel2));
      if (!title.empty()) utf8::draw(c, title, r.left() + 14 * u, r.top() + 22 * u, x.text.inter(600, 13 * u), fill(x.th.ink));
    };
    // a straight line with a head, both = it goes both ways
    const auto arrow = [&](float x0, float y0, float x1, float y1, SkColor col, bool both = false) {
      const float len = std::hypot(x1 - x0, y1 - y0), dx = (x1 - x0) / len, dy = (y1 - y0) / len;
      c->drawLine((x0 + (both ? dx * 6 : 0)) * u, (y0 + (both ? dy * 6 : 0)) * u, (x1 - dx * 6) * u, (y1 - dy * 6) * u, stroke(col, 2.5f * u));
      const auto head = [&](float tx, float ty, float sx, float sy) {
        SkPathBuilder p;
        p.moveTo(tx * u, ty * u).lineTo((tx - sx * 9 - sy * 6) * u, (ty - sy * 9 + sx * 6) * u).lineTo((tx - sx * 9 + sy * 6) * u, (ty - sy * 9 - sx * 6) * u).close();
        c->drawPath(p.detach(), fill(col));
      };
      head(x1, y1, dx, dy);
      if (both) head(x0, y0, -dx, -dy);
    };
    text("How it works", 32, 52, 700, 24, x.th.ink);
    text("From your hands to your ears.", 32, 74, 400, 12.5f, x.th.lab);
    box(rect(24, 96, 190, 254), "You play");
    box(rect(270, 96, 500, 254), "Sound engine · 421Thalamus");
    c->drawRRect(SkRRect::MakeRectXY(rect(270, 96, 500, 254).makeInset(1, 1), winCorner(8), winCorner(8)), stroke(kindInk(x.th, "sound"), 1.5f * u));
    box(rect(826, 96, 190, 254), "You hear");
    const SkColor notes = kindInk(x.th, "notes"), sound = kindInk(x.th, "sound"), song = kindInk(x.th, "song"), screen = kindInk(x.th, "screen");
    arrow(218, 190, 266, 190, notes);
    text("notes", 242, 208, 600, 11, notes, 0.5f);
    arrow(774, 190, 822, 190, sound);
    text("sound", 798, 208, 600, 11, sound, 0.5f);
    if (fChain.size() > 1) {  // small heads between the steps of the sound's way
      const float w = (484 - 10.f * float(fChain.size() - 1)) / float(fChain.size());
      for (size_t i = 0; i + 1 < fChain.size(); ++i) {
        const float ax = 278 + (w + 10) * float(i) + w + 2;
        SkPathBuilder p;
        p.moveTo(ax * u, 141 * u).lineTo((ax + 7) * u, 147 * u).lineTo(ax * u, 153 * u).close();
        c->drawPath(p.detach(), fill(sound));
      }
    }
    c->drawRect(rect(284, 276, 472, 1), fill(x.th.line));
    box(rect(24, 394, 190, 74), "");
    box(rect(270, 394, 200, 74), "");
    box(rect(570, 394, 200, 74), "");
    arrow(218, 431, 266, 431, song);
    arrow(370, 390, 370, 354, song);
    text("the song plays", 380, 377, 600, 11, song);
    arrow(474, 431, 566, 431, screen, true);
    text("drawn", 520, 449, 600, 11, screen, 0.5f);
    for (size_t k = 0; k < 2; ++k) box(rect(24 + 506 * float(k), 492, 486, 104), fRows[k].title);
    float kx = 160;  // the key to the colours, beside the Back button
    for (const auto& [kind, what] : {std::pair<const char*, const char*>{"notes", "Notes and dials"}, {"sound", "Sound"}, {"song", "Your song"},
                                    {"screen", "What you see"}, {"work", "Background work"}, {"net", "Online"}}) {
      c->drawRRect(SkRRect::MakeRectXY(rect(kx, 621, 9, 9), 2 * u, 2 * u), fill(kindInk(x.th, kind)));
      text(what, kx + 14, 630, 400, 11.5f, x.th.lab);
      kx += 30 + utf8::width(x.text.inter(400, 11.5f * u), what) / u;
    }
    text("Runs on " + fPlatforms, kMapW - 24, 630, 400, 11.5f, x.th.lab, 1);
  }

 private:
  std::vector<Group> fColumns, fRows;
  std::string fPlatforms;
  std::vector<PartView*> fYou, fChain, fSide, fHear, fFoot[2];
  PartView *fFiles = nullptr, *fSong = nullptr, *fScreen = nullptr;
  float fU = 1;
};

}  // namespace

MapSide* addAboutMap(View& parent, const AboutInfo& info) { return parent.add<Map>(info); }

}  // namespace fn::frame
