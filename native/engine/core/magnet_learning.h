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

// Phrase timing, pitch history and learned strength belong to one input.
class LivePlayers {
    struct Player {
        uint32_t id = 0;
        Strength strength = Strength::Gentle;
        double lastMs = -1;
        History phrase;
    };
    std::array<Player, 32> players{};
    size_t count = 0;
    History anonymous, overflow;
public:
    struct Attack { Strength strength; History& phrase; };
    template<class Held>
    Attack attack(uint32_t input, Strength preferred, double ms, Held&& held) {
        if (!input) return {Strength::Gentle, anonymous};
        Player* expired = nullptr;
        for (size_t i = 0; i < count; ++i) {
            auto& p = players[i];
            if (p.id == input) {
                if (ms - p.lastMs > phraseMemoryMs && !held(input)) p = {input, preferred, ms, {}};
                p.lastMs = std::max(p.lastMs, ms);
                return {p.strength, p.phrase};
            }
            if (count == players.size() && ms - p.lastMs > phraseMemoryMs && !held(p.id)) expired = &p;
        }
        Player* p = count < players.size() ? &players[count++] : expired;
        if (!p) { overflow = {}; return {preferred, overflow}; }
        *p = {input, preferred, ms, {}};
        return {p->strength, p->phrase};
    }
};

} // namespace al::magnet
