// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how a plug-in of this computer comes along to Fortuan OS (Ilja's pick TL3 TF2 TW2, 27 Dec 2026). Fortuan OS is
// Linux, so a Mac plug-in can't run there. The list is plugins/os_ways.txt, compiled in; nothing here goes online.
#pragma once
#include <string>
#include <vector>

namespace fn::plug {

enum class Way { Free, Linux, Windows, Untried, None, Unknown };
struct OsWay {
  Way way = Way::Unknown;
  std::string page;  // where its maker has it, "" = not known
  std::string id;    // Free: its name in Fortuan OS's own list
};
OsWay osWayOf(const std::string& name, const std::string& maker);
const char* wayWords(Way w);  // "Linux version", for a row

// what a plug-in file is made for, seen from outside: true when it holds a version for Fortuan OS (Linux on an Intel processor)
bool holdsLinux(const std::string& path);
// may this file go along? A plug-in for Linux or Windows, or a download that may hold one. why: a short reason against it
bool canTake(const std::string& path, std::string& why);

}  // namespace fn::plug
