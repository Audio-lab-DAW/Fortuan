// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the outputs mixer, see outputs.h.
#include "os/outputs.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numbers>

#include "../common/web_in.h"
#include "../dsp/al_fft.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/sound_page.h"
#include "frame/settings.h"
#include "frame/store.h"
#include "core/ui/widgets.h"
#include "os/folder_watch.h"
#include "os/system.h"
#include "os/web.h"
#include "out-ring.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"

namespace fn::os {
using frame::Json;

namespace {
constexpr size_t kFft = 4096;
std::string runDir() { const char* d = std::getenv("XDG_RUNTIME_DIR"); return std::string(d && *d ? d : "/run/user/1000"); }
std::string monitorFile() { return runDir() + "/fortuan.monitor"; }
std::string curveDir() { return stateDir() + "/disk/data/eq"; }
std::string num(double v, int places) { char b[32]; std::snprintf(b, sizeof b, "%.*f", places, v); return b; }
bool plainId(const std::string& id) { return !id.empty() && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; }); }
void putPoints(Json& j, const char* name, const std::vector<EqPoint>& v) {
  Json a = Json::array();
  for (const EqPoint& p : v) {
    Json q = Json::object();
    q.set("k", std::string(1, p.kind)); q.set("f", p.f); q.set("g", p.g); q.set("q", p.q);
    a.push(q);
  }
  j.set(name, a);
}
std::vector<EqPoint> getPoints(const Json& j, const char* name, size_t most) {
  std::vector<EqPoint> v;
  if (const Json* a = j.find(name)) for (const Json& q : a->a) {
    const std::string k = q.get("k", "b");
    if (v.size() < most && (k == "b" || k == "l" || k == "h"))
      v.push_back({k[0], std::clamp(q.getNum("f", 1000), 20.0, 20000.0), std::clamp(q.getNum("g"), -24.0, 18.0), std::clamp(q.getNum("q", 1), .1, 40.0)});
  }
  return v;
}
}  // namespace

// ------------------------------------------------------------------------------------------------- the filters
double eqDb(const EqPoint& p, double hz, double rate) {  // the same formulas as fortuan-eq.h, eq_coef
  const double w0 = 2 * std::numbers::pi * std::min(p.f, rate * .45) / rate, c = std::cos(w0), al = std::sin(w0) / (2 * p.q), A = std::pow(10, p.g / 40), r = 2 * std::sqrt(A) * al;
  double b0 = 1 + al * A, b1 = -2 * c, b2 = 1 - al * A, a0 = 1 + al / A, a1 = -2 * c, a2 = 1 - al / A;
  if (p.kind == 'l') { b0 = A * (A + 1 - (A - 1) * c + r); b1 = 2 * A * (A - 1 - (A + 1) * c); b2 = A * (A + 1 - (A - 1) * c - r); a0 = A + 1 + (A - 1) * c + r; a1 = -2 * (A - 1 + (A + 1) * c); a2 = A + 1 + (A - 1) * c - r; }
  if (p.kind == 'h') { b0 = A * (A + 1 + (A - 1) * c + r); b1 = -2 * A * (A - 1 + (A + 1) * c); b2 = A * (A + 1 + (A - 1) * c - r); a0 = A + 1 - (A - 1) * c + r; a1 = 2 * (A - 1 - (A + 1) * c); a2 = A + 1 - (A - 1) * c - r; }
  const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * hz / rate);
  return 20 * std::log10(std::max(1e-9, std::abs((b0 + (b1 + b2 * z) * z) / (a0 + (a1 + a2 * z) * z))));
}
double Curve::db(double hz) const {
  double d = 0;
  if (on) for (const EqPoint& p : points) if (p.g != 0) d += eqDb(p, hz);
  for (const EqPoint& p : notches) d += eqDb(p, hz);
  return d;
}
Curve Curve::flat() { return {true, {{'l', 110, 0, .7}, {'b', 420, 0, 1}, {'b', 2600, 0, 1}, {'h', 8000, 0, .7}}, {}}; }

