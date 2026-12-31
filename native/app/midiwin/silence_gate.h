// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The sound buffer's silence gate is the engine's (native/engine/mix/np_gate.h); its names here for the Capture window.
#pragma once
#include "../../engine/mix/np_gate.h"

namespace fn::midiwin {
using al::np::SilenceGate;
using al::np::gatedPush;
}  // namespace fn::midiwin
