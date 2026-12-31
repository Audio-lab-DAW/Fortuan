// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the phone as a controller (View > Phone as Controller…; ctl/phone.h, docs/native-ui/phone.md): the switch, the
// code to scan, the phones, the cable. And what the phone needs from the rest of the app: the selected device as a picture, a finger
// on it, and the mouse that walks over the screen's edge onto the phone.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>

#include "ai/child.h"
#include "core/code_view.h"
#include "ctl/controllers.h"
#include "devices/dock.h"
#include "devices/panel.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkJpegEncoder.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fn::rest {

using Is = ctl::Phone::Is;
using ui::Button;
using ui::Label;

namespace {
View* line(View* to) {
  View* r = to->add<View>();
  r->row().alignItems(1).gap(8);
  return r;
}

// ---------------------------------------------------------------- the cable: Android's own helper program, where it is installed
std::string findAdb() {
#if defined(__EMSCRIPTEN__)
  return {};
#else
  std::vector<std::string> at;
  const auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : ""); };
#ifdef _WIN32
  const char sep = ';';
  const std::string file = "adb.exe";
  if (!env("LOCALAPPDATA").empty()) at.push_back(env("LOCALAPPDATA") + "/Android/Sdk/platform-tools");
#else
  const char sep = ':';
  const std::string file = "adb";
  if (!env("HOME").empty()) { at.push_back(env("HOME") + "/Library/Android/sdk/platform-tools"); at.push_back(env("HOME") + "/Android/Sdk/platform-tools"); }
  for (const char* d : {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"}) at.push_back(d);
#endif
  const std::string path = env("PATH");
  for (size_t i = 0; i < path.size();) { const size_t e = std::min(path.find(sep, i), path.size()); if (e > i) at.push_back(path.substr(i, e - i)); i = e + 1; }
  std::error_code ec;
  for (const std::string& d : at) if (std::filesystem::is_regular_file(std::filesystem::u8path(d + "/" + file), ec)) return d + "/" + file;
  return {};
#endif
}

struct Cable {  // one run at a time, beside the app
  std::thread run;
  std::atomic<bool> stop{false}, busy{false};
  std::atomic<int> said{-2};  // -2 nothing yet, 0 it works, else not
  ~Cable() { stop = true; if (run.joinable()) run.join(); }
};

// says how the cable went; looks four times a second while the helper runs, else never
class CableSay : public Label {
 public:
  CableSay(std::shared_ptr<Cable> c, std::string page) : Label("Android phone on a cable, USB debugging on", 1, Label::Mut), fC(std::move(c)), fPage(std::move(page)) { lines(2); show(); }
  void show() {
    if (fC->busy && window()) { setText("Asking phone. Say yes there."); window()->wakeAt(this, window()->now() + .25); return; }
    if (fC->said == 0) setText("Cable ready. Open " + fPage + " on phone");
    else if (fC->said != -2) setText("No phone found on cable. Is USB debugging on?");
  }
  void wake(double) override { show(); }
 private:
  std::shared_ptr<Cable> fC;
  std::string fPage;
};

void fillTop(ctl::Phone* P, View* to) {
  to->clearChildren();
  View* r = line(to);
  r->add<ui::Toggle>(P->on(), [P](bool on) { P->setOn(on); })->tip = "Your phone reaches Fortuan only while this is on";
  r->add<Label>(P->on() ? "On" : "Off", 2, Label::Ink);
  if (!P->error().empty()) r->add<Label>(P->error(), 2, Label::Accent);
  if (!P->on()) return;
  const std::string me = P->address();
  if (me.empty()) { to->add<Label>("No network found", 2, Label::Mut); return; }
  View* b = line(to);
  b->gap(16);
#if defined(FN_PHONE_CODE)
  b->add<ui::CodeView>(me);
#endif
  View* t = b->add<View>();
  t->gap(8).grow().shrink(1);
  t->add<Label>("1. Phone and computer on same Wi-Fi\n2. Point phone camera at code\n3. Tap link", 2, Label::Ink)->lines(4);
  t->add<Label>("Or type in its browser:", 1, Label::Mut);
  t->add<Label>(me, 2, Label::Ink)->lines(2);
}

void fillList(ctl::Phone* P, View* to) {
  to->clearChildren();
  if (!P->on() || P->devices().empty()) return;
  to->add<Label>("Phones", 2, Label::Ink, 600);
  for (auto& [id, d] : P->devices()) {
    View* r = line(to);
    r->add<Label>(d.name, 2)->width(120);
    const bool asks = d.is == Is::Asks;
    r->add<Label>(asks ? "Asks, number " + d.code : d.is == Is::Blocked ? "Blocked" : d.here ? "Connected" : "Away", 1, asks ? Label::Accent : Label::Mut)->grow();
    auto b = [&, id = id](const char* text, Is s, const char* tip) { r->add<Button>(text, [P, id, s] { P->set(id, s); })->tip = tip; };
    if (asks || d.is == Is::Blocked) b("This time", Is::Allowed, "Until you close Fortuan");
    if (d.is != Is::Always) b("Always", Is::Always, "Also after a restart");
    if (asks) b("Block", Is::Blocked, "Until you close Fortuan");
    else r->add<Button>("Forget", [P, id = id] { P->forget(id); })->tip = "It has to ask again";
  }
}

// ---------------------------------------------------------------- the selected device, as a picture and under a finger
std::string idOf(const ctl::CDevice& d) {  // "inst" or an effect's id, out of its knobs' ids (song/knobs.h)
  if (d.track || d.params.empty()) return {};
  const std::string& p = d.params[0];
  if (p.rfind("i:", 0) == 0) return "inst";
  if (p.rfind("f:", 0) != 0) return {};
  const size_t a = p.find(':', 2), b = a == std::string::npos ? a : p.find(':', a + 1);
  return b == std::string::npos ? "" : p.substr(a + 1, b - a - 1);
}
dev::DevicePanel* panelNow(AppCore& app) {
  dev::DevicesDock* D = app.devicesDock();
  if (!D || D->hidden() || !app.controllers()) return nullptr;
  const auto d = app.controllers()->hub().follow().device();
  dev::DevicePanel* p = d.i >= 0 ? D->limiterPanel(idOf(d.all[(size_t)d.i])) : nullptr;
  return p ? p : D->instPanel();
}

ctl::Phone::Shot shoot(AppCore& app, int most) {
  ctl::Phone::Shot s;
  dev::DevicePanel* p = panelNow(app);
  if (!p) return s;
  const sk_sp<SkPicture> pic = app.ui().picture(p);
  if (!pic) return s;
  const SkRect r = p->winRect();
  const SkRect from = pic->cullRect();
  if (r.isEmpty() || from.isEmpty()) return s;
  const float k = std::min({(float)most / from.width(), 1600.f / from.height(), 2.f});
  s.w = std::max(1, (int)std::lround(from.width() * k));
  s.h = std::max(1, (int)std::lround(from.height() * k));
  const sk_sp<SkSurface> f = SkSurfaces::Raster(SkImageInfo::Make(s.w, s.h, kN32_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB()));
  if (!f) return {};
  f->getCanvas()->clear(app.ui().theme().panel);
  f->getCanvas()->scale(k, k);
  f->getCanvas()->drawPicture(pic);
  SkPixmap px;
  SkDynamicMemoryWStream out;
  SkJpegEncoder::Options o;
  o.fQuality = 82;
  if (!f->peekPixels(&px) || !SkJpegEncoder::Encode(&out, px, o)) return {};
  const sk_sp<SkData> d = out.detachAsData();
  s.jpeg.assign((const char*)d->data(), d->size());
  if (const auto dv = app.controllers()->hub().follow().device(); dv.i >= 0) s.name = dv.name();
  return s;
}

// ---------------------------------------------------------------- the mouse walks over
struct Walk {
  bool away = false;   // it is on the phone
  bool down = false;
  SkPoint at{0, 0};    // the last place the platform said
};
}  // namespace

