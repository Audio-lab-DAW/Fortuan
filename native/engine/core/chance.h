// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A number 0..1 that belongs to two whole numbers (a branch and a beat, a piece and a hit): the same in every render, on every
// machine. What a device leaves to chance is drawn from this and the song's place, so an export is what was heard.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>

namespace al {

inline double chance(unsigned a, unsigned b) {
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h / 4294967296.0;
}

// Chance and "Plays on" of a note, decided when it comes, round by round of the loop or the part (0 = the first): the same song
// plays the same every time. chance: 0..1; dice: what the scene made of the song's seed, the clip and the note (model/scene.h)
struct NoteChance {
    float chance = 1; uint32_t dice = 0; int8_t nth = 0, of = 0;   // the nth of every `of` rounds; of -1: the first (nth 0) or every one but the first (nth 1)
    bool always() const { return chance >= 1 && !of; }
    bool plays(uint32_t round) const {
        if (always()) return true;
        if (of < 0 ? (round > 0) != (nth != 0) : of > 0 && round % (uint32_t)of + 1 != (uint32_t)nth) return false;
        if (chance >= 1) return true;
        uint32_t h = (dice ^ round) * 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
        return (double)h / 4294967296.0 < chance;
    }
};

// how often a note plays as the scene says it (model/scene.h, chanceNotes): "ch" its chance, "cr" its dice, "cd" its rounds ("2:4", "first", "!first")
template <class J> void noteChance(const J& nt, NoteChance& e) {   // J: JValue; the app takes this header without it
    e.chance = (float)std::max(0.0, std::min(1.0, nt["ch"].num(1))); e.dice = (uint32_t)nt["cr"].num(0);
    const std::string& cd = nt["cd"].str();
    if (cd == "first" || cd == "!first") { e.of = -1; e.nth = cd[0] == '!'; }
    else if (cd.size() == 3 && cd[1] == ':' && cd[0] >= '0' && cd[0] <= '9' && cd[2] >= '1' && cd[2] <= '9') { e.nth = (int8_t)(cd[0] - '0'); e.of = (int8_t)(cd[2] - '0'); }
}

}  // namespace al
