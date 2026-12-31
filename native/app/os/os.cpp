// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: folders, drives and copying, see os.h.
#include "os/os.h"

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "frame/json.h"
#include "platform/linux/main_thread.h"

extern char** environ;

namespace fn::os {
namespace fs = std::filesystem;
namespace {
std::string env(const char* n) { const char* v = std::getenv(n); return v ? v : ""; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string endOf(const std::string& path) {
  const size_t slash = path.find_last_of('/'), dot = path.find_last_of('.');
  return dot == std::string::npos || (slash != std::string::npos && dot < slash) ? "" : lower(path.substr(dot));
}
double nowS() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}  // namespace

bool here() { return !env("FORTUAN_SYSTEM").empty(); }
std::string stateDir() { const std::string t = env("FORTUAN_OS_STATE"); return t.empty() ? "/run/fortuan" : t; }
std::string systemTool(const std::string& name) { const std::string t = env("FORTUAN_OS_TOOLS"); return (t.empty() ? "/usr/lib/fortuan-system" : t) + "/" + name; }

// ------------------------------------------------------------------------------------------------- folders
const std::vector<Folder>& folders() {
  static const std::vector<Folder> F = [] {
    const std::string h = env("HOME") + "/";
    return std::vector<Folder>{{"songs", "Songs", h + "Songs", "note"}, {"samples", "Samples", h + "Samples", "wave"}, {"recordings", "Recordings", h + "Recordings", "record"},
                               {"exports", "Exports", h + "Exports", "export"}, {"pictures", "Pictures", h + "Pictures", "gallery"}, {"plugins", "Plug-ins", h + "Plug-ins", "plug"}, {"downloads", "Downloads", h + "Downloads", "export"}};
  }();
  return F;
}
std::string folder(const std::string& id) {
  for (const Folder& f : folders()) if (f.id == id) return f.path;
  return {};
}
void makeFolders() {
  std::error_code ec;
  for (const Folder& f : folders()) fs::create_directories(f.path, ec);
  for (const char* n : {".vst3", ".clap", ".lv2"}) {  // where plug-ins look for themselves, and where their own installers write
    const fs::path p = fs::path(env("HOME")) / n;
    if (fs::is_symlink(p, ec)) continue;
    if (fs::is_directory(p, ec)) {  // an earlier Fortuan OS: what is in it moves along
      for (const auto& e : fs::directory_iterator(p, ec)) {
        std::error_code no;
        if (const fs::path to = fs::path(folder("plugins")) / e.path().filename(); !fs::exists(to, no)) fs::rename(e.path(), to, no);
      }
      if (!fs::remove(p, ec)) continue;  // something could not move: it stays a folder of its own, and is still looked at
    }
    fs::create_directory_symlink(folder("plugins"), p, ec);
  }
}
Kind kindOf(const std::string& path, bool dir) {
  const std::string e = endOf(path);
  if (e == ".vst3" || e == ".clap" || e == ".lv2") return Kind::Plugin;
  if (dir) return Kind::Folder;
  if (e == ".421") return Kind::Song;
  for (const char* s : {".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".m4a", ".aac", ".caf", ".opus", ".w64", ".rx2", ".rex", ".rcy"}) if (e == s) return Kind::Sound;
  return Kind::Other;
}
std::string folderFor(Kind k) {
  return folder(k == Kind::Song ? "songs" : k == Kind::Plugin ? "plugins" : "samples");
}
std::string sizeText(uint64_t b) {
  char t[32];
  const double m = (double)b / 1e6;
  if (m >= 1000) std::snprintf(t, sizeof t, m >= 10000 ? "%.0f GB" : "%.1f GB", m / 1000);
  else if (m >= 1) std::snprintf(t, sizeof t, m >= 10 ? "%.0f MB" : "%.1f MB", m);
  else std::snprintf(t, sizeof t, "%.0f KB", std::max(1.0, (double)b / 1000));
  return t;
}
Room roomOf(const std::string& path) {
  struct statvfs s{};
  if (statvfs(path.c_str(), &s)) return {};
  return {(uint64_t)s.f_bavail * s.f_frsize, (uint64_t)s.f_blocks * s.f_frsize};
}

// ------------------------------------------------------------------------------------------------- drives
Drives::Drives(std::string dir, std::function<void()> wake) : fDir(std::move(dir)), fWake(std::move(wake)) {
  std::error_code ec;
  read(true);
  if (pipe2(fStop, O_CLOEXEC)) return;
  fThread = std::thread([this] {
    const int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (fd < 0) return;
    // the folder may come only with the first drive: then the one above it is watched too
    const size_t slash = fDir.find_last_of('/');
    const std::string up = fDir.substr(0, slash), name = fDir.substr(slash + 1);
    inotify_add_watch(fd, up.c_str(), IN_CREATE | IN_MOVED_TO | IN_ONLYDIR);
    int in = inotify_add_watch(fd, fDir.c_str(), IN_MOVED_TO | IN_DELETE | IN_ONLYDIR);
    if (in >= 0) { fChanged = true; fWake(); }  // what came between the first look and the watch
    for (;;) {
      pollfd p[2] = {{fd, POLLIN, 0}, {fStop[0], POLLIN, 0}};
      if (poll(p, 2, -1) < 0 && errno != EINTR) break;
      if (p[1].revents) break;
      alignas(inotify_event) char b[4096];
      bool hit = false;
      for (ssize_t n; (n = ::read(fd, b, sizeof b)) > 0;)
        for (char* at = b; at < b + n;) {
          const auto* e = (const inotify_event*)at;
          at += sizeof(inotify_event) + e->len;
          if (e->wd == in) hit = true;
          else if (e->len && name == e->name && in < 0) { in = inotify_add_watch(fd, fDir.c_str(), IN_MOVED_TO | IN_DELETE | IN_ONLYDIR); hit = true; }
        }
      if (hit) { fChanged = true; fWake(); }
    }
    close(fd);
  });
}
Drives::~Drives() {
  if (fThread.joinable()) { [[maybe_unused]] auto n = write(fStop[1], "x", 1); fThread.join(); }
  for (int f : fStop) if (f >= 0) close(f);
}
void Drives::pump() { if (fChanged.exchange(false)) read(false); }
void Drives::read(bool first) {
  std::vector<Drive> now;
  std::error_code ec;
  for (fs::directory_iterator it(fDir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string n = it->path().filename().string();
    if (n.empty() || n[0] == '.' || it->path().extension() != ".json") continue;
    std::ifstream f(it->path());
    std::stringstream s;
    s << f.rdbuf();
    bool ok = false;
    const frame::Json j = frame::Json::parse(s.str(), &ok);
    if (!ok) continue;
    Drive d;
    d.part = j.get("part");
    d.disk = j.get("disk");
    d.name = j.get("name");
    d.path = j.get("path");
    d.kind = j.get("kind");
    d.uuid = j.get("uuid");
    d.why = j.get("why");
    d.size = (uint64_t)j.getNum("size");
    if (const auto* w = j.find("write")) d.write = w->boolean();
    if (const auto* w = j.find("shared")) d.shared = w->boolean();
    if (!d.part.empty()) now.push_back(std::move(d));
  }
  std::sort(now.begin(), now.end(), [](const Drive& a, const Drive& b) { return a.shared != b.shared ? b.shared : a.name < b.name; });
  std::vector<Drive> was = std::move(fList);
  fList = now;
  if (first) return;
  auto in = [](const std::vector<Drive>& v, const Drive& d) { return std::any_of(v.begin(), v.end(), [&](const Drive& o) { return o.part == d.part && o.path == d.path; }); };
  if (onChange) onChange();
  for (const Drive& d : was) if (!in(now, d) && onGone) onGone(d);
  for (const Drive& d : now) if (!in(was, d) && onCame) onCame(d);
}
const Drive* Drives::of(const std::string& path) const {
  for (const Drive& d : fList) if (d.open() && path.compare(0, d.path.size(), d.path) == 0 && (path.size() == d.path.size() || path[d.path.size()] == '/')) return &d;
  return nullptr;
}

// ------------------------------------------------------------------------------------------------- copying
Copier::Copier(std::function<void()> wake) : fWake(std::move(wake)) {}
Copier::~Copier() {
  { std::lock_guard<std::mutex> g(fM); fEnd = true; fStopNow = true; }
  fCv.notify_all();
  if (fThread.joinable()) fThread.join();
}
void Copier::copy(std::vector<std::string> from, std::string to, Taken t, std::function<void(Result)> done) {
  std::lock_guard<std::mutex> g(fM);
  if (fJobs.empty() && !fWorking) fStopNow = false;
  fJobs.push_back({std::move(from), std::move(to), t, std::move(done)});
  if (!fThread.joinable()) fThread = std::thread([this] { loop(); });
  fCv.notify_all();
}
void Copier::stop() { fStopNow = true; }
CopyState Copier::state() const { std::lock_guard<std::mutex> g(fM); return fState; }
bool Copier::busy() const { std::lock_guard<std::mutex> g(fM); return fWorking || !fJobs.empty(); }
void Copier::pump() {
  decltype(fDone) d;
  { std::lock_guard<std::mutex> g(fM); d.swap(fDone); }
  for (auto& [f, r] : d) if (f) f(std::move(r));
}
void Copier::finish() { while (busy()) std::this_thread::sleep_for(std::chrono::milliseconds(2)); pump(); }
void Copier::loop() {
  nice(10);  // the sound and the picture go first (this thread only: on Linux each thread has its own)
  std::unique_lock<std::mutex> g(fM);
  for (;;) {
    fCv.wait(g, [&] { return fEnd || !fJobs.empty(); });
    if (fEnd) return;
    const Job j = std::move(fJobs.front());
    fJobs.pop_front();
    fWorking = true;
    fState = {true, "", j.to, 0, 0, 0};
    g.unlock();
    Result r = run(j);
    g.lock();
    fState = {};
    fWorking = false;
    if (fJobs.empty()) fStopNow = false;
    fDone.emplace_back(j.done, std::move(r));
    g.unlock();
    fWake();
    g.lock();
  }
}

namespace {
uint64_t weigh(const fs::path& p, int& files) {
  std::error_code ec;
  if (fs::is_symlink(p, ec)) return 0;
  if (!fs::is_directory(p, ec)) { ++files; const auto n = fs::file_size(p, ec); return ec ? 0 : (uint64_t)n; }
  uint64_t n = 0;
  for (fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
    if (std::error_code no; !it->is_symlink(no) && it->is_regular_file(no)) { ++files; n += (uint64_t)it->file_size(no); }
  return n;
}
std::string beside(const fs::path& dir, const std::string& name) {  // a free name: "Bass.wav", "Bass 2.wav"
  std::error_code ec;
  fs::path p = dir / name;
  if (!fs::exists(fs::symlink_status(p, ec))) return p.string();
  const std::string stem = p.stem().string(), ext = p.extension().string();
  for (int i = 2;; ++i) if (p = dir / (stem + " " + std::to_string(i) + ext); !fs::exists(fs::symlink_status(p, ec))) return p.string();
}
// the same thing as far as size and time tell; a FAT drive keeps times to two seconds
bool sameFile(const fs::path& a, const fs::path& b) {
  struct stat x{}, y{};
  return !stat(a.c_str(), &x) && !stat(b.c_str(), &y) && x.st_size == y.st_size && std::llabs((long long)x.st_mtime - (long long)y.st_mtime) <= 2;
}
}  // namespace

// written under another name first: a drive that is pulled out leaves no half file under the real one
bool Copier::one(const std::string& from, const std::string& to, std::string& err) {
  auto why = [&](const char* what) {
    err = errno == ENOSPC || errno == EDQUOT ? "it is full" : errno == EFBIG ? "this drive (FAT) takes no file over 4 GB" : errno == EROFS || errno == EACCES || errno == EPERM ? "it can only be read" : errno == EIO || errno == ENODEV ? "the drive was pulled out or is damaged" : std::string(what) + ": " + std::strerror(errno);
  };
  const int in = open(from.c_str(), O_RDONLY | O_CLOEXEC);
  if (in < 0) { why("could not be read"); return false; }
  struct stat st{};
  fstat(in, &st);
  const std::string part = to + ".part";
  const int out = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (out < 0) { why("could not be written"); close(in); return false; }
  std::vector<char> buf(1 << 20);
  bool ok = true;
  uint64_t since = 0;
  for (;;) {
    if (fStopNow) { err = "stopped"; ok = false; break; }
    ssize_t n = read(in, buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) { why("could not be read"); ok = false; break; }
    if (n == 0) break;
    for (ssize_t at = 0; at < n;) {
      const ssize_t w = write(out, buf.data() + at, (size_t)(n - at));
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) { why("could not be written"); ok = false; break; }
      at += w;
    }
    if (!ok) break;
    if ((since += (uint64_t)n) > (32u << 20)) { fdatasync(out); since = 0; }  // the progress is the drive's, not the memory's
    double t = nowS();
    bool tell = false;
    { std::lock_guard<std::mutex> g(fM); fState.done += (uint64_t)n; if (t - fWokeAt > 0.2) { fWokeAt = t; tell = true; } }
    if (tell) fWake();
  }
  if (ok && fsync(out)) { why("could not be written"); ok = false; }
  const timespec times[2] = {st.st_atim, st.st_mtim};
  if (ok) { futimens(out, times); if (st.st_mode & 0111) fchmod(out, 0755); }
  if (close(out) && ok) { why("could not be written"); ok = false; }
  close(in);
  if (ok && rename(part.c_str(), to.c_str())) { why("could not be written"); ok = false; }
  if (!ok) unlink(part.c_str());
  return ok;
}

Copier::Result Copier::run(const Job& j) {
  Result r;
  std::error_code ec;
  int files = 0;
  uint64_t all = 0;
  for (const auto& f : j.from) all += weigh(f, files);
  { std::lock_guard<std::mutex> g(fM); fState.all = all; fState.left = files; }
  fs::create_directories(j.to, ec);
  if (!fs::is_directory(j.to, ec)) { r.err = "the folder is not there"; return r; }
  if (const Room m = roomOf(j.to); m.all && all > m.free && j.t == Taken::Beside) { r.err = "it is full: " + sizeText(all) + " needed, " + sizeText(m.free) + " free"; return r; }
  auto put = [&](const fs::path& from, const std::string& to) {
    { std::lock_guard<std::mutex> g(fM); fState.name = from.filename().string(); }
    std::string e;
    const bool ok = one(from.string(), to, e);
    { std::lock_guard<std::mutex> g(fM); --fState.left; }
    if (!ok && r.err.empty()) r.err = e == "stopped" ? "" : e;
    return ok;
  };
  for (const auto& s : j.from) {
    if (fStopNow || !r.err.empty()) break;
    const fs::path from = s;
    const std::string name = from.filename().string();
    const bool dir = fs::is_directory(from, ec);
    const fs::path want = fs::path(j.to) / name;
    if (from.parent_path() == fs::path(j.to) && j.t == Taken::Newer) { ++r.same; continue; }
    if (dir && (want.string() + "/").compare(0, from.string().size() + 1, from.string() + "/") == 0 && from != want) { r.err = "a folder can't go into itself"; break; }
    if (!dir) {
      std::string to = want.string();
      if (j.t == Taken::Beside) { if (sameFile(from, want) && from != want) { ++r.same; continue; } to = beside(j.to, name); }
      else if (sameFile(from, want)) { ++r.same; std::lock_guard<std::mutex> g(fM); fState.done += (uint64_t)fs::file_size(from, ec); --fState.left; continue; }
      if (!put(from, to)) break;
      ++r.copied;
      r.made.push_back(to);
      continue;
    }
    const std::string root = j.t == Taken::Beside ? beside(j.to, name) : want.string();
    fs::create_directories(root, ec);
    bool ok = !ec;
    if (ec) r.err = ec.message();
    std::error_code walk;
    for (fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, walk), end; ok && !walk && it != end; it.increment(walk)) {
      std::error_code no;
      const std::string to = root + it->path().string().substr(from.string().size());
      if (it->is_symlink(no)) continue;  // a drive's formats have none, and one could point out of the folder
      if (it->is_directory(no)) { fs::create_directory(to, no); continue; }
      if (!it->is_regular_file(no)) continue;
      if (j.t == Taken::Newer && sameFile(it->path(), to)) { ++r.same; continue; }
      ok = put(it->path(), to);
    }
    if (!ok) break;
    ++r.copied;
    r.made.push_back(root);
  }
  r.stopped = fStopNow;
  if (const int d = open(j.to.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) { syncfs(d); close(d); }  // the names are on the drive too
  return r;
}

// ------------------------------------------------------------------------------------------------- the system's commands
void runTool(const std::vector<std::string>& args, bool root, std::function<void(bool, std::string)> done) {
  std::vector<std::string> a = args;
  if (root && env("FORTUAN_OS_TOOLS").empty()) a.insert(a.begin(), {"sudo", "-n"});
  std::thread([a, done = std::move(done)]() mutable {
    std::vector<char*> v;
    for (auto& s : a) v.push_back(const_cast<char*>(s.c_str()));
    v.push_back(nullptr);
    int p[2];
    std::string out;
    int status = 1;
    if (!pipe2(p, O_CLOEXEC)) {
      posix_spawn_file_actions_t f;
      posix_spawn_file_actions_init(&f);
      posix_spawn_file_actions_adddup2(&f, p[1], 1);
      posix_spawn_file_actions_adddup2(&f, p[1], 2);
      pid_t child = 0;
      const bool ok = posix_spawnp(&child, v[0], &f, nullptr, v.data(), environ) == 0;
      posix_spawn_file_actions_destroy(&f);
      close(p[1]);
      char b[4096];
      for (ssize_t n; ok && ((n = read(p[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR));) if (n > 0 && out.size() < 1 << 20) out.append(b, (size_t)n);
      close(p[0]);
      if (ok) waitpid(child, &status, 0);
      if (!ok) out = "It could not be started";
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    platform::onMain([done = std::move(done), ok = WIFEXITED(status) && WEXITSTATUS(status) == 0, out] { if (done) done(ok, out); });
  }).detach();
}

}  // namespace fn::os
