// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Which piece Chop lays where (dev_chop.h): from its settings and the song's place alone, so the engine and the device's picture work
// out the same pieces, and an export is what was heard. No audio in here.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>

namespace al {
namespace chop {

inline double cutBeats(const std::string& s) { return s == "1/32" ? .125 : s == "1/16T" ? 1. / 6 : s == "1/16d" ? .375 : s == "1/8" ? .5 : s == "1/4" ? 1 : .25; }
inline double afterBeats(const std::string& s) { static const char* const N[8] = {"1/16", "1/8T", "1/8", "1/8d", "1/4", "1/2", "1", "2"}; static const double V[8] = {.25, 1. / 3, .5, .75, 1, 2, 4, 8}; for (int i = 0; i < 8; i++) if (s == N[i]) return V[i]; return .75; }
inline double chance(long long st, unsigned s) { uint32_t h = (uint32_t)st * 2654435761u + s * 0x9E3779B9u + 1; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return h / 4294967296.0; }

struct Piece { bool there = true, back = false; double ago = 0; int side = 0; };   // ago: beats from where it is laid back to where it was cut
// piece number st (its place in the song: st times `cut` beats). dir: 0 forward, 1 back, 2 both. scat: 0 to 1. The second of a pair never
// goes missing together with the first, so scatter thins the row out and does not tear holes into it.
inline Piece pieceAt(long long st, double after, int dir, double scat, bool sides) {
    Piece p; p.back = dir == 1 || (dir == 2 && chance(st, 7) < .35); p.side = !sides ? 0 : (st & 1) ? -1 : 1;
    p.ago = after * (1 + scat * .8 * (chance(st, 3) - .5)); p.there = !(scat > 0 && chance(st, 9) < scat * .35 && !(chance(st - 1, 9) < scat * .35)); return p;
}

}  // namespace chop
}  // namespace al
