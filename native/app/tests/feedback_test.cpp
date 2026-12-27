// Fortuan Native: the Feedback window (feedback/) on the whole app with a made-up server: one press and one can write, what is
// sent and what is not, no connection, taking back, the statements; and the text field of several lines.
//   fortuan_native_feedback_test --out DIR      (exit 0 = every check passed)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/text_area.h"
#include "core/ui/widgets.h"
#include "feedback/feedback.h"
#include "fn_version.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ui;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir, clip;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  std::string systemName() override { return "macOS 15.2"; }
  double displayHz() override { return 60; }
};

// the server: what it was asked, and whether it is there
std::mutex gM;
std::vector<ai::HttpRequest> gAsked;
int gStatus = 200;
struct FakeHttp : ai::Http {
  ai::HttpResponse send(const ai::HttpRequest& r) override {
    std::lock_guard<std::mutex> l(gM);
    if (r.url.rfind(feedback::server, 0) != 0) return {0, "", "not here"};
    gAsked.push_back(r);
    if (gStatus == 0) return {0, "", "no route"};
    if (gStatus != 200) return {gStatus, "{\"error\":\"Too many at once. Wait a minute and send again.\"}", ""};
    if (r.method == "GET") return {200, R"({"areas":[{"id":"sound","name":"Sound","ask":"Which one?"},{"id":"new","name":"New topic","ask":"What about it?"}],"statements":[{"id":"n1","text":"A new statement."}],"tally":{}})", ""};
    if (r.method == "DELETE") return {200, "{\"gone\":true}", ""};
    return {200, "{\"id\":\"11111111-2222-3333-4444-555555555555\"}", ""};
  }
};
std::vector<ai::HttpRequest> asked() { std::lock_guard<std::mutex> l(gM); return gAsked; }
void answers(int status) { std::lock_guard<std::mutex> l(gM); gStatus = status; }

