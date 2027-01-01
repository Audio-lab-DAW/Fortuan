// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the app gives those who build devices (devices/grid_share.h): ten seconds of a device, rendered on the
// side by 421Thalamus with none of the song's tracks, effects or Master; a picture for its front; the maker's name.
#pragma once
#include <string>

#include "devices/grid_share.h"

namespace fn {
class AppCore;
}
namespace fn::rest {

void installDeviceMaker(AppCore& app);
void renderDevice(AppCore& app, const fm::Value& g, dev::grid::Make make, std::function<void(std::shared_ptr<dev::DeviceSound>)> done);
std::string devicePhoto(const std::string& bytes);  // a PNG or JPEG file as a small JPEG, base64; "" = not a picture

}  // namespace fn::rest