// ------------------------------------------------------------------------------------------------- feedback
double FeedbackEar::hear(const std::vector<float>& db, double binHz, double now) {
  const auto at = [&](int i) { return i >= 0 && i < (int)db.size() ? (double)db[(size_t)i] : -140.0; };
  int k = 0;
  for (int i = std::max(4, (int)(90 / binHz)); i < std::min((int)db.size() - 2, (int)(14000 / binHz)); ++i) if (!k || db[(size_t)i] > db[(size_t)k]) k = i;
  if (now - fSeen > .5) clear();
  fSeen = now;
  bool good = k && at(k) > -46;
  double hz = 0;
  if (good) {
    double sum = 0; int n = 0;
    for (int i = std::max(1, k / 2); i <= std::min((int)db.size() - 1, k * 2); ++i) if (std::abs(i - k) > 4) { sum += std::pow(10, at(i) / 10); ++n; }  // an octave to each side
    const double d = at(k - 1) - 2 * at(k) + at(k + 1);
    hz = (k + (d < 0 ? std::clamp((at(k - 1) - at(k + 1)) / (2 * d), -.5, .5) : 0)) * binHz;
    const auto over = [&](double x) { const int i = (int)std::lround(x / binHz); return std::max({at(i - 1), at(i), at(i + 1)}); };
    good = n && at(k) - 10 * std::log10(std::max(1e-14, sum / n)) > 34 && at(k) - std::max(over(2 * hz), over(3 * hz)) > 26;  // a note has overtones
  }
  const bool same = fHz > 0 && std::abs(hz - fHz) < std::max(binHz * .4, fHz * .004);
  if (!good || !same || at(k) < fDb - 2.5) {  // it may die away a little between two looks, a struck note does so all the time
    if (--fGood > 0 && fHz > 0) return 0;
    fHz = good ? hz : 0; fDb = at(k); fSince = now; fGood = good ? 2 : 0;
    return 0;
  }
  fGood = 2;
  fDb = std::max(fDb, at(k));
  return now - fSince > .8 ? fHz : 0;
}

