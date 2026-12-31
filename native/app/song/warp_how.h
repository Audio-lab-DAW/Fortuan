// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how a warped clip is stretched, beyond its markers (docs/native-ui/warp-kinds.md).
//
//   c.warp.mode      the clip's kind: "beats" Drums, "cx" Full mix, "ton" Solo, "tex" Texture, "pitch" Tape, "auto", "" Smooth (older clips)
//   c.warp.pts[i].k  from this marker on another kind, until the next marker that has one ("=" the clip's kind again, "smooth" Smooth)
//   c.warp.gap env gz fl tn ti   the kinds' own settings; only what is not the default is kept
//   c.warp.ha hc     hits added and taken away by hand, seconds of the recording
//   c.cd.pl          the pitch line [{x, v}]: beats of the clip's audio, semitones
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "../../model/store.h"
#include "value.h"

namespace fn::song {
struct WarpPt;

struct WarpHow {
  std::string gap;                              // Drums: "" the tail repeats, "b" back and forth, "o" silence
  double env = 100, grain = 60, flux = .25, tones = 1, tight = 0;
  std::vector<double> add, cut;                 // hits changed by hand
  bool operator==(const WarpHow& o) const = default;
  bool plain() const { return *this == WarpHow{}; }
};
WarpHow warpHow(const fm::Value& warp);
fm::Value withHow(fm::Value warp, const WarpHow& h);  // c.warp with these settings
std::string howJob(const WarpHow& h);                 // as fields of an 'ajob' line, each with a comma in front ("" = all defaults)

// the kind of each piece between two markers, as saved: "" = the clip's own
std::vector<std::string> pieceKinds(const std::vector<WarpPt>& w);
void setPieceKind(std::vector<WarpPt>& w, size_t piece, const std::string& kind);  // the pieces after it keep theirs
void carryKinds(const std::vector<WarpPt>& from, std::vector<WarpPt>& to, double shift = 0);  // each piece of `to` takes the kind that `from` has there; to's second + shift = from's
WarpHow shifted(WarpHow h, double by);  // the hits of a recording that now begins `by` seconds later
void eraseMarker(std::vector<WarpPt>& w, size_t i);                                // the piece before it grows over; the ones after keep their kind
std::vector<std::pair<double, std::string>> kindsBySecond(const std::vector<WarpPt>& w);  // for the engine; empty = one kind for all of it

const char* kindName(const std::string& kind);   // "Drums"
inline bool plainKind(const std::string& k) { return k.empty() || k == "smooth"; }

// the pitch line; between two points the pitch glides, two points at one place are a jump
using PitchLine = std::vector<std::pair<double, double>>;
PitchLine pitchLine(const fm::Value& cd);
fm::Value pitchLineValue(PitchLine l);           // null = none
double pitchAt(const PitchLine& l, double x);
}  // namespace fn::song
