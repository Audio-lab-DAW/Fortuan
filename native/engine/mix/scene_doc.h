// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A mixer scene in memory (task W2-C): everything around the nodes, and each node by itself, so that an edit shares the nodes it
// did not touch. mix/scene_load.h makes a graph of it; dir: where file names in it start.
#pragma once
#include "../core/json_value.h"
#include <memory>
#include <string>
#include <vector>

namespace al {
struct SceneDoc { std::shared_ptr<const JValue> head; std::vector<std::shared_ptr<const JValue>> nodes; std::string dir; };
}  // namespace al
