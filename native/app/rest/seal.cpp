// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Sound seal, see seal.h.
#include "rest/seal.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <utility>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "devices/catalog.h"
#include "fn_version.h"
#include "rest/analysis.h"
#include "rest/rest_util.h"
#include "sha256.h"

namespace fn::rest {
using song::Song;
namespace seal = al::seal;

namespace {
constexpr double kTail = 2;                          // seconds after the last clip
constexpr uintmax_t kQuietSave = 200u << 20;         // a larger file is not written again for its seal: it goes along with the next save
std::string systemName() {
#if defined(__APPLE__)
  const char* os = "mac";
#elif defined(_WIN32)
  const char* os = "windows";
#else
  const char* os = "linux";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
  return std::string(os) + " arm64";
#else
  return std::string(os) + " x64";
#endif
}
std::string number(double v) {
  char b[32];
  std::snprintf(b, sizeof b, v < 10 ? "%.1f" : "%.0f", v);
  return b;
}
struct Found { std::string who; seal::Diff d; bool plugin = false; };
}  // namespace

SealWord sealWord(const seal::Seal& was, const seal::Seal& is, const Song& s) {
  if (was.frames != is.frames || was.rate != is.rate || was.points.empty()) return {SealWord::Unlike, "The song's length changed, so its sound can't be compared"};
  std::map<std::string, const seal::Point*> now;
  auto name = [](const seal::Point& p) { return p.track + "\n" + p.id + "\n" + p.type; };
  for (auto& p : is.points) now.emplace(name(p), &p);
  // in the order of the signal: in every track the first point that is off is where it begins, the ones after it only carry it on
  std::vector<Found> own, buses;
  std::set<std::string> off;
  bool exact = true;
  int met = 0;
  for (auto& p : was.points) {
    const auto it = now.find(name(p));
    if (it == now.end()) continue;
    ++met;
    const seal::Diff d = seal::compare(p, *it->second, was.frames);
    exact = exact && d.same;
    if (!d.heard() || !off.insert(p.track).second) continue;
    const int ti = p.track == "@master" ? -1 : s.trackIndex(p.track);
    const std::string where = ti < 0 ? "Master" : s.tracks[(size_t)ti].name;
    Found f;
    f.d = d;
    if (!p.id.empty()) {
      const auto& F = ti < 0 ? s.masterFx : s.tracks[(size_t)ti].fx;
      std::string dev;
      for (auto& x : F) if (x.id == p.id) dev = x.name;
      if (const auto* def = dev.empty() ? dev::Catalog::get().fx(p.type) : nullptr) dev = def->name;
      f.plugin = p.type == "vst3";
      f.who = (dev.empty() ? p.type : dev) + " on " + where;
    } else {
      f.who = where;
      f.plugin = ti >= 0 && p.type == "in" && !s.standbyPlugs(ti).empty();
    }
    (ti < 0 || s.tracks[(size_t)ti].bus || s.tracks[(size_t)ti].group ? buses : own).push_back(std::move(f));
  }
  if (!met) return {SealWord::Unlike, "No device of the song could be compared"};
  if (own.empty()) own = std::move(buses);  // else the buses and the Master only pass on what a track changed
  if (own.empty()) return exact ? SealWord{SealWord::Exact, "Sounds exactly as saved"} : SealWord{SealWord::Close, "Sounds as saved"};
  std::stable_sort(own.begin(), own.end(), [](auto& a, auto& b) { return a.plugin != b.plugin ? !a.plugin : a.d.rel > b.d.rel; });
  const Found& f = own[0];
  const double lv = f.d.level;
  std::string how = lv <= -299 ? "silent now" : lv >= 299 ? "was silent" : std::fabs(lv) >= 0.1 ? number(std::fabs(lv)) + " dB " + (lv > 0 ? "louder" : "quieter") : "difference " + number(std::max(0.0, -f.d.rel)) + " dB under its sound";
  if (f.d.first > 0) how += ", from bar " + s.sigs.bar(was.from + (was.to - was.from) * f.d.first / seal::kParts + 1e-6);
  std::string t = "Sounds different: " + f.who + ", " + how;
  if (own.size() > 1) t += ". " + std::to_string(own.size() - 1) + " more";
  return {f.plugin ? SealWord::Plugin : SealWord::Other, t};
}

Sealer::Sealer(AppCore& app) : fApp(app) { setHidden(true); }

std::string Sealer::version() const { return asVersion.empty() ? FN_APP_VERSION : asVersion; }
std::string Sealer::computer() const { return asComputer.empty() ? fSign : asComputer; }

// one small file of its own: a settings copy that travels must not make two computers one
void Sealer::readNotes() {
  if (std::exchange(fRead, true)) return;
  const std::string dir = fApp.frame().prefs.dir();
  std::ifstream f(std::filesystem::path(dir) / "sound-seals.txt");
  std::string l;
  if (!dir.empty() && std::getline(f, l)) fSign = l;
  while (std::getline(f, l)) if (!l.empty() && fNotes.size() < 1000) fNotes[l] = true;
  if (!fSign.empty()) return;
  std::random_device rd;
  char b[40];
  std::snprintf(b, sizeof b, "%08x%08x", (unsigned)rd(), (unsigned)rd());
  fSign = b;
  if (!dir.empty()) std::ofstream(std::filesystem::path(dir) / "sound-seals.txt") << fSign << "\n";
}
bool Sealer::known(const std::string& key) const { return fNotes.count(key) > 0; }
void Sealer::remember(const std::string& key) {
  if (!std::exchange(fNotes[key], true) && !fApp.frame().prefs.dir().empty())
    std::ofstream(std::filesystem::path(fApp.frame().prefs.dir()) / "sound-seals.txt", std::ios::app) << key << "\n";
}

Sealer::Want Sealer::want(Song& s) {
  if (s.dirty() || s.path.size() < 5 || s.path.compare(s.path.size() - 4, 4, ".421") != 0) return Nothing;
  if (!s.sealed()) return Make;  // changed and saved since it was opened. A song that was only opened is never written to
  const std::string had = s.sealBytes();
  seal::Seal w;
  if (had.empty() || !seal::unpack(had, w)) return Nothing;
  if (w.name == computer() && w.app == version()) return Nothing;
  return known(fm::Sha256::hex(had).substr(0, 24) + " " + version()) ? Nothing : Compare;
}

// The waits come from Host::callLater, so they draw no frame: a pending wakeAt() keeps the whole frame clock running.
static double steady() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void Sealer::waitFor(double s) {
  const double at = steady() + s;
  if (fDue > steady() && fDue <= at) return;  // it is asked for already
  fDue = at;
  fApp.host().callLater(s);
}
void Sealer::timeUp() {
  if (fDue < 0 || steady() < fDue - 0.02) return;
  fDue = -1;
  next();
}

void Sealer::look() {
  fQuietAt = steady() + quietSec;
  if (fRunning || !fApp.frame().prefs.flag("project.seal")) return;
  waitFor(std::min(openSec, quietSec));
}

void Sealer::next() {
  ui::ArrangeScreen* A = fApp.arrangement();
  Song* s = songOf(fApp);
  if (!A || !s || fRunning || A->playing() || A->recording() || !fApp.frame().prefs.flag("project.seal")) return;  // Stop calls look()
  if (fApp.energy().jobsWait()) return;  // AppCore::energyTurned() looks again
  readNotes();
  const Want w = want(*s);
  if (w == Nothing) return;
  const double at = w == Compare ? fQuietAt - quietSec + openSec : fQuietAt;  // one that was just opened is answered soon
  if (const double t = steady(); t < at - 0.02) return waitFor(at - t);
  if (A->engine().loading() || pendingBounces()) return waitFor(1);
  render(*s, w, false);
}

void Sealer::check() {
  ui::ArrangeScreen* A = fApp.arrangement();
  Song* s = songOf(fApp);
  if (!A || !s) return needSong(fApp);
  readNotes();
  if (fRunning) return fApp.ui().notify("Checking already", 0);
  if (!s->sealed() || s->dirty()) return fApp.ui().notify("Save song first", 0);
  if (s->sealBytes().empty()) return fApp.ui().notify("No seal in this song yet. It gets one shortly after a save", 0);
  if (A->playing() || A->recording()) return fApp.ui().notify("Stop song first", 0);
  fApp.ui().notify("Checking sound…", 0);
  render(*s, Compare, true);
}

void Sealer::render(Song& s, Want w, bool asked) {
  song::Engine::BounceJob j;
  j.scene = mixScene(s);
  j.autoList = s.autoListJson();
  j.to = songEndBeat(s);
  j.tail = kTail;
  j.seed = std::max(1LL, s.exportSeed());
  const std::string sig = fm::Sha256::hex(j.scene + "|" + j.autoList + "|" + std::to_string(j.to) + "|" + std::to_string(j.seed));
  const uint64_t mark = s.keepMark();
  if (w == Make && sig == fNo) return;
  if (w == Make && sig == fSig) return done(fBytes, w, false, mark, s.path, sig);  // it sounds as it did: the seal in hand is right
  static int n = 0;
  j.out = renderDir() + "/seal-" + std::to_string(++n) + ".seal";
  fRunning = true;
  AppCore* ap = &fApp;
  bouncePending(*ap, 1);
  fApp.arrangement()->engine().seal(j, renderDir(), [this, ap, alive = fAlive, out = j.out, to = j.to, w, asked, mark, path = s.path, sig](bool ok, std::string res) {
    bouncePending(*ap, -1);
    std::string bytes;
    if (ok) { std::ifstream f(out, std::ios::binary); std::stringstream b; b << f.rdbuf(); bytes = b.str(); }
    std::error_code ec;
    std::filesystem::remove(out, ec);
    if (!*alive) return;
    fRunning = false;
    seal::Seal is;
    if (!ok || !seal::unpack(bytes, is)) {
      const bool later = res.find("cancelled") != std::string::npos || res.find("busy") != std::string::npos || res.find("already running") != std::string::npos;
      if (!later) fNo = sig;
      if (asked) fApp.ui().notify(later ? "Check stopped" : "Sound could not be checked", later ? 0 : 2);
      else if (later) look();
      return;
    }
    is.app = version();
    is.system = systemName();
    is.name = computer();
    is.song = sig.substr(0, 24);
    is.to = to;
    done(seal::pack(is), w, asked, mark, path, sig);
  });
}

void Sealer::done(const std::string& bytes, Want w, bool asked, uint64_t mark, const std::string& path, const std::string& sig) {
  Song* s = songOf(fApp);
  if (!s || s->path != path || s->keepMark() != mark) return look();  // another song, or it was changed meanwhile
  if (w == Compare) {
    seal::Seal was, is;
    const std::string had = s->sealBytes();
    if (!seal::unpack(had, was) || !seal::unpack(bytes, is)) return;
    const SealWord say = sealWord(was, is, *s);
    ++fChecked;
    fSaid = say.text;
    remember(fm::Sha256::hex(had).substr(0, 24) + " " + version());
    // by itself it speaks of Fortuan's own devices: a plug-in may play a little differently each time
    if (asked || (say.kind != SealWord::Unlike && say.kind != SealWord::Plugin)) fApp.ui().notify(say.text, say.kind <= SealWord::Close ? 1 : say.kind == SealWord::Unlike ? 0 : 2);
    return;
  }
  fSig = sig;
  fBytes = bytes;
  s->putSeal(bytes);
  ++fMade;
  std::error_code ec;
  if (s->dirty() || std::filesystem::file_size(std::filesystem::u8path(path), ec) > kQuietSave || ec) return;
  const auto before = std::exchange(Song::beforeSave, nullptr);
  const auto after = std::exchange(Song::afterSave, nullptr);  // the same song: no backup, no version
  std::string err;
  s->save("", err);
  Song::beforeSave = before;
  Song::afterSave = after;
}

}  // namespace fn::rest
