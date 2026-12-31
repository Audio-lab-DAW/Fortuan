// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a finished line in its file: a WAV of 24 kHz, 16 bit, and in a part of its own ("f0 ") the pitch that was sung (pitch.h).
#pragma once
#include <string>
#include <vector>

#include "singer/pitch.h"

namespace fn::singer {

bool writeSung(const std::string& path, const std::vector<float>& wav, const Curve& curve);
bool readSung(const std::string& path, std::vector<float>* wav, Curve& curve);  // wav may be null. A file without the pitch: false

}  // namespace fn::singer
