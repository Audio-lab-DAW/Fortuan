// SPDX-License-Identifier: GPL-3.0-or-later
// Gaia, the Earth device ('gaia', 31 Dec 2026, Ilja's ask): what its instrument (instruments/gaia.cpp), its effect
// (dev_gaia.h) and its picture share. Every number here is a measurement or plain arithmetic on one; none is a claim about
// what a sound does to anyone.
//   Earth day     1 / 86400 s, 24 octaves up              194.18 Hz
//   Earth year    one orbit, 32 octaves up                136.10 Hz  ("Om")
//   Moon          new moon to new moon, 29 octaves up     210.42 Hz
//   Hydrogen      1420.405752 MHz, 22 octaves down        338.65 Hz
//   Slow ringing  the free oscillations of the whole Earth, 0S2 .. 0S7: 0.309 to 1.232 mHz
//   Schumann      the resonances between the ground and the ionosphere: 7.83, 14.3, 20.8, 27.3, 33.8, 39 Hz
#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace al {
namespace earth {

enum Source { Ring, Whistlers, Schumann, Bowls, Radio, kSources };
inline int sourceOf(const std::string& s) { return s == "whistlers" ? Whistlers : s == "schumann" ? Schumann : s == "bowls" ? Bowls : s == "radio" ? Radio : Ring; }

// The tones: a period, taken as a note, octaves up until it can be heard (plain arithmetic, the periods are astronomy's).
// from: once in how often (Hz), octaves: how many up or down, body: what the picture shows for it
constexpr double kDay = 86400;
struct Tone { const char *id, *name; double hz, from; int octaves; const char* body; };
constexpr Tone kTones[] = {{"day", "Earth day", 194.18, 1 / kDay, 24, "earth"}, {"star", "Star day", 194.71, 1 / 86164.09, 24, "earth"}, {"year", "Earth year", 136.10, 1 / (365.242199 * kDay), 32, "earth"},
    {"plato", "Platonic year", 172.06, 1 / (25920 * 365.242199 * kDay), 47, "earth"}, {"schum", "Schumann", 250.56, 7.83, 5, "earth"},
    {"moon", "Moon", 210.42, 1 / (29.530589 * kDay), 29, "moon"}, {"sun", "Sun, one turn", 227.82, 1 / (27.2753 * kDay), 29, "sun"},
    {"mercury", "Mercury", 141.27, 1 / (87.969 * kDay), 30, "mercury"}, {"venus", "Venus", 221.23, 1 / (224.701 * kDay), 32, "venus"}, {"mars", "Mars", 144.72, 1 / (686.98 * kDay), 33, "mars"},
    {"jupiter", "Jupiter", 183.58, 1 / (4332.589 * kDay), 36, "jupiter"}, {"saturn", "Saturn", 147.85, 1 / (10759.22 * kDay), 37, "saturn"}, {"uranus", "Uranus", 207.36, 1 / (30685.4 * kDay), 39, "uranus"},
    {"neptune", "Neptune", 211.44, 1 / (60189 * kDay), 40, "neptune"}, {"pluto", "Pluto", 140.25, 1 / (90735 * kDay), 40, "pluto"},
    {"oumua", "\xCA\xBBOumuamua, one tumble", 134.38, 1 / (8.67 * 3600), 22, "oumua"}, {"bennu", "Bennu, one turn", 135.60, 1 / (4.296057 * 3600), 21, "bennu"},
    {"hydro", "Hydrogen", 338.65, 1420405752.0, -22, "earth"}, {"a432", "A4", 432, 432, 0, "earth"}, {"c528", "C5", 528, 528, 0, "earth"}};
// which body the picture shows: the one picked, or the tone's own ("tone", how Gaia is added)
inline std::string bodyOf(const std::string& body, const std::string& tone) {
    if (!body.empty() && body != "tone") return body;
    for (const Tone& t : kTones) if (tone == t.id) return t.body;
    return "earth";
}
// the tone of a choice in Hz; 0: none ("off"). 432 is the A itself, 528 the C above it
inline double toneHz(const std::string& s) { for (const Tone& t : kTones) if (s == t.id) return t.hz; return 0; }
// Sun by song position: sunrise (6:00 where the place is) at the first bar, midnight after `bars` bars; the UTC hour of it
inline double songUtc(double beat, double bars, double lon) {
    const double p = std::max(0.0, std::min(1.0, beat / (4 * std::max(1.0, bars))));
    return std::fmod(6 + 18 * p - lon / 15 + 48, 24.0);
}
// what the sun follows: the place in the song, or the time that is kept ("set" by hand, "saved" when the song was saved)
inline bool fromSong(const std::string& clock) { return clock != "set" && clock != "saved"; }
constexpr double kHydrogen = 338.65, kSchumann = 7.83;

struct Modes { int n; double r[6], a[6], d[6]; };   // ratio to the note, loudness, how long it rings next to the first
inline const Modes& modes(int src) {
    static const Modes M[kSources] = {
        {6, {1, 1.515, 2.092, 2.716, 3.357, 3.983}, {1, .55, .42, .30, .20, .14}, {1, .85, .72, .62, .52, .45}},
        {4, {1, 2, 3, 4, 0, 0}, {1, .32, .14, .08, 0, 0}, {1, .7, .5, .4, 0, 0}},
        {6, {1, 1.826, 2.656, 3.487, 4.317, 4.981}, {1, .6, .4, .26, .18, .12}, {1, .9, .8, .7, .6, .5}},
        {4, {1, 2.76, 5.40, 8.93, 0, 0}, {1, .42, .20, .09, 0, 0}, {1, .6, .3, .18, 0, 0}},
        {2, {1, 2.003, 0, 0, 0, 0}, {1, .22, 0, 0, 0, 0}, {1, .8, 0, 0, 0, 0}}};
    return M[src < 0 || src >= kSources ? 0 : src];
}

// where the sun stands overhead. day: 1 = 1 January; utc: hours
struct Sun { double lat, lon; };
inline Sun sun(double day, double utc) {
    const double B = 6.283185307179586 * (day - 81) / 364, eot = 9.87 * std::sin(2 * B) - 7.53 * std::cos(B) - 1.5 * std::sin(B);
    return {23.44 * std::sin(6.283185307179586 * (284 + day) / 365), -15 * (utc - 12 + eot / 60)};
}
// the sine of the sun's height over a place: 1 overhead, 0 on the horizon, below 0 at night
inline double height(const Sun& s, double lat, double lon) {
    const double R = 3.141592653589793 / 180;
    return std::sin(lat * R) * std::sin(s.lat * R) + std::cos(lat * R) * std::cos(s.lat * R) * std::cos((lon - s.lon) * R);
}
// how much of day it is there, 0 night .. 1 full day, through twilight
inline double daylight(double day, double utc, double lat, double lon) {
    const double u = std::max(0.0, std::min(1.0, (height(sun(day, utc), lat, lon) + .2) / .8));
    return u * u * (3 - 2 * u);
}
// the cutoff the sun leaves of `cut`: all of it by day, up to three octaves less at night
inline double dayCut(double cut, double amount, double light) { return cut * std::exp2(-3 * amount * (1 - light)); }

}  // namespace earth
}  // namespace al
