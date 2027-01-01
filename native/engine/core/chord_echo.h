// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "effect_harmony.h"
#include "../../dsp/al_filters.h"

namespace al {

// Colour only the audible repeats. The delay lines, feedback and dry signal
// keep their original paths. Fixed bands crossfade at chord changes.
class ChordEcho {
    struct Band {
        dsp::Svf left, right;
        double weight = 0, target = 0;
        bool tuned = false;
    };
    Band bands[12];
    double plain = 1, step = 0;
    uint16_t notes = 0;
    int edge = 0, frames = 0;
    mutable int paramsVersion = -1;
    mutable bool enabled = false;

public:
    bool enabledAt(const Processor& processor) const {
        if (processor.pv != paramsVersion) {
            enabled = processor.p.num("chordEcho") == 1;
            paramsVersion = processor.pv;
        }
        return enabled;
    }

    bool prepare(const Processor& processor, double sr, int n) {
        frames = n;
        enabledAt(processor);
        retarget(processor, sr, 0);
        return enabled || plain < 1;
    }

    void colourAt(const Processor& processor, double sr, int i, double& left, double& right) {
        if (i == edge) retarget(processor, sr, i);
        if (notes || plain < 1) colour(left, right);
    }

private:
    void retarget(const Processor& processor, double sr, int i) {
        edge = enabled ? i + magnet::EffectHarmony::length(processor.harmonyOffset(i), frames - i) : frames;
        const uint16_t next = enabled ? processor.effectChord(i).notes : 0;
        if (next != notes) {
            notes = next;
            step = 1 - std::exp(-1 / (.010 * sr));
            const double level = notes ? .8 / std::sqrt(magnet::pitchClasses(notes)) : 0;
            for (int pc = 0; pc < 12; ++pc) {
                auto& band = bands[pc];
                band.target = SongNotes::in(notes, pc) ? level : 0;
                if (band.target > 0 && !band.tuned) {
                    band.left.set(SongNotes::hz(60 + pc), 16, sr);
                    band.right = band.left;
                    band.tuned = true;
                }
            }
        }
    }

public:
    void clear() {
        for (auto& band : bands) if (band.tuned) { band.left.reset(); band.right.reset(); }
    }

    void colour(double& left, double& right) {
        plain += ((notes ? .2 : 1) - plain) * step;
        double l = plain * left, r = plain * right;
        for (auto& band : bands) {
            if (band.target == 0 && band.weight == 0) continue;
            band.weight += (band.target - band.weight) * step;
            if (band.target == 0 && band.weight < 1e-6) {
                band.weight = 0;
                band.left.reset();
                band.right.reset();
                continue;
            }
            l += band.weight * band.left.tickMode(left, dsp::Svf::BP);
            r += band.weight * band.right.tickMode(right, dsp::Svf::BP);
        }
        if (!notes && plain > 1 - 1e-6) { plain = 1; return; }
        left = l;
        right = r;
    }
};

} // namespace al
