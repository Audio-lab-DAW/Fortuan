// Fortuan Native: one song, several people (docs/native-ui/together.md): the rules, damaged folders, a thousand random steps with
// a sync program between three people, and the whole app on two computers.
//   fortuan_native_together_test --out DIR [--rounds N] [--seeds N]      (exit 0 = every check passed)
#include <cmath>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "files/files.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "rest/rest_util.h"
#include "song/engine.h"
#include "together/together.h"
#include "together_rules.h"

using namespace fn;
using rules::check;
using rules::slurp;
using rules::u8;
namespace fs = std::filesystem;
using together::Sign;
using together::Together;

namespace {
std::string str(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }

struct TestHost : Host {
  std::string dir, folder;
  int frames = 0;
  bool quitted = false;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override { ++frames; }
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return ""; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void openFolderDialog(std::function<void(std::string)> done) override { done(folder); }
  bool openUrl(const std::string&) override { return true; }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override { quitted = true; }
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

template <class F>
ui::View* findIn(ui::View* v, F&& f) {
  if (v->hidden()) return nullptr;
  if (f(v)) return v;
  for (auto& k : v->children()) if (ui::View* r = findIn(k.get(), f)) return r;
  return nullptr;
}

constexpr int W = 1280, H = 800;

// one computer with the app. Only one runs at a time, as the app expects
struct Desk {
  std::string out, name, songs, drop;
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
  double now = 0;
  int renders = 0;
  bool fake = true;  // finished sounds without the engine

