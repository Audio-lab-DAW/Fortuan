// Throwaway (branch feedback-live-check, never merged): the Feedback window against the real server, over the real network.
#include <algorithm>
#include <chrono>
#include <fstream>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/text_area.h"
#include "core/ui/widgets.h"
#include "feedback/feedback.h"
#include "fn_version.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"

#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ui;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
// the same code as in the three main files, which a test cannot link
std::string realSystem() {
#if defined(__APPLE__)
  char v[64] = {}; size_t n = sizeof v - 1;
  sysctlbyname("kern.osproductversion", v, &n, nullptr, 0);
  const std::string s = v;
  return "macOS " + s.substr(0, s.find('.', s.find('.') + 1));
#elif defined(_WIN32)
  using Ask = LONG(WINAPI*)(OSVERSIONINFOW*);
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof v;
  const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  const auto ask = nt ? reinterpret_cast<Ask>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion"))) : nullptr;
  if (!ask || ask(&v) != 0) return "Windows";
  return std::string("Windows ") + (v.dwBuildNumber >= 22000 ? "11" : "10") + " (" + std::to_string(v.dwBuildNumber) + ")";
#else
  std::ifstream f("/etc/os-release");
  for (std::string l; std::getline(f, l);)
    if (l.rfind("PRETTY_NAME=", 0) == 0) {
      l = l.substr(12);
      l.erase(std::remove(l.begin(), l.end(), '"'), l.end());
      return l;
    }
  return "Linux";
#endif
}
#if defined(__linux__)
}  // namespace
namespace fn::platform { std::string settingsFolder() { return "."; } }
namespace {
#endif
struct TestHost : Host {
  std::string dir, clip;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  std::string systemName() override { return realSystem(); }
  double displayHz() override { return 60; }
};

template <class F>
View* findIn(View* v, F&& f) {
  if (v->hidden()) return nullptr;
  if (f(v)) return v;
  for (auto& k : v->children()) if (View* r = findIn(k.get(), f)) return r;
  return nullptr;
}

// the system's own network, only written down
std::mutex gM;
struct Seen { std::string method, url, sent, got, err; int status; };
std::vector<Seen> gSeen;
std::unique_ptr<ai::Http> realHttp();
struct Watched : ai::Http {
  std::unique_ptr<ai::Http> in = realHttp();
  ai::HttpResponse send(const ai::HttpRequest& r) override {
    ai::HttpResponse a = in ? in->send(r) : ai::HttpResponse{0, "", "no network layer"};
    std::lock_guard<std::mutex> l(gM);
    gSeen.push_back({r.method, r.url, r.body, a.body, a.err, a.status});
    std::printf("     %s %s -> %d %s %s\n", r.method.c_str(), r.url.c_str(), a.status, a.body.substr(0, 90).c_str(), a.err.c_str());
    return a;
  }
};
std::unique_ptr<ai::Http> watched() { return std::make_unique<Watched>(); }
std::unique_ptr<ai::Http> realHttp() {
  ai::testHttp = nullptr;
  auto h = ai::makePlatformHttp();
  ai::testHttp = watched;
  return h;
}
std::vector<Seen> seen() { std::lock_guard<std::mutex> l(gM); return gSeen; }

struct Rig {
  TestHost host;
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1280, 800, SkColorSpace::MakeSRGB()));
  std::unique_ptr<AppCore> app;
  double now = 0;
  explicit Rig(const std::string& dir) {
    host.dir = dir;
    app = std::make_unique<AppCore>(host, 0, false);
    settle(0.2);
    app->newSong("");
    settle(0.5);
  }
  ~Rig() { app->frame().shutdown(); }
  void settle(double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) { app->draw(surf->getCanvas(), 1280, 800, 1, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
    }
  }
  void shot(const std::string& f) { SkFILEWStream o(f.c_str()); SkPixmap pm; if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&o, pm, {}); }
  View* win() { for (View* l : app->ui().layers()) if (l->winId == "help.feedback") return l; return nullptr; }
  View* named(const std::string& n) { return win() ? findIn(win(), [&](View* v) { return v != win() && v->describe() == n; }) : nullptr; }
  bool until(const std::function<bool()>& f) { for (int i = 0; i < 1500 && !f(); ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); settle(0.05); } settle(0.1); return f(); }
  void click(View* v) {
    const SkRect r = v->winRect();
    for (auto k : {PointerEvent::Move, PointerEvent::Down, PointerEvent::Up}) { PointerEvent e; e.kind = k; e.x = r.centerX(); e.y = r.centerY(); e.button = 0; e.clicks = 1; app->pointer(e); settle(0.04); }
    settle(0.1);
  }
  void key(Key k, uint32_t mods = 0) { KeyEvent e; e.key = k; e.mods = mods; app->key(e); settle(0.05); }
  void type(const std::string& s) { TextEvent e; e.utf8 = s; app->text(e); settle(0.1); }
  std::string words() { return static_cast<TextArea*>(app->ui().focused())->value(); }
};
}  // namespace

