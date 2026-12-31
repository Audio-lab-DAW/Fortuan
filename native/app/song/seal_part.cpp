// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Sound seal in the song's file (docs/sound-seal.md): part "seal/song.seal", the fingerprint of what the
// song plays (dsp/al_seal.h). It belongs to the song as it was saved: once something was changed the next save leaves it out,
// and rest/seal.cpp makes a new one. It is no part of the undo history, and making one is no edit of the song.
#include <algorithm>

#include "song/song.h"
#include "zip.h"

namespace fn::song {
namespace {
constexpr const char* kPart = "seal/song.seal";
}

std::string Song::sealBytes() const {
  for (auto& p : fNewParts) if (p.name == kPart) return p.bytes;
  if (fFile.bytes.empty() || fFile.isAudiolab) return "";
  fm::zip::Reader z;
  std::string out, e;
  return z.open(fFile.bytes, e) && z.get(kPart, (size_t)64 << 20, out, e) ? out : "";
}

void Song::putSeal(const std::string& bytes) {
  fNewParts.erase(std::remove_if(fNewParts.begin(), fNewParts.end(), [](auto& p) { return p.name == kPart; }), fNewParts.end());
  fm::pf::SaveInfo::Part p;
  p.name = kPart;
  p.bytes = bytes;
  fNewParts.push_back(std::move(p));
  fSealMark = keepMark();
}

// what a save writes: no seal of a song that sounds otherwise by now
void Song::sealForSave(fm::pf::SaveInfo& info) const {
  if (sealed()) return;
  info.parts.erase(std::remove_if(info.parts.begin(), info.parts.end(), [](auto& p) { return p.name == kPart; }), info.parts.end());
  info.drop.push_back(kPart);
}
}  // namespace fn::song
