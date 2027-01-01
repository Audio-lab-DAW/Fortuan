// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// One immutable progression per prepared BusGraph. Only the scene loader
// sizes the table. The audio thread sees it with the rest of the graph.
#pragma once
#include "../core/key_magnet.h"
#include <vector>

namespace al::magnet {

class Harmony {
    std::vector<SongNotes> pages;
public:
    void read(const JValue& h) {
        pages.clear();
        if (h.t != JValue::Object) return;
        const auto& line = h["tl"].a;
        const double key = h["kp"].num(), root = h["kr"].num(NAN);
        if (!(key >= 1 && key <= 4095 && root >= -1 && root < 12) || h["src"].s != "bass" ||
            h["tl"].t != JValue::Array || (line.size() & 1)) return;
        for (size_t i = 0; i < line.size(); i += 2) {
            const double b = line[i].num(NAN), m = line[i + 1].num(-1);
            if (!std::isfinite(b) || (i && b < line[i - 2].n) || !(m >= 0 && m < (13 << 24))) return;
        }
        pages.resize(std::max<size_t>(1, (line.size() / 2 + SongNotes::kMax - 1) / SongNotes::kMax));
        for (size_t i = 0; i < pages.size(); ++i) pages[i].readPage(h, i * SongNotes::kMax);
    }

    Source at(double beat, double bpm) const {
        return atWithTiming(beat, [=](double nextBeat) { return (nextBeat - beat) * beatMs(bpm); });
    }

    // Chord positions are in song beats. A prepared graph can supply elapsed milliseconds on its own clock.
    template<class UntilMs>
    Source atWithTiming(double beat, const UntilMs& untilMs) const {
        if (pages.empty()) return {};
        auto it = std::upper_bound(pages.begin() + 1, pages.end(), beat + 1e-6,
            [](double b, const SongNotes& page) { return b < page.b[0]; }) - 1;
        const int i = it->stepAt(beat);
        Source s;
        s.now.scale = it->base == 0xFFF ? 0 : it->base;
        s.now.root = it->root;
        if (i >= 0 && it->ch[i]) {
            s.now.notes = it->ch[i];
            s.now.root = it->low[i] - 1;
            s.now.colours = it->m[i] & ~it->ch[i];
        }
        int next = i + 1;
        if (next == it->n) { ++it; next = 0; }
        if (it != pages.end() && it->ch[next]) {
            s.next = it->ch[next];
            s.untilMs = untilMs(it->b[next]);
        }
        return s;
    }
};

} // namespace al::magnet
