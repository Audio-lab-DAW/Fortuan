// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Artist Name Lab on the whole app with a made-up AI: the names that come with it, marks and what is learned
// from them, taking a name and giving it back, names from the AI, and what is kept over a restart.
//   fortuan_native_namelab_test --out DIR      (exit 0 = every check passed)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include <algorithm>
#include "ai/ai.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "rest/name_bank.h"
#include "rest/name_lab.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ui;
using rest::names::Bank;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir, clip, url;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  bool openUrl(const std::string& u) override { url = u; return true; }
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

std::mutex gM;
std::vector<ai::HttpRequest> gAsked;
int gStatus = 200;
struct FakeHttp : ai::Http {
  ai::HttpResponse send(const ai::HttpRequest& r) override {
    std::lock_guard<std::mutex> l(gM);
    if (r.url.find("/chat/completions") == std::string::npos && r.url.find("/v1/messages") == std::string::npos) return {0, "", "not here"};
    gAsked.push_back(r);
    if (gStatus != 200) return {gStatus, "{\"error\":{\"message\":\"slow down\"}}", ""};
    frame::Json m = frame::Json::object(), c = frame::Json::object(), a = frame::Json::array(), j = frame::Json::object();
    m.set("content", "Here you go:\nabsurd | Wardrobe Parliament | furniture that votes | home\nsentence | My Toaster Knows Your Mother | gossip in the kitchen | food family\n"
                     "dark | Velvet Midnight | worn out | none\nwordplay | Snake Dentist | there already | animal\nnothing | Not A Section | x | none\n");
    c.set("message", m);
    a.push(c);
    j.set("choices", a);
    return {200, j.dump(), ""};
  }
};
size_t asked() { std::lock_guard<std::mutex> l(gM); return gAsked.size(); }

template <class F>
View* findIn(View* v, F&& f) {
  if (v->hidden()) return nullptr;
  if (f(v)) return v;
  for (auto& k : v->children()) if (View* r = findIn(k.get(), f)) return r;
  return nullptr;
}

struct App {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  int W, H;
  App(const std::string& o, const char* theme = nullptr, int w = 1280, int h = 800) : out(o), W(w), H(h) {
    host.dir = o + "/state";
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    app = std::make_unique<AppCore>(host, 0, false);
    settle(0.2);
    app->newSong("");
    if (theme) app->frame().prefs.set("look.theme", frame::Json(std::string(theme)));
    settle(0.5);
  }
  void settle(double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) { app->draw(surf->getCanvas(), W * 2, H * 2, 2, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
    }
  }
  void shot(const std::string& name) {
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPixmap pm;
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  }
  View* win(const std::string& id = "view.nameLab") { for (View* l : app->ui().layers()) if (l->winId == id) return l; return nullptr; }
  View* named(const std::string& n) { return win() ? findIn(win(), [&](View* v) { return v != win() && v->describe() == n; }) : nullptr; }
  void at(SkPoint p) {
    for (auto k : {PointerEvent::Move, PointerEvent::Down, PointerEvent::Up}) { PointerEvent e; e.kind = k; e.x = p.x(); e.y = p.y(); e.button = 0; e.clicks = 1; app->pointer(e); settle(0.05); }
    settle(0.1);
  }
  bool click(const std::string& n) {
    View* v = named(n);
    if (!v) { std::printf("     no \"%s\"\n", n.c_str()); return false; }
    const SkRect r = v->winRect();
    at({r.centerX(), r.centerY()});
    return true;
  }
  void key(Key k) { KeyEvent e; e.key = k; app->key(e); settle(0.1); }
  void type(const std::string& s) { for (char c : s) { TextEvent e; e.utf8 = std::string(1, c); app->text(e); } settle(0.1); }
  template <class F> bool until(F&& f) { for (int i = 0; i < 400 && !f(); ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); settle(0.05); } settle(0.1); return f(); }
  void open() { app->frame().cmds.run("view.nameLab"); settle(0.4); }
  std::string info(const char* k) { const fm::Value v = app->arrangement()->song()->value().get("info").get(k); return v.isStr() ? std::string(v.str()) : ""; }
  std::string artist() { const fm::Value v = app->arrangement()->song()->value().get("info").get("artist"); return v.isStr() ? std::string(v.str()) : ""; }
};
rest::NamesState st() { return rest::namesState(); }
}  // namespace

