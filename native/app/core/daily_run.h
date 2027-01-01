// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include <chrono>

namespace fn {
class AppCore;
void reportDailyRun(AppCore& app, std::chrono::system_clock::time_point now = std::chrono::system_clock::now());
}