template <class F>
View* findIn(View* v, F&& f) {
  if (v->hidden()) return nullptr;
  if (f(v)) return v;
  for (auto& k : v->children()) if (View* r = findIn(k.get(), f)) return r;
  return nullptr;
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "feedback-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  out = fs::absolute(out).string();
  fs::remove_all(out);
  fs::create_directories(out + "/state");

  {  // ---- the page's questions, and which one comes next
    feedback::Page p = feedback::builtInPage();
    check(p.areas.size() >= 5 && p.statements.size() >= 3, "the page's topics and statements are in the app");
    check(!feedback::readPage("{\"error\":\"Not found\"}", p) && !feedback::readPage("<html>", p) && p.areas.size() >= 5, "an answer that is no page changes nothing");
    static double d = 0.5;
    auto dice = +[] { return d; };
    p.statements = {{"a", "A"}, {"b", "B"}, {"c", "C", true}};
    p.tally["a"] = {60, 2};
    const auto* s = feedback::choose(p, {}, dice);
    check(s && s->id == "b", "a statement that is clear is not asked any more, one switched off neither");
    check(!feedback::choose(p, {"b"}, dice), "one that was answered does not come again");
    p.tally["a"] = {10, 10};
    s = feedback::choose(p, {}, dice);
    check(s && s->id == "b", "the least known comes first");
  }

  ai::testHttp = []() -> std::unique_ptr<ai::Http> { return std::make_unique<FakeHttp>(); };
  TestHost host;
  host.dir = out + "/state";
  const int W = 1280, H = 800;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
  double now = 0;
  auto app = std::make_unique<AppCore>(host, 0, false);
  auto settle = [&](double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) { app->draw(surf->getCanvas(), W * 2, H * 2, 2, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
    }
  };
  auto shot = [&](const std::string& name) {
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPixmap pm;
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  auto until = [&](auto&& f) { for (int i = 0; i < 400 && !f(); ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); settle(0.05); } settle(0.1); return f(); };
  auto ptr = [&](PointerEvent::Kind k, SkPoint p, int clicks = 1) { PointerEvent e; e.kind = k; e.x = p.x(); e.y = p.y(); e.button = 0; e.clicks = clicks; app->pointer(e); settle(0.04); };
  auto click = [&](const View* v) { const SkRect r = v->winRect(); const SkPoint p{r.centerX(), r.centerY()}; ptr(PointerEvent::Move, p); ptr(PointerEvent::Down, p); ptr(PointerEvent::Up, p); settle(0.1); };
  auto key = [&](Key k, uint32_t mods = 0) { KeyEvent e; e.key = k; e.mods = mods; app->key(e); settle(0.05); };
  auto type = [&](const std::string& s) { for (char c : s) { if (c == '\n') { KeyEvent e; e.key = Key::Enter; app->key(e); } else { TextEvent e; e.utf8 = std::string(1, c); app->text(e); } } settle(0.1); };
  settle(0.2);
  check(app->newSong(""), "a song is open");
  settle(0.5);
  ui::Window& U = app->ui();
  ArrangeScreen* A = app->arrangement();
  auto& prefs = app->frame().prefs;
  auto win = [&]() -> View* { for (View* l : U.layers()) if (l->winId == "help.feedback") return l; return nullptr; };
  auto field = [&] { return static_cast<TextArea*>(U.focused()); };
  auto named = [&](const std::string& n) -> View* { return win() ? findIn(win(), [&](View* v) { return v != win() && v->describe() == n; }) : nullptr; };
  auto body = [&](size_t i) { return frame::Json::parse(asked()[i].body); };

  // ---- one press, and one can write
  View* b = A->findControl("top.feedback")->view;
  check(!b->winRect().isEmpty() && !b->hidden(), "the button stands in the top bar");
  click(b);
  settle(0.4);
  check(win() && U.focused() && U.focused()->typing(), "one press opens the window, the field is ready");
  if (!win()) return 1;
  check(win()->winRect().right() <= W && win()->winRect().left() >= 0 && win()->winRect().top() > b->winRect().bottom(), "it stands under its button");
  shot("open");
  check(asked().empty(), "nothing goes out by opening it");
  const size_t steps = A->song()->history().undoSteps().size();
  TextArea* T = field();
  type("Loops are great");
  check(T->value() == "Loops are great", "letters go into the field, not to the song's keys");
  type("\nbut the metronome is loud");
  check(T->value() == "Loops are great\nbut the metronome is loud", "Enter starts a new line, it does not send");
  check(asked().empty(), "still nothing is sent");

  // ---- the field of several lines
  key(Key::Up);
  key(Key::Home);
  check(T->caret() == 0, "Up and Home: the first line's start");
  key(Key::Down);
  key(Key::End);
  check(T->caret() == T->value().size(), "Down and End: the last line's end");
  key(Key::Left, kShift | kAlt);
  check(T->selected() == "loud", "Shift + Alt + Left takes a word");
  type("quiet");
  check(T->value().find("is quiet") != std::string::npos, "typing replaces what is selected");
  key(Key::Z, kPrimary);
  check(T->value().find("is loud") != std::string::npos && A->song()->history().undoSteps().size() == steps, "undo takes back words, never the song");
  key(Key::Z, kPrimary | kShift);
  check(T->value().find("is quiet") != std::string::npos, "and redo");
  host.clip = "One\r\nTwo\tthree \xC3\xA9\xF0\x9F\x8E\xB5";
  key(Key::A, kPrimary);
  key(Key::V, kPrimary);
  check(T->value() == "One\nTwothree \xC3\xA9\xF0\x9F\x8E\xB5", "pasted lines stay lines");
  key(Key::Backspace);
  check(T->value() == "One\nTwothree \xC3\xA9", "Backspace takes a whole sign");
  {
    const SkRect r = T->winRect();
    ptr(PointerEvent::Down, {r.left() + 14, r.top() + 14}, 2);
    ptr(PointerEvent::Up, {r.left() + 14, r.top() + 14}, 2);
    check(T->selected() == "One", "a double-click takes the word");
  }
  { TextEvent e; e.utf8 = "ni"; e.composing = true; app->text(e); settle(0.05); TextEvent f; f.utf8 = "\xE4\xBD\xA0"; app->text(f); settle(0.05); }
  check(T->value() == "\xE4\xBD\xA0\nTwothree \xC3\xA9", "an input method's text goes in");
  key(Key::A, kPrimary);
  std::string longText;
  for (int i = 0; i < 700; ++i) longText += "word" + std::to_string(i) + (i % 40 == 39 ? "\n" : " ");
  host.clip = longText;
  key(Key::V, kPrimary);
  check(T->value().size() == 4000 && T->scrolled() > 100, "4,000 signs are the most, the field scrolls to the caret");
  shot("long");
  { ScrollEvent e; const SkRect r = T->winRect(); e.x = r.centerX(); e.y = r.centerY(); e.dy = 100; app->scroll(e); settle(0.1); }
  check(T->scrolled() < 1, "the wheel scrolls it");
  key(Key::A, kPrimary);
  type("The metronome is too loud when I record vocals.");

  // ---- the words stay when it is closed, also over a restart
  settle(1);
  key(Key::Escape);
  settle(0.4);
  check(!win(), "Escape closes it");
  check(prefs.text("feedback.draft") == "The metronome is too loud when I record vocals.", "the words are kept");
  click(b);
  settle(0.4);
  check(win() && field()->value() == "The metronome is too loud when I record vocals.", "and are there again");
  click(b);
  settle(0.4);
  check(!win(), "a second press on the button closes it");
  click(b);
  settle(0.4);
  T = field();

  // ---- a topic, no connection, too many
  click(named("Recording"));
  check(static_cast<Button*>(named("Recording"))->on() && U.focused() == T, "one click picks a topic, the field keeps the keys");
  shot("written");
  answers(0);
  key(Key::Enter, kPrimary);
  check(until([&] { return asked().size() == 1 && named("No connection. Your words are kept."); }), "no connection: it says so");
  check(T->value() == "The metronome is too loud when I record vocals.", "and keeps the words");
  shot("no-connection");
  answers(429);
  click(named("Send"));
  check(until([&] { return asked().size() == 2 && named("Too many at once. Wait a minute and send again."); }), "the server's own words are shown");

  // ---- sent
  answers(200);
  { TextField* who = static_cast<TextField*>(findIn(win(), [](View* v) { return v->describe().rfind("Email or", 0) == 0; })); click(who); type("a@b.c"); }
  click(named("Send"));
  check(until([&] { return named("Thank you. It arrived.") != nullptr && asked().size() == 4; }), "Send: thank you");
  settle(0.3);
  shot("thanks");
  {
    const auto j = body(2);
    check(asked()[2].method == "POST" && asked()[2].url == feedback::server + "/api/answers", "it goes to the feedback page's server");
    check(j.get("text") == "The metronome is too loud when I record vocals." && j.get("area") == "record" && j.get("contact") == "a@b.c" && j.get("src") == "app", "the words, the topic, the contact, and that it came from the app");
    check(j.get("ver") == FN_DAW_VERSION && j.get("os").rfind("macOS 15.2, ", 0) == 0 && j.get("os").size() <= 60, "with version and system");
    check(j.o.size() == 6, "and nothing else");
    check(asked()[3].method == "GET", "only then the newest questions are read");
  }
  check(prefs.text("feedback.draft").empty(), "the sent words are not kept");

  // ---- one statement, one click
  check(named("Agree") && named("Disagree"), "a statement to agree with");
  click(named("Agree"));
  check(until([&] { return asked().size() == 5; }), "one click sends it");
  check(body(4).find("votes") && body(4).find("votes")->o.size() == 1 && body(4).find("votes")->o[0].second.str() == "y" && !body(4).find("text"), "the vote alone");
  check(until([&] { return named("A new statement.") != nullptr; }), "the next one is from the newest questions");
  click(named("Disagree"));
  check(until([&] { return !named("Agree"); }), "none left: the question goes");
  check(prefs.text("feedback.answered").find("n1") != std::string::npos, "what was answered is remembered");

  // ---- taken back
  click(named("Take it back"));
  check(until([&] { return named("Taken back. Nothing of it is kept.") != nullptr; }), "it can be taken back");
  check(asked().back().method == "DELETE" && asked().back().url == feedback::server + "/api/answers/11111111-2222-3333-4444-555555555555", "that one answer");
  click(named("Write another"));
  settle(0.3);
  check(U.focused() && U.focused()->typing() && named("New topic"), "another one, with the newest topics");

  // ---- without version and system
  View* tick = findIn(win(), [](View* v) { return v->describe().rfind("Fortuan ", 0) == 0; });
  check(tick != nullptr, "version and system are shown before they are sent");
  if (tick) click(tick->parent());
  type("Second");
  size_t n = asked().size();
  key(Key::Enter, kPrimary);
  check(until([&] { return asked().size() >= n + 1 && named("Thank you. It arrived."); }), "Cmd or Ctrl + Enter sends");
  check(!body(n).find("ver") && !body(n).find("os") && !body(n).find("area"), "without the tick neither goes along");
  key(Key::Escape);
  settle(0.3);

  // ---- what is open picks the topic; the other ways in
  A->toggleMixer();
  settle(0.5);
  feedback::Page built = feedback::builtInPage();
  prefs.reset("feedback.page");
  app->frame().cmds.run("help.report");
  settle(0.4);
  check(win() != nullptr, "Report a problem opens the same window");
  type("The fader sticks");
  n = asked().size();
  key(Key::Enter, kPrimary);
  check(until([&] { return asked().size() >= n + 1 && named("Thank you. It arrived."); }) && body(n).get("area") == "mixer", "with the Mixer open it is about the Mixer");
  key(Key::Escape);
  A->toggleMixer();
  settle(0.5);
  app->frame().cmds.run("assistant.report");
  settle(0.4);
  check(win() && field()->describe() == "Which answer was wrong, and why?", "an answer of the assistant has its own question");
  type("Wrong key");
  n = asked().size();
  key(Key::Enter, kPrimary);
  key(Key::Escape);  // closed while it is on its way
  check(until([&] { return asked().size() >= n + 1; }) && body(n).get("src") == "app-assistant", "and its own mark");
  settle(0.5);
  check(!win(), "closed while it is on its way: it stays closed");
  prefs.set("look.theme", frame::Json(std::string("light")));
  click(b);
  settle(0.5);
  shot("light");
  app->frame().shutdown();
  app.reset();
  ai::testHttp = nullptr;
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