// ------------------------------------------------------------------------------------------------- what leaves an output
struct Outputs::Tap {
  std::string file;
  out_ring* m = nullptr;
  uint64_t seen = 0;
  double moved = -1;
  explicit Tap(const std::string& id) : file(runDir() + "/fortuan.out-" + id) {
    const std::string next = file + ".new";
    const int f = open(next.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (f < 0) return;
    if (!ftruncate(f, sizeof(out_ring))) {
      void* p = mmap(nullptr, sizeof(out_ring), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
      if (p != MAP_FAILED) { m = static_cast<out_ring*>(p); m->magic = OUT_MAGIC; }
    }
    close(f);
    if (!m || std::rename(next.c_str(), file.c_str())) unlink(next.c_str());
  }
  ~Tap() { if (m) { munmap(m, sizeof *m); unlink(file.c_str()); } }
  Tap(const Tap&) = delete;
  uint64_t at() const { return m ? __atomic_load_n(&m->at, __ATOMIC_ACQUIRE) : 0; }
};
void Outputs::taps() {
  for (auto it = fTaps.begin(); it != fTaps.end();) it = fListen && of(it->first) ? std::next(it) : fTaps.erase(it);
  if (fListen) for (const Output& o : fList) if (o.eq && !fTaps.count(o.id)) fTaps[o.id] = std::make_unique<Tap>(o.id);
}
void Outputs::listen(bool on) { fListen = on; taps(); }
Outputs::Heard Outputs::heard(const std::string& id) {
  Heard h;
  if (id == kWeb) {
    h.l = al::WebIn::get().peakL.exchange(0, std::memory_order_relaxed);
    h.r = al::WebIn::get().peakR.exchange(0, std::memory_order_relaxed);
    h.plays = h.l + h.r > 0;
    return h;
  }
  const auto it = fTaps.find(id);
  if (it == fTaps.end() || !it->second->m) return h;
  Tap& t = *it->second;
  const uint64_t at = t.at();
  const double now = fSys.app.ui().now();
  if (at != t.seen) t.moved = now;
  h.plays = t.moved >= 0 && now - t.moved < .3;
  const uint64_t n = std::min<uint64_t>(at - std::min(at, t.seen), OUT_FRAMES / 2);
  int32_t top[2] = {};
  for (uint64_t k = at - n; k < at; ++k) for (int i = 0; i < 2; ++i) top[i] = std::max(top[i], (int32_t)std::min<int64_t>(std::llabs((long long)t.m->s[k % OUT_FRAMES][i]), 2147483647));
  t.seen = at;
  h.l = (float)(top[0] / 2147483648.0);
  h.r = (float)(top[1] / 2147483648.0);
  h.held = __atomic_exchange_n(&t.m->held, 0u, __ATOMIC_RELAXED) / 100.0;
  return h;
}
bool Outputs::spectrum(const std::string& id, std::vector<float>& db, double& binHz) {
  const auto it = fTaps.find(id);
  if (it == fTaps.end() || !it->second->m) return false;
  const Tap& t = *it->second;
  const uint64_t at = t.at();
  const double rate = __atomic_load_n(&t.m->rate, __ATOMIC_RELAXED);
  if (at < kFft || rate < 8000 || fSys.app.ui().now() - t.moved > .3) return false;
  static thread_local al::dsp::RealFft<double> fft(kFft);
  static thread_local std::vector<double> x(kFft);
  static thread_local std::vector<std::complex<double>> X(kFft);
  for (size_t i = 0; i < kFft; ++i) {
    const int32_t* s = t.m->s[(at - kFft + i) % OUT_FRAMES];
    const double w = 2 * std::numbers::pi * (double)i / kFft;
    x[i] = ((double)s[0] + s[1]) / 4294967296.0 * (.35875 - .48829 * std::cos(w) + .14128 * std::cos(2 * w) - .01168 * std::cos(3 * w));  // steep sides: one tone must not look like several
  }
  fft.forward(x.data(), X.data());
  db.resize(kFft / 2);
  for (size_t i = 0; i < db.size(); ++i) db[i] = (float)(20 * std::log10(std::max(1e-7, std::abs(X[i]) * 2 / (.35875 * kFft))));
  binHz = rate / kFft;
  return true;
}

// ------------------------------------------------------------------------------------------------- the cards
Outputs::Outputs(System& s) : fSys(s) {
  load();
  std::string t;
  if (frame::readFile(monitorFile(), &t)) { fDim = t.find("dim ") != std::string::npos; fMono = t.find("mono") != std::string::npos; }  // Fortuan started again in between
  frame::CommandDef c;
  c.id = "os.outputs";
  c.title = "Outputs";
  c.group = "View";
  c.keywords = "speakers headphones sound card mixer equalizer eq volume feedback notch";
  c.run = [this] { openOutputs(fSys); };
  fSys.app.frame().cmds.add(c);
  c.id = "os.dim";
  c.title = "Dim";
  c.keywords = "too loud quieter panic outputs speakers -20";
  c.run = [this] { setDim(!fDim); };
  c.checked = [this] { return fDim; };
  fSys.app.frame().cmds.add(c);
  c.id = "os.mute";
  c.title = "Mute All Outputs";
  c.keywords = "silence quiet speakers sound off";
  c.run = [this] { setQuiet(!fQuiet); };
  c.checked = [this] { return fQuiet; };
  fSys.app.frame().cmds.add(c);
  fSys.app.frame().cmds.install(fSys.app.ui());
  const auto again = [this, alive = std::weak_ptr<int>(fHere)] { platform::onMain([this, alive] { if (!alive.expired()) ask(); }); };
  fCards = std::make_unique<FolderWatch>(stateDir(), 400, again);                      // asound.conf: a card came or went
  fVolumes = std::make_unique<FolderWatch>(stateDir() + "/disk/data/volume", 150, again);  // the volume keys, or anybody else
  addTop();
  changed();
  ask();
}
Outputs::~Outputs() {
  if (rest::Sheet* w = rest::findSheet("outputs")) w->close();
  if (fTop && fTop->parent()) fTop->parent()->removeChild(fTop);
}

void Outputs::changed() {
  if (fTop) {  // red while everything is dimmed: with the window closed it says why it is quiet
    fTop->setOn(fDim);
    fTop->tip = fDim ? "Outputs: DIM is on, everything is 20 dB quieter" : "Outputs: volume and equalizer of speakers, headphones and sound cards";
  }
  if (onChange) onChange();
}
const Output* Outputs::of(const std::string& id) const {
  for (const Output& o : fList) if (o.id == id) return &o;
  if (id != kWeb || !fSys.web().runs()) return nullptr;
  const double v = fSys.web().volume();
  fWebOut.id = kWeb;
  fWebOut.name = "Web";
  fWebOut.web = true;
  fWebOut.eq = false;
  fWebOut.db = v < .054 ? kLow : 40 * std::log10(v);  // its gain is v * v (web.cpp)
  return &fWebOut;
}
void Outputs::ask() {
  if (fAsking) { fAgain = true; return; }
  fAsking = true;
  runTool({systemTool("sound"), "list"}, false, [this, alive = std::weak_ptr<int>(fHere)](bool ok, std::string out) {
    if (alive.expired()) return;
    fAsking = false;
    if (ok) take(out);
    if (std::exchange(fAgain, false)) ask();
  });
}
void Outputs::take(const std::string& answer) {
  bool ok = false;
  const Json j = Json::parse(answer, &ok);
  const Json* a = ok ? j.find("out") : nullptr;
  if (!a) return;
  std::vector<Output> v;
  for (const Json& o : a->a) {
    const auto yes = [&](const char* k) { const Json* b = o.find(k); return b && b->boolean(); };
    Output x{o.get("id"), o.get("name"), yes("mac"), yes("usb"), yes("eq"), yes("now"), std::clamp(o.getNum("db"), kLow, 0.0)};
    if (!plainId(x.id)) continue;
    if (x.mac || (!x.usb && x.name.find("HDA") != std::string::npos)) x.name = "Speakers";
    if (x.name.empty()) x.name = x.id;
    if (const Output* old = of(x.id); old && (fSending || fWanted.count(x.id))) x.db = old->db;  // a fader is being moved: that is newer
    if (x.db > kLow + .2 && !fSending && !fWanted.count(x.id)) fMuted.erase(x.id);                  // the volume keys brought it back
    v.push_back(std::move(x));
  }
  std::stable_sort(v.begin(), v.end(), [](const Output& p, const Output& q) { return p.usb < q.usb; });  // the computer's own first
  const Json* q = j.find("quiet");
  fQuiet = q && q->boolean();
  fList = std::move(v);
  taps();
  for (const Output& o : fList) if (o.eq) {  // a card that was never here before, or another place was chosen while it was away
    std::string has;
    if (!frame::readFile(curveDir() + "/" + o.id, &has) || has.find("# place " + fPlaces[(size_t)fPlace].name + "\n") == std::string::npos) writeCurve(o.id);
  }
  changed();
}
void Outputs::setVolume(const std::string& id, double db) {
  db = std::clamp(db, kLow, 0.0);
  for (Output& o : fList) if (o.id == id) o.db = db;
  fMuted.erase(id);
  if (id == kWeb) {
    fSys.web().setVolume(db <= kLow + .2 ? 0 : (float)std::pow(10, db / 40));
    if (onChange) onChange();
    return;
  }
  fWanted[id] = db;
  send(id);
  if (onChange) onChange();
}
void Outputs::setMuted(const std::string& id, bool on) {
  const Output* o = of(id);
  if (!o || on == muted(id)) return;
  const double was = on ? o->db : fMuted[id];
  if (on && was <= kLow + .2) return;  // it is silent already
  setVolume(id, on ? kLow : was);
  if (on) fMuted[id] = was;
  if (onChange) onChange();
}
void Outputs::send(const std::string& id) {  // one at a time, a moving fader leaves out what it has passed
  if (fSending) return;
  const auto it = fWanted.find(id);
  if (it == fWanted.end()) return;
  fSending = true;
  const std::string db = num(it->second, 2);
  fWanted.erase(it);
  runTool({systemTool("sound"), "level", id, db}, false, [this, alive = std::weak_ptr<int>(fHere)](bool, std::string) {
    if (alive.expired()) return;
    fSending = false;
    if (!fWanted.empty()) send(fWanted.begin()->first);
  });
}
void Outputs::play(const std::string& id) {
  const Output* o = of(id);
  if (!o) return;
  std::string uid;
  if (!o->now) for (const std::string& c : frame::settingChoices()["audio.output"]) if (c.compare(0, 9 + id.size(), "hw:CARD=" + id + ",") == 0) { uid = c.substr(0, c.find('|')); break; }
  if (uid.empty() && !o->now) { fSys.app.ui().notify(o->name + " is not ready yet", 2); if (fSys.app.sound()) fSys.app.sound()->findDevices(false); return; }
  fSys.app.frame().prefs.set("audio.output", Json(uid));
}

// ------------------------------------------------------------------------------------------------- dim, mute, mono
void Outputs::writeMonitor() const {
  if (!fDim && !fMono) { std::remove(monitorFile().c_str()); return; }
  const std::string next = monitorFile() + ".new";
  { std::ofstream o(next, std::ios::binary); o << (fDim ? "dim " + num(kDim, 0) + "\n" : "") << (fMono ? "mono\n" : "") << "end\n"; if (!o.good()) return; }
  std::rename(next.c_str(), monitorFile().c_str());
}
void Outputs::setDim(bool on) {
  if (on == fDim) return;
  fDim = on;
  writeMonitor();
  if (std::any_of(fList.begin(), fList.end(), [](const Output& o) { return !o.eq; }))
    runTool({systemTool("sound"), "dim", on ? num(kDim, 0) : "0"}, false, [this, alive = std::weak_ptr<int>(fHere)](bool, std::string) { if (!alive.expired()) ask(); });
  changed();
}
void Outputs::setMono(bool on) {
  if (on == fMono) return;
  fMono = on;
  writeMonitor();
  changed();
}
void Outputs::setQuiet(bool on) {
  if (on == fQuiet) return;
  fQuiet = on;
  runTool({systemTool("sound"), "quiet"}, false, [this, alive = std::weak_ptr<int>(fHere)](bool, std::string) { if (!alive.expired()) ask(); });
  changed();
}

// ------------------------------------------------------------------------------------------------- curves and places
bool Outputs::live() const { ui::ArrangeScreen* A = fSys.app.arrangement(); return A && A->livePlay().on(); }
bool Outputs::locked() const { return live() && !fOpen; }
void Outputs::unlock(bool on) { fOpen = on; if (onChange) onChange(); }
const Curve& Outputs::curve(const std::string& id) const {
  static const Curve none = Curve::flat();
  const auto& m = fPlaces[(size_t)fPlace].curves;
  const auto it = m.find(id);
  return it == m.end() ? none : it->second;
}
void Outputs::setCurve(const std::string& id, Curve c, bool done) {
  if (!plainId(id)) return;
  if (c.points.size() > kMostPoints) c.points.resize(kMostPoints);
  fPlaces[(size_t)fPlace].curves[id] = std::move(c);
  const double now = fSys.app.ui().now();  // a point that is dragged: the sound follows every 60 ms (fortuan-eq.c looks every 80)
  if (done || now - fWroteT > .06) { writeCurve(id); fWroteT = now; }
  if (done) save();
  if (onChange) onChange();
}
bool Outputs::notch(const std::string& id, double hz) {
  Curve c = curve(id);
  for (EqPoint& n : c.notches) if (std::abs(std::log2(n.f / hz)) < .03) { n.g = std::max(-24.0, n.g - 6); setCurve(id, c); return true; }  // still there: deeper
  if (c.notches.size() >= kMostNotches) return false;
  c.notches.push_back({'b', hz, -12, 14});
  setCurve(id, c);
  return true;
}
void Outputs::writeCurve(const std::string& id) const {
  const std::string file = curveDir() + "/" + id;
  std::string t = "# place " + fPlaces[(size_t)fPlace].name + "\n", old;
  const Curve& c = curve(id);
  if (frame::readFile(file, &old))  // the MacBook's own: where its woofers and tweeters part
    for (size_t at = 0; at < old.size();) {
      const size_t e = std::min(old.find('\n', at), old.size());
      if (old.compare(at, 6, "split ") == 0) t += old.substr(at, e - at) + "\n";
      at = e + 1;
    }
  const auto put = [&](const EqPoint& p) { if (p.g != 0) t += std::string("band ") + p.kind + " " + num(p.f, 1) + " " + num(p.g, 2) + " " + num(p.q, 3) + "\n"; };
  if (c.on) for (const EqPoint& p : c.points) put(p);
  for (const EqPoint& p : c.notches) put(p);
  frame::writeFileAtomic(file, t + "end\n");
}

std::vector<std::string> Outputs::places() const {
  std::vector<std::string> v;
  for (const Place& p : fPlaces) v.push_back(p.name);
  return v;
}
void Outputs::setPlace(int i) {
  if (i < 0 || i >= (int)fPlaces.size() || i == fPlace) return;
  fPlace = i;
  for (const Output& o : fList) if (o.eq) writeCurve(o.id);
  save();
  if (onChange) onChange();
}
void Outputs::addPlace(const std::string& name) {
  if (name.empty() || name.find('\n') != std::string::npos || fPlaces.size() >= 24) return;
  Place p = fPlaces[(size_t)fPlace];
  p.name = name;
  for (auto& [id, c] : p.curves) c.notches.clear();  // feedback belongs to a room
  fPlaces.push_back(std::move(p));
  setPlace((int)fPlaces.size() - 1);
}
void Outputs::renamePlace(const std::string& name) {
  if (name.empty() || name.find('\n') != std::string::npos) return;
  fPlaces[(size_t)fPlace].name = name;
  save();
  if (onChange) onChange();
}
void Outputs::removePlace() {
  if (fPlaces.size() < 2) return;
  fPlaces.erase(fPlaces.begin() + fPlace);
  const int to = std::max(0, fPlace - 1);
  fPlace = -1;
  setPlace(to);
}
void Outputs::load() {
  std::string text;
  if (frame::readFile(fSys.app.host().settingsDir() + "/outputs.json", &text)) {
    const Json j = Json::parse(text);
    if (const Json* a = j.find("places")) for (const Json& p : a->a) {
      Place x;
      x.name = p.get("name");
      if (const Json* m = p.find("curves")) for (const auto& [id, c] : m->o) {
        const Json* on = c.find("on");
        x.curves[id] = {!on || on->boolean(true), getPoints(c, "points", kMostPoints), getPoints(c, "notches", kMostNotches)};
      }
      if (!x.name.empty()) fPlaces.push_back(std::move(x));
    }
    fPlace = (int)j.getNum("place");
  }
  if (fPlaces.empty()) fPlaces.push_back({"Home", {}});
  fPlace = std::clamp(fPlace, 0, (int)fPlaces.size() - 1);
}
void Outputs::save() const {
  Json j = Json::object(), a = Json::array();
  for (const Place& p : fPlaces) {
    Json x = Json::object(), m = Json::object();
    x.set("name", p.name);
    for (const auto& [id, c] : p.curves) {
      Json y = Json::object();
      y.set("on", c.on);
      putPoints(y, "points", c.points);
      putPoints(y, "notches", c.notches);
      m.set(id, y);
    }
    x.set("curves", m);
    a.push(x);
  }
  j.set("place", fPlace);
  j.set("places", a);
  frame::writeFileAtomic(fSys.app.host().settingsDir() + "/outputs.json", j.dump());
}

}  // namespace fn::os
