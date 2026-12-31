// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: memory of the computer and of a program (limits.h).
#include "ai/limits.h"

#include <algorithm>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <climits>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#elif !defined(__EMSCRIPTEN__)
#include <climits>
#include <cstdio>
#include <unistd.h>
#endif

namespace fn::ai {

#if defined(_WIN32)

uint64_t physicalMemory() {
  MEMORYSTATUSEX m = {};
  m.dwLength = sizeof m;
  return GlobalMemoryStatusEx(&m) ? m.ullTotalPhys : 0;
}
uint64_t freeMemory() {
  MEMORYSTATUSEX m = {};
  m.dwLength = sizeof m;
  return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : 0;
}
uint64_t memoryOf(int64_t pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
  if (!h) return 0;
  PROCESS_MEMORY_COUNTERS_EX c = {};
  const bool ok = K32GetProcessMemoryInfo(h, (PROCESS_MEMORY_COUNTERS*)&c, sizeof c);
  CloseHandle(h);
  return ok ? std::max<uint64_t>(c.PrivateUsage, c.WorkingSetSize) : 0;
}
std::string ownProgram() {
  wchar_t b[4096];
  const DWORD n = GetModuleFileNameW(nullptr, b, 4096);
  if (n == 0 || n >= 4096) return "";
  const int k = WideCharToMultiByte(CP_UTF8, 0, b, (int)n, nullptr, 0, nullptr, nullptr);
  std::string s((size_t)k, 0);
  WideCharToMultiByte(CP_UTF8, 0, b, (int)n, s.data(), k, nullptr, nullptr);
  return s;
}

#elif defined(__APPLE__)

uint64_t physicalMemory() {
  uint64_t v = 0;
  size_t n = sizeof v;
  return sysctlbyname("hw.memsize", &v, &n, nullptr, 0) == 0 ? v : 0;
}
uint64_t freeMemory() {
  vm_statistics64_data_t s = {};
  mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
  const mach_port_t host = mach_host_self();
  const bool ok = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&s, &n) == KERN_SUCCESS;
  mach_port_deallocate(mach_task_self(), host);
  // unused, and what only copies a file: the system gives those away at once
  return ok ? ((uint64_t)s.free_count + s.external_page_count + s.purgeable_count) * (uint64_t)vm_kernel_page_size : 0;
}
uint64_t memoryOf(int64_t pid) {
  rusage_info_v2 u = {};
  return proc_pid_rusage((int)pid, RUSAGE_INFO_V2, (rusage_info_t*)&u) == 0 ? u.ri_phys_footprint : 0;
}
std::string ownProgram() {
  char b[PATH_MAX];
  uint32_t n = sizeof b;
  return _NSGetExecutablePath(b, &n) == 0 ? b : "";
}

#elif defined(__EMSCRIPTEN__)

uint64_t physicalMemory() { return 0; }
uint64_t freeMemory() { return 0; }
uint64_t memoryOf(int64_t) { return 0; }
std::string ownProgram() { return ""; }

#else

uint64_t physicalMemory() {
  const long p = sysconf(_SC_PHYS_PAGES), s = sysconf(_SC_PAGESIZE);
  return p > 0 && s > 0 ? (uint64_t)p * (uint64_t)s : 0;
}
uint64_t freeMemory() {
  FILE* f = std::fopen("/proc/meminfo", "r");
  if (!f) return 0;
  char l[160];
  unsigned long long kb = 0;
  while (std::fgets(l, sizeof l, f) && std::sscanf(l, "MemAvailable: %llu", &kb) != 1) {}
  std::fclose(f);
  return kb * 1024;
}
uint64_t memoryOf(int64_t pid) {
  char p[64];
  std::snprintf(p, sizeof p, "/proc/%lld/statm", (long long)pid);
  FILE* f = std::fopen(p, "r");
  if (!f) return 0;
  unsigned long long all = 0, in = 0, shared = 0;
  const int n = std::fscanf(f, "%llu %llu %llu", &all, &in, &shared);
  std::fclose(f);
  return n == 3 ? (in - std::min(in, shared)) * (uint64_t)sysconf(_SC_PAGESIZE) : 0;
}
std::string ownProgram() {
  char b[PATH_MAX];
  const ssize_t n = readlink("/proc/self/exe", b, sizeof b);
  return n > 0 && n < (ssize_t)sizeof b ? std::string(b, (size_t)n) : "";
}

#endif

uint64_t memoryCap(uint64_t physical) { return physical / 10 * 6; }
uint64_t memoryLeft(uint64_t physical) { return std::max<uint64_t>(700ull << 20, physical / 20); }
bool tooMuch(uint64_t uses, uint64_t freeNow, uint64_t physical) {
  if (!physical) return false;
  return uses > memoryCap(physical) || (freeNow && freeNow < memoryLeft(physical));
}

}  // namespace fn::ai
