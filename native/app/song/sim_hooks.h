// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: tests only. What the made-up engine (song/engine.cpp) hears on the master.
#pragma once
#include <functional>

#include "song/engine.h"

namespace fn::song {
// Called with the song's time in seconds before the made-up master meter goes out: a test puts a recording's samples and
// levels in it. Empty = the made-up tone.
void setSimMaster(std::function<void(double, Meter&)> f);
}
