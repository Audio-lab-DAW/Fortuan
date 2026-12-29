// Fortuan Native: the Limiter and the whole song (28 Dec 2026). What the picture shows of the song (devices/limiter_song.h) is
// kept here, and what a click in it asks for is done here.
//
// The song in front of the Limiter is rendered once, when somebody asks for it (Learn, Fix, a click on the empty map); from then
// on every move of its dials is worked out from that sound, a moment after the hand rests (song/limiter_measure.h, on a thread of
// its own). When the song itself changes the picture says so and waits: nothing is rendered by itself, that would cost too much.
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>

#include "arrange/arrange.h"
#include "devices/dock.h"
#include "devices/limiter_song.h"
#include "devices/song_link.h"
#include "json.h"
#include "rest/analysis.h"
#include "rest/rest_util.h"
#include "scene.h"
#include "song/limiter_sections.h"

namespace fn::rest {
namespace {
using fm::Value;
namespace lims = dev::lims;
namespace lim = song::lim;

struct Made {  // what a rendered song was made of: the same nodes = the same sound (the song's values are shared, never changed in place)
  std::vector<Value> parts;
  double bpm = 0, end = 0;
  bool same(const Made& o) const {
    if (parts.size() != o.parts.size() || bpm != o.bpm || end != o.end) return false;
    for (size_t i = 0; i < parts.size(); ++i) if (!parts[i].sameNode(o.parts[i])) return false;
    return true;
  }
};
struct Work {  // of one Limiter
  Made made;
  std::string ran;                         // the dials the map was worked out for
  std::shared_ptr<std::atomic<bool>> stop;  // of the sum that is under way
  double due = 0;
};
std::map<std::string, Work> gWork;

class Eye : public ui::View {  // waits for the hand to rest
 public:
  explicit Eye(AppCore& app) : fApp(app) { setHidden(true); }
  void soon(const std::string& fx) { gWork[fx].due = now() + .6; wakeAt(now() + .6); }
  void wake(double t) override;

