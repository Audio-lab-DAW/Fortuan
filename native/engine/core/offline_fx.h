// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A device chain rendered over a finished piece of audio (Clip FX in Fortuan Native: the render-once pipeline of an audio
// clip runs the same devices as a track). Runs on the caller's thread, needs no loaded project and never touches the
// playing graph: every device is made fresh in its own context.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "graph.h"

namespace al {

// chain: [{"type":..,"on":..,"p":{..}}, ..]. L and R are changed in place and keep their length (the caller adds room for the
// tail); each device's lateness is taken out, so the sound stays where it was. The first frame is beat 0. The random parts
// (reverb impulses, grains) are the same on every render of the same chain. Devices without a port here are passed over and
// named in `skipped`.
inline void renderFxOffline(const JValue& chain, std::vector<float>& L, std::vector<float>& R, double sr, double bpm, std::vector<std::string>* skipped = nullptr) {
    const size_t N = L.size();
    if (!N || R.size() != N || chain.t != JValue::Array) return;
    int slot = 0;
    for (const JValue& d : chain.a) {
        const std::string type = d["type"].str();
        slot++;
        if (d["on"].t == JValue::Bool && !d["on"].b) continue;
        RenderContext ctx;
        ctx.sampleRate = sr; ctx.bpm = bpm; ctx.beat0 = 0;
        AppRandom rnd("clip fx " + std::to_string(slot) + " " + type);
        ctx.appRandom = &rnd;
        Chain ch(ctx);
        std::string err;
        if (!ch.add(type, d["p"], err)) { if (skipped) skipped->push_back(type); continue; }
        Processor& pr = ch.slot(0).dev->proc();
        // room for the longest look-ahead a device can report (some take theirs over in the first block, so it is only final after the render)
        const size_t room = std::max<size_t>(8192, (size_t)std::max(pr.maxAddedLatency(), pr.lookAhead()) + 8192), T = N + room;
        std::vector<float> oL(T), oR(T);
        for (size_t at = 0; at < T; at += kQuantum) {
            float l[kQuantum] = {0}, r[kQuantum] = {0};
            for (size_t i = 0; i < (size_t)kQuantum && at + i < N; i++) { l[i] = L[at + i]; r[i] = R[at + i]; }
            ctx.currentFrame = (double)at;
            ch.process(l, r, kQuantum);
            for (size_t i = 0; i < (size_t)kQuantum && at + i < T; i++) { oL[at + i] = std::isfinite(l[i]) ? l[i] : 0.f; oR[at + i] = std::isfinite(r[i]) ? r[i] : 0.f; }
        }
        const size_t late = std::min(room, (size_t)std::max(0, pr.lookAhead()));
        std::copy(oL.begin() + (long)late, oL.begin() + (long)(late + N), L.begin());
        std::copy(oR.begin() + (long)late, oR.begin() + (long)(late + N), R.begin());
    }
}

}  // namespace al
