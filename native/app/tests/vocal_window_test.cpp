// Fortuan Native: the Vocal window (vocal/window.cpp), used by hand as a person does it: words typed, Play, a note picked and
// moved, ideas, rap, singers, dials, each with undo. A picture of every state goes to --out.
//   fortuan_native_vocal_window_test --out DIR [--theme ID]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "arrange/arrange.h"
#include "cmds/more_commands.h"
#include "core/app_core.h"
#include "core/ui/text_area.h"
#include "core/ui/win_tab.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "song/song.h"
#include "song/vocals.h"
#include "files/files.h"
#include "singer/keeper.h"
#include "singer/network.h"
#include "singer/sung_file.h"
#include "vocal/parts.h"
#include "vocal/window.h"

namespace fs = std::filesystem;
using namespace fn;
using ui::View;
namespace sv = fn::song::vocals;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  if (!ok) ++gFails;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

struct TestHost : Host {
  std::string clip, dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  std::string appPath() override { return ""; }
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
  double displayHz() override { return 60; }
};

struct Rig {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  int W = 1440, H = 900;
  View* win_ = nullptr;
  Rig(const std::string& o) : out(o) {
    host.dir = o + "/state";
    fs::remove_all(host.dir);
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 200, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
  }
  ui::Window& win() { return app->ui(); }
  song::Song& song() { return *app->arrangement()->song(); }
  void settle(double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) app->draw(surf->getCanvas(), W, H, 1, now);
    }
  }
  void resize(int w, int h) {
    W = w, H = h;
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    win().invalidateAll();
    settle(0.3);
  }
  // the window alone, as it stands on the screen
  void shot(const std::string& name) {
    app->draw(surf->getCanvas(), W, H, 1, now, true);
    SkIRect ir = win_->winRect().roundOut();
    if (!ir.intersect(SkIRect::MakeWH(W, H))) return;
    SkPixmap pm, part;
    surf->peekPixels(&pm);
    if (!pm.extractSubset(&part, ir)) return;
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPngEncoder::Encode(&f, part, {});
  }
  int clicks = 1;
  void ptr(PointerEvent::Kind k, SkPoint p, int button = 0) {
    PointerEvent e;
    e.kind = k;
    e.x = p.x(), e.y = p.y();
    e.button = button;
    e.clicks = clicks;
    app->pointer(e);
    settle(0.04);
  }
  void click(SkPoint p) { ptr(PointerEvent::Move, p), ptr(PointerEvent::Down, p), ptr(PointerEvent::Up, p); }
  void twice(SkPoint p) {
    click(p);
    clicks = 2;
    click(p);
    clicks = 1;
  }
  void drag(SkPoint a, SkPoint b) {
    ptr(PointerEvent::Move, a), ptr(PointerEvent::Down, a);
    for (int i = 1; i <= 4; ++i) ptr(PointerEvent::Move, {a.x() + (b.x() - a.x()) * (float)i / 4, a.y() + (b.y() - a.y()) * (float)i / 4});
    ptr(PointerEvent::Up, b);
  }
  void key(Key k) {
    KeyEvent e;
    e.key = k;
    app->key(e);
    e.down = false;
    app->key(e);
    settle(0.1);
  }
  void type(const std::string& t) {
    TextEvent e;
    e.utf8 = t;
    app->text(e);
    settle(0.05);
  }
};

View* find(View* v, const std::string& name) {
  if (v->hidden()) return nullptr;
  if (v->describe() == name) return v;
  for (auto& k : v->children())
    if (View* f = find(k.get(), name)) return f;
  return nullptr;
}
// a point of a view in window points
SkPoint at(View* v, float x, float y) {
  const SkRect r = v->winRect();
  return {r.left() + x * v->winScale(), r.top() + y * v->winScale()};
}
SkPoint mid(View* v) { return at(v, v->bounds().width() / 2, v->bounds().height() / 2); }
SkPoint mid(View* v, const SkRect& r) { return at(v, r.centerX(), r.centerY()); }
View* starts(View* v, const std::string& begin) {
  if (v->hidden()) return nullptr;
  if (v->describe().rfind(begin, 0) == 0) return v;
  for (auto& k : v->children())
    if (View* f = starts(k.get(), begin)) return f;
  return nullptr;
}

