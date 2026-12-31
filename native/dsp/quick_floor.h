// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// std::floor, quick on every machine and the same to the last bit for anything below 9e18. Mac (arm64) has an instruction
// for it, which is used; a program for any Intel or AMD chip calls a slow general function instead, and an oscillator
// needs it twice for every unison voice and sample.
#pragma once
#include <cmath>
namespace al {
inline double quickFloor(double x) {
#if defined(__aarch64__) || defined(__SSE4_1__)
    return std::floor(x);
#else
    const double t = (double)(long long)x;
    return t > x ? t - 1 : t;
#endif
}
}  // namespace al
