// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: REX loops (.rx2, .rex and .rcy, made with ReCycle): the whole loop as it was recorded, with its tempo and its slices.
// Read by VelociLoops (native/third_party/velociloops). See docs/native-ui/sound-files.md.
#pragma once
#include <string>
#include <vector>

#include "loops/loop_info.h"

namespace fn::loops {

bool isRex(const std::string& bytes);
// the loop between its two ends, muted slices silent, as loud as other programs play it; R stays empty for a mono loop
bool readRex(const std::string& bytes, std::vector<float>& L, std::vector<float>& R, double& sr, LoopInfo& info, std::string& err);

}  // namespace fn::loops