// a network that answers only when the test says so, with a tone as long as the line
struct StandIn {
  double seconds = 0;
  singer::Line line;
  std::string file;
  singer::Network::Done done;
  bool ready = false;
  void answer() {
    if (!done) return;
    files::Pcm a;
    a.sr = 24000;
    a.L.assign((size_t)std::llround(seconds * 24000), 0.f);
    for (size_t i = 0; i < a.L.size(); ++i) a.L[i] = (float)(.1 * std::sin(i * 2 * 3.14159265358979 * 200 / 24000));
    // its pitch: a slide from below into each note, a consonant without pitch, a swing on long ones; or the pitch it was given
    singer::Curve c = line.along;
    if (c.empty()) {
      c.assign((size_t)(seconds * 50 + 1e-6), 0);
      double t = 0;
      for (const singer::Syl& n : line.notes) {
        if (!n.word.empty())
          for (size_t f = (size_t)std::lround((t + .06) * 50); f < std::min(c.size(), (size_t)std::lround((t + n.sec) * 50)); ++f) {
            const double u = f * .02 - t;
            c[f] = (int)std::lround(n.pitch * 100 - 160 * std::exp(-u / .05) + 35 * std::clamp((u - .25) / .2, 0., 1.) * std::sin(u * 2 * 3.14159265358979 * 5.6));
          }
        t += n.sec;
      }
    }
    check(singer::writeSung(file, a.L, c), "the stand-in writes its file");
    ready = true;
  }
};
struct Stand : singer::Network {
  std::shared_ptr<StandIn> in;
  explicit Stand(std::shared_ptr<StandIn> i) : in(std::move(i)) {}
  std::string id() const override { return "stand-in"; }
  bool here() const override { return true; }
  bool fast() const override { return true; }
  std::string broken() const override { return {}; }
  void sing(const singer::Line& line, const std::string& file, Done done) override {
    in->line = line, in->seconds = line.seconds(), in->file = file, in->done = std::move(done), in->ready = false;
  }
  void stop() override {
    auto d = std::move(in->done);
    in->done = nullptr;
    if (d) d(false, "");
  }
  void rest() override { stop(); }
  void poll() override {
    if (!in->ready || !in->done) return;
    auto d = std::move(in->done);
    in->done = nullptr, in->ready = false;
    d(true, "");
  }
};
}  // namespace

