// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Plug-ins that compute their voices side by side (clap.thread-pool) get threads as urgent as the audio thread itself
// (host/clap_format.cpp, Helpers). Said once in the app and once in each plug-in process.
#pragma once
#include "../../common/coreaudio.h"
#include "../../host/plugin_api.h"

namespace al {
inline WorkgroupJoin& plugHelperJoin() { static thread_local WorkgroupJoin j; return j; }
inline void plugHelpersOn() {
    setPluginHelper([] {
#ifdef __APPLE__
        const uint32_t dev = 0;   // real time, but in no device's group: that one goes away with its device
#else
        const uint32_t dev = defaultOutputDevice();
#endif
        WorkgroupJoin& j = plugHelperJoin(); std::string why;
        joinDeviceWorkgroup(dev, 0.005, j, why);
        return j.realtime;
    }, [] { if (plugHelperJoin().joined) leaveDeviceWorkgroup(plugHelperJoin()); });
}
}  // namespace al
