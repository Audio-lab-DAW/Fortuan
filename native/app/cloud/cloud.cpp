// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the user's own cloud in the app (cloud.h): when it looks, and what happens to the open songs.
#include "cloud/cloud.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/notices.h"
#include "files/files.h"
#include "places/scan.h"

namespace fn::cloud {
namespace fs = std::filesystem;
using frame::Json;
std::unique_ptr<ai::KeyStore> (*testKeys)() = nullptr;
namespace {
constexpr double kGap = 30, kRetry = 60;
const char* const kKey = "cloud";  // its name in the Keychain
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
std::string stem(const std::string& p) { return str(u8(p).stem()); }
double clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::unique_ptr<ai::KeyStore> keys() { return testKeys ? testKeys() : ai::makePlatformKeyStore(); }

std::string computerName() {
  std::string s;
#ifdef _WIN32
  if (const char* n = std::getenv("COMPUTERNAME")) s = n;
  if (std::any_of(s.begin(), s.end(), [](char c) { return (unsigned char)c > 126; })) s.clear();  // in the system's old code page, not ours
#else
  char b[256] = {};
  if (gethostname(b, sizeof b - 1) == 0) s = b;
#endif
  s = s.substr(0, s.find('.'));
  for (char& c : s) if (c == '-' || c == '_') c = ' ';
  return s.empty() || s == "localhost" ? "This computer" : s;
}
std::string words(const Answer& a, const char* none) { return a.err.empty() ? none : a.err; }
}  // namespace

std::string Setup::name() const {
  if (kind == "folder") return "Folder “" + str(u8(url).filename()) + "”";
  const size_t a = url.find("://");
  const std::string s = a == std::string::npos ? url : url.substr(a + 3);
  return s.substr(0, s.find('/'));
}

Cloud::Cloud(AppCore& app) : fA(app), fKeeper(app.host().settingsDir() + "/cloud.json") {
  auto& p = fA.frame().prefs;
  p.define("cloud.place", Json(std::string()));
  p.define("cloud.computer", Json(std::string()));
  const std::string own = p.text("cloud.computer");
  fKeeper.setComputer(own.empty() ? computerName() : own);
  fKeeper.moved = [this] { fMoved = true; fA.host().wakeFromThread(); };
  const Json j = Json::parse(p.text("cloud.place"));
  Setup s{j.get("kind"), j.get("url"), j.get("user")};
  if (s.kind.empty() || s.url.empty()) return;
  fSetup = s;
  // the key is asked for on the worker, with the first look
  if (s.kind == "folder") begin(s, placeOf(s, ""));
}

Cloud::~Cloud() {
  fCancel = true;
  if (fNet) fNet->stop = true;
  fKeeper.moved = nullptr;
  fKeeper.stop();
  fSignIn.reset();
  fJobs.reset();
}

std::shared_ptr<Place> Cloud::placeOf(const Setup& s, const std::string& key) {
  if (s.kind == "folder") return folderPlace(s.url);
  return davPlace(ai::makePlatformHttp(), {s.url, s.user, key});
}

void Cloud::begin(const Setup& s, std::shared_ptr<Place> p) {
  fSetup = s;
  fKeeper.use(std::move(p), s.kind + " " + s.url + " " + s.user);
  fReady = true;
  fNext = 0;
}

bool Cloud::quiet() const {
  ui::ArrangeScreen* a = fA.arrangement();
  return !a || a->livePlay().on() || (fA.fFiles2 && fA.fFiles2->recording());
}

// ---------------------------------------------------------------- when it looks
void Cloud::saved(const std::string& path) {
  if (!on()) return;
  const bool sends = fKeeper.saved(path);
  changed();
  if (sends) look(true);
}
void Cloud::touched() { if (on() && !fRuns && clock() >= fNext) look(false); }
void Cloud::shown(bool front) {
  fFront = front;
  if (front && on()) look(true);
}
void Cloud::timeUp() {
  if (fRetry > 0 && clock() >= fRetry - 0.05) { fRetry = 0; if (on()) look(true); }
}

void Cloud::look(bool now) {
  if (!on() || (!now && clock() < fNext)) return;
  if (fRuns) { fAgain |= now; return; }
  if (quiet()) { fNext = clock() + 5; return; }
  Keeper::Rules r;
  r.send = fA.frame().prefs.flag("cloud.onSave");
  const song::Song* here = fA.fArr->song();
  for (size_t i = 0; i < fA.fTabs.size(); ++i) {
    const auto& t = fA.fTabs[i];
    const bool shown = (int)i == fA.fTab && !fA.fNoSong;
    const song::Song* s = shown ? here : t.song.get();
    const std::string& path = s ? s->path : t.path;
    if (!path.empty() && ((s ? s->dirty() : t.dirty) || (shown && fA.fArr->playing()))) r.busy.insert(path);
  }
  fRuns = true;
  fNext = clock() + kGap;
  const bool first = !fReady;
  work(fJobs, [this, r, first, s = fSetup]() -> std::function<void()> {
    if (first) {  // the first look after the start: the key comes out of the Keychain here, where it may take its time
      auto k = keys();
      const std::string key = k ? k->get(kKey) : "";
      return [this, s, key] {
        fRuns = false;
        if (key.empty()) { fReady = true; fLast = {Answer::Refused, "Sign in again"}; changed(); return; }
        if (fSetup.url == s.url) { begin(s, placeOf(s, key)); look(true); }
      };
    }
    Report got = fKeeper.sync(r);
    return [this, got = std::move(got)]() mutable { arrived(std::move(got)); };
  });
}

// what it gives back runs on the UI thread, which is woken for it
void Cloud::work(std::unique_ptr<ai::Jobs>& on, std::function<std::function<void()>()> f) {
  if (!on) on = std::make_unique<ai::Jobs>(1);
  on->run([this, jobs = on.get(), f = std::move(f)](ai::Jobs::Cancel) -> std::function<void()> {
    if (auto ui = f()) jobs->post(std::move(ui));
    fA.host().wakeFromThread();
    return {};
  });
}

void Cloud::pump() {
  if (fJobs) fJobs->pump();
  if (fSignIn) fSignIn->pump();
  if (fMoved.exchange(false)) changed();
}

void Cloud::finish() {
  for (int i = 0; i < 100; ++i) {
    if (fJobs) fJobs->wait();
    if (fSignIn) fSignIn->wait();
    pump();
    if (!fRuns && !fTrying && !fGetting) return;
  }
}

// ---------------------------------------------------------------- what came
void Cloud::arrived(Report r) {
  fRuns = false;
  const bool was = (bool)fLast;
  fLast = r.answer;
  bool again = std::exchange(fAgain, false);
  for (const Arrival& a : r.arrivals) {
    // the song may have been changed or started since the look began
    bool busy = quiet();
    for (size_t i = 0; i < fA.fTabs.size(); ++i) {
      const auto& t = fA.fTabs[i];
      const bool shown = (int)i == fA.fTab && !fA.fNoSong;
      const song::Song* s = shown ? fA.fArr->song() : t.song.get();
      if ((s ? s->path : t.path) == a.path) busy |= (s ? s->dirty() : t.dirty) || (shown && fA.fArr->playing());
    }
    if (busy) { fKeeper.drop(a); continue; }
    Settled done;
    const auto keep = [this](const std::string& path) { if (song::Song::beforeSave) song::Song::beforeSave(path); };
    if (!fKeeper.settle(a, keep, done)) { again = true; continue; }
    if (!done.copyPath.empty()) {
      movedTab(a.path, done.copyPath);
      fA.fUi.notify("“" + stem(a.path) + "” was changed on two computers, so both are kept. Yours is “" + stem(done.copyPath) + "”", 2);
    } else {
      freshTab(a.path);
      fA.fUi.notify("“" + stem(a.path) + "” updated from " + (a.on.empty() ? "your other computer" : a.on), 1);
    }
  }
  if (!fLast && was && fLast.kind != Answer::Offline && fLast.kind != Answer::Missing) fA.fUi.notify("Cloud: " + words(fLast, "it does not answer"), 2);
  changed();
  if (again) return look(true);
  if (fKeeper.unsent() && !fThen) {  // tried again by itself, also when nobody touches the computer
    fRetry = clock() + kRetry;
    fA.host().callLater(kRetry);
  }
}

// the file of an open song is another one now: its tab shows that
void Cloud::freshTab(const std::string& path) {
  for (int i = 0; i < (int)fA.fTabs.size(); ++i) {
    const bool shown = i == fA.fTab && !fA.fNoSong;
    if (!shown) {
      auto& t = fA.fTabs[(size_t)i];
      if ((t.song ? t.song->path : t.path) == path) t.song.reset();  // read again when it is clicked
      continue;
    }
    song::Song* s = fA.fArr->song();
    if (!s || s->path != path) continue;
    fA.noteTab();
    AppCore::SongTab look;
    { const auto& t = fA.fTabs[(size_t)i]; look.look = t.look; look.view = t.view; look.cursor = t.cursor; look.track = t.track; }
    fA.fTabs[(size_t)i].blank = true;  // read into the same tab
    s->path.clear();
    std::string err;
    if (fA.inNewTab([&] { return fA.fArr->open(path, err); })) fA.lookBack(look);
    else {
      if (fA.fArr->song()) fA.fArr->song()->path = path;
      fA.fUi.notify("“" + stem(path) + "” " + err, 3);
    }
  }
}

// both are kept: an open song goes on under its new name
void Cloud::movedTab(const std::string& from, const std::string& to) {
  fA.frame().timeMachine.moveSong(from, to);
  for (size_t i = 0; i < fA.fTabs.size(); ++i) {
    auto& t = fA.fTabs[i];
    const bool shown = (int)i == fA.fTab && !fA.fNoSong;
    song::Song* s = shown ? fA.fArr->song() : t.song.get();
    if ((s ? s->path : t.path) != from) continue;
    if (s) { s->path = to; s->name = stem(to); }
    t.path = to;
    t.name = stem(to);
    if (shown) {
      if (fA.fVersionsOf == from) fA.fVersionsOf = to;
      fA.frame().session.project = to;
    }
  }
  fA.frame().session.addRecent(to);
  fA.showTabs();
  fA.noteSession();
}

std::string Cloud::signText(const std::string& path) const {
  switch (fKeeper.sign(path)) {
    case Sign::InPlace: return "In your cloud";
    case Sign::Sending: return "Sending, " + std::to_string((int)(fKeeper.progress() * 100)) + " %";
    case Sign::Waiting: return fLast ? "Not sent yet" : "Saved here. Goes out later: " + words(fLast, "no connection");
    case Sign::Newer: return "A newer one waits: save or stop first";
    default: return "";
  }
}

// ---------------------------------------------------------------- Quit
bool Cloud::holdsQuit(std::function<void()> then) {
  if (fGo || !on() || !fKeeper.unsent() || !fA.frame().prefs.flag("cloud.onSave")) return false;
  if (!fRuns && !fLast) return false;  // no connection: it goes out at the next start
  if (!fRuns) look(true);
  if (!fRuns) return false;
  fThen = std::move(then);
  if (fAsk && fA.fUi.hasLayer(fAsk)) return true;
  fA.fHost.toFront();
  fAsk = ui::openDialog(fA.fUi, "Sending to your cloud", "Fortuan closes when it is done.\nClosed now, it goes out at the next start", {"Keep open", "Close now"}, [this](int a) {
    fAsk = nullptr;
    if (a == 1) letGo();
    else fThen = nullptr;
  });
  return true;
}
void Cloud::letGo() {
  fGo = true;
  auto f = std::move(fThen);
  fThen = nullptr;
  if (fAsk && fA.fUi.hasLayer(fAsk)) fA.fUi.closeLayer(fAsk);
  fAsk = nullptr;
  if (f) f();
  fGo = false;
}

// ---------------------------------------------------------------- places
void Cloud::connectFolder(const std::string& folder) { if (!folder.empty()) connect({"folder", folder, ""}, ""); }

void Cloud::connect(const Setup& s, const std::string& key) {
  if (fTrying) return;
  fTrying = true;
  fSaid = "Connecting…";
  std::shared_ptr<Place> p = placeOf(s, key);
  work(fSignIn, [this, s, key, p]() -> std::function<void()> {
    std::vector<Item> it;
    Answer a = p->list("songs", it);
    if (a && s.kind != "folder") if (auto k = keys(); !k || !k->set(kKey, key)) a = {Answer::Failed, "Key can't be kept on this computer"};
    return [this, s, p, a] {
      fTrying = false;
      // at the first sign-in "Sign in again" would not say what is wrong
      fSaid = a ? "" : a.kind == Answer::Refused && s.kind == "dav" ? "Wrong name or password" : words(a, "It does not answer");
      if (a) {
        fLast = {};
        fCode.clear();
        begin(s, p);
        fA.frame().prefs.set("cloud.place", Json(Json::object().set("kind", Json(s.kind)).set("url", Json(s.url)).set("user", Json(s.user)).dump()));
        for (size_t i = 0; i < fA.fTabs.size(); ++i) {  // the open songs go along at once
          const auto& t = fA.fTabs[i];
          const song::Song* S = (int)i == fA.fTab && !fA.fNoSong ? fA.fArr->song() : t.song.get();
          const std::string& path = S ? S->path : t.path;
          if (path.size() > 4 && path.compare(path.size() - 4, 4, ".421") == 0) fKeeper.saved(path);
        }
        look(true);
      }
      changed();
    };
  });
  changed();
}

void Cloud::signInNextcloud(const std::string& typed) {
  if (fTrying) return;
  const std::string address = cleanAddress(typed, fSaid);
  if (address.empty()) return changed();
  fTrying = true;
  fCancel = false;
  fSaid = "Say yes in your web browser…";
  if (!fNet) fNet = ai::makePlatformHttp();
  work(fSignIn, [this, address]() -> std::function<void()> {
    Login l;
    const Answer a = !fNet ? Answer{Answer::Offline, "No connection"} : nextcloudLogin(*fNet, address, [this](const std::string& page) {
      fSignIn->post([this, page] { if (!fA.host().openUrl(page)) fSaid = "Open this page: " + page; changed(); });
      fA.host().wakeFromThread();
    }, fCancel, l);
    return [this, a, l] {
      fTrying = false;
      fSaid = a.err;
      if (a) connect({"nextcloud", l.url, l.user}, l.key);
      changed();
    };
  });
  changed();
}

void Cloud::joinOwn(const std::string& typed, const std::string& code) {
  if (fTrying) return;
  const std::string address = cleanAddress(typed, fSaid, 4210);
  if (address.empty()) return changed();
  fTrying = true;
  fSaid = "Connecting…";
  if (!fNet) fNet = ai::makePlatformHttp();
  work(fSignIn, [this, address, code, me = fKeeper.computer()]() -> std::function<void()> {
    Login l;
    const Answer a = fNet ? ownServerJoin(*fNet, address, code, me, l) : Answer{Answer::Offline, "No connection"};
    return [this, a, l] {
      fTrying = false;
      fSaid = a.err;
      if (a) connect({"own", l.url, l.user}, l.key);
      changed();
    };
  });
  changed();
}

void Cloud::addComputer() {
  if (fTrying || fSetup.kind != "own") return;
  fTrying = true;
  if (!fNet) fNet = ai::makePlatformHttp();
  work(fSignIn, [this, s = fSetup]() -> std::function<void()> {
    auto k = keys();
    std::string code;
    const Answer a = fNet && k ? ownServerCode(*fNet, {s.url, s.user, k->get(kKey)}, code) : Answer{Answer::Offline, "No connection"};
    return [this, a, code] { fTrying = false; fSaid = a.err; fCode = code; changed(); };
  });
  changed();
}

void Cloud::cancel() { fCancel = true; }

void Cloud::disconnect() {
  fKeeper.use(nullptr);
  fSetup = {};
  fReady = false;
  fLast = {};
  fSaid.clear();
  fCode.clear();
  fA.frame().prefs.set("cloud.place", Json(std::string()));
  work(fSignIn, []() -> std::function<void()> { if (auto k = keys()) k->remove(kKey); return {}; });
  changed();
}

// ---------------------------------------------------------------- songs
std::string Cloud::songFolder() const {
  const std::string own = fA.frame().prefs.text("project.folder");
  if (!own.empty()) return own;
  const fs::path home = u8(places::homeFolder());
  const char* os = std::getenv("FORTUAN_SYSTEM");
  return str(os && *os ? home / "Songs" : home / "Music" / "Fortuan");
}

void Cloud::get(const std::string& song) {
  if (fGetting || !on()) return;
  fGetting = true;
  fSaid = "Getting it…";
  work(fJobs, [this, song, dir = songFolder()]() -> std::function<void()> {
    std::string path;
    const Answer a = fKeeper.fetch(song, dir, path);
    return [this, a, path] {
      fGetting = false;
      fSaid = a.err;
      changed();
      if (a) openSong(path);
    };
  });
  changed();
}
void Cloud::openSong(const std::string& path) { if (fA.openSong(path)) { fA.frame().session.project = path; fA.frame().session.addRecent(path); } }

void Cloud::takeOut(const std::string& song) {
  if (fGetting || !on()) return;
  fGetting = true;
  work(fJobs, [this, song]() -> std::function<void()> {
    const Answer a = fKeeper.takeOut(song);
    return [this, a] { fGetting = false; fSaid = a.err; changed(); };
  });
  changed();
}

void Cloud::add(const std::vector<std::string>& paths) {
  bool any = false;
  for (auto& p : paths)
    if (u8(p).extension() == ".421") { fKeeper.keepOut(p, false); fKeeper.sendNow(p); any = true; }
  if (any) look(true);
  changed();
}

void Cloud::rename(const std::string& computer) {
  fA.frame().prefs.set("cloud.computer", Json(computer));
  fKeeper.setComputer(computer.empty() ? computerName() : computer);
}

}  // namespace fn::cloud
