// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see track_look.h.
#include "arrange/track_look.h"

#include <map>
#include <tuple>

namespace fn::ui {

const Theme& trackTheme(const Theme& th, SkColor colour, bool muted, bool picked, int sounds) {
  if (!th.flat) return th;
  // the UI thread only; a song has a handful of colours, a theme's slider in the hand makes a new set each time
  using Of = std::tuple<SkColor, SkColor, SkColor, float, float, bool, bool, bool, int, int, bool>;
  static Of of;
  static std::map<std::tuple<SkColor, bool, bool, int>, Theme> kept;
  const Of now{th.bg, th.panel, th.accentFill, th.toneL, th.toneC, th.light, th.safe, TrackLook::full, TrackLook::shade, (int)TrackLook::amount, th.pure};
  if (now != of) { kept.clear(); of = now; }
  auto [it, fresh] = kept.try_emplace({colour, muted, picked, TrackLook::calm() ? sounds : 0});
  Theme& t = it->second;
  if (!fresh) return t;
  t = th.light && th.screen ? *th.screen : th;  // white writing in a light theme too
  t.screen = nullptr;
  t.onTrack = true;
  t.bg = th.bg;
  t.accentFill = th.accentFill;
  if (TrackLook::calm()) {
    // lightness and strength (of the tone) of the ground, and what one step more adds. Faint and Tint mix grey into the colour, the
    // pure ones keep it clean and are only darker.
    struct Of { float l, c, dl, dc; };
    static constexpr Of kOf[] = {{}, {0.345f, 0.12f, 0.045f, 0.2f}, {0.375f, 0.32f, 0.045f, 0.2f},
                                 {0.355f, 0.72f, 0.035f, 0.05f}, {0.425f, 0.82f, 0.035f, 0.05f}, {TrackLook::kPureL, TrackLook::kPureC, 0.035f, 0.05f}};
    const Of& o = kOf[TrackLook::amount];
    const float more = (picked ? 1 : 0) + sounds / 4.f, d = TrackLook::step();
    auto at = [&](float l, float c) { return th.tone(colour, l - th.toneL, muted ? 0 : c); };
    auto ground = [&](float lighter, float c) { return at(o.l + o.dl * more + lighter, (o.c + o.dc * more) * c); };
    t.panel = ground(0, 1);
    t.panel2 = ground(-d * 0.4f, 1);
    t.strip = ground(-d, 0.85f);
    t.well = t.display = ground(-d * 1.75f, 0.8f);  // darker than the picture's box: what fills a volume is seen at once
    t.box = ground(0.1f, 0.9f);
    t.fill = muted ? ground(0.04f, 0) : SK_ColorWHITE;  // white: the volume's own colours (TrackLook::volume)
    t.plate = at(th.toneL - 0.05f, 1);
    auto white = [&](float a) { return mix(SK_ColorWHITE, t.panel, a); };
    t.ink = muted ? white(0.5f) : SK_ColorWHITE;
    t.lab = white(muted ? 0.45f : 0.92f);
    t.mut = white(muted ? 0.4f : TrackLook::kSoft);
    t.dis = white(muted ? 0.3f : 0.5f);
    t.unit = t.lab;
    t.ok = t.ink;
    t.accent = th.tone(colour, 0.24f, muted ? 0 : 0.8f);
    t.plateInk = mix(SK_ColorWHITE, t.plate, muted ? 0.6f : 0.88f);
    t.line = white(0.3f);
    return t;
  }
  auto step = [&](float lighter, float strength) {  // a muted track: nearly grey and darker, its hue can still be told
    return muted ? th.tone(colour, (th.toneL + lighter) * 0.8f - th.toneL, strength * 0.25f) : th.tone(colour, lighter, strength);
  };
  auto lift = [&](SkColor c, float a) { return picked ? mix(SK_ColorWHITE, c, a) : c; };
  const SkColor white = muted ? 0xffd2d3d6 : SK_ColorWHITE;  // colour: the writing on a track, the same in every theme
  // the ground: the tone itself (Full) or one step deeper; strip and controls a step darker, the row of small signs about half of it
  const float base = TrackLook::base(), k = TrackLook::strength(), d = TrackLook::step();
  t.panel = lift(step(base, k), 0.09f);
  t.panel2 = lift(step(base - d * 0.533f, k * 0.92f), 0.09f);
  t.strip = t.well = t.display = lift(step(base - d, k * 0.9f), 0.05f);
  // white for what can be changed, soft white for what only informs
  t.ink = white;
  t.lab = mix(white, t.panel, 0.92f);
  t.mut = mix(white, t.panel, TrackLook::kSoft);
  t.dis = mix(white, t.panel, 0.45f);
  t.unit = t.lab;
  t.ok = white;
  t.accent = step(0.24f, 0.8f);
  t.plate = picked ? white : t.strip;
  t.plateInk = picked ? SkColor(0xff101114) : mix(white, t.strip, TrackLook::kSoft);  // colour: dark on the white plate
  t.line = mix(white, t.panel, 0.3f);
  return t;
}

}  // namespace fn::ui
