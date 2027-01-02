// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// For the checks that end the whole app without a word, as a power cut does (stage_safe_test, edit_safe_test): the app on
// 421Thalamus and its pretend sound card, and the same program once more as an app of its own, which gets killed.
#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/sound_page.h"
#include "files/audio.h"
#include "files/files.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "frame/settings.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"
#include "platform/fontmgr.h"
#include "song/engine.h"
#include "song/song.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::frame;
using fn::ui::View;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  std::atomic<bool> ready{false};
  void requestFrame() override {}
  void wakeFromThread() override { ready = true; }
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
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
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1000, 700, SkColorSpace::MakeSRGB()));
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double now() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
  bool until(double s, const std::function<bool()>& done) {
    for (const double end = now() + s; now() < end;) {
      if (host.ready.exchange(false)) app->engineReady();
      app->timeUp();  // Host::callLater
      if (app->needsFrame(now())) { app->draw(surf->getCanvas(), 1000, 700, 1, now()); app->frameDone({2.0, -1, 16}); }
      if (done()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    return done();
  }
  void run(double s) { until(s, [] { return false; }); }
  View* named(const std::string& t) {
    std::function<View*(View*)> find = [&](View* v) -> View* {
      if (v->hidden()) return nullptr;
      if (const std::string d = v->describe(); d == t || (d.find(t) != std::string::npos && t != "Start normally")) return v;
      for (auto& k : v->children()) if (View* f = find(k.get())) return f;
      return nullptr;
    };
    auto ls = app->ui().layers();
    for (auto it = ls.rbegin(); it != ls.rend(); ++it) if (View* f = find(*it)) return f;
    return nullptr;
  }
  void click(View* v) {
    const float z = app->ui().zoom();
    const SkRect w = v->winRect(), b = SkRect::MakeLTRB(w.fLeft * z, w.fTop * z, w.fRight * z, w.fBottom * z);
    app->pointer({PointerEvent::Move, b.centerX(), b.centerY()});
    app->pointer({PointerEvent::Down, b.centerX(), b.centerY(), 0, 1, 0});
    app->pointer({PointerEvent::Up, b.centerX(), b.centerY(), 0, 1, 0});
  }
  Json ask(const std::string& line) {
    auto a = std::make_shared<std::string>();
    app->arrangement()->engine().send(line, [a](const std::string& r) { *a = r; });
    until(5, [&] { return !a->empty(); });
    return Json::parse(*a);
  }
  void start(const std::string& dir, bool likeTheApp = false) {
    host.dir = dir;
    fs::create_directories(dir);
    app = std::make_unique<AppCore>(host, 0, likeTheApp);
  }
  bool loaded() { return until(20, [&] { return app->arrangement()->stats.loadOk; }); }
};
void env(const char* k, const char* v) {
#ifdef _WIN32
  _putenv_s(k, v);
#else
  setenv(k, v, 1);
#endif
}
// the same program as an app of its own, which is ended without a word, as a power cut does
struct Other {
#ifdef _WIN32
  PROCESS_INFORMATION p{};
  bool start(const std::string& dir, bool saved, const wchar_t* job = L"--record") {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" " + job + L" \"" + fs::path(dir).wstring() + L"\" --saved " + (saved ? L"1" : L"0");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    return CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &p) != 0;
  }
  bool ended(int& code) {
    if (WaitForSingleObject(p.hProcess, 0) != WAIT_OBJECT_0) return false;
    DWORD c = 0;
    GetExitCodeProcess(p.hProcess, &c);
    code = (int)c;
    return true;
  }
  void kill() { TerminateProcess(p.hProcess, 1); WaitForSingleObject(p.hProcess, 10000); }
  ~Other() { if (p.hThread) CloseHandle(p.hThread); if (p.hProcess) CloseHandle(p.hProcess); }
#else
  pid_t pid = -1;
  std::string exe;
  bool start(const std::string& dir, bool saved, const char* job = "--record") {
    pid = fork();
    if (!pid) {
      execl(exe.c_str(), exe.c_str(), job, dir.c_str(), "--saved", saved ? "1" : "0", (char*)nullptr);
      _exit(9);
    }
    return pid > 0;
  }
  bool ended(int& code) {
    int st = 0;
    if (waitpid(pid, &st, WNOHANG) != pid) return false;
    code = WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st);
    return true;
  }
  void kill() { int st = 0; ::kill(pid, SIGKILL); waitpid(pid, &st, 0); }
#endif
};
}  // namespace