void installPhone(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  ctl::Controllers* K = app.controllers();
  app.frame().prefs.define("phone.mouse", frame::Json(std::string("off")));
  if (!K) return;
  ctl::Phone* P = &K->phone();
  P->shoot = [ap](int most) { return shoot(*ap, most); };
  auto hand = std::make_shared<SkPoint>(SkPoint{-1, -1});
  P->touch = [ap, hand](int kind, float x, float y, float dy) {
    dev::DevicePanel* p = panelNow(*ap);
    if (!p) return;
    if (kind == 0 && ap->ui().captured()) return;  // the mouse holds something here
    const auto d = ap->controllers()->hub().follow().device();
    if (kind == 0 && d.i >= 0) ap->devicesDock()->showDevice(idOf(d.all[(size_t)d.i]));  // it can only be touched where it stands
    const SkRect r = p->winRect();
    const SkPoint q{r.left() + x * r.width(), r.top() + y * r.height()};
    if (kind == 3) { ScrollEvent e; e.x = q.x(); e.y = q.y(); e.dy = dy; e.precise = true; ap->scroll(e); return; }
    PointerEvent e;
    e.x = q.x();
    e.y = q.y();
    if (kind == 0) *hand = q; else if (hand->x() < 0) return;
    e.kind = kind == 0 ? PointerEvent::Down : kind == 1 ? PointerEvent::Move : PointerEvent::Up;
    ap->pointer(e);
    if (kind == 2) { *hand = {-1, -1}; PointerEvent l; l.kind = PointerEvent::Leave; ap->pointer(l); }
  };

  auto W = std::make_shared<Walk>();
  auto back = [ap, W] { if (!W->away) return; W->away = W->down = false; ap->host().holdPointer(false); };
  P->onMouseBack = back;
  app.phonePointer = [ap, P, W, back](const PointerEvent& e) {
    if (W->away) {
      if (e.kind == PointerEvent::Leave) return true;
      int b = -1;
      if (e.button == 0 && e.kind == PointerEvent::Down) b = 1, W->down = true;
      if (e.button == 0 && e.kind == PointerEvent::Up) b = 0, W->down = false;
      const double dx = e.x - W->at.x(), dy = e.y - W->at.y();
      W->at = {e.x, e.y};
      if (!P->mouse(dx, dy, b)) back();
      return true;
    }
    if (e.kind != PointerEvent::Move || !P->on() || !P->any() || ap->ui().captured()) return false;
    const std::string side = ap->frame().prefs.text("phone.mouse");
    if (side != "right" && side != "left") return false;
    if (side == "right" ? e.x < ap->ui().size().width() - 1.5f : e.x > .5f) return false;
    if (!ap->host().holdPointer(true)) return false;
    if (!P->mouse(0, 0, -1, side == "left", e.y / std::max(1.f, ap->ui().size().height()))) { ap->host().holdPointer(false); return false; }
    W->away = true;
    W->down = false;
    W->at = {e.x, e.y};
    return true;
  };
  app.phoneScroll = [P, W](const ScrollEvent& e) { if (W->away) P->mouseWheel(e.dy); return W->away; };
  app.phoneKey = [P, W, back](const KeyEvent& e) {
    if (!W->away || !e.down || e.key != Key::Escape) return false;
    P->mouseOff();
    back();
    return true;
  };

  C("phone.panel", "Phone as controller…", "View", "phone tablet android iphone controller remote touch second screen usb cable qr", [ap, P, K] {
    Sheet* sh = openSheet(*ap, "phone", std::make_unique<Sheet>("Phone as controller", 520));
    sh->body->gap(10);
    View* top = sh->body->add<View>();
    top->gap(8);
    View* list = sh->body->add<View>();
    list->gap(6);
    View* more = sh->body->add<View>();
    more->gap(10);
    auto cable = std::make_shared<Cable>();
    auto fillMore = [ap, P, more, cable] {
      more->clearChildren();
      if (!P->on()) return;
      View* m = line(more);
      m->add<Label>("Mouse goes over to phone", 2, Label::Ink)->grow();
      const std::string now = ap->frame().prefs.text("phone.mouse");
      for (auto& [v, t] : std::vector<std::pair<std::string, std::string>>{{"off", "Off"}, {"left", "Left edge"}, {"right", "Right edge"}}) {
        auto* b = m->add<Button>(t, [ap, v = v] { ap->frame().prefs.set("phone.mouse", frame::Json(v)); if (ap->controllers()->onPhone) ap->controllers()->onPhone(); });
        b->setOn(now == v);
        b->tip = v == "off" ? "Mouse stays on this screen" : "Push mouse against this edge. Back: same way, or Escape";
      }
      const std::string adb = findAdb();
      View* c = line(more);
      if (adb.empty()) {
        c->add<Label>("Android phone on a cable: needs USB debugging on phone and Google's adb on this computer", 1, Label::Mut)->lines(2).grow().shrink(1);
        return;
      }
      CableSay* say = c->add<CableSay>(cable, P->cableAddress());
      say->grow().shrink(1);
      c->add<Button>("Use Cable", [P, cable, adb, say] {
        if (cable->busy.exchange(true)) return;
        if (cable->run.joinable()) cable->run.join();
        const std::string port = "tcp:" + std::to_string(P->port());
        Cable* q = cable.get();
        cable->run = std::thread([q, adb, port] { q->said = ai::Child::run({adb, "reverse", port, port}, q->stop); q->busy = false; });
        say->show();
      })->tip = "Then open " + P->cableAddress() + " on phone";
    };
    sh->note->setText("Knobs, window, keys and mixer. Not encrypted: use a network you trust.");
    auto fill = [P, top, list, fillMore] { fillTop(P, top); fillList(P, list); fillMore(); };
    fill();
    K->onPhone = [fill] { if (findSheet("phone")) fill(); };
  });
}

}  // namespace fn::rest
