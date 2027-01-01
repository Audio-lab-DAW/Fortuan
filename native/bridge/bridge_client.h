// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge, the plug-in's half, the same for every plug-in format (clap.cpp, vst3.cpp; common/daw_proto.h).
// Delay: what goes out now is what Fortuan made for the frame one largest block ago, so Fortuan always has at least one
// block of time and the delay never changes. The plug-in tells the DAW that number (latency()), the DAW takes it back.
// Bit-exact check: every frame that comes back is compared with what was sent (the echo) and with its check word.
#pragma once
#include "../common/daw_proto.h"
#include <algorithm>
#include <memory>
#include <vector>

namespace al::daw {

struct Transport { bool playing = false; double beat = 0, bpm = 0; };

class Client {
public:
    enum State { NoFortuan = 0, Connected = 1, OtherBridge = 2 };
    ~Client() { deactivate(); }

    bool activate(double sampleRate, uint32_t largestBlock) {
        rate = sampleRate; block = std::max<uint32_t>(1, std::min(largestBlock, MAX_BLOCK));
        S = mem.open(); if (!S) return false;
        go.open("go"); made.open("done"); hello.open("hello");
        sent.assign((size_t)N * IN_CH, 0.f);
        static std::atomic<uint32_t> next{1};
        id = (myPid() << 8) ^ next.fetch_add(1) ^ (uint32_t)nowNs(); if (!id) id = 1;
        base = 0; claimed = false; blocks = 0; bad = 0; checked = 0; missed = 0; state = NoFortuan;
        return true;
    }
    void deactivate() {
        if (!S) return;
        uint32_t me = id;
        if (claimed && S->plugOwner.compare_exchange_strong(me, 0)) { S->plugLive = 0; hello.set(); }
        claimed = false; S = nullptr; mem.close(); go.close(); made.close(); hello.close();
    }
    // the delay the DAW has to take back, in frames: one block, and what Fortuan's own effects look ahead
    uint32_t latency() const { return block + (S ? std::min<uint32_t>(S->appLead.load(std::memory_order_relaxed), N / 4) : 0); }

    // in: a stereo pair or null. out: OUT_CH channels, any of them null. n <= the largest block. offline: the DAW renders
    // faster than it plays, so wait for Fortuan. midi(offset, bytes, n): what Fortuan sends, at its frame.
    template <class MidiOut>
    void process(const float* const* in, float* const* out, uint32_t n, const Transport& t, bool offline, MidiOut&& midi) {
        auto silent = [&] { for (int c = 0; c < OUT_CH; c++) if (out[c]) std::memset(out[c], 0, sizeof(float) * n); };
        if (!S || !n || n > MAX_BLOCK || !claim()) { silent(); return; }
        const int64_t now = nowNs();
        S->plugBeatNs.store(now, std::memory_order_relaxed);
        const uint64_t T = S->posted.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < n; i++) {
            const size_t k = (T + i) % N;
            const float l = in && in[0] ? in[0][i] : 0.f, r = in && in[1] ? in[1][i] : l;
            S->in[k][0] = sent[k * 2] = l; S->in[k][1] = sent[k * 2 + 1] = r;
        }
        const uint32_t bw = S->blockW.load(std::memory_order_relaxed);
        S->block[bw % BLOCKS] = {T, n, t.playing ? 1u : 0u, t.beat, t.bpm, rate};
        S->blockW.store(bw + 1, std::memory_order_release);
        S->posted.store(T + n, std::memory_order_release);
        if (++blocks == 16) { S->plugLive.store(1); hello.set(); }   // a scan that only looks at the plug-in moves nothing in Fortuan
        go.set();

        const bool there = now - S->appBeatNs.load(std::memory_order_relaxed) < 500000000 && alive(S->appPid.load(std::memory_order_relaxed));
        state = there ? Connected : NoFortuan;
        const uint64_t end = T + n >= block ? T + n - block : 0;   // one past the last frame that goes out now
        if (offline && alive(S->appPid.load(std::memory_order_relaxed))) for (int tries = 0; tries < 2000 && S->done.load(std::memory_order_acquire) < end; tries++) made.wait(1);
        const uint64_t done = S->done.load(std::memory_order_acquire), from = S->validFrom.load(std::memory_order_acquire);
        uint32_t lost = 0;
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t p = T + i;
            const bool mine = p >= base + block;
            const uint64_t j = mine ? p - block : 0;
            const size_t k = j % N;
            if (mine && j >= from && j < done) {
                float f[OUT_CH]; std::memcpy(f, S->out[k], sizeof f);
                const bool same = std::memcmp(S->echo[k], &sent[k * 2], sizeof(float) * IN_CH) == 0 && checkWord(f, OUT_CH) == S->sum[k];
                checked++; if (!same) bad++;
                for (int c = 0; c < OUT_CH; c++) if (out[c]) out[c][i] = f[c];
            } else {
                if (mine && there) lost = 1;
                for (int c = 0; c < OUT_CH; c++) if (out[c]) out[c][i] = 0.f;
            }
        }
        if (lost && blocks > 16) missed++;
        uint32_t r = S->midiOutR.load(std::memory_order_relaxed);
        const uint32_t w = S->midiOutW.load(std::memory_order_acquire);
        if (w - r > MIDIS) r = w - MIDIS;
        const uint64_t first = T >= block ? T - block : 0;
        for (; r != w; r++) {
            const Midi& m = S->midiOut[r % MIDIS];
            if (m.frame >= end) break;
            const uint64_t at = m.frame > first ? m.frame - first : 0;
            midi((uint32_t)std::min<uint64_t>(at, n - 1), m.b, (int)m.n);
        }
        S->midiOutR.store(r, std::memory_order_release);
    }
    // a message from the DAW, at frame `offset` of the block that the next process() sends
    void midiIn(uint32_t offset, const uint8_t* b, int n) {
        if (!S || !claimed || n < 1 || n > 3) return;
        const uint32_t w = S->midiInW.load(std::memory_order_relaxed);
        if (w - S->midiInR.load(std::memory_order_acquire) >= MIDIS) return;
        Midi& m = S->midiIn[w % MIDIS]; m.frame = S->posted.load(std::memory_order_relaxed) + offset; m.n = (uint8_t)n;
        std::memcpy(m.b, b, (size_t)n);
        S->midiInW.store(w + 1, std::memory_order_release);
    }
    // the first call of a block, before midiIn: whether this plug-in is the one that is connected
    bool claim() {
        if (!S) return false;
        if (claimed && S->plugOwner.load(std::memory_order_relaxed) == id) return true;
        uint32_t cur = S->plugOwner.load();
        const bool stale = cur && (!alive(S->plugPid.load()) || nowNs() - S->plugBeatNs.load() > 2000000000);
        if ((cur && !stale) || !S->plugOwner.compare_exchange_strong(cur, id)) { claimed = false; state = OtherBridge; return false; }
        claimed = true; blocks = 0; base = S->posted.load();
        S->plugPid = myPid(); S->maxBlock = block; S->rate = rate; S->plugBeatNs = nowNs();
        S->midiOutR.store(S->midiOutW.load());
        return true;
    }
    State state = NoFortuan;
    uint64_t bad = 0, checked = 0, missed = 0;   // frames that were not bit for bit; frames compared; blocks Fortuan was too late for

private:
    Memory mem; Signal go, made, hello;
    Shared* S = nullptr;
    std::vector<float> sent;
    double rate = 48000; uint32_t block = 512, id = 0, blocks = 0;
    uint64_t base = 0;
    bool claimed = false;
};

}  // namespace al::daw
