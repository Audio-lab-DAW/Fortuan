// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// SoulX behind the interface (network.h): starts fortuan-singer when there is a line to sing and talks to it (sing_main.cpp has the lines).
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <mutex>
#include <sstream>

#include "ai/child.h"
#include "singer/network.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fn::singer {
namespace fs = std::filesystem;

namespace {
std::string u8(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }

class Soulx : public Network {
 public:
  explicit Soulx(SoulxAt at) : fAt(std::move(at)) {}

  std::string id() const override { return "soulx-mf-4"; }  // the few-step weights, four steps
  bool here() const override { std::error_code ec; const std::string f = fAt.file(); return !fAt.program.empty() && !f.empty() && fs::is_regular_file(fs::u8path(f), ec); }
  bool fast() const override { return fAt.chip; }
  std::string broken() const override { return fBroken; }

  void sing(const Line& line, const std::string& file, Done done) override {
    if (!fBroken.empty()) return done(false, fBroken);
    fDone = std::move(done);
    fStopping = false;
    char b[96];
    std::string l = (line.along.empty() ? "sing " : "follow ") + std::to_string(++fJob) + " " + line.who + " 4 " + std::to_string(line.seed) + " " + std::to_string(line.notes.size());
    for (const Syl& n : line.notes) {
      const long ms = std::lround(n.sec * 1000);  // in whole numbers: a comma from the computer's language never gets in
      std::snprintf(b, sizeof b, " %ld.%03ld %s %d %d", ms / 1000, ms % 1000, n.word.empty() ? "-" : n.word.c_str(), n.pitch, n.type);
      l += b;
    }
    if (!line.along.empty()) {
      l += " " + std::to_string(line.along.size());
      for (int c : line.along) l += " " + std::to_string(c);
    }
    l += " " + file;
    if (!line.along.empty()) l += "\t" + line.first;
    if (!fChild && !start()) { fBroken = "the singer did not start"; return finish(false, fBroken); }
    fChild->say(l);
  }
  void stop() override { if (fChild && fDone && !fStopping) { fStopping = true; fChild->say("stop"); } }
  void rest() override {
    fChild.reset();  // its reading thread has ended after this
    fPost.lines.clear();
    fPost.ended = false;
    finish(false, "");
  }
  void poll() override {
    std::deque<std::string> l;
    bool end = false;
    {
      std::lock_guard<std::mutex> g(fPost.m);
      l.swap(fPost.lines);
      std::swap(end, fPost.ended);
    }
    for (const std::string& s : l) heard(s);
    if (end) ended();
  }

 private:
  bool start() {
    fChild = std::make_unique<ai::Child>();
    std::error_code ec;
    fs::create_directories(fs::u8path(fAt.logs), ec);
    if (fChild->start({fAt.program, fAt.file(), fAt.chip ? "1" : "0", std::to_string(fAt.threads)}, fAt.logs + "/singer.txt",
                      [this](const std::string& l) { std::lock_guard<std::mutex> g(fPost.m); fPost.lines.push_back(l); },
                      [this](int) { std::lock_guard<std::mutex> g(fPost.m); fPost.ended = true; })) return true;
    fChild.reset();
    return false;
  }
  void heard(const std::string& l) {
    std::istringstream in(l);
    std::string what, job, why;
    in >> what;
    if (what == "no") { std::getline(in >> std::ws, why); fBroken = why.empty() ? "it does not run on this computer" : why; return; }  // it ends now
    in >> job;
    if (job != std::to_string(fJob)) return;
    std::getline(in >> std::ws, why);
    if (what == "done") { fFell = 0; finish(true, ""); }
    else if (what == "stopped") finish(false, "");
    else if (what == "failed") finish(false, why.empty() ? "it could not sing this line" : why);
  }
  void ended() {  // by itself: not enough memory, or this processor can't do it
    fChild.reset();
    if (fBroken.empty() && ++fFell >= 3) fBroken = "the singer stopped three times";
    if (fDone) finish(false, fBroken.empty() ? "the singer stopped" : fBroken);
  }
  void finish(bool ok, const std::string& why) { Done d = std::move(fDone); fDone = nullptr; if (d) d(ok, why); }

  SoulxAt fAt;
  struct { std::mutex m; std::deque<std::string> lines; bool ended = false; } fPost;  // what the program said, from the reading thread
  std::unique_ptr<ai::Child> fChild;  // after fPost: it ends first
  Done fDone;
  std::string fBroken;
  int fJob = 0, fFell = 0;
  bool fStopping = false;
};
}  // namespace

std::unique_ptr<Network> makeSoulx(SoulxAt at) { return std::make_unique<Soulx>(std::move(at)); }

std::string singerProgram() {
  fs::path me;
  std::error_code ec;
#if defined(_WIN32)
  wchar_t b[4096];
  const DWORD n = GetModuleFileNameW(nullptr, b, 4096);
  if (n && n < 4096) me = std::wstring(b, n);
  const char* name = "fortuan-singer.exe";
#elif defined(__APPLE__)
  char b[4096];
  uint32_t n = sizeof b;
  if (_NSGetExecutablePath(b, &n) == 0) me = b;
  const char* name = "fortuan-singer";
#elif defined(__EMSCRIPTEN__)
  const char* name = "";
#else
  me = fs::read_symlink("/proc/self/exe", ec);
  const char* name = "fortuan-singer";
#endif
  if (me.empty()) return "";
  const fs::path p = me.parent_path() / name;
  return fs::is_regular_file(p, ec) ? u8(p) : "";
}

}  // namespace fn::singer
