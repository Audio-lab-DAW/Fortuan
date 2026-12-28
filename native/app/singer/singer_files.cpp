// Fortuan Native: the singing networks and their downloads (singer_files.h).
// A download has a thread of its own and not one of AiServices' two job threads (ai/net.h, Jobs): 700 MB takes long on a
// slow line, and with one of the two held, a second long job (a stem split, a Cortex model) would leave none for the rest.
// The thread touches nothing of the app: it has its own network layer and model store. What it found out is taken over on
// the UI thread by a view without size that wakes on the window's frame clock while a download runs (as ai.cpp's pump).
// That view ends and joins the threads when the app closes.
#include "singer/singer_files.h"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <thread>

#include "ai/ai.h"
#include "yoga/Yoga.h"

namespace fn::singer {
namespace {

// The SHA-256 of soulx-q8.gguf; .github/workflows/singer-models.yml reads this line and publishes nothing else.
// "PENDING" = not known yet: only tests may download then.
constexpr const char* kSoulxSha256 = "d7b9155e35591f3b49abc285b68feeaf82e3bced24b492d5cf46f67204889b4b";
constexpr double kSoulxBytes = 757590784;

std::vector<NetFile> makeList() {
  NetFile s;
  s.id = "soulx";
  s.name = "Real Singer";
  s.by = "SoulX-Singer by Soul-AILab";
  s.licence = "Apache 2.0";
  s.link = "https://github.com/Soul-AILab/SoulX-Singer";
  s.what = "Makes Vocal sound like a real singer.";
  s.file.id = "soulx";
  s.file.file = "soulx-q8.gguf";
  s.file.sha256 = kSoulxSha256;
  s.file.mb = kSoulxBytes / 1048576.0;
  s.file.licence = s.licence;
  s.urls = {"https://github.com/Fortuan-Audio/Fortuan/releases/download/singer-models/soulx-q8.gguf",
            "https://github.com/Audio-lab-DAW/Fortuan421/releases/download/singer-models/soulx-q8.gguf"};
  return {s};
}
std::vector<NetFile>& list() {
  static std::vector<NetFile> v = makeList();
  return v;
}

// the reason in plain words
std::string plain(const std::string& e, double megabytes) {
  auto has = [&](const char* s) { return e.find(s) != std::string::npos; };
  if (has("disk space")) return "Not enough disk space:" + e.substr(e.find(':') + 1) + ".";
  if (has("checksum")) return "File arrived damaged, so it was not used.";
  if (has("server answered")) return "Server could not send file (" + e.substr(e.rfind(' ') + 1) + ").";
  if (has("could not write")) return "Could not save file. Check disk.";
  if (has("libcurl")) return "Install libcurl to go online.";
  return megabytes >= 1 ? "Download broke off. Check internet." : "No connection. Check internet.";
}

// one download, on its own thread
struct Run {
  std::atomic<bool> cancel{false}, done{false}, checking{false};
  std::atomic<double> fraction{0}, megabytes{0};
  std::unique_ptr<ai::Http> http;
  bool ok = false;    // these two: written by the thread before `done`
  std::string error;
  std::thread thread;
  void end() {
    cancel = true;
    if (http) http->stop = true;
  }
  ~Run() {
    end();
    if (thread.joinable()) thread.join();
  }
};

struct Slot {
  std::shared_ptr<Run> run;
  std::string error;  // of the last try ("" = none)
};

class Hub;
std::map<const ai::AiServices*, Hub*>& hubs() {
  static std::map<const ai::AiServices*, Hub*> m;
  return m;
}

class Hub : public ui::View {
 public:
  explicit Hub(ai::AiServices& ai) : fAi(ai) {
    width(0).height(0);
    YGNodeStyleSetPositionType(node(), YGPositionTypeAbsolute);
    hubs()[&ai] = this;
  }
  ~Hub() override {
    for (auto it = hubs().begin(); it != hubs().end();) it = it->second == this ? hubs().erase(it) : std::next(it);
    for (auto& [id, s] : slots)
      if (s.run) s.run->end();  // all of them first, then each is waited for
  }
  bool hitSelf(SkPoint) const override { return false; }
  void watch() {
    if (!fOn) { fOn = true; wakeAt(now() + 0.05); }
  }
  void wake(double t) override {
    bool more = false;
    std::vector<std::string> arrived;
    for (auto& [id, s] : slots) {
      if (!s.run) continue;
      if (!s.run->done) { more = true; continue; }
      s.run->thread.join();
      if (s.run->ok) arrived.push_back(id);
      else if (!s.run->cancel) s.error = s.run->error;
      s.run.reset();
    }
    fOn = more;
    if (more) wakeAt(t + 0.15);
    for (auto& id : arrived) {
      if (fAi.modelsChanged) fAi.modelsChanged();
      const auto call = ready;  // a listener may add one
      for (auto& f : call) f(id);
    }
  }
  std::map<std::string, Slot> slots;
  std::vector<std::function<void(const std::string&)>> ready, removing;

