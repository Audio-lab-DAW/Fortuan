// The computer's typing keys straight to the engine (Ilja's pick of 30 Dec 2026, "Typing keys skip the screen"). The window's
// thread can stand waiting for the display for a whole refresh, so a thread of its own hears the keys (platform/linux/x11.cpp)
// and plays them. The app's thread says beforehand what each key plays (arm); it hears the same key later, and leaves out
// what has sounded already (take). A key that went down this way comes up this way, whatever changed in between.
#pragma once
#include <array>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace fn::ui {
class DirectKeys {
 public:
  static constexpr int kPlaces = 49;  // KeyEvent::pos, 1..48
  using Sink = std::function<void(const std::string& track, bool on, int pitch, float vel)>;
  struct Note { std::string track; int pitch; float vel; };
  using Table = std::array<std::vector<Note>, kPlaces>;
  using Sounded = std::vector<std::pair<std::string, int>>;  // track, pitch

  // ---- the app's thread
  void arm(Table keys, Sink sink) {  // no sink: nothing is played here
    std::lock_guard<std::mutex> g(fM);
    fKeys = std::move(keys);
    fSink = std::move(sink);
  }
  void disarm() { arm({}, {}); }
  // the app heard this press: what of it has sounded already. Nothing: the key thread has not had it yet, and will not play it
  Sounded take(int pos) {
    std::lock_guard<std::mutex> g(fM);
    if (pos <= 0 || pos >= kPlaces) return {};
    Place& p = fPlace[(size_t)pos];
    forget(p);
    if (p.done.empty()) { if (fHeard) { ++p.ahead; p.aheadAt = Clock::now(); } return {}; }
    Sounded s = std::move(p.done.front().what);
    p.done.erase(p.done.begin());
    return s;
  }
  void stop() {  // the engine goes
    std::lock_guard<std::mutex> g(fM);
    fSink = {};
    fPlace = {};
    fHeard = false;
  }

  // ---- the key thread
  void listens() { std::lock_guard<std::mutex> g(fM); fHeard = true; }
  // modified: with Ctrl, Alt, Cmd or Shift held a key may be a shortcut: the app's thread decides
  void key(int pos, bool down, bool modified) {
    std::lock_guard<std::mutex> g(fM);
    if (pos <= 0 || pos >= kPlaces) return;
    Place& p = fPlace[(size_t)pos];
    if (!down) {
      p.isDown = false;
      const std::vector<Note> was = std::move(p.held);
      p.held.clear();
      for (const Note& n : was)
        if (p.sink && !stillHeld(n)) p.sink(n.track, false, n.pitch, 0);
      return;
    }
    if (p.isDown) return;  // repeating
    p.isDown = true;
    forget(p);
    if (p.ahead > 0) { --p.ahead; return; }  // the app was first
    if (!fSink || modified || fKeys[(size_t)pos].empty()) { p.done.push_back({{}, Clock::now()}); return; }
    Sounded s;
    for (const Note& n : fKeys[(size_t)pos]) {
      fSink(n.track, true, n.pitch, n.vel);
      s.push_back({n.track, n.pitch});
    }
    p.held = fKeys[(size_t)pos];
    p.sink = fSink;
    p.done.push_back({std::move(s), Clock::now()});
  }

 private:
  using Clock = std::chrono::steady_clock;
  struct Done { Sounded what; Clock::time_point at; };
  struct Place {
    bool isDown = false;
    int ahead = 0;              // presses the app had before the key thread
    Clock::time_point aheadAt;
    std::vector<Done> done;     // presses the key thread had before the app, oldest first
    std::vector<Note> held;     // what sounds by the key thread's hand
    Sink sink;                  // and where it went
  };
  // The two threads hear the same press milliseconds apart. What the other never came for (keys typed into another
  // program, which the app does not hear) is forgotten, so that the two never get out of step
  static void forget(Place& p) {
    const auto old = Clock::now() - std::chrono::milliseconds(500);
    if (p.aheadAt < old) p.ahead = 0;
    std::erase_if(p.done, [&](const Done& d) { return d.at < old; });
  }
  bool stillHeld(const Note& n) const {
    for (const Place& p : fPlace)
      for (const Note& h : p.held)
        if (h.track == n.track && h.pitch == n.pitch) return true;
    return false;
  }
  std::mutex fM;  // held for a lookup and the engine's queue, never while the app does anything else
  Table fKeys;
  Sink fSink;
  std::array<Place, kPlaces> fPlace;
  bool fHeard = false;  // a key thread is there
};
}  // namespace fn::ui
