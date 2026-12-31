// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What the readers call in the rest of the app, for a program without the rest.
#include "files/audio.h"
#include "files/note_rec.h"
#include "samples/library.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_libs/dr_flac.h"

namespace fn::files { fm::Value exprOf(const RecNote&) { return {}; } }
namespace fn::smp {
bool decodeFile(const std::string& path, Pcm& out, double, std::string* err) {
  files::Pcm p; std::string e;
  if (!files::readAudio(path, p, e)) { if (err) *err = e; return false; }
  out.sr = p.sr; out.ch = p.channels(); out.frames = (int64_t)p.frames(); out.R = p.R.empty() ? p.L : p.R; out.L = std::move(p.L);
  return true;
}
}  // namespace fn::smp
