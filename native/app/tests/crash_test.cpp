// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: crash reports (crash/). The test starts itself again as a small program that really crashes, in every way
// that matters, and reads what that left; then what is sent, and which names never go in.
//   fortuan_native_crash_test --out DIR      (exit 0 = every check passed)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "crash/crash.h"
#include "frame/json.h"

namespace fs = std::filesystem;
using namespace fn;

#if defined(_MSC_VER)
#define OWN __declspec(noinline)
#else
#define OWN __attribute__((noinline))
#endif

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}

volatile int gSink = 0;
int* volatile gNowhere = nullptr;
void (*volatile gNoCode)() = nullptr;
OWN void writes() { *gNowhere = 1; gSink = gSink + 1; }
OWN void deeper() { writes(); gSink = gSink + 1; }
OWN int endless(int n) {
  volatile char room[2000];
  room[n % 2000] = (char)n;
  return endless(n + 1) + room[(n * 7) % 2000];
}

// the small program: the last steps of somebody, then the end
OWN int child(const std::string& how, const std::string& dir) {
#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
  crash::begin(dir, "9.999", "77", "test-x64");
  crash::about("Test OS 1", "Test card");
  crash::names = [] { return std::vector<std::string>{"My secret song", "Vocals"}; };
  crash::state = [] { return std::string("12 tracks, playing"); };
  for (int i = 0; i < 80; ++i) crash::step("step " + std::to_string(i));
  crash::step("edit: Volume Vocals");
  crash::step("edit: Volume Vocals");
  { crash::Doing d("command done.before"); }
  crash::Doing d("command file.save");
  if (how == "write") deeper();
  if (how == "jump") gNoCode();
  if (how == "abort") std::abort();
  if (how == "stack") gSink = endless(1);
  if (how == "thread") { std::thread t([] { deeper(); }); t.join(); }
  if (how == "kill" || how == "lives") { std::printf("ready\n"); std::fflush(stdout); std::this_thread::sleep_for(std::chrono::seconds(how == "kill" ? 30 : 3)); }
  crash::end();
  if (how == "late") deeper();
  return 0;
}

// starts it, waits for its end; kill = ends it from outside in the middle
int run(const std::string& self, const std::string& how, const std::string& dir, bool kill = false, bool wait = true) {
  const bool stop = kill;
#ifdef _WIN32
  std::string line = "\"" + self + "\" --child " + how + " \"" + dir + "\"";
  STARTUPINFOA si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return -1;
  if (stop) { Sleep(1500); TerminateProcess(pi.hProcess, 9); }
  if (!wait) { Sleep(1000); return 0; }
  WaitForSingleObject(pi.hProcess, 30000);
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return (int)code;
#else
  const char* av[] = {self.c_str(), "--child", how.c_str(), dir.c_str(), nullptr};
  pid_t p = 0;
  if (posix_spawn(&p, self.c_str(), nullptr, nullptr, const_cast<char* const*>(av), environ)) return -1;
  if (stop) { usleep(1500000); ::kill(p, SIGKILL); }
  if (!wait) { usleep(1000000); return 0; }
  int st = 0;
  waitpid(p, &st, 0);
  return WIFSIGNALED(st) ? 1000 + WTERMSIG(st) : WEXITSTATUS(st);
#endif
}

