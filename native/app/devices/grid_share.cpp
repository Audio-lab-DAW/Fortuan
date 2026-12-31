// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: sharing an own device, see grid_share.h.
#include "devices/grid_share.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ai/train.h"
#include "core/ui/soon.h"
#include "core/ui/flat.h"
#include "core/ui/win_tab.h"
#include "files/files.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace fn::dev {
using namespace grid;
using fm::Value;

DeviceMaker& deviceMaker() {
  static DeviceMaker m;
  return m;
}
const char* const kPictures[4] = {"", "dunes", "moon", "waves"};
const char* const kScreens[4] = {"", "wave", "rings", "bars"};

namespace {
constexpr size_t kName = 40, kLine = 80, kFrom = 16;
struct Licence { const char *id, *name; };
const Licence kLicences[] = {{"CC-BY-4.0", "CC BY 4.0: credit maker"}, {"CC-BY-SA-4.0", "CC BY-SA 4.0: credit, same licence"}, {"CC0-1.0", "CC0: no conditions"}};
const Licence& licenceOf(const Value& front) {
  for (auto& l : kLicences) if (front.get("lic").str() == l.id) return l;
  return kLicences[0];
}
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o.isObj() ? o : fm::ObjBuilder().build(), fm::key(k), std::move(v)); }
std::string cut(std::string_view s, size_t n) {  // whole letters only
  if (s.size() <= n) return std::string(s);
  while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) --n;
  return std::string(s.substr(0, n));
}
bool oneOf(const std::string& s, const char* const (&all)[4]) { return std::any_of(std::begin(all), std::end(all), [&](const char* a) { return s == a; }); }
sk_sp<SkImage> photoOf(const Value& front) {  // decoded once; the last few are kept
  const Value v = front.get("photo");
  if (!v.isStr() || v.str().empty() || v.str().size() > kPhotoText) return nullptr;
  static std::vector<std::pair<std::string, sk_sp<SkImage>>> kept;
  for (auto& k : kept) if (k.first == v.str()) return k.second;
  if (kept.size() >= 8) kept.erase(kept.begin());
  sk_sp<SkImage> im = files::decodePicture(ai::fromBase64(std::string(v.str())));
  if (im && (im->width() > 2048 || im->height() > 2048)) im = nullptr;
  if (im) im = im->makeRasterImage(nullptr);
  kept.push_back({std::string(v.str()), im});
  return im;
}
}  // namespace

std::string deviceMark(const Patch& p) {
  uint64_t h = 1469598103934665603ull;
  auto add = [&](std::string_view s) { for (unsigned char c : s) h = (h ^ c) * 1099511628211ull; h = (h ^ 31) * 1099511628211ull; };
  for (auto& m : p.mods) {
    add(m.id);
    add(m.type);
    if (const Kind* k = kind(m.type))
      for (auto& q : k->knobs) {
        if (q.sound || p.onFront(m.id, q.p.k)) continue;  // turning what the maker put on the front is using it
        char b[40];
        std::snprintf(b, sizeof b, "%.6g", q.number() ? m.num(q) : 0.);
        add(q.p.k);
        add(q.number() ? std::string(b) : m.word(q));
      }
  }
  for (auto& c : p.cables) { add(c.a); add(c.b); add(std::to_string(c.ao * 64 + c.bi)); }
  char out[24];
  std::snprintf(out, sizeof out, "%016llx", (unsigned long long)h);
  return out;
}

std::vector<Origin> madeFrom(const Value& front) {
  std::vector<Origin> out;
  const Value f = front.get("from");
  for (size_t i = 0; i < f.size() && out.size() < kFrom; ++i) out.push_back({cut(f.at(i).get("name").str(), kName), cut(f.at(i).get("maker").str(), kName)});
  return out;
}

bool isTheirs(const Patch& p) { return !p.front.get("mark").str().empty() && p.front.get("mark").str() == deviceMark(p); }

