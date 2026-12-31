// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: headless checks of the singing networks' download and its window (singer/singer_files.h).
//   fortuan_native_singer_dl_test --out DIR
// Yes and no, progress, stop, a damaged file, no connection, the second address, the window closed and opened again,
// remove, the app closing in the middle, no disk space, and the platform's own network layer against a small server on
// this machine that stops answering. A stand-in for the network everywhere else: no real server is asked. Saves a picture
// of every state of the window in the dark and the light theme.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "ai/ai.h"
#include "core/app_core.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "singer/singer_files.h"

#ifdef FN_TEST_CURL  // net_linux.cpp is linked in: the app's main gives this
#include "platform/linux/settings_dir.h"
std::string fn::platform::settingsFolder() { return std::filesystem::temp_directory_path().string(); }
#endif

namespace fs = std::filesystem;
using namespace fn;
using singer::Stage;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  if (!ok || std::getenv("FN_VERBOSE")) std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// ---- the stand-in network: what it does next is set here
enum class Way { Whole, HoldHalf, HoldAtEnd, Offline, FirstGone, BreaksOff };
struct Net {
  std::mutex m;
  std::vector<std::string> asked;
  std::string body = std::string(3 << 20, 'x');
  std::atomic<Way> way{Way::Whole};
  std::atomic<bool> release{false};
  int count() { std::lock_guard g(m); return (int)asked.size(); }
} gNet;

constexpr int64_t kShownAll = 757590784, kShownHalf = 312ll << 20;  // the figures the window is told (the file itself is small)

struct FakeHttp : ai::Http {
  ai::HttpResponse send(const ai::HttpRequest&) override { return {0, {}, "offline", {}}; }
  ai::HttpResponse download(const std::string& url, const std::string& path, const std::function<void(int64_t, int64_t)>& progress,
                            const std::atomic<bool>* cancel) override {
    size_t n;
    { std::lock_guard g(gNet.m); gNet.asked.push_back(url); n = gNet.asked.size(); }
    const Way way = gNet.way;
    auto halted = [&] { return stop || (cancel && *cancel); };
    if (way == Way::Offline) return {0, {}, "no answer (Couldn't resolve host name)", {}};
    if (way == Way::FirstGone && n == 1) { if (progress) progress(9, 9 * 1000); return {404, {}, {}, {}}; }
    const fs::path part = fs::u8path(path + ".part");
    std::ofstream f(part, std::ios::binary);
    f.write(gNet.body.data(), (std::streamsize)(gNet.body.size() / 2));
    f.flush();
    if (progress) progress(kShownHalf, kShownAll);
    if (way == Way::BreaksOff) return {0, {}, "no answer (transfer closed)", {}};  // the .part stays: the store has to see to it
    if (way == Way::HoldAtEnd && progress) progress(kShownAll, kShownAll);
    while ((way == Way::HoldHalf || way == Way::HoldAtEnd) && !gNet.release) {
      if (halted()) return {0, {}, "stopped", {}};  // the .part stays here too
      nap(5);
    }
    f.write(gNet.body.data() + gNet.body.size() / 2, (std::streamsize)(gNet.body.size() - gNet.body.size() / 2));
    f.close();
    std::error_code ec;
    fs::rename(part, fs::u8path(path), ec);
    return {ec ? 0 : 200, {}, ec ? ec.message() : std::string(), {}};
  }
};
std::unique_ptr<ai::Http> fake() { return std::make_unique<FakeHttp>(); }
std::unique_ptr<ai::Http> none() { return nullptr; }

struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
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
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  static constexpr int W = 1280, H = 820, S = 2;  // the pictures are taken at twice the size
  Rig(const std::string& dir, const std::string& o) : out(o) {
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    host.dir = dir;
    app = std::make_unique<AppCore>(host, 50, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * S, H * S, SkColorSpace::MakeSRGB()));
    settle(1);
  }
  ui::Window& win() { return app->ui(); }
  ai::AiServices& ai() { return *app->ai(); }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    if (app->needsFrame(now)) app->draw(surf->getCanvas(), W * S, H * S, S, now);
  }
  void settle(double s = 0.4) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  // frames go by (and the thread gets time) until `done`
  bool until(const std::function<bool()>& done, double seconds = 10) {
    const auto t0 = Clock::now();
    while (!done()) {
      if (since(t0) > seconds) return false;
      frame(0.05);
      nap(5);
    }
    settle(0.3);
    return true;
  }
  singer::State state() { return singer::state(ai(), "soulx"); }
  bool phase(Stage p) { return until([&] { return state().phase == p; }); }
  ui::View* open() {
    ui::View* v = singer::openDownload(ai(), "soulx");
    settle();
    return v;
  }
  ui::View* layer() {
    for (ui::View* l : win().layers())
      if (l->describe() == "download soulx") return l;
    return nullptr;
  }
  static ui::View* find(ui::View* v, const std::string& t) {
    if (!v || v->hidden()) return nullptr;
    if (v->describe() == t) return v;
    for (auto& k : v->children())
      if (ui::View* f = find(k.get(), t)) return f;
    return nullptr;
  }
  bool shows(const std::string& t) { return find(layer(), t) != nullptr; }
  bool press(const std::string& t, ui::View* in = nullptr) {
    auto* b = static_cast<ui::Button*>(find(in ? in : layer(), t));
    if (!b || !b->onClick) return false;
    const auto f = b->onClick;
    f();
    settle();
    return true;
  }
  void close() { if (ui::View* l = layer()) win().closeLayer(l); settle(0.2); }
  void png(const std::string& name, SkRect r) {
    SkPixmap all, cut;
    surf->peekPixels(&all);
    SkIRect ir = SkRect::MakeLTRB(r.left() * S, r.top() * S, r.right() * S, r.bottom() * S).roundOut();
    if (!ir.intersect(SkIRect::MakeWH(W * S, H * S)) || !all.extractSubset(&cut, ir)) return;
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPngEncoder::Encode(&f, cut, {});
  }
  // the window in the dark and in the light theme, with a little of what is around it
  void shot(const std::string& name) {
    for (const char* th : {"light", "dark"}) {
      app->frame().prefs.set("look.theme", frame::Json(th));
      settle(0.6);
      app->draw(surf->getCanvas(), W * S, H * S, S, now, true);
      ui::View* top = layer();
      for (ui::View* l : win().layers())
        if (l != top && l->nearTo.width() > 0) top = l;  // the question beside it
      SkRect r = layer() ? layer()->winRect() : SkRect::MakeWH(W, H);
      if (top && top != layer()) r.join(top->winRect());
      png(name + "-" + th, r.makeOutset(16, 16));
    }
  }
};

// the files the download may have left in the network's folder
std::vector<std::string> leftIn(const Rig& r) {
  std::vector<std::string> v;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(fs::u8path(r.host.dir) / "models" / "soulx", ec)) v.push_back(e.path().filename().string());
  return v;
}
std::string list(const std::vector<std::string>& v) {
  std::string s;
  for (auto& f : v) s += " " + f;
  return s;
}

// ---- a server on this machine: the head and a first piece, then nothing (or the whole body)
#ifdef _WIN32
using Sock = SOCKET;
void shut(Sock s) { closesocket(s); }
#else
using Sock = int;
void shut(Sock s) { close(s); }
#endif
struct Server {
  Sock ls{};
  int port = 0;
  std::atomic<bool> quit{false}, whole{false};
  std::thread t;
  static constexpr size_t kBody = 400000;
  bool readable(Sock s) {
    fd_set f;
    FD_ZERO(&f);
    FD_SET(s, &f);
    timeval tv{0, 20000};
    return select((int)s + 1, &f, nullptr, nullptr, &tv) > 0;
  }
  Server() {
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    ls = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(ls, (sockaddr*)&a, sizeof a);
    listen(ls, 4);
    socklen_t n = sizeof a;
    getsockname(ls, (sockaddr*)&a, &n);
    port = ntohs(a.sin_port);
    t = std::thread([this] {
      while (!quit) {
        if (!readable(ls)) continue;
        const Sock c = accept(ls, nullptr, nullptr);
        char req[4096];
        recv(c, req, sizeof req, 0);
        const bool all = whole;
        const std::string head = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(kBody) + "\r\nConnection: close\r\n\r\n";
        const std::string body(all ? kBody : 1000, 'y');
        const std::string msg = head + body;
        for (size_t i = 0; i < msg.size();) {
          const auto k = send(c, msg.data() + i, (int)(msg.size() - i), 0);
          if (k <= 0) break;
          i += (size_t)k;
        }
        char z[64];
        while (!all && !quit && !(readable(c) && recv(c, z, sizeof z, 0) <= 0)) {}  // until the other side gives up
        shut(c);
      }
    });
  }
  ~Server() {
    quit = true;
    t.join();
    shut(ls);
  }
  std::string url() const { return "http://127.0.0.1:" + std::to_string(port) + "/file"; }
};