int main(int argc, char** argv) {
  std::string out = "feedback-live-out", tag = "local";
  for (int i = 1; i + 1 < argc; ++i) { if (std::string(argv[i]) == "--out") out = argv[i + 1]; if (std::string(argv[i]) == "--tag") tag = argv[i + 1]; }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  out = fs::absolute(out).string();
  fs::remove_all(out);
  fs::create_directories(out + "/state");
  ai::testHttp = watched;
  const std::string real = feedback::server;
  const std::string text = "Fortuan test, please ignore (" + tag + "): caf\xC3\xA9 \xC3\xBC \xF0\x9F\x8E\xA7 \"quoted\" back\\slash\nsecond line \xE4\xBD\xA0";
  {  // no connection: a name that nobody has, over the system's own network layer
    feedback::server = "https://no-such-server.invalid";
    Rig r(out + "/state");
    r.app->frame().cmds.run("help.feedback");
    r.settle(0.4);
    check(r.win() != nullptr && seen().empty(), "the window opens, nothing goes out");
    if (!r.win()) return 1;
    auto* T = static_cast<TextArea*>(r.app->ui().focused());
    r.host.clip = text;
    r.key(Key::V, kPrimary);
    check(r.words() == text, "the words are in the field");
    r.click(r.named("Send"));
    check(r.until([&] { return r.named("No connection. Your words are kept.") != nullptr; }) && seen().size() == 1 && seen()[0].status == 0, "no connection: the window says so");
    check(T->value() == text, "and the words stay in the field");
    r.shot(out + "/no-connection.png");
    r.settle(1);
  }
  {  // Fortuan starts again, now with the real server
    feedback::server = real;
    Rig r(out + "/state");
    r.app->frame().cmds.run("help.feedback");
    r.settle(0.4);
    check(r.words() == text, "after a restart the words are there again");
    if (View* v = r.named("Recording")) r.click(v);
    View* who = findIn(r.win(), [](View* v) { return v->describe().rfind("Email or", 0) == 0; });
    r.click(who);
    r.type("test-" + tag);
    r.click(r.named("Send"));
    const bool there = r.until([&] { return r.named("Thank you. It arrived.") != nullptr || r.named("No connection. Your words are kept.") != nullptr; }) && r.named("Thank you. It arrived.");
    check(there, "the real server takes it");
    r.shot(out + "/thanks.png");
    if (there) {
      std::printf("STORED %s id=%s\nSENT %s\n", tag.c_str(), frame::Json::parse(seen()[1].got).get("id").c_str(), seen()[1].sent.c_str());
      check(r.until([&] { return seen().size() >= 3 && !r.app->frame().prefs.text("feedback.page").empty(); }), "the newest questions come back and are kept");
      r.click(r.named("Write another"));
      r.settle(0.3);
      r.type("Fortuan test, please ignore (" + tag + "), taken back");
      r.key(Key::Enter, kPrimary);
      check(r.until([&] { return r.named("Take it back") != nullptr; }), "a second one arrives");
      r.click(r.named("Take it back"));
      check(r.until([&] { return r.named("Taken back. Nothing of it is kept.") != nullptr; }) && seen().back().method == "DELETE" && seen().back().got.find("\"gone\":true") != std::string::npos, "and is taken back: the server says it is gone");
    }
  }
  ai::testHttp = nullptr;
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
