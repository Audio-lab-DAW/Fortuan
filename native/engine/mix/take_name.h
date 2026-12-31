// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Names of the sound files recordings go into. The take counter starts at zero on every launch and the folder stays, so a
// name may be taken by a take of an earlier day, or by one a crash left unrecovered: that file is never written over.
#pragma once
#include <cstdio>
#include <string>

namespace al {
inline bool fileThere(const std::string& path) { if (FILE* f = std::fopen(path.c_str(), "rb")) { std::fclose(f); return true; } return false; }
// stem + ".wav", or stem + "_2.wav", "_3" ... : the first with neither the sound nor its .json beside it
inline std::string freshWav(const std::string& stem) {
    std::string s = stem;
    for (int i = 2; (fileThere(s + ".wav") || fileThere(s + ".json")) && i < 100000; i++) s = stem + "_" + std::to_string(i);
    return s + ".wav";
}
}  // namespace al