void claim(Patch& p, const std::string& maker) {
  if (isTheirs(p)) return;
  const std::string was(p.front.get("maker").str());
  if (!p.front.get("mark").str().empty()) {  // opened from a file and changed
    std::vector<Origin> from = madeFrom(p.front);
    const std::string name(p.front.get("was").str());
    if (from.size() >= kFrom) from.erase(from.begin() + 1);  // the first maker always stays
    from.push_back({name, was});
    std::vector<Value> v;
    for (auto& o : from) {
      fm::ObjBuilder b;
      b.set(fm::key("name"), Value::str(o.name));
      b.set(fm::key("maker"), Value::str(o.maker));
      v.push_back(b.build());
    }
    p.front = with(p.front, "from", fm::makeArr(std::move(v)));
    p.front = with(p.front, "mark", Value::str(""));
    p.front = with(p.front, "was", Value::str(""));
  }
  p.front = with(p.front, "maker", Value::str(cut(maker, kName)));
}

Value cleanFront(const Value& f) {
  if (!f.isObj()) return f;
  fm::ObjBuilder o;
  auto text = [&](const char* k, size_t n) { if (const std::string s = cut(f.get(k).str(), n); !s.empty()) o.set(fm::key(k), Value::str(s)); };
  text("name", kName);
  text("maker", kName);
  text("text", kLine);
  if (f.get("color").isNum()) o.set(fm::key("color"), f.get("color"));
  if (f.get("items").isArr()) {
    std::vector<Value> v;
    for (size_t i = 0; i < f.get("items").size() && v.size() < kFront; ++i) {
      const Value x = f.get("items").at(i);
      fm::ObjBuilder b;
      for (const char* k : {"m", "k"}) b.set(fm::key(k), Value::str(cut(x.get(k).str(), 64)));
      b.set(fm::key("n"), Value::str(cut(x.get("n").str(), 24)));
      v.push_back(b.build());
    }
    o.set(fm::key("items"), fm::makeArr(std::move(v)));
  }
  const std::string pic(f.get("pic").str()), scr(f.get("scr").str());
  if (pic == "photo" ? photoOf(f) != nullptr : !pic.empty() && oneOf(pic, kPictures)) o.set(fm::key("pic"), Value::str(pic));
  if (pic == "photo" && photoOf(f)) o.set(fm::key("photo"), f.get("photo"));
  if (!scr.empty() && oneOf(scr, kScreens)) o.set(fm::key("scr"), Value::str(scr));
  if (f.get("lic").isStr()) o.set(fm::key("lic"), Value::str(licenceOf(f).id));
  std::vector<Value> from;
  for (auto& q : madeFrom(f)) {
    fm::ObjBuilder b;
    b.set(fm::key("name"), Value::str(q.name));
    b.set(fm::key("maker"), Value::str(q.maker));
    from.push_back(b.build());
  }
  if (!from.empty()) o.set(fm::key("from"), fm::makeArr(std::move(from)));
  return o.build();
}

