// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The devices that change or make notes instead of sound: they stand before the instrument and stay on when a track's effects are off.
// The one list for the model (scene.h), the engine and the app.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace al {

inline bool isNoteDevice(std::string_view t) {
    for (std::string_view k : {"arp", "mutil", "bnotes", "ndelay", "nlen", "nlatch", "nstrum", "nquant", "nvel", "nfilt", "nmono", "nrand", "nrep", "nacc", "nharm", "nseq", "nbend", "nlfo", "ntide", "ncan", "colny", "nhab", "nmet", "nffl", "nans", "grnt"})
        if (t == k) return true;
    return false;
}

namespace midi {

// the scales by their keys, bit 0 = the root (0: no such scale)
inline uint16_t scaleMask(const std::string& s) {
    static const struct { const char* k; uint16_t m; } T[] = {
        {"major", 0xAB5}, {"minor", 0x5AD}, {"dorian", 0x6AD}, {"phrygian", 0x5AB}, {"lydian", 0xAD5}, {"mixolydian", 0x6B5}, {"locrian", 0x56B},
        {"harmonic", 0x9AD}, {"harmonic minor", 0x9AD}, {"melodic", 0xAAD}, {"melodic minor", 0xAAD}, {"pentmaj", 0x295}, {"major pentatonic", 0x295},
        {"pentmin", 0x4A9}, {"minor pentatonic", 0x4A9}, {"blues", 0x4E9}, {"whole", 0x555}, {"whole tone", 0x555},
        {"dim", 0xB6D}, {"phrygdom", 0x5B3}, {"hungarian", 0x9CD}};
    for (auto& t : T) if (s == t.k) return t.m;
    return 0;
}
// the note names a note device has picked, bit 0 = C: "all", a scale counted from `root`, or the own picks in `notes`
inline uint16_t pickedNotes(const std::string& scale, int root, int notes) {
    if (scale == "own") return (uint16_t)((notes & 0xFFF) ? notes & 0xFFF : 0xFFF);
    const uint16_t m = scaleMask(scale);
    return m ? (uint16_t)(((m << root) | (m >> (12 - root))) & 0xFFF) : 0xFFF;
}

}  // namespace midi
}  // namespace al
