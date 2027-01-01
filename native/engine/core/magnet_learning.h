// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "key_magnet.h"

namespace al::magnet {

// Each strength step spans two points of evidence. Cap the evidence so
// reversing direction never requires undoing a long history of feedback.
struct LearningScore {
    static constexpr int limit = 4;
    int evidence = 0;
    bool add(int direction) {
        const int next = std::clamp(evidence + (direction > 0) - (direction < 0), 0, limit);
        if (next == evidence) return false;
        evidence = next;
        return true;
    }
    Strength strength() const { return static_cast<Strength>((int)Strength::Gentle + evidence / 2); }
};

inline bool learnsIn(Mode mode) {
    return mode == Mode::Chord || mode == Mode::Colour || mode == Mode::Melody;
}
inline constexpr uint16_t bypassGestureMask = 0x1FFF;

// The producer supplies the current preference with the attack. Keep the
// first preference for each input until a gap with all keys and sustain up.
// The track's note ownership and release mappings remain with the live engine.
class LiveStrength {
    struct Player { uint32_t id = 0; Strength strength = Strength::Gentle; };
    std::array<Player, 32> players{};
    size_t count = 0;
    double lastMs = -1;
public:
    template<class Held>
    Strength attack(uint32_t input, Strength preferred, double ms, Held&& held) {
        if (!input) return Strength::Gentle;
        if (lastMs < 0 || (ms - lastMs > phraseMemoryMs && !held())) count = 0;
        lastMs = std::max(lastMs, ms);
        for (size_t i = 0; i < count; ++i)
            if (players[i].id == input) return players[i].strength;
        if (count == players.size()) return Strength::Gentle;
        players[count++] = {input, preferred};
        return preferred;
    }
};

} // namespace al::magnet
