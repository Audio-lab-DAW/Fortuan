// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "key_magnet.h"

namespace al::magnet {

// Effects share a lazy lookup for a span of the song without a chord change.
// The scope belongs to the rendering thread, even when a device was kept from
// an earlier graph or sits in a Rack. Standalone chains have no song source.
class EffectHarmony {
public:
    struct Span { Chord chord; double end; };
private:
    using Read = Span (*)(const void*, double);
    static EffectHarmony*& current() {
        static thread_local EffectHarmony* scope = nullptr;
        return scope;
    }

    EffectHarmony* previous;
    const void* graph;
    double frame;
    Read read;
    double from = 0;
    Span span{{}, -INFINITY};

    const Span& at(double songFrame) {
        if (songFrame < from || songFrame >= span.end) {
            from = songFrame;
            span = read(graph, songFrame);
        }
        return span;
    }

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

    static int length(int offset, int count) {
        auto* scope = current();
        if (!scope) return count;
        const double start = scope->frame + offset;
        const double left = scope->at(start).end - start;
        return left < count ? std::max(1, (int)left) : count;
    }

    static Chord now(int offset = 0) {
        auto* scope = current();
        return scope ? scope->at(scope->frame + offset).chord : Chord{};
    }
};

inline bool chordEchoDevice(std::string_view type) {
    return type == "delay" || type == "tdelay" || type == "bdelay" || type == "vdelay" || type == "etape";
}

inline bool effectFollowsHarmony(std::string_view type, std::string_view pitch, std::string_view body, bool echo) {
    if (type == "comb") return pitch == "harmony";
    if (type == "fila" || type == "rmat" || type == "latt") return body == "Song harmony";
    return echo && chordEchoDevice(type);
}

inline int effectRoot(const Chord& chord, int note) {
    if (chord.root < 0) return note;
    const int root = SongNotes::snap(note, static_cast<uint16_t>(1u << chord.root));
    if (root < 0) return root + 12;
    return root > 127 ? root - 12 : root;
}

} // namespace al::magnet
