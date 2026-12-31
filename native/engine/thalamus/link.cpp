// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Ableton Link: the network's half (the song's half is mix/np_link.h and parts/link.inc). Ableton's library, header only, GPL-2.0-or-later
// (https://github.com/Ableton/link); its Link Audio class, which is Link plus sound between the same programs. Made at the first
// linkSet(on), so a Fortuan that never uses Link has no thread and no socket of it.
#include "thalamus.h"
#include "../mix/np_buses.h"
#include "../mix/np_link_audio.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#undef interface                   // Windows makes it a word for struct, Ableton's headers have variables of that name
#endif
#include <ableton/LinkAudio.hpp>   // last: the terminal's headers it brings define B0 and the like
#include <array>
#include <memory>
#include <mutex>

al::link::Sync& linkSync();
extern void (*gLinkEnd)();
void linkTaps(const std::vector<al::np::Buses::Want>& v);

namespace {
using Us = std::chrono::microseconds;
using Net = ableton::LinkAudio;

struct Real : al::link::Session {
    explicit Real(double bpm) : net(bpm, "Fortuan"), st(net.captureAppSessionState()) { net.setChannelsChangedCallback([this] { changed = true; }); }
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

    // ---- sound (mix/np_link_audio.h). Channel 0 is the mix, 1 to 4 copies of tracks. A sink exists while it is shared: the others see
    // it by its name, and it sends only while somebody listens. out[k].m: the device's thread never waits for it, it leaves a block out
    static constexpr int OUTS = 1 + al::np::Buses::N;
    struct Out { std::mutex m; std::unique_ptr<ableton::LinkAudioSink> sink; } out[OUTS]; std::atomic<int> outs{0};
    struct In { thal::LinkChan want; std::unique_ptr<ableton::LinkAudioSource> src; ableton::ChannelId id{}; bool there = false; } in[al::link::NetIn::FEEDS];
    std::atomic<bool> changed{true}; thal::LinkSound sound;
    bool sends() override { return outs.load(std::memory_order_relaxed) > 0; }
    void send(int k, const float* L, const float* R, int frames, double beat, double bar, double rate) override {
        if (k < 0 || k >= OUTS) return;
        std::unique_lock<std::mutex> l(out[k].m, std::try_to_lock); if (!l.owns_lock() || !out[k].sink) return;
        ableton::LinkAudioSink::BufferHandle b(*out[k].sink); if (!b || b.maxNumSamples < (size_t)frames * 2) return;   // nobody listens
        for (int i = 0; i < frames; i++) {
            b.samples[2 * i] = (int16_t)std::lrintf(std::max(-1.f, std::min(1.f, L[i])) * 32767.f);
            b.samples[2 * i + 1] = (int16_t)std::lrintf(std::max(-1.f, std::min(1.f, R[i])) * 32767.f);
        }
        b.commit(st, beat, bar, (size_t)frames, 2, (uint32_t)std::lround(rate));
    }
    void share(const thal::LinkSound& w) {
        const bool any = w.on && net.isEnabled(); int n = 0; std::vector<al::np::Buses::Want> taps;
        if (any != net.isLinkAudioEnabled()) net.enableLinkAudio(any);
        for (int k = 0; k < OUTS; k++) {
            const bool is = any && (k ? (size_t)k <= w.tracks.size() : w.mix); const std::string name = k == 0 ? "Main" : is ? w.tracks[(size_t)k - 1].name : "";
            if (k && is) taps.push_back({w.tracks[(size_t)k - 1].id, k - 1});
            std::unique_ptr<ableton::LinkAudioSink> made;
            if (is && !out[k].sink) made = std::make_unique<ableton::LinkAudioSink>(net, name, (size_t)2 * 8192);
            { std::lock_guard<std::mutex> l(out[k].m); if (is && made) out[k].sink = std::move(made); else if (is && out[k].sink->name() != name) out[k].sink->setName(name); else if (!is) made = std::move(out[k].sink); }
            n += is;
        }
        outs = n; linkTaps(taps); sound = w; changed = true; listen();
    }
    // the channels we want, found by the names of their program and of themselves: they come and go with the others
    void listen() {
        if (!changed.exchange(false)) return;
        const auto all = net.isLinkAudioEnabled() ? net.channels() : std::vector<Net::Channel>(); uint32_t used = 0;
        for (int k = 0; k < al::link::NetIn::FEEDS; k++) {
            In& i = in[k]; const thal::LinkChan w = (size_t)k < sound.from.size() ? sound.from[(size_t)k] : thal::LinkChan();
            const Net::Channel* c = nullptr; if (!w.name.empty()) for (auto& a : all) if (a.name == w.name && a.peerName == w.peer) { c = &a; break; }
            if (!w.name.empty()) used |= 1u << k;
            i.want = w; i.there = c != nullptr;
            if (!c) { i.src.reset(); continue; }
            if (i.src && i.id == c->id) continue;
            i.src.reset(); al::link::NetIn::feed(k).clear(); i.id = c->id;
            i.src = std::make_unique<ableton::LinkAudioSource>(net, c->id, [this, k](ableton::LinkAudioSource::BufferHandle b) {
                const double bar = linkSync().bar.load(); const auto s = net.captureAppSessionState(); const auto at = b.info.beginBeats(s, bar); if (!at) return;
                al::link::NetIn::feed(k).put(b.samples, (int)b.info.numChannels, (int)b.info.numFrames, b.info.sampleRate, (double)s.timeAtBeat(*at, bar).count(), (double)net.clock().micros().count());
            });
        }
        al::link::NetIn::used() = used;
    }
    ~Real() override { for (auto& i : in) i.src.reset(); for (auto& o : out) o.sink.reset(); al::link::NetIn::used() = 0; }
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
    gReal->net.enable(w.on); S.on.store(w.on, std::memory_order_release); gReal->share(gReal->sound);
}
LinkNow linkNow() {
    std::lock_guard<std::mutex> l(gM); LinkNow r; r.can = true; if (!gReal) return r;
    const al::link::Sync& S = linkSync(); r.on = gReal->net.isEnabled(); if (!r.on) return r;
    gReal->listen(); r.behindMs = S.behindMs.load();
    const auto s = gReal->net.captureAppSessionState();
    r.peers = (int)gReal->net.numPeers(); r.bpm = s.tempo(); r.playing = s.isPlaying(); r.beat = s.beatAtTime(gReal->net.clock().micros(), S.bar.load());
    r.waitBeats = S.waitBeats.load(); r.offMs = S.offMs.load(); r.held = S.held.load(); r.slips = S.slips.load(); r.jumps = S.jumps.load();
    return r;
}
void linkSound(const LinkSound& w) { std::lock_guard<std::mutex> l(gM); if (gReal) gReal->share(w); }
std::vector<LinkChan> linkChannels() {
    std::lock_guard<std::mutex> l(gM); std::vector<LinkChan> r; if (!gReal || !gReal->net.isLinkAudioEnabled()) return r;
    for (auto& c : gReal->net.channels()) r.push_back({c.peerName, c.name});
    std::sort(r.begin(), r.end(), [](const LinkChan& a, const LinkChan& b) { return a.peer != b.peer ? a.peer < b.peer : a.name < b.name; }); return r;
}
void linkFollowed(double bpm) { linkSync().followed(bpm); }
void linkFresh() { linkSync().fresh = true; }
void linkJoinStart() { linkSync().joinStart = true; }
void linkTempo(double bpm) {
    std::lock_guard<std::mutex> l(gM); if (!gReal || !gReal->net.isEnabled()) return;
    auto s = gReal->net.captureAppSessionState(); s.setTempo(bpm, gReal->net.clock().micros()); gReal->net.commitAppSessionState(s);
}
}  // namespace thal
