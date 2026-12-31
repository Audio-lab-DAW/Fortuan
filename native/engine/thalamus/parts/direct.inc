// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// 421Thalamus (libthalamus), part of thalamus/engine.cpp: included there in order, not compiled alone.
// Straight to the DAC (Settings > Audio, 31 Dec 2026): the output for Fortuan alone. In order, and the first one that plays stays:
//   1  exclusive use, the device's deepest whole-number format that nobody mixes: this engine writes the bytes the DAC gets
//   2  exclusive use, the deepest format the system mixes: no other program is in it, the system turns decimals into whole numbers
//   0  shared, as without it
// "Plays" is checked, not believed: after each open the device has to ask for sound (in 2025 players opened such a format on macOS 26
// and stayed silent). What cannot be seen from here is a DAC that takes the samples and stays silent; for that the user can choose 2.
// `why` says what kept it from 1. A chosen output only, never "system default": macOS moves the default elsewhere when a program takes it.
struct DirectLive { int asked = 0, mode = 0; std::string why; };
static DirectLive gDir;   // under the command lock

// before exclusive use ends: the device goes back to a format every program can play in, and never to 16 bits
static void directLeave() {
    if (E.wantDeepest.load() && !E.deepMixable.load() && deviceThere(E.dev)) {
        const double r = deviceRate(E.dev); const int b = deepestIntegerBits(E.dev, r, true);
        std::string now, e; if (b > 0) setIntegerFormat(E.dev, r, b, true, now, e);
    }
    E.wantDeepest = false; E.deepMixable = true;
}
// nobody mixes what goes out and nobody converts it (the texts of each system's device layer)
static bool directWire(const DeviceInfo& d) {
    const std::string& f = d.physicalFormat;
    return d.transport == "ASIO" || f.find("not mixable") != std::string::npos || f.find("exclusive (Windows") != std::string::npos || f.find("straight to the card") != std::string::npos;
}
static bool directFlows() {
    for (int i = 0; i < 150; i++) {
        if (E.stream.callbacks.load() >= 3) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
static std::string openDirect(const Msg& m, int want) {
    gDir = DirectLive(); gDir.asked = want;
    for (int step = want; step == 1 || step == 2; step++) {
        Msg k = m; k.v["exclusive"] = "true"; k.v["bits"] = "deepest"; k.v["integer"] = step == 1 ? "true" : "false";
        const std::string r = openDevice(k);
        const bool ok = r.rfind("\"ok\":true", 0) == 0;
        if (!E.dev || !deviceThere(E.dev)) return r;   // the device is not there: nothing to try
        const DeviceInfo d = deviceInfo(E.dev);
        if (d.transport == "ASIO") { if (ok) { gDir.mode = 1; return r; } break; }
        if (!E.hog) { gDir.why = d.hogPid > 0 && d.hogPid != (int)getpid() ? "another program has it for itself" : "it can't be used by one program alone"; std::lock_guard<std::mutex> g(E.devLock); directLeave(); break; }
        const bool plays = ok && directFlows(), wire = directWire(d);
        if (plays && (wire || step == 2)) { gDir.mode = wire ? 1 : 2; if (wire) gDir.why.clear(); return r; }
        gDir.why = !ok ? "it did not open that way" : !plays ? "it opened but took no sound" : "it has no format of its own without the system's mixer";
    }
    return openDevice(m);
}
static std::string directJson(const DeviceInfo& d) {   // for 'running'
    const int64_t last = E.cbOutNs.load(std::memory_order_relaxed);
    const bool flows = E.isOpen.load() && last > 0 && steadyNs() - last < 1000000000ll;
    return std::string("\"exclusive\":") + tf(d.hogPid == (int)getpid()) + ",\"handedToUs\":" + jstr(E.stream.formatText) + ",\"unmixed\":" + tf(directWire(d)) + ",\"flows\":" + tf(flows)
        + ",\"callbacks\":" + std::to_string(E.stream.callbacks.load()) + ",\"direct\":{\"asked\":" + std::to_string(gDir.asked) + ",\"mode\":" + std::to_string(gDir.mode) + ",\"why\":" + jstr(gDir.why) + "}";
}
