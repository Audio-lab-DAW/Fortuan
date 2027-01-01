// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A value worked out again only when what it comes from has moved: for the pow(), sin() and exp() of a dial in a loop that
// runs every sample. `kept(x, [](double x) { return ...; })`: the same number as without it, to the last bit. What the
// function reads besides x must not change, or the value must be reset (`kept = Kept()`).
#pragma once
#include <cmath>

namespace al {
namespace dsp {

struct Kept {
    double x = NAN, y = 0;   // NAN equals nothing: the first call always works it out
    template <class F> double operator()(double v, F f) { if (v != x) { x = v; y = f(v); } return y; }
};

}  // namespace dsp
}  // namespace al
