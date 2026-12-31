// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The same maths on every computer. std::sin, exp, pow and the rest come from each system's own library, and Apple's,
// Microsoft's and Linux's answers differ in the last digit now and then. Most devices do not mind (130 dB and more under the
// sound), but one that decides something from the number (which line is strongest, which way a particle turns) can grow that
// digit until it is heard. Such a device calls al::smath:: instead of std::, and then a song sounds the same everywhere.
// fdlibm (native/third_party) is plain arithmetic, so its bits depend on nothing but -ffp-contract=off, which every target has.
// Test: tools/native-lab/seal_nudge.c turns the system's last digits over; a device on al::same does not change at all.
#pragma once
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "../third_party/fdlibm/ieee754.h"

namespace al {
namespace smath {

template <class T> using Out = std::conditional_t<std::is_same_v<T, float>, float, double>;   // as std:: does: float in, float out
#define AL_SAME1(name) template <class T> inline Out<T> name(T x) { return (Out<T>)fdlibm::name((double)x); }
template <class T> inline std::complex<T> exp(const std::complex<T>& z);
AL_SAME1(sin) AL_SAME1(cos) AL_SAME1(tan) AL_SAME1(asin) AL_SAME1(acos) AL_SAME1(atan)
AL_SAME1(sinh) AL_SAME1(cosh) AL_SAME1(tanh) AL_SAME1(exp) AL_SAME1(expm1)
AL_SAME1(log) AL_SAME1(log1p) AL_SAME1(log2) AL_SAME1(log10) AL_SAME1(cbrt)
#undef AL_SAME1

template <class A, class B> using Out2 = std::conditional_t<std::is_same_v<A, float> && std::is_same_v<B, float>, float, double>;
template <class A, class B> inline Out2<A, B> pow(A x, B y) { return (Out2<A, B>)fdlibm::pow((double)x, (double)y); }
template <class A, class B> inline Out2<A, B> atan2(A y, B x) { return (Out2<A, B>)fdlibm::atan2((double)y, (double)x); }
template <class A, class B> inline Out2<A, B> hypot(A x, B y) { return (Out2<A, B>)std::sqrt((double)x * (double)x + (double)y * (double)y); }   // sqrt is exact by rule everywhere
template <class T> inline std::complex<T> exp(const std::complex<T>& z) { const T r = smath::exp(z.real()); return {r * smath::cos(z.imag()), r * smath::sin(z.imag())}; }
// 2^x: whole numbers exactly
template <class T> inline Out<T> exp2(T v) {
    const double x = (double)v;
    if (!(x > -1000 && x < 1000)) return (Out<T>)std::exp2(x);   // out of the audio range: 0, infinity or NaN
    const double n = std::floor(x + .5), r = x - n;
    const uint64_t bits = (uint64_t)((int64_t)n + 1023) << 52; double two; std::memcpy(&two, &bits, 8);   // 2^n, written straight into the exponent
    return (Out<T>)(r == 0 ? two : fdlibm::exp(r * 0.693147180559945309417) * two);
}

// a turn on the unit circle, for the FFT's tables (std::polar with radius 1)
template <class T> inline std::complex<T> unit(T a) { return {(T)fdlibm::cos((double)a), (T)fdlibm::sin((double)a)}; }

}  // namespace smath
}  // namespace al
