// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Windows 11 slows programs down that it takes for background work ("efficiency mode", EcoQoS: the slow cores at a low clock,
// and coarse timers while a window is covered). Sound made ahead then comes too late. This program says that it is none of
// those, for all its threads, before it does anything else; plug-in processes are this same program and say it too. Older
// systems do not know the question and answer with an error, which changes nothing.
#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace al {
inline bool steadyProcess() {
#ifdef PROCESS_POWER_THROTTLING_CURRENT_VERSION
    PROCESS_POWER_THROTTLING_STATE s{};
    s.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    s.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;   // decided here, not by the system
    s.StateMask = 0;                                            // and never throttled
    const bool ok = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &s, sizeof s) != 0;
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    s.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;   // Windows 11 only: asked on its own, so that the line above stands on 10
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &s, sizeof s);
#endif
    return ok;
#else
    return false;
#endif
}
}  // namespace al
#endif