 private:
  ai::AiServices& fAi;
  bool fOn = false;
};

Hub* findHub(const ai::AiServices& ai) {
  auto it = hubs().find(&ai);
  return it == hubs().end() ? nullptr : it->second;
}
Hub* hubOf(ai::AiServices& ai) {
  if (Hub* h = findHub(ai)) return h;
  return ai.win.root() ? ai.win.root()->add<Hub>(ai) : nullptr;
}

}  // namespace

const std::vector<NetFile>& netFiles() { return list(); }
std::vector<NetFile>& netFilesForTests() { return list(); }
const NetFile* netFile(const std::string& id) {
  for (auto& n : list())
    if (n.id == id) return &n;
  return nullptr;
}

bool have(ai::ModelStore& s, const std::string& id) {
  const NetFile* n = netFile(id);
  return n && s.installed(n->file);
}
std::string pathOf(ai::ModelStore& s, const std::string& id) {
  const NetFile* n = netFile(id);
  return n ? s.pathOf(n->file) : std::string();
}

bool available(ai::AiServices& ai) {
#ifdef __EMSCRIPTEN__
  return false;
#else
  return ai.http != nullptr;
#endif
}

State state(ai::AiServices& ai, const std::string& id) {
  State st;
  Hub* h = findHub(ai);
  Slot* s = nullptr;
  if (h) {
    auto it = h->slots.find(id);
    if (it != h->slots.end()) s = &it->second;
  }
  if (s && s->run && !s->run->cancel) {
    st.phase = s->run->checking ? Stage::Checking : Stage::Loading;
    st.fraction = s->run->fraction;
    st.megabytes = s->run->megabytes;
  } else if (have(ai.store, id)) {
    st.phase = Stage::Ready;
    st.fraction = 1;
    if (const NetFile* n = netFile(id)) st.megabytes = n->file.mb;
  } else if (s && !s->error.empty()) {
    st.phase = Stage::Failed;
    st.error = s->error;
  }
  return st;
}

void start(ai::AiServices& ai, const std::string& id) {
  const NetFile* n = netFile(id);
  if (!n || !available(ai) || have(ai.store, id)) return;
  Hub* h = hubOf(ai);
  if (!h) return;
  Slot& s = h->slots[id];
  if (s.run && !s.run->cancel) return;  // it runs already
  s.error.clear();
  ai::ModelFile file = n->file;
  if (file.sha256 == "PENDING") {
    if (!ai::testHttp) { s.error = "Not published yet."; return; }
    file.sha256.clear();  // tests: no check
  }
#ifndef __EMSCRIPTEN__
  auto run = std::make_shared<Run>();
  run->http = ai::makePlatformHttp();
  if (!run->http) return;
  std::shared_ptr<Run> before = std::move(s.run);  // stopped a moment ago and still tidying: the new one waits for it
  s.run = run;
  run->thread = std::thread([r = run.get(), before = std::move(before), file, urls = n->urls, root = ai.store.root()]() mutable {
    before.reset();
    ai::ModelStore store(root, r->http.get());
    std::string error;
    for (auto& url : urls) {
      if (r->cancel) break;
      file.url = url;
      r->fraction = 0;
      r->megabytes = 0;
      std::string e;
      r->ok = store.fetch(file, [r, &file](double f, double mb) {
        if (f >= 1) { r->checking = true; r->fraction = 1; return; }
        r->megabytes = mb;
        r->fraction = std::min(0.999, f > 0 ? f : mb / std::max(1.0, file.mb));
      }, r->cancel, e);
      if (r->ok) break;
      error = plain(e, r->megabytes);
      // the other address: only where this one gave nothing (moved, gone, not reachable)
      if (r->checking || r->megabytes >= 1 || e.find("disk space") != std::string::npos) break;
    }
    r->error = error;
    r->done = true;
  });
  h->watch();
#endif
}

void stop(const std::string& id) {
  for (auto& [ai, h] : hubs()) {
    auto it = h->slots.find(id);
    if (it != h->slots.end() && it->second.run) it->second.run->end();
  }
}

bool remove(ai::AiServices& ai, const std::string& id) {
  const NetFile* n = netFile(id);
  if (!n) return false;
  if (Hub* h = findHub(ai)) {
    const auto call = h->removing;
    for (auto& f : call) f(id);
    h->slots[id].error.clear();
  }
  ai.store.remove(n->file);
  const bool gone = !ai.store.installed(n->file);
  if (gone && ai.modelsChanged) ai.modelsChanged();
  return gone;
}

void onReady(ai::AiServices& ai, std::function<void(const std::string&)> f) {
  if (Hub* h = hubOf(ai)) h->ready.push_back(std::move(f));
}
void onRemove(ai::AiServices& ai, std::function<void(const std::string&)> f) {
  if (Hub* h = hubOf(ai)) h->removing.push_back(std::move(f));
}

}  // namespace fn::singer
