// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// alseal: the Sound seal of a scene (dsp/al_seal.h), and two seals against each other. No sound card.
//   alseal take scene.json out.seal [seconds=0: the scene's own frames]
// Compared by tools/native-lab/seal_compare.cpp. The scenes of the check across computers come from tools/native-lab/seal_songs.py.
#include "../common/json.h"
#include "core/json_value.h"
#include "mix/scene_load.h"
#include "mix/seal_ear.h"
#include <cstdio>
#include <fstream>
#include <thread>
using namespace al;

static int take(const char* scene, const char* out, double secs) {
    BusGraph g; size_t frames = 0; std::string err; std::vector<std::string> skipped;
    SceneOpts o; o.lenient = true; o.sr = 48000; o.quantum = 128; o.skipped = &skipped; o.seed = "1";
    if (!loadScene(scene, g, frames, {}, err, o)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
    const long n = secs > 0 ? std::lround(secs * g.sr) / g.quantum * g.quantum : (long)frames / g.quantum * g.quantum;
    const int Q = g.quantum, lead = (g.sourceDelay() + Q - 1) / Q * Q, threads = (int)std::max(1u, std::thread::hardware_concurrency());
    std::vector<float> L(Q), R(Q); SealEar ear(g, (uint64_t)n); NodePool pool(threads);
    g.seek(0);
    for (long p = 0; p < n + lead; p += Q) {
        ear.on = p >= lead; g.renderQuantum((size_t)p, L.data(), R.data(), &pool, threads);
        if (ear.on) ear.quantum(g, L.data(), R.data(), Q);
    }
    seal::Seal s; s.rate = g.sr; s.frames = (uint64_t)n; ear.finish(g, s);
    std::ofstream f(out, std::ios::binary); const std::string b = seal::pack(s); f.write(b.data(), (std::streamsize)b.size());
    printf("%s: %zu points, %.1f s of sound, %zu bytes", scene, s.points.size(), n / g.sr, b.size());
    for (auto& k : skipped) printf(", left out: %s", k.c_str());
    printf("\n");
    return f.good() ? 0 : 2;
}
int main(int argc, char** argv) {
    const std::string c = argc > 1 ? argv[1] : "";
    if (c == "take" && argc > 3) return take(argv[2], argv[3], argc > 4 ? atof(argv[4]) : 0);
    fprintf(stderr, "usage: alseal take scene.json out.seal [seconds]\n"); return 2;
}