// ------------------------------------------------------------------------------------------------- the picture
void drawFrontPicture(SkCanvas* c, const SkRect& r, const Value& front, SkColor col) {
  const std::string_view pic = front.get("pic").str();
  if (pic.empty() || r.isEmpty()) return;
  SkAutoCanvasRestore keep(c, true);
  c->clipRect(r, true);
  // drawn 600 by 240, as large as covers the place
  const float k = std::max(r.width() / 600, r.height() / 240);
  if (pic == "photo") {
    const sk_sp<SkImage> im = photoOf(front);
    if (!im) return;
    const float q = std::max(r.width() / im->width(), r.height() / im->height());
    const SkSize z{r.width() / q, r.height() / q};
    c->drawImageRect(im, SkRect::MakeXYWH((im->width() - z.width()) / 2, (im->height() - z.height()) / 2, z.width(), z.height()), r,
                     SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear), nullptr, SkCanvas::kFast_SrcRectConstraint);
    return;
  }
  c->translate(r.centerX(), r.centerY());
  c->scale(k, k);
  c->translate(-300, -120);
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(ui::wellGround(0xff0e0f10));
  c->drawRect(SkRect::MakeWH(600, 240), p);
  if (pic == "dunes") {
    p.setColor(col);
    c->drawCircle(470, 62, 30, p);
    SkPathBuilder a, b;
    a.moveTo(0, 150).quadTo(120, 70, 260, 140).quadTo(400, 210, 600, 110).lineTo(600, 240).lineTo(0, 240).close();
    b.moveTo(0, 190).quadTo(180, 120, 340, 180).quadTo(480, 232, 600, 160).lineTo(600, 240).lineTo(0, 240).close();
    p.setColor(ui::withAlpha(col, .35f));
    c->drawPath(a.detach(), p);
    p.setColor(ui::withAlpha(col, .5f));
    c->drawPath(b.detach(), p);
  } else if (pic == "moon") {
    p.setColor(ui::withAlpha(col, .6f));
    c->drawCircle(300, 120, 78, p);
    p.setColor(ui::wellGround(0xff0e0f10));
    c->drawCircle(334, 98, 70, p);
    p.setColor(col);
    int i = 0;
    for (int x : {40, 110, 170, 430, 500, 560}) c->drawCircle((float)x, (float)(30 + i++ * 47 % 170), 2.5f, p);
  } else if (pic == "waves") {
    p.setStyle(SkPaint::kStroke_Style);
    for (int i = 0; i < 6; ++i) {
      SkPathBuilder w;
      const float y = 50.f + i * 32;
      w.moveTo(0, y);
      for (int x = 0; x < 600; x += 150) w.quadTo(x + 75.f, y + (x / 150 % 2 ? 30 : -30), x + 150.f, y);
      p.setColor(ui::withAlpha(col, .25f + i * .1f));
      p.setStrokeWidth(2.f + i);
      c->drawPath(w.detach(), p);
    }
  }
}

// ------------------------------------------------------------------------------------------------- the moving screen
FrontScreen::FrontScreen(std::string kind, SkColor color) : fKind(std::move(kind)), fColor(color) { width(150).shrink(1).alignSelf(4); }

void FrontScreen::heard(const std::vector<NoteIn>& in, float level, bool stopped) {
  fLevel = level;
  if (fMove.feed(in, level, stopped, nullptr, now())) animate();
}
bool FrontScreen::tick(double t) {
  if (fMove.on && window() && !window()->beat(t)) return true;
  if (!fMove.due(t, .8)) return fMove.on;
  const float to = fMove.on ? std::clamp(std::sqrt(fLevel) * 1.4f, 0.f, 1.f) : 0;
  fShown = to > fShown ? to : fShown + (to - fShown) * .25f;
  if (!fMove.on) fShown = 0;
  invalidate();
  return fMove.on;
}
void FrontScreen::paint(SkCanvas* c, const ui::Ctx&) {
  const float W = bounds().width(), H = bounds().height(), t = fMove.on ? (float)std::fmod(fMove.notes.now, 1000.) : 0, a = fMove.on ? fShown : .3f;
  SkAutoCanvasRestore keep(c, true);
  c->clipRRect(SkRRect::MakeRectXY(bounds(), 5, 5), true);
  c->drawColor(ui::wellGround(0xff0e0f10));
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(fColor);
  std::vector<double> pitch;  // of what sounds; a note in the middle while nothing does
  for (auto& n : fMove.notes.notes) pitch.push_back(n.pitch);
  if (pitch.empty()) pitch.push_back(57);
  if (fKind == "bars") {
    const int k = std::max(4, (int)(W / 9));
    for (int i = 0; i < k; ++i) {
      const float at = 24 + 72.f * (i + .5f) / k;
      float e = .06f;
      for (double q : pitch) e = std::max(e, std::exp(-(at - (float)q) * (at - (float)q) / 40) + .45f * std::exp(-(at - (float)q - 12) * (at - (float)q - 12) / 30));
      const float h = std::max(2.f, H * .86f * a * e * (fMove.on ? .8f + .2f * std::sin(t * 17 + i * 1.7f) : 1));
      c->drawRect(SkRect::MakeXYWH(W * i / k + 1, H - h, W / k - 2, h), p);
    }
    return;
  }
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(1.6f);
  if (fKind == "rings") {
    for (int j = 1; j < 7; ++j) {
      p.setColor(ui::withAlpha(fColor, 1.05f - j * .15f));
      const int lobes = 3 + (int)pitch[(size_t)j % pitch.size()] % 7;
      SkPathBuilder w;
      for (int i = 0; i <= 72; ++i) {
        const float g = i / 72.f * 6.2831853f, rr = H * (.05f + j * .055f + a * j * .035f) + (fMove.on ? a * H * .03f * std::sin(g * lobes + t * 5 + j) : 0);
        const SkPoint q{W / 2 + std::cos(g) * rr, H / 2 + std::sin(g) * rr};
        if (i) w.lineTo(q); else w.moveTo(q);
      }
      c->drawPath(w.detach(), p);
    }
    return;
  }
  SkPathBuilder w;
  for (float x = 0; x <= W; x += 2) {
    float y = 0;
    for (double q : pitch) y += std::sin(x / W * 6.2831853f * 2 * (float)std::pow(2., (q - 48) / 12) + t * 6) / (float)pitch.size();
    y = H / 2 - y * H * .42f * a * std::sin(x / W * 3.1415927f);
    if (x > 0) w.lineTo(x, y); else w.moveTo(x, y);
  }
  c->drawPath(w.detach(), p);
}

