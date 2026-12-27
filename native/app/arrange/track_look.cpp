// Fortuan Native: see track_look.h.
#include "arrange/track_look.h"

#include <map>
#include <tuple>

namespace fn::ui {

const Theme& trackTheme(const Theme& th, SkColor colour, bool muted, bool picked) {
  if (!th.flat) return th;
  // the UI thread only; a song has a handful of colours, a theme's slider in the hand makes a new set each time
  using Of = std::tuple<SkColor, SkColor, SkColor, float, float, bool, bool, bool, int>;
  static Of of;
  static std::map<std::tuple<SkColor, bool, bool>, Theme> kept;
  const Of now{th.bg, th.panel, th.accentFill, th.toneL, th.toneC, th.light, th.safe, TrackLook::full, TrackLook::shade};
  if (now != of) { kept.clear(); of = now; }
  auto [it, fresh] = kept.try_emplace({colour, muted, picked});
  Theme& t = it->second;
  if (!fresh) return t;
  t = th.light && th.screen ? *th.screen : th;  // white writing in a light theme too
  t.screen = nullptr;
  t.onTrack = true;
  t.bg = th.bg;
  t.accentFill = th.accentFill;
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
