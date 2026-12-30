// What Catch hears in a sound: ear_run RATE HEAD LATE THR SOUND HOLD < mono f32 > lines of text: "on time key id", "off time id", and with a 7th
// argument every step's notes "at time id pitch level". Used by measure.py.
#include "../../native/instruments/catch_ear.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
int main(int c, char** a) {
    const double sr = c > 1 ? atof(a[1]) : 48000; al::ear::Ear e; e.make(); if (!e.works()) { fprintf(stderr, "no network\n"); return 1; }
    if (c > 2) e.head = atoi(a[2]);
    if (c > 3) e.lateBy = atoi(a[3]);
    if (c > 4) e.thr = atof(a[4]);
    if (c > 5) e.sound = atof(a[5]);
    if (c > 6) e.hold = atoi(a[6]);
    al::ear::Down d; d.make(sr); float b[al::ear::kHop], y, x; int n = 0; long t = 0; uint32_t was[al::ear::kMost] = {}; double ms = 0, worst = 0;
    while (fread(&x, 4, 1, stdin) == 1) {
        t++; if (!d.push(x, y)) continue;
        b[n++] = y; if (n < al::ear::kHop) continue;
        n = 0; const auto q = std::chrono::steady_clock::now(); e.step(b); const double m = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - q).count(); ms += m; worst = std::max(worst, m);
        for (int i = 0; i < al::ear::kMost; i++) { const auto& h = e.note[i]; const uint32_t id = h.on ? h.id : 0;
            if (was[i] && was[i] != id) printf("off %.4f %u\n", t / sr, was[i]);
            if (id && was[i] != id) printf("on %.4f %d %u\n", t / sr, h.note, id);
            if (id && c > 7) printf("at %.4f %u %.3f %.5f\n", t / sr, id, h.note + h.bend, h.level);
            was[i] = id; }
    }
    fprintf(stderr, "%.3f ms a step on average, %.3f the longest, %.2f %% of a core\n", ms / std::max(1L, e.steps), worst, 100 * ms / 1000 / (t / sr));
}
