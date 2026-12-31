// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a changeable copy of an instrument (docs/native-ui/changeable-copies.md) as a device. In a song it is an instrument
// "pcopy~<...>": behind the sign stand its name, its colour, the dials it keeps and the names of its versions, so the description
// is there wherever the track goes, also on a computer without the instrument it was made of.
#pragma once
#include <string>
#include <vector>

#include "devices/catalog.h"

namespace fn::dev {

struct CopyDial {
  std::string k, label, unit;
  double lo = 0, hi = 1, def = 0;
  bool log = false;
};
struct CopyFace {
  bool fx = false;  // of an effect: "fcopy~..." (song/copy_fx.cpp)
  std::string name;
  SkColor color = 0xff8a93a6;  // colour: its instrument's, kept in the song
  std::vector<CopyDial> dials;
  std::vector<std::string> versions;  // beside the first
};
bool isCopy(std::string_view type);  // "pcopy~..."
bool isFxCopy(std::string_view type);  // "fcopy~..."
std::string copyType(const CopyFace& f);
bool readCopyType(const std::string& type, CopyFace& f);
struct InstPic;
const InstPic* copyPic(const std::string& type);  // the pad between its versions (inst_pics_copy.cpp); null: it has none
const DeviceDef* copyDef(const std::string& type);  // made once per type and kept; null: no copy

}  // namespace fn::dev
