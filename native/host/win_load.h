// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Why Windows did not load a plug-in's file, in words that say what to do. Smart App Control and company rules refuse files
// without a known signature; Windows gives only a number, or a line in its own language.
#pragma once
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace al {
inline const char* winLoadWords(unsigned long code) {   // nullptr: nothing better to say than the number
    switch (code) {
        case 4551: case 4556: case 4557: case 4558: case 4559:   // ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION, ..._REPUTATION_...
            return "Windows blocked it: Smart App Control or a company rule does not know its maker. Look for a newer, signed version";
        case 1260: return "blocked by a rule on this computer (group policy)";
        case 225: case 226: return "Windows Security took it for a virus. Look in its Protection history";
        case 193: return "not made for 64-bit Windows";
        case 126: return "a file it needs is missing, often Microsoft's Visual C++ Redistributable. Install the plug-in again";
        case 5: return "Windows does not let this account read it";
        default: return nullptr;
    }
}
inline std::string winLoadError(unsigned long code) {
    const char* w = winLoadWords(code);
    return w ? w : "the file could not be loaded (" + std::to_string(code) + ")";
}
#ifdef _WIN32
// Steinberg's loader puts Windows' own line for the error into its text and drops the number: found again by that line
inline std::string winLoadError(const std::string& sdk) {
    if (sdk.compare(0, 12, "LoadLibraryW") != 0) return sdk;
    for (unsigned long code : {4551ul, 4556ul, 4557ul, 4558ul, 4559ul, 1260ul, 225ul, 226ul, 193ul, 126ul, 5ul}) {
        char b[1024];
        DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), b, sizeof b, nullptr);
        while (n && (unsigned char)b[n - 1] <= ' ') n--;
        const std::string line(b, n), number = "number: " + std::to_string(code) + " ";
        // before the line stands ": ", and behind it only the line's end: "%1" in it stays as it is in both
        if ((n && sdk.find(": " + line) != std::string::npos) || sdk.find(number) != std::string::npos) return winLoadWords(code);
    }
    return sdk;
}
#endif
}  // namespace al