 private:
  AppCore& fApp;
};
Eye* gEye = nullptr;

// where the effect stands: track -1 = the Master. False: the song has none of that name
bool find(song::Song& S, const std::string& fx, int& track, int& slot, Value& f) {
  auto in = [&](const Value& F) { for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("id").str() == fx && F.at(i).get("type").str() == "mlim") { slot = (int)i; f = F.at(i); return true; } return false; };
  track = -1;
  if (in(S.value().get("mfx"))) return true;
  const Value T = S.shown().get("tracks");
  for (track = 0; track < (int)T.size(); ++track) if (in(T.at((size_t)track).get("fx"))) return true;
  return false;
}

Made madeOf(song::Song& S, int track, int slot) {
  Made m;
  m.bpm = S.bpm;
  m.end = S.endBeat;
  const Value v = S.value(), t = track < 0 ? v : v.get("tracks").at((size_t)track), F = t.get(track < 0 ? "mfx" : "fx");
  for (int i = 0; i < slot; ++i) m.parts.push_back(F.at((size_t)i));
  if (track < 0) for (const char* k : {"tracks", "master", "tempo", "auto"}) m.parts.push_back(v.get(k));
  else for (const char* k : {"clips", "inst", "lanes"}) m.parts.push_back(t.get(k));
  return m;
}

double seconds(song::Song& S) { return std::max(.001, S.tempo.secOf(S.endBeat)); }

std::vector<lim::Part> partsOf(song::Song& S, const Value& f) {
  const double end = seconds(S);
  if (!song::limiterSectionsOn(f)) return {{0, end, "", f.get("p")}};
  std::vector<lim::Part> o;
  const auto spans = S.sectionSpans();
  for (size_t i = 0; i < spans.size(); ++i) {
    const double a = S.tempo.secOf(spans[i].first), b = i + 1 < spans.size() ? S.tempo.secOf(spans[i + 1].first) : end;
    if (a < end && b > a) o.push_back({a, std::min(b, end), spans[i].second, song::limiterSectionDials(f, spans[i].second)});
  }
  return o;
}
std::string textOf(const std::vector<lim::Part>& p) {
  std::string t;
  for (auto& q : p) t += std::to_string(q.a) + q.id + fm::json::toText(q.p) + ";";
  return t;
}

void looks(AppCore& app) { if (auto* D = app.devicesDock()) D->limiterLooks(); }

// what the picture shows, read from the song again. True: something in it is new
bool follow(song::Song& S, const std::string& fx) {
  int t, i;
  Value f;
  if (!find(S, fx, t, i, f)) return false;
  lims::Song& L = lims::of(fx);
  const double end = seconds(S);
  std::vector<lims::Sec> secs;
  for (const auto& s : S.sections) {
    if (s.start >= S.endBeat) continue;
    lims::Sec q;
    q.id = s.id;
    q.name = s.name;
    q.col = s.color;
    q.a = S.tempo.secOf(s.start) / end;
    q.b = std::min(1., S.tempo.secOf(s.start + s.len) / end);
    q.off = fm::scene::truthy(song::limiterSection(f, s.id).get("off"));
    for (const auto& o : L.secs) if (o.id == q.id) q.lufs = o.lufs;
    secs.push_back(std::move(q));
  }
  std::stable_sort(secs.begin(), secs.end(), [](const lims::Sec& a, const lims::Sec& b) { return a.a < b.a; });
  const bool per = song::limiterSectionsOn(f), old = L.in && !madeOf(S, t, i).same(gWork[fx].made);
  bool news = per != L.per || old != L.old || secs.size() != L.secs.size();
  for (size_t k = 0; !news && k < secs.size(); ++k) {
    const auto &a = secs[k], &b = L.secs[k];
    news = a.id != b.id || a.name != b.name || a.col != b.col || a.a != b.a || a.b != b.b || a.off != b.off;
  }
  L.secs = std::move(secs);
  L.per = per;
  L.old = old;
  if (!per) L.copying = false;
  if (L.sel.size() && std::none_of(L.secs.begin(), L.secs.end(), [&](const lims::Sec& s) { return s.id == L.sel; })) L.sel.clear();
  const Made& was = gWork[fx].made;
  if (L.in && was.bpm == S.bpm && was.end == S.endBeat && textOf(partsOf(S, f)) != gWork[fx].ran && gEye) gEye->soon(fx);
  return news;
}

// the map for the dials as they stand
void work(AppCore& app, const std::string& fx) {
  song::Song* S = songOf(app);
  int t, i;
  Value f;
  lims::Song& L = lims::of(fx);
  if (!S || !L.in || !find(*S, fx, t, i, f)) return;
  Work& w = gWork[fx];
  auto parts = partsOf(*S, f);
  const std::string key = textOf(parts);
  if (key == w.ran) return;
  w.ran = key;
  if (w.stop) *w.stop = true;
  auto stop = w.stop = std::make_shared<std::atomic<bool>>(false);
  AppCore* ap = &app;
  background(app, [ap, fx, in = L.in, parts, stop, key]() -> std::function<void()> {
    auto m = std::make_shared<lim::Map>(lim::run(*in, parts, stop.get()));
    return [ap, fx, parts, m, stop, key] {
      if (*stop || !m->ok || gWork[fx].ran != key) return;
      lims::Song& L = lims::of(fx);
      L.map = std::move(*m);
      for (auto& s : L.secs) {  // a section that stands in two pieces: its loudest
        s.lufs = -120;
        for (size_t k = 0; k < parts.size() && k < L.map.parts.size(); ++k) if (parts[k].id == s.id) s.lufs = std::max(s.lufs, L.map.parts[k]);
      }
      looks(*ap);
    };
  });
}
void Eye::wake(double t) {
  double next = 0;
  for (auto& [fx, w] : gWork) {
    if (w.due <= 0) continue;
    if (t >= w.due - 1e-6) { w.due = 0; work(fApp, fx); } else if (next == 0 || w.due < next) next = w.due;
  }
  if (next > 0) wakeAt(next);
}

// the song as it reaches the Limiter, once; then: what to do with it
void scan(AppCore& app, const std::string& fx, std::function<void()> then) {
  song::Song* S = songOf(app);
  int t, i;
  Value f;
  lims::Song& L = lims::of(fx);
  if (!S || L.busy || !find(*S, fx, t, i, f)) return;
  if (L.in && madeOf(*S, t, i).same(gWork[fx].made)) { L.old = false; then(); return; }
  if (app.arrangement()->playing()) { app.ui().notify("Stop song first. Then the Limiter listens to all of it.", 0); return; }
  if (t >= 0 && (S->tracks[(size_t)t].bus || S->tracks[(size_t)t].group)) { app.ui().notify("Whole song shows for the Limiter on the Master or on a track.", 0); return; }
  RenderReq r;
  if (t < 0) {
    std::vector<Value> before;
    const Value F = S->value().get("mfx");
    for (int k = 0; k < i; ++k) before.push_back(F.at((size_t)k));
    r.scene = S->sceneJsonOf(fm::objWith(S->value(), fm::key("mfx"), fm::makeArr(std::move(before))), 48000, S->audioDir());
  } else {
    song::Song::BouncePart P;
    P.tracks = {S->tracks[(size_t)t].id};
    P.upTo = i;
    P.level = false;
    r.scene = S->sceneJsonPart(48000, S->audioDir(), P);
    r.track = S->tracks[(size_t)t].id;
  }
  static int count = 0;
  r.out = (std::filesystem::path(renderDir()) / ("limiter-" + std::to_string(++count) + ".wav")).string();
  r.to = S->endBeat;
  L.busy = true;
  looks(app);
  AppCore* ap = &app;
  const Made made = madeOf(*S, t, i);
  renderAll(app, {r}, [ap, S, fx, made, then](std::vector<std::string> got) {
    const std::string path = got.empty() ? "" : got[0];
    background(*ap, [ap, S, fx, made, then, path]() -> std::function<void()> {
      ai::Audio a;
      std::shared_ptr<lim::Input> in;
      if (loadWav(path, a)) in = lim::read(a.ch[0], a.ch.size() > 1 ? a.ch[1] : a.ch[0], a.sr);
      if (std::getenv("FN_LIMDBG")) {
        const size_t n = in ? in->L.size() : 0;
        std::printf("LIMDBG frames %zu sr %.0f lufs %.2f\n", n, in ? in->sr : 0.0, in ? in->lufs : 0.0);
        for (int q = 0; in && q < 16; ++q) {
          double pk = 0, e = 0, pr = 0;
          for (size_t k = n * q / 16; k < n * (q + 1) / 16; ++k) { pk = std::max<double>(pk, std::fabs(in->L[k])); pr = std::max<double>(pr, std::fabs(in->R[k])); e += (double)in->L[k] * in->L[k]; }
          std::printf("LIMDBG %2d peakL %.4f peakR %.4f rms %.4f\n", q, pk, pr, std::sqrt(e / std::max<size_t>(1, n / 16)));
        }
        std::fflush(stdout);
      }
      std::error_code ec;
      if (!path.empty()) std::filesystem::remove(path, ec);
      return [ap, S, fx, made, then, in] {
        lims::Song& L = lims::of(fx);
        L.busy = false;
        if (songOf(*ap) != S) return;
        if (!in) ap->ui().notify("Song could not be listened to. Try again.", 2);
        else {
          L.in = in;
          L.map = {};
          gWork[fx].made = made;
          gWork[fx].ran.clear();
          follow(*S, fx);
          then();
          work(*ap, fx);
        }
        looks(*ap);
      };
    });
  });
}

// several changes as one step of Undo
struct Step {
  song::Song& S;
  int track;
  std::string fx;
  bool first = true;
  void next() { if (!first) S.amendNext(); first = false; }
  void whole(const std::function<Value(Value p)>& f) {
    const Value F = track < 0 ? S.value().get("mfx") : S.trackValue(track).get("fx");
    std::vector<Value> xs;
    for (size_t i = 0; i < F.size(); ++i) xs.push_back(F.at(i).get("id").str() == fx ? fm::objWith(F.at(i), fm::key("p"), f(F.at(i).get("p"))) : F.at(i));
    next();
    S.setTrackDevices(track, "fx", fm::makeArr(std::move(xs)), false);
  }
  void section(const std::string& id, const char* key, double v) { next(); S.setLimiterSection(track, fx, id, key, Value::num(v)); }
};
double tenth(double v) { return std::floor(v * 10) / 10; }

void learn(AppCore& app, const std::string& fx) {
  song::Song* S = songOf(app);
  int t, i;
  Value f;
  if (!S || !find(*S, fx, t, i, f)) return;
  lims::Song& L = lims::of(fx);
  auto parts = partsOf(*S, f);
  std::vector<std::string> ids;
  std::vector<int> group;
  for (auto& p : parts) {
    size_t k = 0;
    while (k < ids.size() && ids[k] != p.id) ++k;
    if (k == ids.size()) ids.push_back(p.id);
    group.push_back((int)k);
  }
  const std::string alg(f.get("p").get("alg").str());
  std::vector<double> styles;
  if ((alg.empty() || alg == "own") && f.get("p").get("aus").str() != "0" && !(f.get("p").get("aus").isBool() && !f.get("p").get("aus").boolean())) styles = {0, 1, 2};
  L.busy = true;
  looks(app);
  AppCore* ap = &app;
  background(app, [ap, S, fx, in = L.in, parts, group, ids, styles, only = L.per ? L.sel : std::string()]() -> std::function<void()> {
    const auto found = lim::learn(*in, parts, group, styles);
    return [ap, S, fx, found, ids, only, per = parts.size() > 1 || !parts[0].id.empty()] {
      lims::of(fx).busy = false;
      int t, i;
      Value f;
      if (songOf(*ap) != S || !find(*S, fx, t, i, f) || found.size() < ids.size()) return looks(*ap);
      Step step{*S, t, fx};
      double top = 0;
      for (size_t k = 0; k < ids.size(); ++k) {
        const auto& q = found[k];
        top = std::max(top, q.gain);
        if (per && !ids[k].empty()) {
          if (!only.empty() && ids[k] != only) continue;
          step.section(ids[k], "gain", tenth(q.gain));
          if (q.sty >= 0) step.section(ids[k], "sty", q.sty);
        } else if (only.empty()) step.whole([&](Value p) {
          p = fm::objWith(p, fm::key("gain"), Value::num(tenth(q.gain)));
          return q.sty >= 0 ? fm::objWith(p, fm::key("sty"), Value::num(q.sty)) : p;
        });
      }
      S->endLive();
      ap->arrangement()->edited(true);
      ap->ui().notify(per && only.empty() ? "Learned: every section is as loud as it stays clean." : "Learned: as loud as it stays clean.", 0);
      work(*ap, fx);
      looks(*ap);
    };
  });
}

void fix(AppCore& app, const std::string& fx) {
  song::Song* S = songOf(app);
  int t, i;
  Value f;
  lims::Song& L = lims::of(fx);
  if (!S || !find(*S, fx, t, i, f)) return;
  if (!L.map.ok) { app.ui().notify("One moment, song is being measured.", 0); return; }
  const lim::Worst w = lim::worst(L.map);
  if (w.v < 1) { app.ui().notify("Nothing to fix: song sounds clean everywhere.", 0); return; }
  // the section it stands in. One setting for the whole song: the sections get their own now, so that only this one goes down
  const double at = (w.slice + .5) / lim::kSlices * seconds(*S);
  const int sec = S->sectionAt(S->tempo.beatOf(at));
  const bool turn = sec >= 0 && !L.per;
  if (turn) { S->nameParts(); f = fm::objWith(f, fm::key("sec"), fm::objWith(f.get("sec").isObj() ? f.get("sec") : fm::emptyObj(), fm::key("on"), Value::boolean(true))); }
  auto parts = partsOf(*S, f);
  size_t part = 0;
  for (size_t k = 0; k < parts.size(); ++k) if (at >= parts[k].a && at < parts[k].b) part = k;
  const std::string id = parts[part].id, name = sec >= 0 ? S->sections[(size_t)sec].name : "";
  L.busy = true;
  looks(app);
  AppCore* ap = &app;
  background(app, [ap, S, fx, in = L.in, parts, part, id, name, turn]() -> std::function<void()> {
    const double g = lim::fix(*in, parts, (int)part);
    return [ap, S, fx, g, id, name, turn] {
      lims::of(fx).busy = false;
      int t, i;
      Value f;
      if (songOf(*ap) != S || !find(*S, fx, t, i, f)) return looks(*ap);
      Step step{*S, t, fx};
      if (turn) { step.next(); S->setLimiterSections(t, fx, true); }
      if (id.empty()) step.whole([&](Value p) { return fm::objWith(p, fm::key("gain"), Value::num(tenth(g))); });
      else step.section(id, "gain", tenth(g));
      S->endLive();
      ap->arrangement()->edited(true);
      ap->ui().notify(name.empty() ? "Fixed: Loudness is turned down just far enough." : "Fixed: only " + name + " is turned down, just far enough.", 0);
      work(*ap, fx);
      looks(*ap);
    };
  });
}

void menu(AppCore& app, const std::string& fx) {
  static const char* const kNames[5] = {"Bass to Highs", "Loudness", "Health", "Sections", "Grey"};
  std::vector<ui::MenuItem> items;
  auto head = [&](const char* t) { ui::MenuItem m; m.label = t; m.head = true; items.push_back(m); };
  AppCore* ap = &app;
  head("Song colour");
  for (int k = 0; k < 5; ++k) {
    ui::MenuItem m{kNames[k], [ap, k] { lims::look().colours = k; looks(*ap); }};
    m.check = true;
    m.checked = lims::look().colours == k;
    items.push_back(std::move(m));
  }
  head("Limiter colour");
  for (int k = 0; k < 2; ++k) {
    ui::MenuItem m{k ? "One Each" : "Warm", [ap, k] { lims::look().each = k; looks(*ap); }};
    m.check = true;
    m.checked = lims::look().each == (k == 1);
    items.push_back(std::move(m));
  }
  dev::DevicePanel* p = app.devicesDock()->limiterPanel(fx);
  const SkRect r = p && p->picture() ? p->picture()->winRect() : SkRect::MakeXYWH(200, 200, 10, 10);
  openMenu(app.ui(), std::move(items), {r.left() + 8, r.top() + 26});
}

void act(AppCore& app, const std::string& fx, const std::string& what, const std::string& sec, double v) {
  song::Song* S = songOf(app);
  int t, i;
  Value f;
  if (auto* D = app.devicesDock()) D->flush();
  if (!S || !find(*S, fx, t, i, f)) return;
  lims::Song& L = lims::of(fx);
  AppCore* ap = &app;
  auto changed = [&] { app.arrangement()->edited(true); looks(app); };
  if (what == "looks") return menu(app, fx);
  if (what == "scan") return scan(app, fx, [] {});
  if (what == "learn") return scan(app, fx, [ap, fx] { learn(*ap, fx); });
  if (what == "fix") {
    if (L.in && !L.map.ok) { gWork[fx].ran.clear(); work(app, fx); }
    return scan(app, fx, [ap, fx] { if (lims::of(fx).map.ok) fix(*ap, fx); else ap->ui().notify("Song is measured now. Click Fix again.", 0); });
  }
  if (what == "go") { app.arrangement()->locate(S->tempo.beatOf(v * seconds(*S))); return; }
  if (what == "per") {
    if (!L.per && S->sections.empty()) { app.ui().notify("Song has no sections yet. Draw them above tracks, then each can have its own loudness and sound.", 0); return; }
    L.sel.clear();
    S->setLimiterSections(t, fx, !L.per);
    return changed();
  }
  if (what == "off") { const auto* c = L.chosen(); if (c) S->setLimiterSectionOff(t, fx, c->id, !c->off); return changed(); }
  if (what == "copy") { L.copying = !L.copying; return looks(app); }
  if (what == "pick") {
    if (L.copying) { if (sec != L.sel && S->copyLimiterSection(t, fx, L.sel, {sec})) changed(); return; }
    L.sel = L.sel == sec ? "" : sec;
    return looks(app);
  }
  if (what == "edge") {  // the end of a section, with the start of the one that touches it
    int a = -1, b = -1;
    for (int k = 0; k < (int)S->sections.size(); ++k) if (S->sections[(size_t)k].id == sec) a = k;
    if (a < 0) return;
    const auto& A = S->sections[(size_t)a];
    for (int k = 0; k < (int)S->sections.size(); ++k) if (k != a && std::fabs(S->sections[(size_t)k].start - A.start - A.len) < 1e-6) b = k;
    double to = std::max(A.start + 1, std::round(S->tempo.beatOf(v * seconds(*S)) / 4) * 4);
    std::vector<song::Song::SectionEdit> ed;
    if (b >= 0) {
      const auto& B = S->sections[(size_t)b];
      to = std::min(to, B.start + B.len - 1);
      ed.push_back({b, to, B.start + B.len - to});
    }
    if (std::fabs(to - A.start - A.len) < 1e-6) return;
    ed.push_back({a, -1, to - A.start});
    S->setSections(ed, "Section length", true);
    app.arrangement()->edited(false);
    if (follow(*S, fx)) looks(app);
    return;
  }
  if (what == "edged") { S->endLive(); return changed(); }
}
}  // namespace

