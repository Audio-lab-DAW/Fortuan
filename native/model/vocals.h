// SPDX-License-Identifier: GPL-3.0-or-later
// Words that are sung or rapped, as a song keeps them (28 Dec 2026, wave 1 of the vocals), and the score the engine gets from them.
//
// A clip      "voc": {"text": what was typed, "mode": "sing" | "rap", "takes": [take of line 0, of line 1, ...]}
// A note      "ly":  {"t": its letters, "ph": its sounds ("S IH1 NG"), "li": line, "wi": word in the line, "st": 1 stressed, "ac": 1 an accent,
//                     "sc": slide in (1 as usual, 0 none), "vb": vibrato (1 as usual), without them the singer decides, "bd": where a rapped note ends, semitones,
//                     "x": 1 a note made by splitting one for a further syllable}; no "ph": the vowel before goes on
//             "nex": {"ps"} the glide of the note editor: here the pitch drawn by hand
// The Throat  "vox": {"who": a person of singing/tune.h, "crew": [{"id", "k": lead dbl up dn oct spot adl, "x": -1 left .. 1 right,
//                     "y": 0 in front .. 1 at the back, "who", "off", "vol": percent}],
//                     "alg": who does the singing: "both" (SoulX leads, Scylla's Band doubles; also when it is missing), "soulx", "scylla", "sketch" (this voice alone)};
//                     "vlead" "vdbl" "vhar" "vans" "vess" (100), "vtune", "vdist" and "vair" (air on top) (0): percent
// The song    "say": {"word": its sounds}, the song's own way to say a word
//
// The engine sings from "vs", "vr" and "vk" beside these (native/instruments/vox.h), made here and never saved.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "json.h"
#include "value.h"

namespace fm { namespace vocals {

inline double numOr(const Value& v, double d) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
inline bool yes(const Value& v) { return v.isBool() ? v.boolean() : v.isNum() && v.num() != 0; }
// has this clip words that are sung: its text alone is not enough, a note must have one
inline bool sings(const Value& clip) {
    if (!clip.get("voc").isObj()) return false;
    const Value N = clip.get("notes"); for (size_t i = 0; i < N.size(); i++) if (N.at(i).get("ly").get("ph").isStr()) return true;
    return false;
}
inline bool sings(const Value& track, std::string_view preset) {
    if (preset != "thrt") return false;
    const Value C = track.get("clips"); for (size_t i = 0; i < C.size(); i++) if (!yes(C.at(i).get("mute")) && sings(C.at(i))) return true;
    return false;
}
// Where a singer of the crew is heard from inside the vocal's own stereo picture: Width (percent, 70 = as placed) draws them together or
// apart, Distance (0..1) takes all of them back. The engine does the same (instruments/thrt.cpp, sung::Part::away).
struct Heard { double x = 0, y = 0; };   // -1 left .. 1 right, 0 in front .. 1 at the back
inline Heard heardAt(double x, double y, double width, double back) {
    return {std::clamp(x * width / 70, -1.0, 1.0), std::clamp(y + (1 - y) * back, 0.0, 1.0)};
}
// and back: what the song has to say so that a singer is heard there. Nearly no Width, or all the Distance: then that side of it cannot be
// told, and stays as it was
inline Heard writtenAt(Heard at, Heard was, double width, double back) {
    return {width < 5 ? was.x : std::clamp(at.x * 70 / width, -1.0, 1.0), back > .995 ? was.y : std::clamp((at.y - back) / (1 - back), 0.0, 1.0)};
}
// does its crew need the song's chords
inline bool harmonies(const Value& inst) {
    const Value C = inst.get("vox").get("crew"); for (size_t i = 0; i < C.size(); i++) { const std::string_view k = C.at(i).get("k").str(); if ((k == "up" || k == "dn") && !yes(C.at(i).get("off"))) return true; }
    return false;
}
// a sung clip's notes as the engine gets them beside the score: without the glides (they are in the score; a glide would make a second Throat)
inline Value plainNotes(const Value& notes) {
    std::vector<Value> o; bool any = false;
    for (size_t i = 0; i < notes.size(); i++) { const Value n = notes.at(i); if (n.get("nex").isObj()) { any = true; o.push_back(objWithout(n, key("nex"))); } else o.push_back(n); }
    return any ? makeArr(std::move(o)) : notes;
}

class Score {
public:
    // notes: the clip's, with Chance and ratchets decided
    void add(const Value& clip, const Value& notes) {
        auto r = [](double x) { return Value::num(std::round(x * 1e6) / 1e6); };
        const double cs = numOr(clip.get("start"), 0), off = numOr(clip.get("off"), 0), len = numOr(clip.get("len"), 1e9); const Value voc = clip.get("voc"), takes = voc.get("takes"); const bool rap = voc.get("mode").str() == "rap"; int most = 0;
        for (size_t i = 0; i < notes.size(); i++) {
            const Value n = notes.at(i), y = n.get("ly"); if (yes(n.get("m"))) continue;
            const double s = numOr(n.get("s"), 0), l = std::max(1e-3, numOr(n.get("l"), .25)); if (s < off || s >= off + len) continue;
            const int li = (int)numOr(y.get("li"), 0); most = std::max(most, li);
            std::vector<Value> e{r(cs + s - off), r(std::min(l, off + len - s)), Value::num(numOr(n.get("p"), 60)), Value::num(numOr(n.get("v"), .8)), Value::num(line_ + li), Value::num(numOr(y.get("wi"), 0)),
                Value::num((yes(y.get("st")) ? 1 : 0) | (yes(y.get("ac")) ? 2 : 0) | (rap ? 4 : 0)), Value::str(y.get("ph").str()), Value::num(numOr(y.get("sc"), 1)), Value::num(numOr(y.get("vb"), 1)), y.get("bd").isNum() ? y.get("bd") : Value(), Value::num(li >= 0 ? numOr(takes.at((size_t)li), 0) : 0)};
            if (const Value p = n.get("nex").get("ps"); p.isArr() && p.size()) e.push_back(p);
            vs_.push_back(makeArr(std::move(e)));
        }
        line_ += most + 1; vr_.push_back(r(cs)); vr_.push_back(r(cs + std::min(len, 1e6)));
    }
    bool empty() const { return vs_.empty(); }
    Value into(const Value& inst) { return objWith(objWith(inst, key("vs"), makeArr(std::move(vs_))), key("vr"), makeArr(std::move(vr_))); }

private:
    std::vector<Value> vs_, vr_; int line_ = 0;
};

}}  // namespace fm::vocals
