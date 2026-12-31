// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the start after a crash: what is known about it (crash/crash.h), what the person was doing in their own
// words, and one press that goes on and sends it. The tick is on, and what goes out can be read first. What could not be sent
// waits in crash-unsent.json for the next start.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

#include "ai/ai.h"
#include "ai/net.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/text_area.h"
#include "core/ui/theme.h"
#include "core/ui/win_tab.h"
#include "crash/crash.h"
#include "feedback/feedback.h"
#include "frame/frame.h"
#include "mixer/mixer.h"
#include "pianoroll/piano_roll.h"
#include "song/song.h"

namespace fn::feedback {
namespace {
using namespace fn::ui;

std::filesystem::path waiting(AppCore& app) {
  const std::string p = app.ui().host().settingsDir() + "/crash-unsent.json";
  return std::filesystem::path(std::u8string(p.begin(), p.end()));
}

}  // namespace

void send(AppCore& app, const std::string& body, const std::string& said) {
  std::error_code ec;
  if (!app.ai() || !app.ai()->http) return;
  { std::ofstream f(waiting(app), std::ios::binary | std::ios::trunc); f << body; }  // first of all: the app may close or crash again
  ai::HttpRequest r;
  r.method = "POST";
  r.url = server + "/api/crashes";
  r.body = body;
  r.timeoutS = 15;
  r.headers = {{"Cache-Control", "no-cache"}, {"Content-Type", "application/json"}};
  AppCore* a = &app;
  app.ai()->work([http = app.ai()->http.get(), r, a, said](ai::Jobs::Cancel) -> std::function<void()> {
    const ai::HttpResponse got = http->send(r);
    const int status = got.status;
    // What the server calls the report, unreadable: a later version can say that it is fixed (trouble.cpp)
    const std::string id = status / 100 == 2 ? frame::Json::parse(got.body).get("id") : "";
    const std::string mark = id.empty() ? "" : ai::sha256(id.data(), id.size()).substr(0, 12);
    return [a, status, said, mark] {
      const bool sent = status / 100 == 2;
      std::error_code ec;
      if (sent || status == 400 || status == 413) std::filesystem::remove(waiting(*a), ec);  // one that is refused is not sent for ever
      if (!mark.empty()) {
        frame::Json l = a->frame().prefs.get("reports.sent");
        if (l.type != frame::Json::Arr) l = frame::Json::array();
        l.push(frame::Json(mark));
        while (l.a.size() > 50) l.a.erase(l.a.begin());
        a->frame().prefs.set("reports.sent", l);
      }
      if (!said.empty()) a->frame().notices.post(sent ? said : "Report not sent. Fortuan tries again at next start", sent ? 1 : 2, frame::Notices::Loud);
    };
  });
}

namespace {
class CrashWindow : public Box {
 public:
  static constexpr float kW = 440, kIn = kW - 36;
  CrashWindow(AppCore& app, crash::Report r, const std::string& body, std::function<void(int)> done)
      : Box(Box::Panel2, kWindowCorner, true), fApp(app), fR(std::move(r)), fDone(std::move(done)) {
    question = true;
    outset = 12;
    width(kW).padding(18).gap(12);
    add<Label>(fR.kind == "froze" ? "Fortuan stopped answering" : "Fortuan crashed", 4, Label::Ink, 600);
    add<Label>(body, 2, Label::Lab);
    add<Label>("What were you doing?", 2, Label::Ink);
    fNote = add<TextArea>("", "You can leave this empty", kIn, 62.f, 1500);
    fNote->onSend = [this] { finish(1); };
    fWhat = add<ScrollView>();
    fWhat->height(150);
    fWhat->content()->padding(8);
    fWhat->content()->add<Label>(crash::asText(fR), 1, Label::Lab)->table();
    fWhat->setHidden(true);
    View* line = add<View>();
    line->row().alignItems(1).justify(3).gap(10);
    View* tick = line->add<View>();
    tick->row().alignItems(1).gap(7);
    fSend = tick->add<Toggle>(app.frame().prefs.flag("crash.send"), [this](bool on) { fApp.frame().prefs.set("crash.send", frame::Json(on)); });
    tick->add<Label>("Send crash report", 1, Label::Lab)->oneLine();
    Button* show = line->add<Button>("Show report", [this] { fWhat->setHidden(!fWhat->hidden()); relayout(); });
    show->quiet = true;
    show->tip = "All that is sent. Never your songs or their names";
    View* foot = add<View>();
    foot->row().justify(2).gap(8);
    foot->add<Button>("Safe mode", [this] { finish(0); });
    foot->add<Button>("Start normally", [this] { finish(1); })->setOn(true);
  }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.key == Key::Escape) { finish(-1); return true; }
    if (e.key == Key::Enter) { finish(1); return true; }
    return e.key != Key::Tab;
  }
  std::string describe() const override { return "Crash report"; }

 private:
  void finish(int i) {
    if (!fDone) return;
    const auto done = std::exchange(fDone, nullptr);
    AppCore& app = fApp;
    const std::string body = fSend->on() ? crash::bodyOf(fR, fNote->value()) : "";
    window()->closeLayer(this);
    done(i);
    if (!body.empty()) send(app, body, "Crash report sent. Thank you");
  }
  AppCore& fApp;
  crash::Report fR;
  std::function<void(int)> fDone;
  TextArea* fNote = nullptr;
  ScrollView* fWhat = nullptr;
  Toggle* fSend = nullptr;
};
}  // namespace

void installCrash(AppCore& app) {
  AppCore* a = &app;
  crash::about(app.ui().host().systemName(), app.ui().host().backendName() + ", " + app.ui().host().cardName());
  crash::names = [a] {
    std::vector<std::string> v;
    const ArrangeScreen* A = a->arrangement();
    if (!A || !A->song()) return v;
    for (auto& t : A->song()->tracks) { v.push_back(t.name); for (auto& c : t.clips) v.push_back(c.name); }
    for (auto& s : A->song()->sections) v.push_back(s.name);
    v.push_back(A->song()->name);
    return v;
  };
  crash::state = [a] {
    ArrangeScreen* A = a->arrangement();
    if (!A || !A->song()) return std::string("no song");
    std::string s = std::to_string(A->song()->tracks.size()) + " tracks, " + (A->playing() ? "playing" : "stopped");
    if (A->mode() == ArrangeScreen::Mode::Live) s += ", Live";
    if (A->mixer() && !A->mixer()->hidden()) s += ", Mixer open";
    if (A->pianoRoll() && A->pianoRoll()->isOpen()) s += ", piano roll open";
    return s;
  };
  app.frame().askCrash = [a](const std::string& body, std::function<void(int)> done) {
    if (!crash::last()) return false;
    crash::Report r = *crash::last();
    crash::setLast(nullptr);
    View* v = a->ui().openLayer(std::make_unique<CrashWindow>(*a, std::move(r), body, std::move(done)), {0, 0}, true);
    a->ui().focus(v);
    return true;
  };
  app.frame().sendWaiting = [a] {
    std::ifstream f(waiting(*a), std::ios::binary);
    const std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    // a report of sound gaps waits here too, and has its own setting
    const bool may = body.find("\"kind\":\"late\"") != std::string::npos || body.find("\"kind\":\"slow\"") != std::string::npos ? a->frame().prefs.text("trouble.reports") != "never" : a->frame().prefs.flag("crash.send");
    if (!body.empty() && may) send(*a, body, "");
    sayFixed(*a);
  };
}

}  // namespace fn::feedback