// ------------------------------------------------------------------------------------------------- the window
namespace {
class PictureCard : public ui::View {  // what others see first
 public:
  PictureCard() { height(116).shrink(0); }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkAutoCanvasRestore keep(c, true);
    c->clipRRect(SkRRect::MakeRectXY(bounds(), 6, 6), true);
    const SkColor col = frontColor(front);
    c->drawColor(ui::wellGround(0xff0e0f10));
    if (front.get("pic").str().empty()) c->drawColor(ui::withAlpha(col, .25f)); else drawFrontPicture(c, bounds(), front, col);
    SkPaint p;
    p.setColor(col);
    c->drawRect(SkRect::MakeWH(bounds().width(), 3), p);
    (void)x;
  }
  std::string describe() const override { return "device picture"; }
  Value front;
};
class WavePic : public ui::View {  // the ten seconds
 public:
  WavePic() { height(34).grow().shrink(1); }
  void set(const DeviceSound& s) {
    fTop.assign(120, 0);
    const size_t n = s.L.size();
    for (size_t i = 0; i < n; ++i) { float& t = fTop[i * fTop.size() / n]; t = std::max({t, std::fabs(s.L[i]), i < s.R.size() ? std::fabs(s.R[i]) : 0.f}); }
    invalidate();
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(ui::withAlpha(x.th.ink, .05f));
    c->drawRRect(SkRRect::MakeRectXY(bounds(), 4, 4), p);
    p.setColor(x.th.mut);
    const float w = bounds().width() / std::max<size_t>(1, fTop.size()), h = bounds().height();
    for (size_t i = 0; i < fTop.size(); ++i) { const float e = std::max(.5f, std::min(1.f, fTop[i]) * (h / 2 - 2)); c->drawRect(SkRect::MakeXYWH(i * w, h / 2 - e, std::max(.6f, w - .8f), 2 * e), p); }
  }
  std::string describe() const override { return "device wave"; }

 private:
  std::vector<float> fTop;
};

