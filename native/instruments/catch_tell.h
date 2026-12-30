// The notes Catch plays elsewhere, told to the app: for a MIDI output, and for Record and Capture on the track it plays.
// The audio thread never waits (a busy queue drops the line); the app takes them every millisecond while a Catch sends.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace al {
namespace catchn {

struct Told { char to[48]; char port[96]; uint32_t serial; uint8_t kind, pitch; float v; };   // kind: NoteSend::Kind
struct ToldQueue { std::mutex m; std::array<Told, 512> q; size_t r = 0, w = 0; };
inline ToldQueue& toldQueue() { static ToldQueue o; return o; }
inline void tell(const Told& e) {
    ToldQueue& o = toldQueue();
    if (!o.m.try_lock()) return;
    if (o.w - o.r < o.q.size()) { o.q[o.w % o.q.size()] = e; o.w++; }
    o.m.unlock();
}
inline void told(std::vector<Told>& out) {
    ToldQueue& o = toldQueue(); std::lock_guard<std::mutex> l(o.m);
    while (o.r < o.w) { out.push_back(o.q[o.r % o.q.size()]); o.r++; }
}

}  // namespace catchn
}  // namespace al
