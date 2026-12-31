// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what goes along to Fortuan OS, in a folder "For Fortuan OS" on the shared part of the disk, a stick or any other
// place both systems open: Plug-ins (files the user got for it), Songs, and free.json (free plug-ins that have a Linux version;
// only their names, Fortuan OS asks before it gets one). Files only: nothing here draws or goes online.
#pragma once
#include <string>
#include <vector>

namespace fn::plug {

struct BagFree { std::string id, name; };
struct Bag {
  std::vector<std::string> plugins, songs;  // paths
  std::vector<BagFree> free;
  bool empty() const { return plugins.empty() && songs.empty() && free.empty(); }
};
std::string bagIn(const std::string& place);
Bag readBag(const std::string& place);
bool writeFree(const std::string& place, const std::vector<BagFree>& f);
// copies one file or bundle into it, written beside its place and renamed when it is whole. "" = it is there, else why not
std::string putInBag(const std::string& place, const std::string& file, bool song);
std::string sharedPart();  // of this Mac: "/Volumes/FORTUANSWAP" when it is there, else ""

}  // namespace fn::plug