void installLimiter(AppCore& app, Reg& C) {
  AppCore* ap = &app;
  gEye = app.ui().root()->add<Eye>(app);
  lims::act = [ap](const std::string& fx, const char* what, const std::string& sec, double v) { act(*ap, fx, what, sec, v); };
  lims::placeOf = [ap](double beat) { song::Song* S = songOf(*ap); const double f = S ? S->tempo.secOf(beat) / seconds(*S) : -1; return f > 1 ? -1 : f; };
  auto before = app.arrangement()->onSongChanged;
  app.arrangement()->onSongChanged = [ap, before] {
    if (song::Song* S = songOf(*ap)) {
      static const song::Song* of = nullptr;
      static unsigned opened = 0;
      if (of != S || opened != S->plugsOpened()) {  // another song
        for (auto& [k, w] : gWork) if (w.stop) *w.stop = true;
        gWork.clear();
        lims::all().clear();
        of = S;
        opened = S->plugsOpened();
      }
      bool news = false;
      auto look = [&](const Value& F) { for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("type").str() == "mlim") news = follow(*S, std::string(F.at(i).get("id").str())) || news; };
      look(S->value().get("mfx"));
      const Value T = S->shown().get("tracks");
      for (size_t i = 0; i < T.size(); ++i) look(T.at(i).get("fx"));
      if (before) before();
      if (news) if (auto* D = ap->devicesDock()) D->limiterDraw();
      return;
    }
    if (before) before();
  };
  C("limiter.learn", "Limiter: learn loudness from whole song", "Edit", "limiter master loud lufs learn auto", [ap] {
    song::Song* S = songOf(*ap);
    if (!S) return needSong(*ap);
    const Value F = S->value().get("mfx");
    for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("type").str() == "mlim") return act(*ap, std::string(F.at(i).get("id").str()), "learn", "", 0);
    ap->ui().notify("Put a Limiter on Master first", 0);
  });
}

}  // namespace fn::rest