void platformLayer(const fs::path& root) {
  ai::testHttp = nullptr;
#ifndef _WIN32
  for (const char* v : {"http_proxy", "https_proxy", "all_proxy", "ALL_PROXY", "HTTPS_PROXY"}) unsetenv(v);
#endif
  auto http = ai::makePlatformHttp();
  if (!http) { std::printf("no network layer here: the platform's download is not checked\n"); return; }
  fs::create_directories(root);
  Server srv;
  const std::string path = (root / "got.bin").string();
  auto left = [&] { return fs::exists(path) || fs::exists(path + ".part"); };

  srv.whole = true;
  int64_t got = 0;
  auto r = http->download(srv.url(), path, [&](int64_t n, int64_t) { got = n; });
  std::error_code ec;
  check(r.status == 200 && fs::file_size(path, ec) == Server::kBody && !fs::exists(path + ".part"),
        "platform: a whole file arrives (" + std::to_string(r.status) + " " + r.err + ")");
  fs::remove(path, ec);

  srv.whole = false;
  std::atomic<bool> cancel{false};
  std::atomic<bool> began{false};
  Clock::time_point pressed;
  std::thread hand([&] {
    const auto t0 = Clock::now();
    while (!began && since(t0) < 5) nap(10);
    nap(500);  // nothing arrives any more
    pressed = Clock::now();
    cancel = true;
  });
  r = http->download(srv.url(), path, [&](int64_t n, int64_t) { if (n > 0) began = true; }, &cancel);
  const auto ended = Clock::now();
  hand.join();
  const double took = std::chrono::duration<double>(ended - pressed).count();
  check(r.status != 200 && took >= 0 && took < 1.6, "platform: cancel ends a download that stands still (" + std::to_string(took) + " s, " + r.err + ")");
  check(!left(), "platform: nothing of it is left");

  std::thread closing([&] { nap(600); http->stop = true; });
  const auto t1 = Clock::now();
  r = http->download(srv.url(), path, {});
  closing.join();
  check(r.status != 200 && since(t1) < 2.5 && !left(), "platform: closing the app ends it too");
}
}  // namespace

