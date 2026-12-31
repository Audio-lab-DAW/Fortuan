// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: another Mac's Finder and any phone (Ilja's pick FM3, 26 Dec 2026). Off at every start and in Live.
// What the system's tool "share" wrote into share.json is shown: the name in Finder with its password, and the page's address.
#include "core/app_core.h"
#include "os/files_window.h"
#include "os/system.h"
#include "rest/rest_util.h"

namespace fn::os {
namespace {
class ShareSheet : public rest::Sheet {
 public:
  explicit ShareSheet(System& s) : Sheet("Other Mac or phone", 420), fS(s) {
    ui::View* top = body->add<ui::View>();
    top->row();
    fOn = top->add<ui::FaceButton>(ui::FaceButton::Tick, "", "Share over Wi-Fi", [this] { flip(); });
    fOn->tip = "Off again at the next start, and while Live is on";
    fMore = body->add<ui::View>();
    fMore->gap(10);
    show();
  }
  void show() {
    fOn->setOn(fS.sharing());
    fMore->clearChildren();
    if (!fS.sharing()) return;
    const frame::Json& j = fS.share();
    part("On another Mac", "In Finder under Locations: " + j.get("name"), {{"Name", j.get("user")}, {"Password", j.get("password")}, {"Or by address", j.get("address")}});
    part("On a phone", "In the same Wi-Fi, open this address and choose files. Songs go to Songs, all else to Recordings", {{"Address", j.get("page")}});
  }

 private:
  void part(const std::string& head, const std::string& how, const std::vector<std::pair<std::string, std::string>>& rows) {
    ui::View* b = fMore->add<ui::View>();
    b->gap(4);
    b->add<ui::Label>(head, 2, ui::Label::Ink, 600)->oneLine();
    b->add<ui::Label>(how, 1, ui::Label::Mut);
    for (const auto& [k, v] : rows) {
      ui::View* r = b->add<ui::View>();
      r->row().alignItems(1).gap(8);
      ui::Label* l = r->add<ui::Label>(k, 2, ui::Label::Lab);
      l->oneLine().width(96);
      r->add<ui::Label>(v, k == "Address" ? 4 : 3, ui::Label::Ink, 600)->table().oneLine();
    }
  }
  void flip() {
    fOn->setEnabled(false);
    const bool on = !fS.sharing();
    note->setText(on ? "Switching on…" : "");
    fS.setSharing(on, [](std::string err) {
      if (auto* me = static_cast<ShareSheet*>(rest::findSheet("share"))) { me->fOn->setEnabled(true); me->note->setText(err); me->show(); }
    });
  }
  System& fS;
  ui::FaceButton* fOn = nullptr;
  ui::View* fMore = nullptr;
};
}  // namespace

void System::openShare() {
  if (rest::Sheet* s = rest::findSheet("share")) { s->close(); return; }
  rest::openSheet(app, "share", std::make_unique<ShareSheet>(*this));
}

}  // namespace fn::os
