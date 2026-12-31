// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Apple Lossless sound (ALAC), as M4A and CAF files carry it. Own decoder; the format is public (Apple, 2011).
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fn::files {
// `config` = the 24 bytes that describe the stream. `skip` = frames of silence to leave out at the start, `len` = frames of real
// sound (-1 = not said). R stays empty for mono; of surround sound the first two channels are read.
bool decodeAlac(const std::string& config, const std::vector<std::string_view>& packets, double skip, double len, int64_t maxFrames,
                std::vector<float>& L, std::vector<float>& R, double& sr, int64_t& total, std::string& err);
}  // namespace fn::files
