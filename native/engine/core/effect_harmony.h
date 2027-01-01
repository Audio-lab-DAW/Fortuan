// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "key_magnet.h"

namespace al::magnet {

// Effects share one lazy lookup at the song position of this render quantum.
// The scope belongs to the rendering thread, even when a device was kept from
// an earlier graph or sits in a Rack. Standalone chains have no song source.
class EffectHarmony {
    using Read = Source (*)(const void*, double);
    static EffectHarmony*& current() {
        static thread_local EffectHarmony* scope = nullptr;
        return scope;
    }

    EffectHarmony* previous;
    const void* graph;
    double frame;
    Read read;
    bool resolved = false;
    Chord chord;

public:
    EffectHarmony(const void* graph, double frame, Read read)
        : previous(current()), graph(graph), frame(frame), read(read) { current() = this; }
    ~EffectHarmony() { current() = previous; }
    EffectHarmony(const EffectHarmony&) = delete;
    EffectHarmony& operator=(const EffectHarmony&) = delete;

    static bool covers(const void* graph, double frame) {
        const auto* scope = current();
        return scope && scope->graph == graph && scope->frame == frame;
    }

    static Chord now() {
        auto* scope = current();
        if (!scope) return {};
        if (!scope->resolved) {
            const Source song = scope->read(scope->graph, scope->frame);
            scope->chord = song.now;
            if (!song.now.notes && song.key.root >= 0)
                scope->chord = {static_cast<uint16_t>(1u << song.key.root), 0, song.key.root};
            scope->resolved = true;
        }
        return scope->chord;
    }
};

inline int effectRoot(const Chord& chord, int note) {
    if (chord.root < 0) return note;
    const int root = SongNotes::snap(note, static_cast<uint16_t>(1u << chord.root));
    if (root < 0) return root + 12;
    return root > 127 ? root - 12 : root;
}

} // namespace al::magnet
