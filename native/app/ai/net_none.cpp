// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 15): builds without a network layer (headless tests, Linux, the browser build).
#include "ai/net.h"

namespace fn::ai {
std::unique_ptr<Http> makePlatformHttp() { return testHttp ? testHttp() : nullptr; }
std::unique_ptr<KeyStore> makePlatformKeyStore() { return std::make_unique<MemoryKeyStore>(); }
}  // namespace fn::ai