int main(int argc, char** argv) {
  std::string out = "namelab-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  out = fs::absolute(out).string();
  fs::remove_all(out);
  fs::create_directories(out + "/state");

  {  // ---- the names and the taste
    Bank b = Bank::builtIn();
    int n[rest::names::kSections] = {};
    for (auto& x : b.all) ++n[x.section];
    check(b.all.size() > 150, std::to_string(b.all.size()) + " names come with the app");
    check(*std::min_element(n, n + rest::names::kSections) >= 8, "every section has names");
    check(b.find("snake dentist!") >= 0 && !b.add({0, "SNAKE  DENTIST", "", {}}), "the same name in other letters is the same name");
    const int dark = rest::names::sectionOf("dark"), absurd = rest::names::sectionOf("absurd");
    int d = 0, a = 0;
    for (auto& x : b.all) {
      if (x.section == dark && d < 8) { b.setMark(x.name, 'l'); ++d; }
      if (x.section == absurd && a < 8) { b.setMark(x.name, 'n'); ++a; }
    }
    b.learn();
    double sd = 0, sa = 0;
    int kd = 0, ka = 0;
    for (auto& x : b.all) if (!b.mark(x.name)) {
      if (x.section == dark) { sd += b.score(x); ++kd; }
      if (x.section == absurd) { sa += b.score(x); ++ka; }
    }
    check(sd / kd > sa / ka + 0.5, "eight liked dark names and eight refused absurd ones: dark comes first");
    const auto all = b.sorted(-1, 1), only = b.sorted(dark, 1);
    check(all.size() == b.all.size() - 8 && (int)only.size() == n[dark], "refused names are out of the lists, liked ones are not");
    int top = 0;
    for (int i = 0; i < 40; ++i) top += b.all[all[i]].section == dark;
    check(top > 40 * n[dark] / (int)b.all.size(), "and more dark names stand among the first forty (" + std::to_string(top) + ")");
    Bank c = Bank::builtIn();
    c.readMarks(b.marksText());
    check(c.marks == b.marks && c.order == b.order, "marks read back as they were written");
    const std::string q = b.brief("cheese \"from\" Ghent", dark, 24);
    check(q.find("cheese") != std::string::npos && q.find("all in the section dark") != std::string::npos && q.find(b.order[0]) != std::string::npos, "the question holds the wish, the section and the marks");
    check(b.readAnswer("**dark** | \"Tax Choir\" | singing auditors | office, church\nx|y").size() == 1, "an answer with signs around it is read");
  }

  {  // ---- song names and what the song feels like
    using rest::names::feelOf;
    Bank b = Bank::builtIn(true);
    int n[rest::names::kSections] = {};
    for (auto& x : b.all) ++n[x.section];
    check(b.all.size() > 150 && *std::min_element(n, n + rest::names::kSections) >= 5, std::to_string(b.all.size()) + " song names come with the app, some of every kind");
    check(feelOf(145, 1, "Kick Bass").group == "psy" && feelOf(174, -1, "").group == "heavy" && feelOf(125, 0, "").group == "groove" && feelOf(145, -1, "my trap demo").group == "heavy", "tempo and words tell the kind of music");
    auto shared = [&](const rest::names::Feel& f) {
      b.feel = f;
      const auto l = b.sorted(-1, 3);
      int k = 0;
      for (int i = 0; i < 20; ++i) for (auto& t : b.all[l[i]].topics) if (t == "fast" || t == "trippy") ++k;
      return k;
    };
    const int psy = shared(feelOf(145, 1, "psytrance")), slow = shared(feelOf(80, 1, "ambient"));
    check(psy > slow + 3, "a fast trippy song gets other names than a slow one (" + std::to_string(psy) + " against " + std::to_string(slow) + ")");
    check(b.brief("the sea", -1, 24).find("slow music") != std::string::npos, "the question says what the song is like");
    check(b.readAnswer("place | Frog Airport | they all jump | trippy funny fast slow").size() == 1 && b.readAnswer("wordplay | X Y | z | fast").empty(), "its own kinds are read");
  }

  ai::testHttp = []() -> std::unique_ptr<ai::Http> { return std::make_unique<FakeHttp>(); };
  std::string took;
  {
    App a(out);
    a.open();
    check(a.win() && st().open && !st().at.empty() && st().section == -1, "the command opens it with a name up");
    if (!a.win()) return 1;
    a.shot("open");
    check(asked() == 0, "nothing goes out by opening it");
    check(a.named("Set up AI") != nullptr, "without a key it offers to set up an AI");
    a.click("Write new names");
    check(a.until([] { return !st().writing; }) && asked() == 0 && !st().say.empty(), "and says so: " + st().say);

    const std::string first = st().at;
    a.key(Key::Right);
    check(st().at != first, "the arrow keys go through the names");
    a.key(Key::L);
    check(st().liked == 1, "L likes the one that is up");
    a.key(Key::L);
    check(st().liked == 0, "and again takes it back");
    a.click("Like");
    check(st().liked == 1 && a.named("Liked"), "so does the button");
    const std::string gone = st().at;
    const int shown = st().shown;
    a.key(Key::Right);
    const std::string no = st().at;
    a.click("Not for me");
    check(st().shown == shown - 1 && st().at != no, "Not for me: it leaves and the next one comes up");
    a.click("Bring back");
    check(st().at == no && st().shown == shown, "and can come back");
    // the rail: Liked is its first row
    { const SkRect r = a.named("Sections")->winRect(); a.at({r.left() + 60, r.top() + 12}); }
    check(st().section == -2 && st().shown == 1 && st().at == gone, "Liked shows the liked ones");
    { const SkRect r = a.named("Sections")->winRect(); a.at({r.left() + 60, r.top() + 29 * 2 + 27 + 29 * 2 + 12}); }
    check(st().section == 2, "a section shows its own");
    a.shot("sentences");

    // taking a name
    took = st().at;
    a.click("Take this name");
    check(st().asking && st().taken.empty(), "Take this name asks first");
    a.shot("ask");
    a.key(Key::Escape);
    check(!st().asking && st().open, "Escape: keep looking");
    a.key(Key::Enter);
    a.key(Key::Enter);
    check(st().taken == took && a.artist() == took, "yes: it is the user's name, and the song's artist");
    a.shot("taken");
    a.click("Copy");
    check(a.host.clip == took, "Copy");
    a.click("Give it back");
    check(st().taken.empty() && a.artist().empty(), "Give it back: gone, from the song too");
    a.click("Take this name");
    a.click("Yes, take it");
    check(st().taken == took, "taken with the mouse");
    a.click("Look it up");
    check(a.host.url.rfind("https://open.spotify.com/search/", 0) == 0 && a.host.url.find(' ') == std::string::npos, "Look it up opens the browser");

    // names for the song
    a.click("Songs");
    check(st().songs && st().taken.empty() && !st().at.empty() && st().at != took, "Songs: names for the open song");
    a.shot("songs");
    const std::string tune = st().at;
    a.key(Key::Enter);
    check(st().asking, "it asks first too");
    a.shot("songs-ask");
    a.key(Key::Enter);
    check(st().taken == tune && a.info("title") == tune && a.artist() == took, "yes: it is the song's title, the artist stays");
    a.shot("songs-taken");
    a.key(Key::Right);
    const std::string other = st().at;
    a.click("Take this name");
    a.click("Yes, take it");
    a.click("Give it back");
    check(a.info("title").empty() && other != tune, "Give it back: the title from before any suggestion");
    a.app->arrangement()->song()->undo();
    a.settle(0.2);
    check(a.info("title") == other, "and Undo works on it");
    a.click("Artists");
    check(!st().songs && st().at == took && st().taken == took && st().liked >= 1, "Artists: back at the own name");

    // names from the AI
    a.app->ai()->assistant.settings.provider = "ollama";
    a.click("About you: a food, your town, your genre");
    a.type("cheese from Ghent");
    { const auto was = st(); a.key(Key::L); a.key(Key::Right); a.type("x"); a.key(Key::Backspace); check(st().liked == was.liked && st().shown == was.shown && st().at == was.at, "keys typed in the line mark nothing"); }
    const int total = st().total;
    { std::lock_guard<std::mutex> l(gM); gStatus = 429; }
    a.click("Write new names");
    check(a.until([] { return !st().writing; }) && st().total == total && st().say.find("Too many") == 0, "a busy AI: " + st().say);
    { std::lock_guard<std::mutex> l(gM); gStatus = 200; }
    a.click("About you: a food, your town, your genre");
    a.key(Key::Enter);
    check(a.until([] { return !st().writing && st().total > 0; }) && st().total == total + 2, "two usable names of five come in: " + st().say);
    { std::lock_guard<std::mutex> l(gM); check(gAsked.back().body.find("cheese from Ghent") != std::string::npos, "the AI got the wish"); }
    check(a.app->ai()->assistant.messages().empty(), "the assistant's conversation is untouched");
    a.shot("written");
    // closed while it writes
    a.click("Write new names");
    a.app->ui().closeLayer(a.win());
    a.settle(0.3);
    a.until([] { return true; });
    check(!st().open, "closing it while it writes is safe");
    a.open();
    check(st().at == took, "opened again: the own name is up");
    a.key(Key::Escape);
    a.settle(0.3);
    check(!st().open, "Escape closes it");
    a.app->newSong("");
    a.settle(0.3);
    a.app->openSongInfo();
    a.settle(0.3);
    View* f = nullptr;
    for (View* l : a.app->ui().layers()) if (!f) f = findIn(l, [&](View* v) { return v->typing() && static_cast<TextField*>(v)->value() == took; });
    check(f != nullptr, "a new song's info has the name as Artist");
    a.shot("song-info");
    View* find = nullptr;
    for (View* l : a.app->ui().layers()) if (!find) find = findIn(l, [](View* v) { return v->describe() == "Find a song name"; });
    check(find != nullptr, "Song info has a button for a song name");
    if (find) { const SkRect r = find->winRect(); a.at({r.centerX(), r.centerY()}); }
    a.settle(0.3);
    check(st().open && st().songs, "and it opens the song names");
  }
  {
    App a(out, "light", 1000, 640);
    a.app->frame().cmds.run("view.nameLab");
    a.settle(0.4);
    check(st().taken == took && st().at == took, "after a restart the name is still there");
    check(st().total > (int)Bank::builtIn().all.size() && st().liked >= 1, "and so are the written names and the marks (" + std::to_string(st().total) + ", " + std::to_string(st().liked) + ")");
    a.shot("restart-small");
  }
  std::printf("%s\n", gFails ? "FAILED" : "all passed");
  return gFails ? 1 : 0;
}
