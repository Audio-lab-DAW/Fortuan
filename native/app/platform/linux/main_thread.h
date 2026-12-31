// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Linux: hands work to the app's main thread (main_linux.cpp's event loop). Any thread; the calls run in order.
#pragma once
#include <functional>

namespace fn::platform {
void onMain(std::function<void()> f);
}
