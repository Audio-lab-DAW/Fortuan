// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "files/run_lock.h"

#ifdef _WIN32
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fn::files {
#ifdef _WIN32
bool RunLock::take(const std::filesystem::path& f) {
  h = CreateFileW(f.wstring().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  return h != INVALID_HANDLE_VALUE;
}
RunLock::~RunLock() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
#elif defined(__EMSCRIPTEN__)
bool RunLock::take(const std::filesystem::path&) { return true; }
RunLock::~RunLock() {}
#else
bool RunLock::take(const std::filesystem::path& f) {
  fd = ::open(f.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  return fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) == 0;
}
RunLock::~RunLock() { if (fd >= 0) ::close(fd); }
#endif
}  // namespace fn::files
