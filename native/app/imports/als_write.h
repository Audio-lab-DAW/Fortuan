// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: writes a neutral project (foreign.h) as an Ableton Live Set, as Live 11.0 saves one, so that Live 11 and 12
// open it (docs/native-ui/together.md, section 8; docs/imports/README.md). Live refuses a set in which a part it expects is
// missing, or one it does not know is there, so the whole document is made here: every block with all its values, in the
// order Live 11.0 has them. How a set is built was learned by reading sets; no file of Ableton's is used or kept.
// In it: tempo and time signature with their changes, locators, MIDI, audio and group tracks (name, info text, colour, volume,
// pan, mute), the arrangement's clips with notes, or with their recording (offset, gain, fades, transpose, warp markers and
// mode). A return goes as an audio track. No devices, sends, other automation or launcher clips: what a project has of these
// is not written (unbuild.h says so to the user).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "imports/foreign.h"

namespace fn::imports {

struct AlsNotes {
  std::vector<int64_t> trackIds;       // the number each track of the project has in the set
  std::vector<std::string> left;       // clips that could not go in ("Kick.wav")
};
// FClip::file names a WAV file that is there; the set finds it relative to its own folder. The file `path` is made new: one
// that is there already is never written over (false, err)
bool writeAbleton(const Project& p, const std::string& path, std::string& err, AlsNotes* notes = nullptr);
// the document as text; folder: where the set will lie
std::string abletonText(const Project& p, const std::string& folder, AlsNotes* notes = nullptr);
std::string abletonFile(const Project& p, const std::string& folder, AlsNotes* notes = nullptr);  // the same as the bytes of a file
// The set's own note holds a sum of the whole document, so a set that Live has saved since is told from one nobody touched.
// xml: abletonXml (als_read.h)
bool asWeWroteIt(std::string xml);
int abletonColorIndex(uint32_t argb);  // the nearest of Live's 70 colours
int abletonSig(int n, int d);          // a time signature as its number (4/4 = 201), -1 = Live has none like it

}  // namespace fn::imports
