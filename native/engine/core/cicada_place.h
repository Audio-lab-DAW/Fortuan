// SPDX-License-Identifier: GPL-3.0-or-later
// Where every cicada of the instrument Cicadas sits (native/instruments/cicad.cpp), for the sound and for its picture alike.
#pragma once
#include <cstdint>

namespace al {
namespace cicada {
constexpr int kMost = 48;
inline double hash01(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return (double)x / 4294967296.0; }
struct Seat { float x, z, own, own2, ph; };   // left to right -1..1, how deep in the trees 0..1, two characters of its own -1..1, 0..1
inline Seat seat(int i, int seed) {
    const uint32_t s = (uint32_t)seed * 7919u + (uint32_t)i * 131u;
    double x = (i + .5) * .6180339887 + hash01((uint32_t)seed * 97u); x -= (double)(long)x;   // evenly over the width however many sing
    return {(float)(2 * x - 1), (float)hash01(s + 1), (float)(2 * hash01(s + 2) - 1), (float)(2 * hash01(s + 3) - 1), (float)hash01(s + 4)};
}
// two choirs that answer each other stand apart: nobody in the middle
inline double apart(double x) { return x > 0 ? .6 + .4 * x : -.6 + .4 * x; }
}  // namespace cicada
}  // namespace al
