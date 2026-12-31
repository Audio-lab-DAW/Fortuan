// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the tracks' look in the flat themes (Ilja's picks of 26 Dec 2026: TN2 CT1 WR3 NB2 LI3 SP5 SD2 SC3 HC4).
// A track's header is filled with its colour, in one lightness for every hue (Theme::tone). Its number strip and its controls are
// one darker step of the same colour, the row of small signs a smaller step; the writing is white. So that every part of a header
// (drawHdrPart, the buttons, the wells, a layout of one's own, a thin row) follows without knowing of it, a row is painted with
// its own Theme: the theme in use with the greys exchanged for steps of the track's colour.
#pragma once
#include "core/ui/theme.h"
#include "include/core/SkRect.h"

namespace fn::ui {

struct TrackLook {
  static constexpr float kGap = 1;       // half the dark gap between two tracks: a clip keeps the same from its row's edges
  static constexpr float kCorner = 4;    // the header's two left corners
  static constexpr float kStrip = 18;    // the number strip

  // The smaller, calmer header (Ilja's pick of 27 Dec 2026: RM3 SZ1 GP2 NW4 BW2 MB2 PB4 LW3 LR1 OF4 WH2 SW2 FZ1 FH1).
  // From the top of the coloured part: room, Mute Solo record, room, volume and pan, room, then the row of small signs.
  static constexpr float kTop = 3, kButton = 13, kStep = 4, kWell = 14.5f, kFoot = 2.5f;
  static constexpr float kHead = kTop + kButton + kStep + kWell + kFoot;  // 37: where the row of small signs starts
  static constexpr float kSigns = 18;                                     // that row, on a track of the standard height
  static constexpr float kRow = kHead + kSigns + 2 * kGap;                // 57: a track of the standard height
  static constexpr float kPicture = 24;  // the picture's small box
  static constexpr float kLevel = 5;     // the level: two thin lines
  static constexpr float kPair = 50;     // Mute Solo record together, and the pan under them
  static constexpr float kName = 12, kOut = 9.5f;  // the name, and where the track goes
  static constexpr float kSoft = 0.72f;  // soft white, for what only informs: number, kind, picture, the instrument's name
  // how wide the headers are: dragged at their edge, a double-click brings the standard back
  static constexpr float kWidth = 196, kNarrow = 170, kWide = 235;
  static float pair(float width) { return std::round(std::max(38.f, kPair - std::max(0.f, kWidth - width) * 0.5f)); }  // narrow tracks: these give way first

  // Settings > Look > Tracks
  static inline bool full = false;   // look.trackColour: the tracks' full colour
  // Calm colours (Ilja's pick of 28 Dec 2026: AM9 ITv MOps MK0 MB2 BO2 LO4 RE2 OU4 LC3 INchu QU3; later the pointer and FX3): colour tells something. The
  // ground is calmer than the clips' colour, the number strip runs down the whole height in the track's own colour; a track that
  // is selected, sounds or is under the pointer has one step more, a silent one none. Signs that are on are boxes in their own colour, the level is
  // green, a volume over 0 dB amber. Off (Deeper, Full) = the look of 27 Dec 2026.
  enum Amount { Off, Faint, Tint, PureDark, Pure, PureLight };
  static inline Amount amount = PureLight;
  static bool calm() { return amount != Off; }
  // The clean colour of the headers' standard ground, for whatever else shows a track's colour as calmly (the clips): one lightness
  // and strength for every hue, `lighter` or darker by a step.
  static SkColor pure(const Theme& th, SkColor colour, float lighter = 0) { return th.tone(colour, kPureL + lighter - th.toneL, kPureC); }
  static constexpr float kPureL = 0.495f, kPureC = 0.9f;
  static constexpr SkColor kLevelGreen = 0xff4fae6c;  // colour: the level's own, the same on every track
  // How loud a volume is set: quiet below -12 dB, up to 0 dB, over it. And which side a pan leans to.
  static constexpr SkColor kQuiet = 0xff3f86c9, kGood = 0xff3f9d63, kLoud = 0xffa87416;  // colour: the volume's, on every track
  static constexpr SkColor kLeft = 0xff3f86c9, kRight = 0xffcf6a9f;                      // colour: the pan's two sides
  static constexpr SkColor kLanes = 0xff8ab8ff;  // colour: the lanes sign of a track with automation whose lanes are closed
  static constexpr SkColor kEffects = 0xff23879a;  // colour: FX on a track whose effects work
  static SkColor volume(double gain) { return gain > 1.006 ? kLoud : gain >= 0.2512 ? kGood : kQuiet; }
  static inline int shade = 0;       // look.trackShade: 0 goes with the colour (soft on deeper, strong on full), 1 faint, 2 soft, 3 medium, 4 strong
  static inline bool fxOff = true;   // tracks.fxOff: Effects off in the row of small signs
  static inline bool phase = false;  // tracks.phase
  static inline bool devices = false;  // tracks.devices: how many devices a track has, under its number
  static inline bool load = false;     // tracks.load: how much of the processor it needs, a line under its picture
  static inline bool autoMode = false; // tracks.autoMode: the letter of the way automation is written, on a track that writes
  static float base() { return full ? 0 : -0.09f; }        // the header's ground against the theme's tone
  static float strength() { return full ? 1 : 0.95f; }
  static float step() {                                     // strip and controls: this much darker than the ground
    static constexpr float kSteps[] = {0, 0.05f, 0.105f, 0.15f, 0.2025f};
    return kSteps[shade >= 1 && shade <= 4 ? shade : full ? 4 : 2] * (calm() ? 0.8f : 1);
  }
};

// The theme for one row. `ground` = Theme::panel, strip and controls = Theme::strip and well, the band = Theme::panel2, writing =
// ink, small signs = lab, something off = dis, a level or an amount = accent. Kept for the colours in use; the reference is good
// until the theme changes. Classic (not flat): the theme itself.
// `picked`: a selected track, a little lighter and with a white number strip (Ilja, 26 Dec 2026: SE7 MV1 LF1 OT0 MK1 LB1 NR1 HV1).
// `sounds` 0 .. 4 (calm colours): how far it has lit up because it plays or the pointer is on it, in quarters of a step. `muted`: also one that another
// track's Solo or its group's Mute silences.
const Theme& trackTheme(const Theme& th, SkColor colour, bool muted, bool picked = false, int sounds = 0);

}  // namespace fn::ui
