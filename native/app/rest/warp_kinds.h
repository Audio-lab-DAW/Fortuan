// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how a clip is stretched, picked by its own sound (Ilja's warp page, 30 Dec 2026): a card with one picture per
// kind, each showing this clip as that kind makes it, and the few settings of the one that is on. docs/native-ui/warp-kinds.md
#pragma once
#include <string>
#include <vector>

#include "clipfx/audio.h"
#include "clipfx/settings.h"
#include "core/ui/widgets.h"

namespace fn {
class AppCore;
}
namespace fn::rest {

struct WarpKind { const char *key, *name, *icon, *tip; };
const std::vector<WarpKind>& warpKinds();  // Auto, Drums, Full Mix, Solo, Texture, Tape; then Smooth, which only older clips have

// pieces: seconds inside the pieces between two markers it is for; none = the whole clip
void openWarpKinds(AppCore& app, const std::string& id, std::vector<double> pieces, SkPoint at);

// the clip's sound between two seconds of its recording as `kind` makes it: the loudest of every 1/n, 0..1 (a worker's job)
std::vector<float> kindPicture(const clipfx::ClipJob& j, const clipfx::Buf& rec, const std::string& kind, double s0, double s1, int n, std::string* autoTook = nullptr);
void installWarpKinds(AppCore& app);
}  // namespace fn::rest
