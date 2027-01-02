// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the small song the setup shows on the first start, so that every answer is seen on something.
#pragma once
#include <memory>

#include "song/song.h"

namespace fn::setup {

inline constexpr const char* kExampleClip = "setup-keys";  // the clip whose notes the setup opens
std::unique_ptr<song::Song> exampleSong();

}  // namespace fn::setup
