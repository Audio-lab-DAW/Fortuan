// Ableton Link: the network's half (the song's half is mix/np_link.h and parts/link.inc). Ableton's library, header only, GPL-2.0-or-later
// (https://github.com/Ableton/link); its Link Audio class, which is Link plus sound between the same programs. Made at the first
// linkSet(on), so a Fortuan that never uses Link has no thread and no socket of it.
#include <ableton/LinkAudio.hpp>
#include "thalamus.h"
#include "../mix/np_link.h"
#include <memory>
#include <mutex>

al::link::Sync& linkSync();
extern void (*gLinkEnd)();

namespace {
using Us = std::chrono::microseconds;
using Net = ableton::LinkAudio;

struct Real : al::link::Session {
    explicit Real(double bpm) : net(bpm, "Fortuan"), st(net.captureAppSessionState()) {}
    Net net; Net::SessionState st; int n = 0;
    static Us us(double v) { return Us((int64_t)std::llround(v)); }
    int64_t now() override { return net.clock().micros().count(); }
    void take() override { st = net.captureAudioSessionState(); n = (int)net.numPeers(); }
    void give() override { net.commitAudioSessionState(st); }
    int peers() override { return n; }
    double tempo() override { return st.tempo(); }
    double beatAt(double t, double bar) override { return st.beatAtTime(us(t), bar); }
    bool playing() override { return st.isPlaying(); }
    double playingSince() override { return (double)st.timeForIsPlaying().count(); }
    void setTempo(double bpm, double t) override { st.setTempo(bpm, us(t)); }
    void setBeat(double beat, double t, double bar) override { st.requestBeatAtTime(beat, us(t), bar); }
    void setPlaying(bool on, double t) override { st.setIsPlaying(on, us(t)); }
    bool sharesPlay() override { return net.isStartStopSyncEnabled(); }
};
std::mutex gM; std::unique_ptr<Real> gReal;
}  // namespace

namespace thal {
void linkSet(const LinkWant& w) {
    std::lock_guard<std::mutex> l(gM); al::link::Sync& S = linkSync();
    S.bar.store(w.bar > 0 ? w.bar : 4); S.offsetMs.store(w.offsetMs);
    if (!gReal) {
        if (!w.on) return;
        gReal = std::make_unique<Real>(w.bpm);
        gLinkEnd = [] { std::lock_guard<std::mutex> g(gM); linkSync().on = false; linkSync().session = nullptr; gReal.reset(); };   // the sound card is closed by then
        S.session.store(gReal.get(), std::memory_order_release);
    }
    gReal->net.enableStartStopSync(w.startStop);
    if (w.on == gReal->net.isEnabled()) return;
    if (w.on) { auto s = gReal->net.captureAppSessionState(); s.setTempo(w.bpm, gReal->net.clock().micros()); gReal->net.commitAppSessionState(s); }
    gReal->net.enable(w.on); S.on.store(w.on, std::memory_order_release);
}
LinkNow linkNow() {
    std::lock_guard<std::mutex> l(gM); LinkNow r; r.can = true; if (!gReal) return r;
    const al::link::Sync& S = linkSync(); r.on = gReal->net.isEnabled(); if (!r.on) return r;
    const auto s = gReal->net.captureAppSessionState();
    r.peers = (int)gReal->net.numPeers(); r.bpm = s.tempo(); r.playing = s.isPlaying(); r.beat = s.beatAtTime(gReal->net.clock().micros(), S.bar.load());
    r.waitBeats = S.waitBeats.load(); r.offMs = S.offMs.load(); r.held = S.held.load(); r.slips = S.slips.load(); r.jumps = S.jumps.load();
    return r;
}
void linkFollowed(double bpm) { linkSync().followed(bpm); }
void linkFresh() { linkSync().fresh = true; }
void linkJoinStart() { linkSync().joinStart = true; }
void linkTempo(double bpm) {
    std::lock_guard<std::mutex> l(gM); if (!gReal || !gReal->net.isEnabled()) return;
    auto s = gReal->net.captureAppSessionState(); s.setTempo(bpm, gReal->net.clock().micros()); gReal->net.commitAppSessionState(s);
}
}  // namespace thal