int main(int argc, char** argv) {
  fs::path out = "singer-dl-out";
  for (int i = 1; i + 1 < argc; ++i)
    if (std::string(argv[i]) == "--out") out = fs::u8path(argv[i + 1]);
  out = fs::absolute(out);
  std::error_code ec;
  fs::create_directories(out, ec);
  const std::string O = out.string();

  ai::testHttp = fake;
  auto& net = singer::netFilesForTests();
  const auto real = net;
  check(net.size() == 1 && net[0].id == "soulx" && net[0].urls.size() == 2 && net[0].urls[0].find("Fortuan421/Fortuan/releases/download/singer-models/soulx-q8.gguf") != std::string::npos &&
            net[0].urls[1].find("Fortuan-Audio/Fortuan/") != std::string::npos,
        "one network, two addresses");
  check(std::lround(net[0].file.mb) == 722, "its size: " + std::to_string(net[0].file.mb) + " MB");
  net[0].file.sha256 = ai::sha256(gNet.body.data(), gNet.body.size());

  {
    Rig r((out / "state").string(), O);
    int changed = 0, ready = 0, removing = 0;
    const auto was = r.ai().modelsChanged;
    r.ai().modelsChanged = [&changed, was] { ++changed; if (was) was(); };
    singer::onReady(r.ai(), [&](const std::string& id) { ready += id == "soulx"; });
    singer::onRemove(r.ai(), [&](const std::string& id) { removing += id == "soulx" && singer::have(r.ai().store, id); });

    // ---- no
    ui::View* v = r.open();
    check(v && r.layer() == v && r.shows("Real Singer") && r.shows("Download") && r.shows("Not now"), "the window asks");
    check(r.shows("Optional. Everything stays on this computer."), "it says it is optional and stays here");
    check(singer::openDownload(r.ai(), "soulx") == v && r.win().layers().size() == 1, "asked again: the same window");
    check(!singer::openDownload(r.ai(), "no such network"), "an unknown network has no window");
    r.shot("1-ask");
    check(r.press("Not now") && !r.layer(), "Not now closes it");
    check(gNet.count() == 0 && leftIn(r).empty() && r.state().phase == Stage::Idle, "no: nothing was asked for or written");

    // ---- yes, then the window closed and opened again while it loads
    gNet.way = Way::HoldHalf;
    r.open();
    check(r.press("Download"), "Download");
    check(r.until([&] { return r.state().megabytes > 0 && r.shows("312 of 722 MB"); }), "progress in megabytes");
    check(r.state().phase == Stage::Loading && std::abs(r.state().fraction - 312.0 * 1048576 / kShownAll) < 0.01, "progress as a fraction");
    check(r.shows("Stop") && !r.shows("Download"), "while it loads: Stop");
    r.shot("2-loading");
    r.close();
    r.settle(0.5);
    r.open();
    check(r.shows("312 of 722 MB") && r.shows("Stop") && gNet.count() == 1, "closed and opened: it goes on, one download");
    singer::start(r.ai(), "soulx");
    check(gNet.count() == 1, "asked to start twice: still one");

    // ---- stop
    const auto t0 = Clock::now();
    check(r.press("Stop"), "Stop");
    check(r.state().phase == Stage::Idle && r.shows("Download"), "stopped: it asks again");
    check(r.until([&] { return leftIn(r).empty(); }, 3) && since(t0) < 2, "stop leaves no file:" + list(leftIn(r)));
    check(ready == 0 && changed == 0 && singer::state(r.ai(), "soulx").error.empty(), "and is no failure");

    // ---- stop and straight on again
    r.press("Download");
    r.until([&] { return r.state().megabytes > 0; });
    r.press("Stop");
    r.press("Download");
    check(r.until([&] { return r.state().megabytes > 0 && r.state().phase == Stage::Loading; }), "Download right after Stop starts afresh");
    r.press("Stop");
    r.until([&] { return leftIn(r).empty(); }, 3);
    check(leftIn(r).empty(), "nothing left after that");

    // ---- no connection, then try again
    gNet.way = Way::Offline;
    gNet.asked.clear();
    r.press("Download");
    check(r.phase(Stage::Failed) && r.state().error == "No connection. Check internet.", "offline: " + r.state().error);
    check(gNet.count() == 2 && leftIn(r).empty(), "both addresses were asked, nothing written");
    check(r.shows("No connection. Check internet.") && r.shows("Try again") && r.shows("Not now"), "the reason and Try again");
    r.shot("3-failed");
    r.close();
    r.open();
    check(r.shows("Try again"), "opened again it still says why");

    // ---- checking
    gNet.way = Way::HoldAtEnd;
    gNet.release = false;
    r.press("Try again");
    check(r.phase(Stage::Checking) && r.shows("Checking file…") && r.shows("Stop"), "all here: checking");
    r.shot("4-checking");
    gNet.release = true;
    check(r.phase(Stage::Ready), "ready after the check: " + r.state().error);
    check(leftIn(r) == std::vector<std::string>{"soulx-q8.gguf"}, "one file, under its own name:" + list(leftIn(r)));
    check(singer::have(r.ai().store, "soulx") && fs::exists(fs::u8path(singer::pathOf(r.ai().store, "soulx"))), "have and pathOf");
    check(ready == 1 && changed == 1, "the app is told once (" + std::to_string(ready) + ", " + std::to_string(changed) + ")");
    check(r.shows("Ready") && r.shows("Vocal now sings with a real voice.") && r.shows("Remove") && r.shows("Done") && !r.shows("Optional") && !r.shows("Download"), "Ready: Done, and Remove");
    r.shot("5-ready");
    int drawn = 0;
    for (int i = 0; i < 120; ++i) { r.now += 1 / 60.0; drawn += r.app->needsFrame(r.now); }
    check(drawn == 0, "nothing moves afterwards: no frames (" + std::to_string(drawn) + ")");

    // ---- remove, with a question
    r.press("Remove");
    ui::View* ask = nullptr;
    for (ui::View* l : r.win().layers())
      if (l != r.layer()) ask = l;
    check(ask && r.find(ask, "Keep") && r.find(ask, "Remove"), "Remove asks first");
    r.shot("6-remove");
    r.press("Keep", ask);
    check(singer::have(r.ai().store, "soulx") && removing == 0, "Keep keeps it");
    r.press("Remove");
    for (ui::View* l : r.win().layers())
      if (l != r.layer()) ask = l;
    r.press("Remove", ask);
    check(!singer::have(r.ai().store, "soulx") && leftIn(r).empty() && r.shows("Download"), "removed; it may be had again");
    check(removing == 1 && changed == 2, "told while the file was still there, and afterwards");

    // ---- the first address is gone
    gNet.way = Way::FirstGone;
    gNet.asked.clear();
    r.press("Download");
    check(r.phase(Stage::Ready) && gNet.count() == 2 && gNet.asked[0] == net[0].urls[0] && gNet.asked[1] == net[0].urls[1], "the second address serves");
    singer::remove(r.ai(), "soulx");

    // ---- a damaged file
    gNet.way = Way::Whole;
    gNet.asked.clear();
    net[0].file.sha256 = std::string(64, '0');
    singer::start(r.ai(), "soulx");
    check(r.phase(Stage::Failed) && r.state().error == "File arrived damaged, so it was not used.", "wrong checksum: " + r.state().error);
    check(leftIn(r).empty() && gNet.count() == 1 && !singer::have(r.ai().store, "soulx"), "it is not kept:" + list(leftIn(r)));
    r.open();
    r.shot("7-damaged");
    net[0].file.sha256 = ai::sha256(gNet.body.data(), gNet.body.size());

    // ---- breaks off half way
    gNet.way = Way::BreaksOff;
    gNet.asked.clear();
    r.press("Try again");
    check(r.phase(Stage::Failed) && r.state().error == "Download broke off. Check internet.", "broken: " + r.state().error);
    check(leftIn(r).empty() && gNet.count() == 1, "no .part or .download stays:" + list(leftIn(r)));

    // ---- no room on the disk
    const double mb = net[0].file.mb;
    net[0].file.mb = 1e12;
    gNet.way = Way::Whole;
    gNet.asked.clear();
    r.press("Try again");
    check(r.phase(Stage::Failed) && r.state().error == "Not enough disk space: 1000000000100 MB needed.", "disk: " + r.state().error);
    check(gNet.count() == 0 && leftIn(r).empty(), "nothing was fetched");
    net[0].file.mb = mb;

    // ---- not published: never fetched unchecked outside a test
    net[0].file.sha256 = "PENDING";
    ai::testHttp = nullptr;
    gNet.asked.clear();
    singer::start(r.ai(), "soulx");
    check(r.state().phase == Stage::Failed && gNet.count() == 0 && leftIn(r).empty(), "without a checksum nothing is fetched: " + r.state().error);
    ai::testHttp = fake;
    net[0].file.sha256 = ai::sha256(gNet.body.data(), gNet.body.size());

    // ---- it arrives while the window is closed
    r.close();
    gNet.way = Way::HoldHalf;
    gNet.release = false;
    const int before = ready;
    singer::start(r.ai(), "soulx");
    r.until([&] { return r.state().megabytes > 0; });
    gNet.release = true;
    check(r.until([&] { return ready == before + 1; }) && r.state().phase == Stage::Ready, "arrives with the window closed: the app is told");
    r.open();
    check(r.shows("Ready"), "and the window says Ready");
  }

  // ---- the app closes in the middle
  {
    auto r = std::make_unique<Rig>((out / "state-close").string(), O);
    gNet.way = Way::HoldHalf;
    gNet.release = false;
    r->open();
    r->press("Download");
    r->until([&] { return r->state().megabytes > 0; });
    check(!leftIn(*r).empty(), "half a file is there while it loads");
    const fs::path dir = fs::u8path(r->host.dir) / "models" / "soulx";
    const auto t0 = Clock::now();
    r->app.reset();
    check(since(t0) < 2, "the app closes at once (" + std::to_string(since(t0)) + " s)");
    check(fs::is_empty(dir), "and leaves nothing");
  }

  // ---- a build that cannot download (the browser)
  {
    ai::testHttp = none;
    Rig r((out / "state-web").string(), O);
    check(!r.open() && !r.layer(), "no network layer: no window that offers what can't be had");
    singer::start(r.ai(), "soulx");
    check(r.state().phase == Stage::Idle, "nothing starts");
  }

  net = real;
  platformLayer(out / "server");

  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
