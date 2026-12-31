// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the OSC window (View > OSC Remote Control…): the switch, the devices that may control Fortuan, where lights and
// visuals listen, and the addresses. What it all does: ctl/osc_remote.h.
#include <cmath>

#include "ctl/controllers.h"
#include "frame/frame.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fn::rest {

using Is = ctl::OscRemote::Is;
using ui::Button;
using ui::Label;

namespace {
struct Parts { View* top; View* list; };  // what changes by itself: never the fields someone is typing in

View* line(View* to) {
  View* r = to->add<View>();
  r->row().alignItems(1).gap(8);
  return r;
}

void fillTop(ctl::OscRemote* O, View* to) {
  to->clearChildren();
  View* r = line(to);
  r->add<ui::Toggle>(O->on(), [O](bool on) { O->setOn(on); })->tip = "Fortuan listens on your network only while this is on";
  r->add<Label>(O->on() ? "On" : "Off", 2, Label::Ink);
  if (!O->error().empty()) r->add<Label>(O->error(), 2, Label::Accent);
  const std::string me = O->on() ? ctl::osc::ownAddress() : "";
  if (O->on()) r->add<Label>(me.empty() ? "No network found" : "Address for your phone: " + me, 2, Label::Mut);
}

void fillList(ctl::OscRemote* O, View* to) {
  to->clearChildren();
  if (!O->on()) return;
  to->add<Label>("Devices", 2, Label::Ink, 600);
  if (O->devices().empty()) to->add<Label>("Move something on your phone. It shows here, and works once you allow it.", 1, Label::Mut)->lines(2);
  for (auto& [ip, is] : O->devices()) {
    View* r = line(to);
    r->add<Label>(ctl::osc::ipText(ip), 2)->table().width(120);
    r->add<Label>(is == Is::Asks ? "Asks" : is == Is::Allowed ? "Allowed this time" : is == Is::Always ? "Always allowed" : "Blocked", 1,
                  is == Is::Asks ? Label::Accent : Label::Mut)->grow();
    auto b = [&, ip = ip](const char* text, Is s, const char* tip) { r->add<Button>(text, [O, ip, s] { O->set(ip, s); })->tip = tip; };
    if (is == Is::Asks || is == Is::Blocked) b("This time", Is::Allowed, "Until you close Fortuan");
    if (is != Is::Always) b("Always", Is::Always, "Also after a restart");
    if (is == Is::Asks) b("Block", Is::Blocked, "Until you close Fortuan");
    else r->add<Button>("Forget", [O, ip = ip] { O->forget(ip); })->tip = "It has to ask again";
  }
}
}  // namespace

void installOsc(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  C("osc.panel", "OSC remote control…", "View", "osc remote control phone tablet network touchosc lights visuals", [ap] {
    ctl::Controllers* K = ap->controllers();
    if (!K) return;
    ctl::OscRemote* O = &K->osc();
    Sheet* sh = openSheet(*ap, "osc", std::make_unique<Sheet>("OSC remote control", 500));
    sh->body->gap(8);
    const Parts p{sh->body->add<View>(), nullptr};
    View* top = p.top;

    View* r = line(sh->body);
    auto port = [&](const char* text, int now, const char* tip, std::function<void(int)> set) {
      r->add<Label>(text, 1, Label::Mut);
      auto* f = r->add<ui::NumberField>(now, 1024, 65535, "", 0);
      f->step = 1;
      f->tip = tip;
      f->onChange = [set](double v) { set((int)std::round(v)); };
    };
    port("Port", O->port(), "Your phone sends to this port", [O](int v) { O->setPort(v); });
    port("Phone's port", O->answers(), "Your phone listens on this port", [O](int v) { O->setAnswers(v); });

    View* list = sh->body->add<View>();
    list->gap(6);

    sh->body->add<Label>("Lights and visuals", 2, Label::Ink, 600);
    View* l = line(sh->body);
    auto* to = l->add<ui::TextField>(O->sendTo(), "192.168.1.30:7000", 300.f);
    auto keep = [ap, O, to] {
      const std::string bad = O->setSendTo(to->value());
      ap->ui().notify(bad.empty() ? to->value().empty() ? "Lights and visuals get nothing" : "Lights and visuals get the song's beat, parts and levels" : bad,
                      bad.empty() ? 0 : 2);
    };
    to->onEnter = [keep](const std::string&) { keep(); };
    l->add<Button>("Use", keep)->tip = "Send beat, parts, levels and names there. Several: a comma between them";

    View* h = line(sh->body);
    h->add<Label>("Addresses", 2, Label::Ink, 600)->grow();
    h->add<Button>("Copy", [ap] {
      std::string t;
      for (auto& [a, what] : ctl::OscRemote::help()) t += a + "\t" + what + "\n";
      ap->host().setClipboardText(t);
      ap->ui().notify("Copied", 0);
    });
    for (auto& [a, what] : ctl::OscRemote::help()) {
      View* x = line(sh->body);
      x->add<Label>(a, 1, Label::Ink)->lines(1).table().width(200);  // addresses to type: code
      x->add<Label>(what, 1, Label::Mut)->lines(2).grow().shrink(1);
    }
    sh->note->setText("OSC has no password. Allow only devices you know, on a network you trust.");

    auto fill = [O, top, list] { fillTop(O, top); fillList(O, list); };
    fill();
    K->onOsc = [fill] { if (findSheet("osc")) fill(); };
  });
}

}  // namespace fn::rest
