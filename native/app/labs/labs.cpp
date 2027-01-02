// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "labs/labs.h"

#include "core/app_core.h"
#include "core/sound_page.h"

namespace fn::labs {

std::string stepLine(double age) {
  if (age < 0) return "Not linked yet: picks stay on this computer";
  return age < 90 ? "In step with web" : "Web not linked now: picks wait here";
}

namespace {
void open(AppCore& app, const char* id, const char* title, bool sound) {
  Host& host = app.host();
  SoundPage* s = app.sound();
  const std::string dir = host.settingsDir();
  const bool here = LabFolder(dir, id).ready();
  if (here) {
    LabWindow w;
    w.id = id; w.title = title; w.before = LabDesk::before(48000, sound && s);
    LabOutput out;
    if (sound && s) {
      out.take = [ap = &app](double rate, Render r, std::function<void(double)> done, std::function<void()> ended) {
        if (SoundPage* p = ap->sound()) p->takeOutput(rate, std::move(r), [done = std::move(done)](double real, const SoundPage::Direct&) { done(real); }, std::move(ended));
      };
      out.give = [ap = &app] { if (SoundPage* p = ap->sound()) p->giveOutput(); };
      w.output = [ap = &app] { SoundPage* p = ap->sound(); return p ? p->directLine() : std::string(); };
      w.outputs = [ap = &app] {
        std::vector<ui::MenuItem> v;
        SoundPage* p = ap->sound();
        if (!p) return v;
        v = p->outputMenu();
        if (const std::string why = p->direct().why; !why.empty()) {
          ui::MenuItem h;
          h.head = true; h.label = "Not direct yet"; h.sub = why;
          v.insert(v.begin(), std::move(h));
        }
        return v;
      };
      w.watch = [ap = &app](const void* who, std::function<void()> f) {
        if (SoundPage* p = ap->sound()) { const bool on = !!f; p->watch(who, std::move(f)); if (on) p->look(); }
      };
    }
    w.desk = std::make_shared<LabDesk>(dir, id, sound && s, std::move(out));
    if (frame::LabRecord* r = app.frame().labs.get(); r && r->on()) {
      w.desk->onPut = [ap = &app, id = w.id](const std::string& put) {
        ap->frame().labs->note(id, "pick " + put);
        ap->frame().labs->snapshot();
      };
    }
    if (host.openLab(w)) {
      if (auto& r = app.frame().labs) r->note(w.id, "opened");
      return;
    }
  }
  if (sound) app.frame().cmds.run("view.soundPicker");  // the app's own rounds, without the web's
  else app.ui().notify(here ? std::string(title) + " opens in Fortuan on a Mac only" : std::string(title) + " has not come over from web yet", 0);
}
}  // namespace

void installLabs(AppCore& app) {
  auto add = [&](const char* id, const char* title, const char* words, std::function<void()> run) {
    frame::CommandDef d;
    d.id = id; d.title = title; d.group = "Developer"; d.keywords = words;
    d.run = std::move(run);
    app.frame().cmds.add(std::move(d));
  };
  AppCore* ap = &app;
  add("dev.soundLab", "Sound Lab…", "sound picker round listen compare hi-fi dac developer picks", [ap] { open(*ap, "sound", "Sound Lab", true); });
  add("dev.sdk", "Desktop SDK…", "design picker round look developer picks", [ap] { open(*ap, "design", "Desktop SDK", false); });
}

}  // namespace fn::labs