int main(int argc, char** argv) {
  std::string out = "vocal-window-out", theme;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
    if (std::string(argv[i]) == "--theme") theme = argv[i + 1];
  }
  fs::create_directories(out);
  Rig R(out);
  if (!theme.empty()) R.win().setTheme(theme);
  R.app->newSong("beat");
  R.settle(1);
  if (!R.app->arrangement() || !R.app->arrangement()->song()) {
    check(false, "the app has a song");
    return 1;
  }

  {  // chords to sing over: A minor, F, C, G, a bar each
    const int pad = cmds::addInstrumentTrack(*R.app, "sub");
    check(pad >= 0, "a pad for the chords");
    if (pad >= 0) {
      const std::string id = R.song().addMidiClip(pad, 0, 16);
      std::vector<song::Song::ENote> ns;
      static const int kChords[4][3] = {{57, 60, 64}, {53, 57, 60}, {48, 52, 55}, {55, 59, 62}};
      for (int b = 0; b < 4; ++b)
        for (int p : kChords[b]) {
          song::Song::ENote e;
          e.s = b * 4, e.l = 4, e.p = p;
          ns.push_back(e);
        }
      R.song().setClipNotes(id, ns, false);
      R.app->arrangement()->selectTrack(0);
      R.app->arrangement()->edited(true);
      R.settle(0.3);
    }
  }
  const size_t tracks = R.song().tracks.size();
  R.win_ = vocal::open(*R.app);
  R.settle(0.5);
  check(R.win_ && R.song().tracks.size() == tracks, "the window opens and changes nothing by itself");
  View* w = R.win_;
  if (!w) return 1;
  auto part = [&](const std::string& n) { return find(w, n); };
  auto press = [&](const std::string& n) {
    View* b = part(n);
    check(b != nullptr, "there is \"" + n + "\"");
    if (b) R.click(mid(b)), R.settle(0.3);
  };
  auto* box = static_cast<ui::TextArea*>(part("Type words, one line each phrase"));
  auto* roll = static_cast<vocal::Roll*>(part("Melody grid"));
  auto* chips = static_cast<vocal::Chips*>(part("Words as sung"));
  auto* faces = static_cast<vocal::Faces*>(part("Singers to pick"));
  auto* stage = static_cast<vocal::Stage*>(part("Stage of singers"));
  check(box && roll && chips && faces && stage, "all four steps are there");
  if (!(box && roll && chips && faces && stage)) return 1;
  R.shot("1-empty");

  // ---- type words: the track, the clip and the melody are made
  R.click(mid(box));
  R.type("Stay with me until the morning light");
  R.key(Key::Enter);
  R.type("I can hear you breathing in the night");
  R.settle(1);
  auto vocal = [&]() -> int {
    for (int i = 0; i < (int)R.song().tracks.size(); ++i)
      if (R.song().value().get("tracks").at((size_t)i).get("inst").get("preset").str() == "thrt") return i;
    return -1;
  };
  check(vocal() >= 0, "a Vocal track is there");
  if (vocal() < 0) return 1;
  auto clipId = [&] { return R.song().tracks[(size_t)vocal()].clips.empty() ? std::string() : R.song().tracks[(size_t)vocal()].clips[0].id; };
  auto clip = [&] { return R.song().clipValue(clipId()); };
  check(sv::wordsOf(clip()).text == "Stay with me until the morning light\nI can hear you breathing in the night", "the words are in the song");
  check(clip().get("notes").size() == 18, "a note for each of the 18 syllables, not " + std::to_string(clip().get("notes").size()));
  R.shot("2-words");

  // ---- play: hear them sung
  press("Play");
  R.settle(1.5);
  check(R.app->arrangement()->playing(), "Play plays");
  R.shot("3-playing");
  press("Stop");
  check(!R.app->arrangement()->playing(), "Stop stops");

  // ---- a singer
  R.click(mid(faces, faces->card(2)));
  R.settle(0.3);
  check(sv::person(R.song().value().get("tracks").at((size_t)vocal())) == "sol", "a click on a face picks the singer");

  // ---- a note: picked, moved, stretched, slid, split, deleted, each undone in one step
  R.click(mid(roll, roll->noteRect(2)));
  R.settle(0.3);
  R.shot("4-note-picked");
  auto note = [&](int i, const char* k) { return clip().get("notes").at((size_t)i).get(k).num(); };
  {
    const double was = note(2, "p");
    const SkRect r = roll->noteRect(2);
    R.drag(mid(roll, r), at(roll, r.centerX(), r.centerY() - 30));
    R.settle(0.2);
    check(note(2, "p") > was, "a drag moves a note up");
    R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.2);
    check(note(2, "p") == was, "one undo puts it back");
  }
  R.click(mid(roll, roll->noteRect(2)));
  {
    const SkPoint h = roll->handleAt(2, false);
    R.drag(at(roll, h.x(), h.y()), at(roll, h.x(), h.y() - 14));
    check(sv::wordAt(clip(), 2).slideSet, "the left dot sets the slide in");
  }
  {
    const size_t n = clip().get("notes").size();
    press("Split");
    check(clip().get("notes").size() == n + 1, "Split cuts the picked note in two");
    press("Delete");
    check(clip().get("notes").size() == n, "Delete takes a note away");
  }
  R.twice(mid(roll, roll->noteRect(0)));
  check(roll->wordField() != nullptr, "a double-click on a note opens its word");
  if (roll->wordField()) {
    R.type("Go");
    R.key(Key::Enter);
    R.settle(0.5);
    check(sv::wordsOf(clip()).text.rfind("Go with", 0) == 0, "the word changes, in the text too: " + sv::wordsOf(clip()).text.substr(0, 12));
    check(box->value() == sv::wordsOf(clip()).text, "the box says the same");
  }

  // ---- words and rhymes
  {
    const SkRect r = chips->takeRect(0);
    R.click(mid(chips, r));
    check(!sv::wordsOf(clip()).takes.empty() && sv::wordsOf(clip()).takes[0] == 1, "Take sings the line another way");
    R.click(mid(chips, chips->wordRect(0, 6)));
    R.settle(0.3);
    check(!chips->rhymes().empty(), "a click on a word shows rhymes");
    R.shot("5-rhymes");
    if (!chips->rhymes().empty()) {
      const std::string to = chips->rhymes()[0];
      R.click(mid(chips, chips->rhymeRect(0)));
      R.settle(0.3);
      check(sv::wordsOf(clip()).text.find(to + "\n") != std::string::npos, "a rhyme takes the word's place: " + to);
    }
  }

  // ---- ideas
  press("Need an idea?");
  auto* ideas = static_cast<vocal::Ideas*>(part("Melody ideas"));
  check(ideas != nullptr, "the ideas show");
  if (ideas) {
    R.ptr(PointerEvent::Move, mid(ideas, ideas->card(1)));
    R.settle(0.2);
    R.shot("6-ideas");
    const size_t n = clip().get("notes").size();
    double before = 0, after = 0;
    for (size_t i = 0; i < n; ++i) before = before * 1.01 + note((int)i, "p") + note((int)i, "s");
    R.click(mid(ideas, ideas->card(1)));
    R.settle(0.3);
    for (size_t i = 0; i < clip().get("notes").size(); ++i) after = after * 1.01 + note((int)i, "p") + note((int)i, "s");
    check(std::fabs(before - after) > 1e-6, "a click writes the idea");
  }
  press("Hide ideas");

  // ---- singers
  press("Pop chorus");
  auto crew = [&] { return sv::crew(R.song().value().get("tracks").at((size_t)vocal())); };
  check(crew().size() == 6, "Pop chorus: six singers");
  press("+ Octave");
  check(crew().size() == 7, "+ Octave adds one");
  {
    const vocal::Singer s = crew()[1];
    const SkPoint p = stage->place(s);
    R.drag(at(stage, p.x(), p.y()), at(stage, p.x() + 60, p.y() - 10));
    check(crew()[1].x > s.x + .05, "a drag places a singer");
    R.twice(at(stage, stage->place(crew()[1]).x(), stage->place(crew()[1]).y()));
    R.settle(0.3);
    check(crew().size() == 6, "a double-click takes a singer away");
  }

  // ---- dials
  {
    std::vector<View*> dials;
    std::function<void(View*)> all = [&](View* v) {
      if (v->describe() == "dial" && !v->hidden()) dials.push_back(v);
      for (auto& k : v->children()) all(k.get());
    };
    all(w);
    check(dials.size() == 7, "seven dials");
    auto inst = [&](const char* k) {
      const fm::Value v = R.song().value().get("tracks").at((size_t)vocal()).get("inst").get(k);
      return v.isNum() ? v.num() : -1.0;
    };
    if (dials.size() == 7) {
      static const char* const kKey[6] = {"human", "press", "breath", "vtune", "vair", "space"};
      for (int i = 0; i < 6; ++i) {
        const double was = inst(kKey[i]);
        const SkPoint p = at(dials[(size_t)i], dials[(size_t)i]->bounds().width() / 2, 24);
        R.drag(p, {p.x(), p.y() - 60});
        check(inst(kKey[i]) > std::max(0.0, was), std::string("the dial turns ") + kKey[i]);
      }
      const SkPoint p = at(dials[6], dials[6]->bounds().width() / 2, 24);
      R.drag(p, {p.x(), p.y() - 50});
      const fm::Value F = R.song().value().get("tracks").at((size_t)vocal()).get("fx");
      check(F.size() == 1 && F.at(0).get("type").str() == "delay" && F.at(0).get("p").get("mix").num() > 0, "Echo puts an echo on the track");
      R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.2);
      check(R.song().value().get("tracks").at((size_t)vocal()).get("fx").size() == 0, "one undo takes it off again");
    }
  }
  R.shot("7-sound");

  // ---- rap
  press("Rap");
  check(sv::wordsOf(clip()).rap, "Rap");
  R.shot("8-rap");
  press("Need an idea?");
  R.shot("9-rap-ideas");
  press("Hide ideas");
  press("Sing");
  check(!sv::wordsOf(clip()).rap, "and Sing again");

  // ---- the real voice: its download is offered; the old voice is the Robot effect, a card of its own
  {
    auto alg = [&] { return sv::algorithm(R.song().value().get("tracks").at((size_t)vocal())); };
    auto shown = [&](const std::string& n) { return part(n) != nullptr; };
    check(shown("Get real voice") && shown("Real singer"), "with no network there, the Voice step offers its download");
    press("Play");
    R.settle(0.2);
    check(shown("Offer, pointed at"), "Play points at the download");
    R.shot("16-point");
    press("Stop");
    R.settle(1.5);
    check(!shown("Offer, pointed at"), "and the pointing ends");
    check(!shown("Quick sketch") && !shown("Sketch sings until then"), "no sketch wording");
    R.click(mid(faces, faces->card(6)));
    R.settle(0.4);
    check(alg() == "sketch", "the card after the singers picks the Robot effect");
    check(!shown("Get real voice") && !shown("Real singer"), "with the Robot there is nothing to get, and no network to pick");
    R.shot("13-robot");
    R.click(mid(faces, faces->card(2)));
    R.settle(0.4);
    check(alg() == sv::algorithms()[0].id && sv::person(R.song().value().get("tracks").at((size_t)vocal())) == "sol", "a click on a singer is the real voice again");
    R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.4);
    check(alg() == "sketch", "one undo is the Robot again");
    R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.4);
    check(alg() == sv::algorithms()[0].id, "and one more the real voice");
  }

  // ---- the real singer at work, with a stand-in network: a line never sung is silent and marked, an edited one is renewed
  {
    auto net = std::make_shared<StandIn>();
    R.app->dropSinger();
    R.app->wireSinger(std::make_unique<Stand>(net));
    R.app->arrangement()->soundChanged(true);
    R.settle(1.5);
    auto says = [&](const std::string& begin) { return starts(w, begin) != nullptr; };
    check(!part("Get real voice") && says("Singing "), "a line never sung shows as being sung");
    R.shot("14-first");
    for (int i = 0; i < 40 && (net->done || says("Singing ")); ++i) net->answer(), R.settle(0.5);
    check(!says("Singing ") && !says("Renewing"), "all lines are there, and nothing is said");
    R.shot("17-sung-line");
    {  // the pitch by hand: drawn, a dot, and back to what was sung
      const std::string before = fm::json::toText(clip());
      press("Draw pitch");
      const SkRect a = roll->noteRect(1), b = roll->noteRect(3);
      const SkPoint from = at(roll, a.centerX(), a.centerY() - 12), to = at(roll, b.centerX(), b.centerY() - 26);
      R.ptr(PointerEvent::Move, from), R.ptr(PointerEvent::Down, from);
      for (int i = 1; i <= 12; ++i) R.ptr(PointerEvent::Move, {from.x() + (to.x() - from.x()) * (float)i / 12, from.y() + (to.y() - from.y()) * (float)i / 12 + 8 * std::sin((float)i)});
      R.shot("18-drawing");
      R.ptr(PointerEvent::Up, to);
      R.settle(0.3);
      check(sv::changed(clip(), 1) && sv::changed(clip(), 2) && sv::changed(clip(), 3) && !sv::changed(clip(), 4), "a stroke changes the notes under it, and no other");
      check(note(1, "s") == R.song().clipValue(clipId()).get("notes").at(1).get("s").num(), "and moves none");
      check(says("Renewing "), "the line is sung again");
      for (int i = 0; i < 20 && (net->done || says("Renewing")); ++i) net->answer(), R.settle(0.5);
      check(!net->line.along.empty(), "along the drawn pitch");
      R.shot("19-drawn");
      R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.5);
      check(fm::json::toText(clip()) == before && !says("Renewing"), "one undo takes the stroke away, and the line as sung is back at once");
      press("Draw pitch");
      R.click(mid(roll, roll->noteRect(2)));
      const SkPoint h = roll->handleAt(2, false);
      R.drag(at(roll, h.x(), h.y()), at(roll, h.x(), h.y() - 14));
      check(sv::changed(clip(), 2), "a dot changes the picked note");
      R.settle(0.5);
      press("As sung");
      check(!sv::changed(clip(), 2), "As sung gives it back to the singer");
      for (int i = 0; i < 20 && (net->done || says("Renewing")); ++i) net->answer(), R.settle(0.5);
    }
    const SkPoint p = mid(roll, roll->noteRect(2));
    R.ptr(PointerEvent::Move, p), R.ptr(PointerEvent::Down, p), R.ptr(PointerEvent::Move, {p.x(), p.y() - 30}), R.ptr(PointerEvent::Up, {p.x(), p.y() - 30});
    R.settle(1.5);
    check(says("Renewing "), "an edited line is renewed, its last version heard");
    R.shot("15-renewing");
    R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.4);
    R.app->dropSinger();
    R.app->wireSinger();
    R.app->arrangement()->soundChanged(true);
    R.settle(0.5);
  }

  // ---- Clear
  press("Clear");
  check(clip().get("notes").size() == 0 && !sv::wordsOf(clip()).text.empty(), "Clear takes notes, words stay");
  R.shot("10-cleared");
  R.twice(at(roll, roll->pointAt(2, 69).x(), roll->pointAt(2, 69).y()));
  R.settle(0.3);
  check(clip().get("notes").size() == 1, "a double-click writes a note");
  R.song().undo(), R.song().undo(), R.app->arrangement()->edited(true), R.settle(0.2);

  // ---- a long text, a small window
  R.click(at(box, box->bounds().width() - 6, box->bounds().height() - 6));
  for (int i = 0; i < 8; ++i) {
    R.key(Key::Enter);
    R.type("and every single little word I could not say before is singing now");
  }
  R.settle(1);
  R.shot("11-long");
  R.resize(1000, 640);
  R.shot("12-small");
  R.resize(1440, 900);

  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
