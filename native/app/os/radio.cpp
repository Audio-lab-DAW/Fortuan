// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: Wi-Fi, Bluetooth and the lock (os/radio.h).
#include "os/radio.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "core/app_core.h"
#include "core/ui/face_button.h"
#include "core/ui/materials.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPath.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"

namespace fn::os {
using namespace ui;
using frame::Json;

namespace {
std::string lockFile() { const char* h = std::getenv("HOME"); return std::string(h ? h : ".") + "/.fortuan-lock"; }
bool yes(const Json* j, const char* k) { const Json* v = j ? j->find(k) : nullptr; return v && v->boolean(); }
}  // namespace

Radio::Radio(System& s) : fSys(s) {
  frame::CommandDef c;
  c.id = "sys.lock";
  c.title = "Lock screen";
  c.group = "File";
  c.keywords = "password pin away";
  c.key = Key::Q;
  c.mods = kCtrl | kCmd;  // as on a Mac
  c.run = [this] { lock(); };
  fSys.app.frame().cmds.add(c);
  c = {};
  c.group = "Settings";
  c.id = "sys.lockNew";
  c.title = "New password for locked screen…";
  c.keywords = "pin numbers";
  c.run = [this] { newPassword(); };
  fSys.app.frame().cmds.add(c);
  c.id = "sys.lockForget";
  c.title = "Take password away";
  c.run = [this] { forgetPassword(); };
  c.enabled = [this] { return locks(); };
  fSys.app.frame().cmds.add(c);
  fSys.app.frame().cmds.install(fSys.app.ui());
}
Radio::~Radio() = default;

void Radio::told() { for (auto& [who, f] : std::map(onChange)) if (onChange.count(who)) f(); }

void Radio::ask(std::vector<std::string> args, const std::string& what) {
  args.insert(args.begin(), systemTool("radio"));
  ++fBusy;
  fSays = what;
  told();
  runTool(args, true, [this, alive = std::weak_ptr<int>(fHere)](bool ok, std::string out) {
    if (alive.expired()) return;
    --fBusy;
    bool good = false;
    Json j = Json::parse(out.substr(out.rfind('\n') + 1), &good);
    if (!ok || !good || !j.find("wifi")) { fSays = out.empty() ? "No answer" : out.substr(0, 160); fCode.clear(); told(); return; }
    fSays = j.get("err");
    fCode = j.get("code");
    fState = std::move(j);
    if (!fCode.empty()) { ask({"bt", "wait"}); return; }  // the code stays until the keyboard has answered
    told();
  });
  if (args.size() > 2 && args[2] != "wait") fCode.clear();
}

void Radio::join(const std::string& name, const std::string& password) {
  if (!password.empty()) {  // through a file: what a program is started with, others can read, and it would stand in the log
    const char* d = std::getenv("XDG_RUNTIME_DIR");
    const std::string f = std::string(d ? d : "/run/user/1000") + "/fortuan.pass";
    unlink(f.c_str());
    const int h = open(f.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    const bool ok = h >= 0 && write(h, password.data(), password.size()) == (ssize_t)password.size();
    if (h >= 0) close(h);
    if (!ok) { fSays = "It did not work"; told(); return; }
  }
  ask({"wifi", "join", name}, "Connecting to " + name + "…");
}

void Radio::stage(bool on) { runTool({systemTool("radio"), "bt", on ? "stage" : "offstage"}, true, nullptr); }

bool Radio::locks() const { struct stat s {}; return !stat(lockFile().c_str(), &s) && s.st_size > 0; }
void Radio::lockTool(std::vector<std::string> args, const std::string& done) {
  args.insert(args.begin(), systemTool("fortuan-lock"));
  runTool(args, false, [this, done, alive = std::weak_ptr<int>(fHere)](bool ok, std::string) {
    if (alive.expired()) return;
    if (ok && !done.empty()) fSys.app.ui().notify(done, 1);
    told();
  });
}
void Radio::lock() { if (locks()) lockTool({}, ""); else newPassword(); }
void Radio::newPassword() { lockTool({"set", fSys.app.frame().prefs.text("sys.lockKind")}, "Password kept. Control + ⌘ + Q locks"); }
void Radio::forgetPassword() { lockTool({"forget"}, "Password taken away"); }

// ------------------------------------------------------------------------------------------------- the page
namespace {
// how strong, or what it is
class Sign : public View {
 public:
  Sign(std::string kind, int signal, bool lit) : fKind(std::move(kind)), fSignal(signal), fLit(lit) { width(22); height(18); shrink(0); }
  bool hitSelf(SkPoint) const override { return false; }
  void paint(SkCanvas* c, const Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    const SkColor ink = fLit ? x.th.accent : x.th.lab;
    const float l = bounds().left() + 2, t = bounds().top();
    if (fKind == "wifi") {
      const int n = fSignal >= 75 ? 4 : fSignal >= 50 ? 3 : fSignal >= 25 ? 2 : 1;
      for (int i = 0; i < 4; ++i) {
        p.setColor(i < n ? ink : withAlpha(x.th.lab, 0.22f));
        const float h = 5 + i * 3.f;
        c->drawRoundRect(SkRect::MakeXYWH(l + i * 4.5f, t + 16 - h, 3, h), 1, 1, p);
      }
      return;
    }
    p.setColor(ink);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.5f);
    p.setStrokeCap(SkPaint::kRound_Cap);
    if (fKind == "keys") {
      c->drawRoundRect(SkRect::MakeXYWH(l, t + 4, 18, 11), 2, 2, p);
      for (int i = 0; i < 3; ++i) c->drawPoint(l + 4.5f + i * 4.5f, t + 8, p);
      c->drawLine(l + 5.5f, t + 11.7f, l + 12.5f, t + 11.7f, p);
    } else if (fKind == "mouse") {
      c->drawRoundRect(SkRect::MakeXYWH(l + 4, t + 1.5f, 10, 15), 5, 5, p);
      c->drawLine(l + 9, t + 4.5f, l + 9, t + 7, p);
    } else if (fKind == "sound") {
      c->drawArc(SkRect::MakeXYWH(l + 2, t + 2, 14, 14), 180, 180, false, p);
      c->drawRoundRect(SkRect::MakeXYWH(l + 1, t + 9, 4, 7), 1.5f, 1.5f, p);
      c->drawRoundRect(SkRect::MakeXYWH(l + 13, t + 9, 4, 7), 1.5f, 1.5f, p);
    } else {
      c->drawCircle(l + 9, t + 9, 6, p);
    }
  }

 private:
  std::string fKind;
  int fSignal;
  bool fLit;
};

class RadioPage : public View {
 public:
  explicit RadioPage(Radio& r) : fR(r) {
    gap(18);
    fR.onChange[this] = [this] { later(); };
    show();
    fR.ask({"state"});
  }
  ~RadioPage() override { fR.onChange.erase(this); }
  std::string describe() const override { return "Wireless"; }

 private:
  Label* text(View* to, const std::string& s, Label::Role role, int weight = 400, int size = 2) {
    Label* l = to->add<Label>(s, size, role, weight);
    l->oneLine();
    return l;
  }
  FaceButton* press(View* to, const std::string& word, std::function<void()> f, FaceButton::Face face = FaceButton::Key) {
    FaceButton* b = to->add<FaceButton>(face, "", word, std::move(f));
    b->shrink(0);
    return b;
  }
  // the head of a block: its switch, what it is connected to, Search
  void head(const std::string& id, const std::string& name, const Json* j, const std::string& now) {
    View* h = add<View>();
    h->row().alignItems(1).gap(10);
    const bool on = yes(j, "on"), there = yes(j, "there");
    FaceButton* t = press(h, name, [this, id, name, on] { fR.ask({id, on ? "off" : "on"}, on ? "" : name + " is starting…"); }, FaceButton::Tick);
    t->setOn(on);
    t->setEnabled(there && !fR.busy());
    Label* l = text(h, !j ? "" : !there ? "Not found in this computer" : now, Label::Mut);
    l->grow().shrink(1);
    if (on) press(h, "Search", [this, id] { fR.ask({id, "look"}, "Searching…"); })->setEnabled(!fR.busy());
  }
  View* line(const Json& n, const std::string& kind, const std::string& more) {
    View* r = add<View>();
    r->row().alignItems(1).gap(8);
    const bool now = yes(&n, "now");
    r->add<Sign>(kind, (int)n.getNum("signal"), now);
    text(r, n.get("name"), Label::Ink, now ? 600 : 400)->shrink(1);
    text(r, more, Label::Mut, 400, 1)->grow().shrink(1);
    return r;
  }
  // after the click that asked for it: its own button goes away here
  void later() {
    if (std::exchange(fDue, true)) return;
    platform::onMain([this, alive = std::weak_ptr<int>(fHere)] { if (!alive.expired()) { fDue = false; show(); } });
  }
  void show() {
    std::string typed = fPass ? fPass->value() : "";
    const bool had = fPass && window() && window()->focused() == fPass;
    fPass = nullptr;
    clearChildren();
    gap(6);
    const Json &s = fR.state(), *w = s.find("wifi"), *b = s.find("bt");
    if (!fR.says().empty()) text(this, fR.says(), Label::Ink, 600);
    if (!fR.code().empty()) {
      text(this, "Type this on keyboard, then Enter", Label::Ink, 600);
      add<Label>(fR.code(), 4, Label::Accent, 600)->table().oneLine();
    }
    head("wifi", "Wi-Fi", w, w ? w->get("now") + (w->get("address").empty() ? "" : "  " + w->get("address")) : "");
    size_t shown = 0;
    if (w && w->find("list")) for (const Json& n : w->find("list")->a) {
      if (++shown > (fAll ? 40u : 10u)) { press(this, "More networks", [this] { fAll = true; later(); }); break; }
      const std::string name = n.get("name");
      const bool now = yes(&n, "now"), known = yes(&n, "known"), locked = yes(&n, "lock"), company = yes(&n, "company");
      View* r = line(n, "wifi", now ? "Connected" : company ? "Needs a company account" : known ? "Known" : locked ? "" : "Open, without a password");
      if (known) press(r, "Forget", [this, name] { fR.ask({"wifi", "forget", name}); })->setEnabled(!fR.busy());
      if (now || company) continue;
      const bool wants = locked && !known;
      if (wants && fJoin == name) {
        fPass = r->add<TextField>(typed, "Password", 180);
        auto go = [this, name] { if (!fPass) return; if (fPass->value().empty()) { window()->notify("Type password first", 2); window()->focus(fPass); return; } const std::string p = fPass->value(); fJoin.clear(); fR.join(name, p); };
        fPass->onEnter = [go](const std::string&) { go(); };
        press(r, "Connect", go, FaceButton::Main);
      } else {
        press(r, "Connect", [this, name, wants] {
          if (!wants) { fR.join(name, ""); return; }
          fJoin = name;
          fFocus = true;
          later();
        })->setEnabled(!fR.busy());
      }
    }
    add<View>()->height(12);
    head("bt", "Bluetooth", b, yes(b, "on") && b->find("list") && b->find("list")->a.empty() ? "Put your device into pairing mode, then Search" : "");
    if (b && b->find("list")) for (const Json& n : b->find("list")->a) {
      const std::string id = n.get("id");
      const bool now = yes(&n, "now"), known = yes(&n, "known");
      const int battery = (int)n.getNum("battery", -1);
      View* r = line(n, n.get("kind"), std::string(now ? "Connected" : known ? "Known" : "") + (battery >= 0 ? (now || known ? ", " : "") + std::to_string(battery) + " %" : ""));
      if (known) press(r, "Forget", [this, id] { fR.ask({"bt", "forget", id}); })->setEnabled(!fR.busy());
      if (now) press(r, "Disconnect", [this, id] { fR.ask({"bt", "disconnect", id}); })->setEnabled(!fR.busy());
      else press(r, "Connect", [this, id, known, name = n.get("name")] { fR.ask({"bt", known ? "connect" : "pair", id}, "Connecting to " + name + "…"); })->setEnabled(!fR.busy());
    }
    if (fPass && window() && (std::exchange(fFocus, false) || had)) window()->focus(fPass);
  }
  Radio& fR;
  TextField* fPass = nullptr;
  std::string fJoin;   // whose password is asked for
  bool fAll = false, fDue = false, fFocus = false;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};
}  // namespace

void addRadioPage(View* page, Radio& r) { page->add<RadioPage>(r); }

}  // namespace fn::os