// reads what is left, in a program of its own: begin() is once per run
int look(const std::string& dir) {
  crash::begin(dir, "9.999", "78", "test-x64");
  if (const crash::Report* r = crash::last()) std::printf("%s", crash::bodyOf(*r, "I pressed \"save\"\n").c_str());
  crash::end();
  return 0;
}
std::string looked(const std::string& self, const std::string& dir) {
#ifdef _WIN32
  FILE* p = _popen(("\"\"" + self + "\" --look \"" + dir + "\"\"").c_str(), "r");
#else
  FILE* p = popen(("\"" + self + "\" --look \"" + dir + "\"").c_str(), "r");
#endif
  std::string s;
  char b[4096];
  for (size_t n; p && (n = std::fread(b, 1, sizeof b, p)) > 0;) s.append(b, n);
#ifdef _WIN32
  if (p) _pclose(p);
#else
  if (p) pclose(p);
#endif
  return s;
}
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc == 4 && !std::strcmp(argv[1], "--child")) return child(argv[2], argv[3]);
  if (argc == 3 && !std::strcmp(argv[1], "--look")) return look(argv[2]);
  std::string out = "crash-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  out = fs::absolute(out).string();
  fs::remove_all(out);
  const std::string self = fs::absolute(argv[0]).string();
  auto place = [&](const std::string& n) { fs::create_directories(out + "/" + n); return out + "/" + n; };

  for (const std::string how : {"write", "jump", "abort", "stack", "thread"}) {
    const std::string dir = place(how);
    const int code = run(self, how, dir);
#ifndef _WIN32
    check(code >= 1000, how + ": the program ends as the system ends it (" + std::to_string(code) + ")");
#else
    check(code != 0, how + ": the program ends as the system ends it (" + std::to_string(code) + ")");
#endif
    const std::string text = looked(self, dir);
    bool ok = false;
    const frame::Json j = frame::Json::parse(text, &ok);
    const frame::Json *stack = j.find("stack"), *trail = j.find("trail");
    check(ok && j.get("kind") == "crash" && j.get("ver") == "9.999" && j.get("build") == "77" && j.get("os") == "Test OS 1", how + ": a report is there");
    if (!ok || !stack || !trail) continue;
    std::printf("     %s, %s:", j.get("what").c_str(), j.get("thread").c_str());
    int own = 0;
    for (size_t i = 0; i < stack->a.size(); ++i) { const std::string f = stack->a[i].str(); if (f.rfind("Fortuan+0x", 0) == 0) ++own; if (i < 8) std::printf(" %s", f.c_str()); }
    std::printf("\n");
    check(!j.get("what").empty(), how + ": what happened");
    check((j.get("thread") == "main") == (how != "thread"), how + ": on which thread (" + j.get("thread") + ")");
    check(own >= (how == "stack" ? 20 : how == "write" ? 3 : 2), how + ": the way through the program, " + std::to_string(own) + " places of its own");
    if (how == "write") check(stack->a[0].str().rfind("Fortuan+0x", 0) == 0, "write: the first place is where it crashed");
    check(trail->a.size() == 64, how + ": the last 64 steps");
    check(trail->a.back().str().find("command file.save") != std::string::npos && j.get("now") == "12 tracks, playing", how + ": what was done last, and in which state");
    check(text.find("Vocals") == std::string::npos && text.find("edit: Volume * x2") != std::string::npos, how + ": a step that repeats is one line, without the track's name");
    check(j.get("note") == "I pressed \"save\"\n" && text.size() < 20000, how + ": the note goes with it, small enough for the server");
    check(looked(self, dir).empty(), how + ": it comes once");
  }

  {
    const std::string dir = place("well");
    check(run(self, "well", dir) == 0 && looked(self, dir).empty(), "a run that ends well leaves no report");
  }
  {
    const std::string dir = place("late");
    run(self, "late", dir);
    check(frame::Json::parse(looked(self, dir)).get("kind") == "crash", "a crash while closing is one too");
  }
  {
    const std::string dir = place("kill");
    run(self, "kill", dir, true);
    const frame::Json j = frame::Json::parse(looked(self, dir));
    check(j.get("kind") == "froze" && j.get("what") == "ended during command file.save", "ended from outside in the middle of a command: it hung there");
  }
  {
    const std::string dir = place("two");
    run(self, "lives", dir, false, false);
    check(looked(self, dir).empty(), "a copy that still runs is no crash");
    std::this_thread::sleep_for(std::chrono::seconds(4));
  }
  {
    const std::string dir = place("broken");
    std::FILE* f = std::fopen((dir + "/last-steps.bin").c_str(), "wb");
    std::fputs("not a trail", f);
    std::fclose(f);
    check(looked(self, dir).empty(), "a damaged file is no report");
  }

  {  // names
    const std::vector<std::string> n{"Bass", "Bass 2", "A", "Mix", "\xC3\x9C"};
    check(crash::without("Volume Bass 2", n) == "Volume *", "the longer name goes first");
    check(crash::without("Add Mixer", n) == "Add Mixer", "a short name does not eat words");
    check(crash::without("Send to A", n) == "Send to *", "but goes where it stands alone");
    check(crash::without("Delete clip Hey you", {}) == "Delete clip", "what is deleted keeps no name");
    check(crash::without("Load \"My song\"", {}) == "Load ", "nothing in quotes");
  }
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