class ShareWindow : public ui::View {
 public:
  ShareWindow(const GridHost& h, std::weak_ptr<int> owner, std::function<void()> edited) : fHost(h), fOwner(std::move(owner)), fEdited(std::move(edited)) {
    width(640).padding(12).gap(10);
    coversMeters = true;
    floats = true;
    const Patch p = Patch::read(patch());
    fFront = p.front.isObj() ? p.front : fm::ObjBuilder().build();
    fTheirs = isTheirs(p);
    ui::View* head = add<ui::View>();
    head->row().alignItems(1).gap(6).height(24);
    ui::addWinTab(this, head, "Share Device", [this] { close(); });
    ui::View* two = add<ui::View>();
    two->row().gap(16).alignItems(0);

    ui::View* left = two->add<ui::View>();
    left->width(270).gap(7).shrink(0);
    fPic = left->add<PictureCard>();
    fName = left->add<ui::Label>("", 3, ui::Label::Ink, 600);
    fName->lines(1);
    fBy = left->add<ui::Label>("", 1, ui::Label::Mut);
    fBy->lines(1);
    ui::View* play = left->add<ui::View>();
    play->row().gap(6).alignItems(1);
    fListen = play->add<ui::Button>("Listen");
    fListen->tip = "Ten seconds of this device. They go into the file";
    fListen->onClick = [this] {
      if (fSound && deviceMaker().listen) deviceMaker().listen(*fSound);
      else if (!fRendering) render();
    };
    fWave = play->add<WavePic>();
    fState = left->add<ui::Label>("", 1, ui::Label::Mut);
    fState->lines(2);
    if (const auto from = madeFrom(p.front); !from.empty() || (!fTheirs && !p.front.get("mark").str().empty())) {
      std::string s;
      for (auto& o : from) s += (s.empty() ? "" : "\n") + line(o);
      if (!fTheirs && !p.front.get("mark").str().empty()) s += (s.empty() ? "" : "\n") + line({std::string(p.front.get("was").str()), std::string(p.front.get("maker").str())});
      left->add<ui::Label>("Made from", 0, ui::Label::Mut);
      fFrom = left->add<ui::Label>(s, 1, ui::Label::Lab);
      fFrom->lines(6);
    }

    ui::View* right = two->add<ui::View>();
    right->grow().shrink(1).gap(6);
    auto field = [&](const char* what, const char* k, const std::string& v, size_t most, const char* hint) {
      right->add<ui::Label>(what, 0, ui::Label::Mut);
      auto* f = right->add<ui::TextField>(v, hint, 320);
      f->onChange = [this, f, k, most](const std::string& t) {
        if (t.size() > most) { f->setValue(cut(t, most)); }
        fFront = with(fFront, k, Value::str(cut(t, most)));
        fDirty = true;
        look();
      };
      return f;
    };
    field("Name", "name", std::string(fFront.get("name").str()), kName, "Device name");
    field("Description", "text", std::string(fFront.get("text").str()), kLine, "One line: what it does");
    if (fTheirs) right->add<ui::Label>("Made by " + std::string(fFront.get("maker").str()) + ". Change a module and it is your remix.", 1, ui::Label::Mut)->lines(2);
    else {
      std::string me = deviceMaker().name ? deviceMaker().name() : std::string();
      if (me.empty() && p.front.get("mark").str().empty()) me = std::string(fFront.get("maker").str());
      fMe = me;
      right->add<ui::Label>("Maker", 0, ui::Label::Mut);
      auto* f = right->add<ui::TextField>(me, "Your artist name", 320);
      f->onChange = [this](const std::string& t) { fMe = cut(t, kName); fDirty = true; look(); };
    }
    right->add<ui::Label>("Licence", 0, ui::Label::Mut);
    if (fTheirs) right->add<ui::Label>(licenceOf(fFront).name, 1, ui::Label::Lab);
    else {
      auto* lic = right->add<ui::Button>(licenceOf(fFront).name);
      lic->drop();
      lic->tip = "What others may do with it. Everybody can look inside and remix it";
      lic->onClick = [this, lic] {
        if (!window()) return;
        std::vector<ui::MenuItem> items;
        for (auto& l : kLicences) {
          ui::MenuItem it{l.name, [this, lic, &l] { fFront = with(fFront, "lic", Value::str(l.id)); fDirty = true; lic->setText(l.name); }};
          it.check = true;
          it.checked = &l == &licenceOf(fFront);
          items.push_back(std::move(it));
        }
        const SkRect r = lic->winRect();
        ui::openMenu(*window(), items, {r.left(), r.bottom() + 2});
      };
    }
    right->add<ui::Label>("Check", 0, ui::Label::Mut);
    fChecks = right->add<ui::View>();
    fChecks->gap(4);

    ui::View* foot = add<ui::View>();
    foot->row().gap(8).alignItems(1);
    fSize = foot->add<ui::Label>("", 0, ui::Label::Mut);
    fSize->lines(1).grow().shrink(1);
    foot->add<ui::SoonRow>("On My Page", "With a Fortuan account")->width(250).shrink(0);
    auto* save = foot->add<ui::Button>("Save as File\xE2\x80\xA6", [this] { this->save(); });
    save->setOn(true);
    save->tip = "One .421d file. Data only, never a program";
    look();
    render();
  }
  ~ShareWindow() override = default;
  std::string describe() const override { return "share window"; }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override { if (e.key != Key::Escape) return false; close(); return true; }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.panel2);
    c->drawRRect(SkRRect::MakeRectXY(bounds(), ui::windowCorner(), ui::windowCorner()), p);
  }

  void wake(double) override {
    if (const int f = std::exchange(fFix, 0)) fix(f == 2);
  }

 private:
  static std::string line(const Origin& o) { return (o.name.empty() ? std::string("A device") : o.name) + (o.maker.empty() ? "" : ", by " + o.maker); }
  Value patch() const { return fOwner.expired() || !fHost.patch ? Value() : fHost.patch(); }
  // the patch as it would be shared: the song's modules, this window's front
  Value made(bool mine) const {
    Patch p = Patch::read(patch());
    Value f = fFront;
    for (const char* k : {"items", "pic", "photo", "scr", "color", "mark", "was", "maker", "from"}) if (p.front.get(k).isStr() || p.front.get(k).isNum() || p.front.get(k).isArr()) f = with(f, k, p.front.get(k));
    p.front = f;
    if (mine) claim(p, fMe);
    return p.write();
  }
  void keep(bool mine) {
    const Value g = patch();
    if (!g.isObj() || !fHost.edit || (!fDirty && !mine)) return;
    if (deviceMaker().setName && !fTheirs && !fMe.empty()) deviceMaker().setName(fMe);
    const Value next = made(mine);
    if (fm::json::toText(next.get("front")) != fm::json::toText(g.get("front"))) fHost.edit(next, "gpos");
    fFront = next.get("front");
    fDirty = false;
    if (fEdited) fEdited();
  }
  void close() {
    keep(false);
    if (window()) window()->closeLayer(this);
  }
  void render() {
    if (!deviceMaker().sound || !patch().isObj()) { say("No sound engine here"); return; }
    fRendering = true;
    fSound = nullptr;
    say("Rendering 10 seconds\xE2\x80\xA6");
    deviceMaker().sound(patch(), fHost.make, [this, w = std::weak_ptr<int>(fAlive)](std::shared_ptr<DeviceSound> s) {
      if (w.expired()) return;
      fRendering = false;
      if (s && s->why.empty()) { fSound = s; fWave->set(*s); say({}); }
      else say(s ? s->why : "Could not render sound");
      look();
    });
  }
  void say(const std::string& s) {
    char b[80] = "";
    if (s.empty() && fSound) std::snprintf(b, sizeof b, "%.1f LUFS, %.1f dBTP", fSound->lufs, fSound->peak);
    fState->setText(s.empty() ? b : s);
  }
  void look() {
    const Value g = made(false);
    fPic->front = g.get("front");
    fPic->invalidate();
    const std::string name(fFront.get("name").str());
    fName->setText(name.empty() ? "No name yet" : name);
    const std::string by = fTheirs ? std::string(fFront.get("maker").str()) : fMe;
    fBy->setText(std::string(fHost.make == Make::Notes ? "Note effect" : fHost.make == Make::Effect ? "Effect" : "Instrument") + (by.empty() ? "" : " by " + by));
    std::vector<std::pair<std::string, int>> bad;  // what, and which Fix: 0 none, 1 the device, 2 the level
    for (auto& s : deviceProblems(g, fHost.make)) bad.push_back({s, s == "No name" || s == "Sample has no sound" ? 0 : 1});
    if (fFront.get("text").str().empty()) bad.push_back({"No description", 0});
    if (fSound) {
      char b[60];
      if (fSound->peak < -60) bad.push_back({"No sound comes out", 0});
      else if (fSound->lufs > kLoud && fHost.make != Make::Notes) { std::snprintf(b, sizeof b, "Too loud: %.1f LUFS", fSound->lufs); bad.push_back({b, 2}); }
    }
    std::string shape;
    for (auto& b : bad) shape += b.first + "\n";
    if (shape == fShape && !fChecks->children().empty()) return;
    fShape = shape;
    fChecks->clearChildren();
    if (bad.empty()) fChecks->add<ui::Label>(fSound ? "Ready to share" : "Nothing missing", 1, ui::Label::Lab);
    for (auto& b : bad) {
      ui::View* r = fChecks->add<ui::View>();
      r->row().gap(8).alignItems(1);
      r->add<ui::Label>(b.first, 1, ui::Label::Ink)->lines(1).shrink(1);
      if (b.second) r->add<ui::Button>(b.second == 2 ? "Fix Level" : "Fix")->onClick = [this, what = b.second] {
        fFix = what;  // in wake(), after the click: this row goes away with it
        wakeAt(ui::View::now());
      };
    }
    relayout();
  }
  void fix(bool level) {
    if (!patch().isObj() || !fHost.edit) return;
    if (level && fSound) {
      Patch p = Patch::read(patch());
      const double by = std::pow(10, (kLevelTo - fSound->lufs) / 20);
      for (size_t i = 0; i < p.mods.size(); ++i)
        if (p.mods[i].type == "out") p.set((int)i, "lvl", Value::num(std::clamp(p.mods[i].num(*kind("out")->knob("lvl")) * by, .01, 1.)));
      fHost.edit(p.write(), "g");
    } else {
      const std::string name(fFront.get("name").str());
      Value g = deviceFix(patch(), fHost.make);
      if (name.empty()) fFront = with(fFront, "name", g.get("front").get("name"));
      fHost.edit(g, "g");
    }
    if (fEdited) fEdited();
    render();
    look();
  }
  void save() {
    keep(true);
    const Value g = patch();
    if (!g.isObj() || !fHost.saveFile) return;
    const std::string name(g.get("front").get("name").str());
    const std::string text = deviceText(g, fHost.make, fHost.soundOut, fSound ? fSound->flac : std::string());
    if (text.size() > kDeviceBytes) { ui::openDialog(*window(), "Can't save device", "Its sounds are too long for one file. Use shorter ones.", {"OK"}, [](int) {}); return; }
    char b[40];
    std::snprintf(b, sizeof b, "%.1f MB", text.size() / 1048576.);
    fSize->setText(b);
    fHost.saveFile(name.empty() ? "My device" : name, text);
  }

  std::shared_ptr<int> fAlive = std::make_shared<int>(0);
  GridHost fHost;
  std::weak_ptr<int> fOwner;
  std::function<void()> fEdited;
  Value fFront;
  std::string fMe, fShape;
  int fFix = 0;
  bool fTheirs = false, fDirty = false, fRendering = false;
  std::shared_ptr<DeviceSound> fSound;
  PictureCard* fPic = nullptr;
  WavePic* fWave = nullptr;
  ui::Label *fName = nullptr, *fBy = nullptr, *fState = nullptr, *fFrom = nullptr, *fSize = nullptr;
  ui::Button* fListen = nullptr;
  ui::View* fChecks = nullptr;
};
}  // namespace

void openShare(ui::Window& w, const GridHost& h, std::weak_ptr<int> owner, std::function<void()> onEdited) {
  auto v = std::make_unique<ShareWindow>(h, owner, [owner, f = std::move(onEdited)] { if (!owner.expired() && f) f(); });
  const SkSize z = w.size();
  w.openLayer(std::move(v), {std::max(8.f, (z.width() - 640) / 2), std::max(8.f, z.height() * .16f)}, false, false)->focus();
}

}  // namespace fn::dev
