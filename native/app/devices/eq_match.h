// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Match in the Pro EQ (30 Dec 2026): bands that bring one sound's tone to another's. The tones come as third
// octaves in dB, 31 Hz to 16 kHz, measured by the assistant's ears (ai/measure.h toneOf); reading the song and rendering the track
// is rest/match_tone.cpp. Pure, no state.
#pragma once
#include <array>
#include <vector>

#include "devices/catalog.h"

namespace fn::dev {

constexpr int kMatchThirds = 28;
using MatchTone = std::array<double, kMatchThirds>;  // dB per third octave
inline double matchHz(int k) { return 31.25 * std::pow(2.0, k / 3.0); }
// how far each third has to move, dB: how loud the two are does not count, a third that either sound does not have stays where it
// is, and no more than kMatchMost each way
constexpr double kMatchMost = 9;
MatchTone matchWant(const MatchTone& now, const MatchTone& to);
// the bands: a shelf at each end and bells between, eight at most, fewer where the tones are close already
std::vector<Band> matchBands(const MatchTone& want);

}  // namespace fn::dev