  Desk(const std::string& o, const std::string& n) : out(o), name(n), songs(o + "/" + n + "/Songs"), drop(o + "/" + n + "/Drop") {
    host.dir = o + "/" + n + "/state";
    host.folder = drop;
    for (auto& d : {songs, drop, host.dir}) fs::create_directories(u8(d));
  }
  void start() {
    app = std::make_unique<AppCore>(host, 0, false);
    settle(0.2);
    app->frame().prefs.set("project.folder", frame::Json(songs));
    if (T()->myName() != name) T()->setName(name);
    if (fake) T()->render = [this](const std::vector<std::string>& ids, std::function<void(bool, Together::Sounds)> got) {
      Together::Sounds s;
      for (auto& id : ids) { s.push_back({id, "finished " + id + " by " + name}); ++renders; }
      got(true, std::move(s));
    };
  }
  void stop() { app.reset(); }
  Together* T() { return app->togetherIf(); }
  ui::ArrangeScreen* A() { return app->arrangement(); }
  song::Song* S() { return A()->song(); }
  void settle(double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) { app->draw(surf->getCanvas(), W * 2, H * 2, 2, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
    }
  }
  void done() { T()->finish(); settle(0.2); T()->finish(); settle(0.1); }
  void look() { T()->look(true); done(); }
  void open(const std::string& p) { check(app->openSong(p), name + " opens the song"); done(); }
  void shot(const std::string& n) {
    settle(0.6);
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now, true);
    SkFILEWStream f((out + "/" + n + ".png").c_str());
    SkPixmap pm;
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  }
  void ptr(PointerEvent::Kind k, SkPoint p) { PointerEvent e; e.kind = k; e.x = p.x(); e.y = p.y(); e.button = 0; e.clicks = 1; app->pointer(e); settle(0.04); }
  void clickAt(SkPoint p) { ptr(PointerEvent::Move, p); ptr(PointerEvent::Down, p); ptr(PointerEvent::Up, p); settle(0.1); }
  ui::View* named(const std::string& n) {
    ui::View* w = rest::findSheet("together");
    for (ui::View* l : app->ui().layers()) if (l != w) if (ui::View* v = findIn(l, [&](ui::View* x) { return x->describe() == n; })) return v;
    return w ? findIn(w, [&](ui::View* v) { return v->describe() == n; }) : nullptr;
  }
  void press(ui::View* v) { if (v) { const SkRect r = v->winRect(); clickAt({r.centerX(), r.centerY()}); } settle(0.2); }
  void press(const std::string& n) { ui::View* v = named(n); check(v != nullptr, name + " finds: " + n); press(v); }
  ui::View* inRow(const std::string& track, const std::string& button) {  // a row of the window
    ui::View* v = named(track);
    while (v && !findIn(v, [&](ui::View* x) { return x->describe() == button; })) { v = v->parent(); if (v && v->describe() == "Together") return nullptr; }
    return v ? findIn(v, [&](ui::View* x) { return x->describe() == button; }) : nullptr;
  }
  int track(const std::string& n) { for (size_t i = 0; i < S()->tracks.size(); ++i) if (S()->tracks[i].name == n) return (int)i; return -1; }
  std::string id(const std::string& n) { const int i = track(n); return i < 0 ? "" : S()->tracks[(size_t)i].id; }
  double vol(const std::string& n) { const int i = track(n); return i < 0 ? -1 : S()->trackValue(i).get("vol").num(); }
  void setVol(const std::string& n, double v) { S()->setTrackValue(track(n), "vol", v, false); A()->edited(true); settle(0.1); }
  bool holds(const std::string& n) { return T()->state()->holds(n == "song" ? n : id(n)); }
  int versions(const std::string& kind) { int n = 0; for (auto& v : app->frame().timeMachine.list()) n += v.kind == kind; return n; }
  void send() { T()->send(); done(); }
};
void sync(Desk& from, Desk& to) { rules::sync(from.drop, to.drop); }
std::vector<float> tone(double hz, size_t n) { std::vector<float> v(n); for (size_t i = 0; i < n; ++i) v[i] = 0.4f * (float)std::sin(2 * 3.14159265 * hz * (double)i / 48000); return v; }
size_t filesIn(const std::string& d) { size_t n = 0; for (auto& e : fs::recursive_directory_iterator(u8(d))) n += e.is_regular_file(); return n; }

void theApp(const std::string& out) {
  std::printf("---- the app on two computers\n");
  Desk ana(out, "Ana"), ben(out, "Ben");
  // ---------------- Ana starts
  ana.start();
  ana.app->newSong("");
  ana.settle(0.3);
  {
    song::Song* s = ana.S();
    std::string err;
    const auto a = tone(220, 48000), b = tone(330, 48000);
    const std::string x = s->addAudio(a, a, 48000, err), y = s->addAudio(b, b, 48000, err);
    s->addAudioTrack((int)s->tracks.size() - 1, "Bass", x, 0, "Bass take", "Add track");
    s->addAudioTrack((int)s->tracks.size() - 1, "Guitar", y, 4, "Guitar take", "Add track");
    s->setSongKey("bpm", fm::Value::num(96), "Tempo");
    ana.A()->edited(true);
    check(s->save(ana.songs + "/Tide.421", err), "Ana saves a song " + err);
    s->name = "Tide";
  }
  check(!ana.T()->on() && ana.A()->tabMatesBox(0).isEmpty() && !fs::exists(u8(ana.host.dir + "/together.json")), "a song of one person: no sign, nothing kept");
  ana.app->frame().cmds.run("together.open");
  ana.settle(0.4);
  check(ana.named("Choose folder…") && ana.named("Join…"), "the window offers a folder");
  ana.shot("1-start");
  ana.press("Choose folder…");
  ana.done();
  const std::string box = ana.drop + "/Tide Together";
  check(ana.T()->on() && ana.T()->folder() == box && fs::exists(u8(box + "/Fortuan/together.json")) && fs::exists(u8(box + "/Read Me.txt")), "the folder is made");
  check(ana.T()->sign() == Sign::InPlace && !ana.A()->tabMatesBox(ana.app->tab()).isEmpty(), "everything is sent, the tab shows two people");
  check(ana.holds("Bass") && ana.holds("Guitar") && ana.holds("song"), "Ana has every track");
  check(ana.renders >= 2, "with a finished sound of the audio tracks");
  ana.shot("2-ana-alone");
  const std::string anaSong = ana.S()->path;
  {
    const size_t n = filesIn(ana.drop);
    ana.send();
    check(filesIn(ana.drop) == n && ana.renders < 6, "Send again: nothing new, nothing rendered");
  }
  ana.stop();
  sync(ana, ben);

  // ---------------- Ben joins
  ben.start();
  ben.settle(0.2);
  ben.app->frame().cmds.run("together.open");
  ben.settle(0.4);
  ben.press("Join…");
  ben.done();
  check(ben.T()->on() && ben.S() && ben.S()->name == "Tide" && ben.track("Bass") >= 0 && std::fabs(ben.S()->bpm - 96) < 1e-9, "Ben joins: the song is there");
  if (!ben.T()->on()) return;
  check(ben.S()->audio.size() == 2 && !ben.S()->soundBytes(ben.S()->audio.begin()->first).empty(), "with its recordings");
  check(!ben.holds("Bass") && !ben.holds("song") && ben.A()->holderOf(ben.id("Bass")) == "Ana", "Ana has everything, the track header says so");
  check(ben.T()->sign() == Sign::InPlace, "and there is nothing to send");
  const std::string benSong = ben.S()->path;
  if (!rest::findSheet("together")) { ben.app->frame().cmds.run("together.open"); ben.settle(0.3); }
  ben.shot("3-ben-joined");

  // ---- the guard
  const double was = ben.vol("Bass");
  const fm::Value before = ben.S()->value();
  ben.setVol("Bass", 0.33);
  check(ben.vol("Bass") == was && ben.S()->value().sameNode(before), "an edit on Ana's track doesn't go in");
  check(ben.T()->refusal(ben.id("Bass")) == "Ana has Bass. Ask for it", "and Ben hears whose it is: " + ben.T()->refusal(ben.id("Bass")));
  for (int i = 0; i < 20; ++i) ben.S()->setTrackValue(ben.track("Bass"), "vol", 0.2 + i * 0.01, true);  // a drag
  ben.settle(0.2);
  check(ben.vol("Bass") == was && ben.S()->tracks[(size_t)ben.track("Bass")].vol == ben.S()->trackValue(ben.track("Bass")).get("vol").num(), "a drag neither");
  ben.S()->setSongKey("bpm", fm::Value::num(140), "Tempo");
  ben.A()->edited(true);
  check(std::fabs(ben.S()->bpm - 96) < 1e-9, "nor the tempo");
  ben.S()->deleteTrack(ben.track("Bass"));
  ben.A()->edited(true);
  check(ben.track("Bass") >= 0, "nor deleting it");
  ben.S()->setTrackFlag(ben.track("Bass"), "solo", true);
  ben.A()->edited(true);
  check(ben.S()->tracks[(size_t)ben.track("Bass")].solo, "solo is everybody's own");
  ben.S()->setTrackFlag(ben.track("Bass"), "solo", false);
  check(!ben.app->fileServices().mayRecord(ben.id("Bass")), "no recording can start on it");

  {
    bool asks = false;
    for (auto& i : ben.A()->trackMenuFill(ben.track("Bass"), 0, true, {300, 300}).top) asks |= i.label == "Ask Ana for it";
    check(asks, "the track's menu offers to ask");
  }

  // ---- a track of his own, and asking
  {
    std::string err;
    const auto v = tone(440, 48000);
    ben.S()->addAudioTrack((int)ben.S()->tracks.size() - 1, "Voice", ben.S()->addAudio(v, v, 48000, err), 0, "Voice take", "Add track");
    ben.A()->edited(true);
  }
  ben.look();
  check(ben.T()->sign() == Sign::NotSent && ben.T()->unsent().size() == 1, "Ben's new track is not sent: " + ben.T()->signText());
  ben.settle(0.2);
  ben.press(ben.inRow("Bass", "Ask"));
  ben.done();
  check(ben.inRow("Bass", "Asked") != nullptr, "Ben asks for Bass");
  ben.shot("4-ben-asked");
  ben.press("Send");
  ben.done();
  check(ben.T()->sign() == Sign::InPlace && ben.holds("Voice"), "and sends his track");
  const std::string voice = ben.S()->audio.size() == 3 ? "ok" : "";
  ben.stop();
  sync(ben, ana);

  // ---------------- Ana takes it in
  ana.start();
  ana.open(anaSong);
  check(ana.track("Voice") >= 0 && ana.S()->audio.size() == 3 && !voice.empty(), "Ana gets the new track with its sound");
  check(ana.A()->holderOf(ana.id("Voice")) == "Ben" && ana.versions("before") == 1, "it is Ben's, and Time Machine has the song as it was");
  check(ana.T()->state()->asking(ana.id("Bass")).size() == 1, "and hears that Ben asks");
  ana.app->frame().cmds.run("together.open");
  ana.settle(0.4);
  ana.shot("5-ana-asked");
  ana.setVol("Bass", 0.5);
  ana.press(ana.inRow("Bass", "Give"));
  check(ana.named("Send and give") != nullptr, "Give with changes that are not sent asks");
  ana.shot("6-give-asks");
  ana.press("Send and give");
  ana.done();
  check(!ana.holds("Bass") && ana.A()->holderOf(ana.id("Bass")) == "Ben" && ana.T()->sign() == Sign::InPlace, "Ben has Bass now");
  ana.setVol("Bass", 0.9);
  check(ana.vol("Bass") == 0.5, "so Ana can't change it any more");
  const int undos = ana.renders;
  // undo of an edit that is not hers any more
  ana.S()->undo();
  ana.A()->edited(true);
  check(ana.vol("Bass") == 0.5, "not by Undo either");
  check(undos == ana.renders, "(nothing rendered for that)");
  ana.stop();
  sync(ana, ben);

  ben.start();
  ben.open(benSong);
  check(ben.holds("Bass") && ben.vol("Bass") == 0.5 && ben.A()->holderOf(ben.id("Bass")).empty(), "Ben has Bass, with Ana's last change");
  ben.setVol("Bass", 0.7);
  check(ben.vol("Bass") == 0.7, "and can change it");
  // closing asks
  ben.host.quitted = false;
  ben.app->closeAsked();
  ben.settle(0.3);
  check(ben.named("Don't send") != nullptr && !ben.host.quitted, "Quit asks: Send changes first?");
  ben.shot("7-quit-asks");
  ben.press("Send");
  ben.done();
  ben.settle(0.5);
  check(ben.host.quitted, "and closes after it");
  ben.stop();
  sync(ben, ana);

  // ---------------- while Ana plays
  ana.start();
  ana.fake = true;
  {
    // the change arrives while the song plays
    std::string was = out + "/later";
    fs::rename(u8(box + "/Fortuan/people"), u8(was));
    ana.open(anaSong);
    ana.A()->play(0);
    ana.settle(0.2);
    std::error_code ec;
    fs::remove_all(u8(box + "/Fortuan/people"), ec);
    fs::rename(u8(was), u8(box + "/Fortuan/people"));
    if (ana.A()->playing()) {
      ana.look();
      check(ana.vol("Bass") == 0.5 && ana.T()->sign() == Sign::New, "while it plays, news wait: " + ana.T()->signText());
      ana.shot("8-news");
      const SkRect r = ana.A()->tabMatesBox(ana.app->tab());
      ana.clickAt({r.centerX(), r.centerY()});
      ana.done();
      check(ana.vol("Bass") == 0.7 && ana.A()->playing(), "a click on the sign takes them, and the song plays on");
      ana.A()->stop();
    } else {
      ana.look();
    }
    check(ana.vol("Bass") == 0.7, "Ana has Ben's change");
  }
  // idle: no frame, no job
  {
    if (ui::View* w = rest::findSheet("together")) static_cast<rest::Sheet*>(w)->close();
    ana.settle(12);  // the notices are gone
    ana.host.frames = 0;
    int drawn = 0;
    for (int i = 0; i < 300; ++i) { ana.now += 1 / 60.0; if (ana.app->needsFrame(ana.now)) { ++drawn; ana.app->draw(ana.surf->getCanvas(), W * 2, H * 2, 2, ana.now); } }
    check(drawn == 0 && !ana.T()->runs(), "five idle seconds: no frame and no look (" + std::to_string(drawn) + ")");
  }
  // Save as: the new file goes on; the old one is a copy
  {
    const std::string next = str(u8(ana.songs) / u8("Tide 2.421"));
    std::string err;
    check(ana.S()->save(next, err), "Save as " + err);
    ana.done();
    check(ana.T()->on(), "the new file goes on");
    ana.open(anaSong);
    check(!ana.T()->on() && ana.T()->copy(), "the old one is a copy and goes alone");
    ana.app->frame().cmds.run("together.open");
    ana.settle(0.3);
    ana.shot("9-copy");
    ana.press("Use this file");
    ana.done();
    check(ana.T()->on() && ana.track("Voice") >= 0 && ana.vol("Bass") == 0.7, "until it takes the place, with what is new laid in");
  }
  // both change the same track: Ben seized it while Ana was away
  ana.setVol("Guitar", 0.61);
  ana.look();
  ana.A()->save();
  ana.done();
  ana.stop();
  sync(ana, ben);
  ben.start();
  ben.open(benSong);
  const std::string g = ben.id("Guitar");
  ben.T()->ask(g);
  ben.done();
  ben.T()->seize(g);
  ben.done();
  check(ben.holds("Guitar"), "Ben takes Guitar anyway");
  ben.setVol("Guitar", 0.22);
  ben.send();
  ben.stop();
  sync(ben, ana);
  ana.start();
  const int kept = ana.versions("before");
  ana.open(anaSong);
  check(ana.vol("Guitar") == 0.22 && ana.versions("before") == kept + 1, "both changed Guitar: its holder's counts, Ana's is in Time Machine");
  check(ana.T()->state()->offers.count(ana.id("Guitar")) == 1, "and stays in the folder as an offer");
  {
    bool there = false;
    for (auto& v : ana.app->frame().timeMachine.list()) if (std::string d; v.kind == "before" && ana.app->frame().timeMachine.read(v.id, &d)) there |= d.find("0.61") != std::string::npos;
    check(there, "with her change in it");
  }
  // a crash: the file is older than the notes
  {
    const std::string older = slurp(u8(anaSong));
    ana.stop();
    sync(ana, ben);
    ben.start();
    ben.open(benSong);
    ben.setVol("Voice", 0.44);
    ben.send();
    ben.stop();
    sync(ben, ana);
    ana.start();
    ana.open(anaSong);
    check(ana.vol("Voice") == 0.44, "a change of Voice comes");
    ana.stop();
    rules::spit(u8(anaSong), older);
    ana.start();
    ana.open(anaSong);
    check(ana.vol("Voice") == 0.44 && ana.T()->sign() == Sign::InPlace, "an older file of the song gets it again");
  }
  // the folder is away
  {
    ana.setVol("Voice", 0.1);
    fs::rename(u8(ana.drop), u8(ana.drop + " off"));
    ana.look();
    check(ana.T()->trouble() && !ana.T()->line().empty() && ana.T()->on(), "the folder is gone: " + ana.T()->line());
    ana.S()->setSongKey("bpm", fm::Value::num(97), "Tempo");
    ana.A()->edited(true);
    check(std::fabs(ana.S()->bpm - 97) < 1e-9, "work goes on");
    ana.send();
    check(!ana.T()->busy() && ana.T()->sign() == Sign::NotSent, "Send says so, nothing is lost");
    fs::rename(u8(ana.drop + " off"), u8(ana.drop));
    ana.send();
    check(!ana.T()->trouble() && ana.T()->sign() == Sign::InPlace, "it is back: sent");
  }
  // the notes are gone (another settings folder): the song is joined again and is no second one
  ana.stop();
  fs::remove(u8(ana.host.dir + "/together.json"));
  ana.start();
  ana.open(anaSong);
  check(!ana.T()->on() && ana.T()->copy(), "without its notes the song is a copy");
  ana.host.folder = box;
  ana.app->frame().cmds.run("together.open");
  ana.settle(0.3);
  ana.press("Join…");
  ana.done();
  ana.shot("9b-same-name");
  ana.press("Yes");
  ana.done();
  check(ana.T()->on() && ana.S()->path == anaSong && std::fabs(ana.S()->bpm - 97) < 1e-9 && ana.holds("song"), "Join finds it again: still Ana, still hers");
  ana.T()->leave();
  ana.done();
  check(!ana.T()->on() && ana.track("Bass") >= 0 && !ana.S()->value().get("tog").isObj(), "Leave: her copy stays, without the folder");
  ana.stop();
  sync(ana, ben);
  ben.start();
  ben.open(benSong);
  check(std::fabs(ben.S()->bpm - 97) < 1e-9, "Ben has the tempo");
  ben.T()->take("song");
  ben.done();
  check(ben.holds("song"), "and what Ana had is free");
  // a click on the track header's name still selects; a small row says it in the name
  ben.shot("10-ben-end");
  ben.stop();
}

#ifdef FN_WITH_ENGINE
void theEngine(const std::string& out) {
  std::printf("---- a finished sound from 421Thalamus\n");
  song::useThalamus();
  Desk d(out + "/engine", "Ana");
  d.fake = false;
  d.start();
  d.app->newSong("");
  d.settle(0.3);
  std::string err;
  const auto a = tone(220, 96000);
  d.S()->addAudioTrack((int)d.S()->tracks.size() - 1, "Bass", d.S()->addAudio(a, a, 48000, err), 0, "Bass take", "Add track");
  d.S()->setTrackValue(d.track("Bass"), "vol", 0.1, false);  // before the fader: it doesn't count
  d.A()->edited(true);
  check(d.S()->save(d.songs + "/Tide.421", err), "saved " + err);
  d.T()->start(d.drop);
  for (int i = 0; i < 600 && !(d.T()->on() && !d.T()->busy() && d.T()->sign() == Sign::InPlace); ++i) { d.T()->finish(); d.settle(0.05); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
  const auto& R = d.T()->state()->recs;
  auto r = R.find(d.id("Bass"));
  check(r != R.end() && !r->second.part.sound.empty() && r->second.part.soundOf == r->second.part.piece, "Bass has a finished sound");
  if (r == R.end() || r->second.part.sound.empty()) return;
  std::string bytes;
  together::Share sh(d.T()->folder());
  check((bool)sh.get(r->second.part.sound, bytes) && bytes.substr(0, 4) == "fLaC", "a FLAC file in the folder");
  song::Audio au;
  au.enc = "flac";
  std::vector<float> L, Q;
  double sr = 0, peak = 0;
  check(song::decodeSound(bytes, au, L, Q, sr, err), "that can be read " + err);
  for (float x : L) peak = std::max(peak, (double)std::fabs(x));
  check(L.size() > 90000 && peak > 0.2 && peak < 0.7, "as loud as before the fader (" + std::to_string(peak) + ", " + std::to_string(L.size()) + " samples)");
}
#endif
}  // namespace

int main(int argc, char** argv) {
  std::string out = "together-out";
  int rounds = 1000, seeds = 6;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
    if (std::string(argv[i]) == "--rounds") rounds = std::atoi(argv[i + 1]);
    if (std::string(argv[i]) == "--seeds") seeds = std::atoi(argv[i + 1]);
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  out = str(fs::absolute(u8(out)));
  fs::remove_all(u8(out));
  fs::create_directories(u8(out));
  rules::ruleTests(out);
  for (int i = 1; i <= seeds; ++i) rules::fuzz(out, rounds, (unsigned)i);
  theApp(out);
#ifdef FN_WITH_ENGINE
  theEngine(out);
#endif
  if (!rules::gFails) {  // the pictures stay
    std::vector<fs::path> dirs;
    for (auto& e : fs::directory_iterator(u8(out))) if (e.is_directory()) dirs.push_back(e.path());
    std::error_code ec;
    for (auto& d : dirs) fs::remove_all(d, ec);
  }
  std::printf("%d failed\n", rules::gFails);
  return rules::gFails ? 1 : 0;
}
