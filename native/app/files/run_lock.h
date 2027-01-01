// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a file that says "an open app works in this folder" (take_safe.h, edit_safe.h). The system lets go of it
// when the app ends in any way. Held as long as this exists; programs started by the app do not get it.
#pragma once
#include <cstdint>
#include <filesystem>

namespace fn::files {

class RunLock {
 public:
  RunLock() = default;
  RunLock(const RunLock&) = delete;
  RunLock& operator=(const RunLock&) = delete;
  ~RunLock();
  bool take(const std::filesystem::path& file);  // false = another open app has it

 private:
#ifdef _WIN32
  void* h = (void*)(intptr_t)-1;
#else
  int fd = -1;
#endif
};

}  // namespace fn::files
