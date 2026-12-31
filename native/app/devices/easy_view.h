// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Easy, the second face of a big device (Ilja, 29 and 30 Dec 2026): three or four large dials and the presets in place
// of the picture, the tabs and all the rest. Every dial is one of the device's own, so its lane, modulators, presets and undo stay as they
// are; nothing in the sound changes. The picture is away, so it costs nothing while it shows.
#pragma once
#include <string>
#include <vector>

#include "core/ui/dial_cap.h"
#include "devices/catalog.h"

namespace fn::dev {
// its large dials, the one that changes the sound the most first; none: a small device, one face is enough
const std::vector<std::string>& easyDials(const DeviceDef& d);
ui::CapPic capPicOf(const DeviceDef& d, const ParamDef& q);  // panel.cpp: which living picture a dial has in its cap
constexpr int kEasyBit = 16;  // in the shown bits a device keeps (DeviceHost::shownView): 1 picture, 2 parameters, 4 and 8 before it was folded
}  // namespace fn::dev
