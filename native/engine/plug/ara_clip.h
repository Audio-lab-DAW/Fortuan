// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// task ARA: one audio clip as the ARA host takes it (plain data, no SDK); see ara_link.h.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "../../dsp/al_fade.h"

namespace al {
// a sound that lives in the app while the plug-in runs in a process of its own: read piece by piece (apart_ara.inc)
struct AraSound {
    long frames = 0; int ch = 2;
    virtual ~AraSound() = default;
    virtual bool read(long long pos, long long n, void* const bufs[], bool f64) = 0;   // any thread; silence outside the sound
};
struct AraClip {   // one clip, in frames at the graph's rate (the buffers are already at that rate)
    long at = 0, off = 0, len = 0;
    std::shared_ptr<const std::vector<float>> L, R;
    std::shared_ptr<AraSound> away;   // instead of L and R
    const void* sound() const { return away ? (const void*)away.get() : (const void*)L.get(); }   // which one it is
    std::string src;   // the sound file's name (the audio source's persistent id)
    std::string id;    // the clip's own id in the song ("id" in the scene; may be empty): selection and notes name clips by it
    // the clip's own level, laid over what the plug-in plays (the plug-in reads the raw file): gain and the two fades,
    // the same numbers and curve as AClip::level (mix/bus_graph.h), so a song sounds the same with and without ARA
    float gain = 1; long fi = 0, fo = 0; float ki = 1, ko = 1; FadeS si, so;
    bool flat() const { return gain == 1.f && fi <= 0 && fo <= 0; }
    float level(long r) const {
        float g = 1.f;
        if (fi > 0 && r < fi) { float x = (float)r / (float)fi; if (si) x = si.at(x); g = ki == 1.f ? x : std::pow(x, ki); }
        if (fo > 0 && r > len - fo) { float x = std::max(0.f, (float)(len - r) / (float)fo); if (so) x = so.at(x); const float h = ko == 1.f ? x : std::pow(x, ko); if (h < g) g = h; }
        return g * gain;
    }
};
// the song's tempo for ARA plug-ins: where each quarter note falls in seconds of playback (two entries or more, rising)
struct AraTempo { double sec = 0, quarter = 0; };
// an ARA document's saved edits (Melodyne's notes...): factory = the plug-in's ARA factory id, archiveId = the format the
// plug-in wrote (it is asked again on reading), name = the plug-in's name (for the log)
struct AraArchive { std::string factory, archiveId, name; std::vector<uint8_t> data; };
}  // namespace al
