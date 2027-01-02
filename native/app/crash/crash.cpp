// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: crash reports (see crash.h): the mapped file, the steps, and what runs in the moment of a crash. That part
// may call almost nothing: no memory is asked for, no lock is taken, everything it writes to is there already.
#include "crash/crash.h"
#include "crash/use_log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>

#include "frame/json.h"

#if defined(__EMSCRIPTEN__)
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <csignal>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/ucontext.h>
#else
#include <execinfo.h>
#include <sys/prctl.h>
#include <sys/uio.h>
#include <ucontext.h>
#endif
#endif

namespace fn::crash {

std::function<std::string()> state;
std::function<std::vector<std::string>()> names;

namespace {
constexpr char kMagic[8] = {'F', 'N', 'T', 'R', 'A', 'I', 'L', '1'};
constexpr int kSteps = 64, kFrames = 48;
enum State : uint32_t { Running = 1, Clean = 2, Crashed = 3 };

struct Trail {  // the file as it is; only this version of the app reads it, or it is thrown away (size, magic)
  char magic[8];
  uint32_t size, state;
  uint64_t pid;
  char ver[24], build[16], plat[16], os[64], gpu[80], now[200];
  char busy[64];            // the command that runs now
  uint32_t count;           // steps so far; step i stands at i % kSteps
  struct Step { uint32_t ms, times; char text[88]; } steps[kSteps];
  uint32_t endMs;           // when it crashed
  char what[80], thread[32];
  uint32_t frames;
  struct Frame { uint64_t off; char mod[56]; } frame[kFrames];
};

Trail* gT = nullptr;
std::unique_ptr<Report> gLast;
std::chrono::steady_clock::time_point gT0;
uint32_t msNow() { return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - gT0).count(); }

template <size_t N>
void put(char (&to)[N], std::string_view s) {
  size_t n = std::min(s.size(), N - 1);
  if (n < s.size()) while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;  // never half a sign
  std::memcpy(to, s.data(), n);
  to[n] = 0;
}
template <size_t N>
std::string get(const char (&t)[N]) {
  std::string s(t, strnlen(t, N));
  for (char& c : s) if ((unsigned char)c < 32) c = ' ';
  return s;
}

std::filesystem::path path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

bool runs(uint64_t pid);

void stepsOf(const Trail& t, uint32_t at, Report& r) {
  r.up = (int)(at / 1000);
  for (uint32_t i = t.count - std::min<uint32_t>(t.count, kSteps); i != t.count; ++i) {
    const Trail::Step& s = t.steps[i % kSteps];
    char ago[24];
    std::snprintf(ago, sizeof ago, "-%.1fs ", at >= s.ms ? (at - s.ms) / 1000.0 : 0.0);
    r.trail.push_back(ago + get(s.text) + (s.times > 1 ? " x" + std::to_string(s.times) : ""));
  }
}

void read(const std::filesystem::path& p) {
  FILE* f = nullptr;
#ifdef _WIN32
  f = _wfopen(p.c_str(), L"rb");
#else
  f = std::fopen(p.c_str(), "rb");
#endif
  if (!f) return;
  auto t = std::make_unique<Trail>();
  const bool whole = std::fread(t.get(), 1, sizeof(Trail), f) == sizeof(Trail);
  std::fclose(f);
  if (!whole || std::memcmp(t->magic, kMagic, 8) || t->size != sizeof(Trail)) return;
  const bool stuck = t->state == Running && t->busy[0] && !runs(t->pid);
  if (t->state != Crashed && !stuck) return;
  auto r = std::make_unique<Report>();
  r->kind = stuck ? "froze" : "crash";
  r->what = stuck ? "ended during " + get(t->busy) : get(t->what);
  r->thread = stuck ? "main" : get(t->thread);
  r->ver = get(t->ver); r->build = get(t->build); r->plat = get(t->plat); r->os = get(t->os); r->gpu = get(t->gpu); r->now = get(t->now);
  uint32_t at = t->endMs;
  if (stuck) at = t->count ? t->steps[(t->count - 1) % kSteps].ms : 0;
  stepsOf(*t, at, *r);
  for (uint32_t i = 0; i < std::min<uint32_t>(t->frames, kFrames); ++i) {
    char h[24];
    std::snprintf(h, sizeof h, "+0x%llx", (unsigned long long)t->frame[i].off);
    std::string m = get(t->frame[i].mod);
    std::replace(m.begin(), m.end(), '+', '_');
    r->stack.push_back((m.empty() ? std::string("?") : m) + h);
  }
  gLast = std::move(r);
}

// ---- in the moment of a crash

[[maybe_unused]] void copy(char* to, size_t n, const char* s) { size_t i = 0; for (; s && s[i] && i + 1 < n; ++i) to[i] = s[i]; to[i] = 0; }
[[maybe_unused]] void addHex(char* to, size_t n, uint64_t v) {
  char d[17];
  int k = 0;
  do { d[k++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v);
  size_t i = 0;
  while (i < n && to[i]) ++i;
  for (const char* p = " at 0x"; *p && i + 1 < n; ++p) to[i++] = *p;
  while (k && i + 1 < n) to[i++] = d[--k];
  if (i < n) to[i] = 0;
}
[[maybe_unused]] const char* lastPart(const char* p) { const char* r = p; for (; p && *p; ++p) if (*p == '/' || *p == '\\') r = p + 1; return r; }
[[maybe_unused]] void addFrame(uint64_t off, const char* mod) {
  if (gT->frames >= kFrames) return;
  Trail::Frame& f = gT->frame[gT->frames];
  f.off = off;
  copy(f.mod, sizeof f.mod, mod);
  gT->frames = gT->frames + 1;
}
[[maybe_unused]] std::atomic<int> gIn{0};  // the first thread that crashes writes, the others wait for it
[[maybe_unused]] void opens(const char* what) {
  copy(gT->what, sizeof gT->what, what);
  gT->endMs = msNow();
  gT->frames = 0;
  gT->state = Crashed;  // from here on it counts, also if the rest does not get done
}

#if defined(__EMSCRIPTEN__)

bool runs(uint64_t) { return false; }
Trail* map(const std::filesystem::path&) { return nullptr; }
void watch() {}

#elif defined(_WIN32)

HMODULE gSelf = nullptr;
DWORD gMain = 0;
LPTOP_LEVEL_EXCEPTION_FILTER gBefore = nullptr;

bool runs(uint64_t pid) {
  if (pid == GetCurrentProcessId()) return false;
  const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
  if (!h) return false;
  DWORD code = 0;
  const bool on = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
  CloseHandle(h);
  return on;
}

Trail* map(const std::filesystem::path& p) {
  const HANDLE f = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return nullptr;  // a second copy of the app: the first one has it
  const HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READWRITE, 0, sizeof(Trail), nullptr);
  void* v = m ? MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Trail)) : nullptr;
  if (m) CloseHandle(m);
  if (!v) CloseHandle(f);  // else it stays open, so that no second copy takes the file
  return static_cast<Trail*>(v);
}

void walk(const CONTEXT* from) {
  static CONTEXT c;  // big, and the stack may be used up
  c = *from;
  for (int i = 0; i < kFrames; ++i) {
#ifdef _M_ARM64
    const DWORD64 pc = c.Pc;
#else
    const DWORD64 pc = c.Rip;
#endif
    if (!pc) {  // a call to nowhere: the caller's address lies on the stack
#ifdef _M_ARM64
      if (i || !c.Lr) return;
      c.Pc = c.Lr;
#else
      if (i || !c.Rsp) return;
      SIZE_T got = 0;
      if (!ReadProcessMemory(GetCurrentProcess(), (void*)c.Rsp, &c.Rip, 8, &got) || got != 8) return;
      c.Rsp += 8;
#endif
      continue;
    }
    HMODULE m = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &m) && m) {
      if (m != gSelf) GetModuleFileNameA(m, name, MAX_PATH);
      addFrame(pc - (DWORD64)m, m == gSelf ? "Fortuan" : lastPart(name));
    } else addFrame(pc, "?");
    DWORD64 base = 0;
    const PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(pc, &base, nullptr);
    if (!fn) {  // a function that calls nothing and keeps nothing
#ifdef _M_ARM64
      if (i || c.Pc == c.Lr) return;
      c.Pc = c.Lr;
#else
      SIZE_T got = 0;
      if (!ReadProcessMemory(GetCurrentProcess(), (void*)c.Rsp, &c.Rip, 8, &got) || got != 8) return;
      c.Rsp += 8;
#endif
      continue;
    }
    void* data = nullptr;
    DWORD64 frame = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, pc, fn, &c, &data, &frame, nullptr);
  }
}

void note(const char* what, const CONTEXT* c) {
  if (!gT || gIn.fetch_add(1) != 0) return;
  opens(what);
  copy(gT->thread, sizeof gT->thread, GetCurrentThreadId() == gMain ? "main" : "another");
  walk(c);
  FlushViewOfFile(gT, sizeof(Trail));
}

LONG WINAPI onFault(EXCEPTION_POINTERS* e) {
  const EXCEPTION_RECORD* r = e->ExceptionRecord;
  char what[80];
  switch (r->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION: copy(what, sizeof what, r->ExceptionInformation[0] == 1 ? "write fault" : r->ExceptionInformation[0] == 8 ? "jump fault" : "read fault"); addHex(what, sizeof what, r->ExceptionInformation[1]); break;
    case EXCEPTION_STACK_OVERFLOW: copy(what, sizeof what, "stack overflow"); break;
    case EXCEPTION_ILLEGAL_INSTRUCTION: copy(what, sizeof what, "illegal instruction"); break;
    case EXCEPTION_INT_DIVIDE_BY_ZERO: copy(what, sizeof what, "division by zero"); break;
    case 0xE06D7363: copy(what, sizeof what, "C++ exception"); break;  // colour: none, the number of an exception
    default: copy(what, sizeof what, "exception"); addHex(what, sizeof what, r->ExceptionCode);
  }
  note(what, e->ContextRecord);
  return gBefore ? gBefore(e) : EXCEPTION_CONTINUE_SEARCH;
}

void onAbort(int) {
  CONTEXT c;
  RtlCaptureContext(&c);
  note("abort", &c);
}

void watch() {
  gSelf = GetModuleHandleW(nullptr);
  gMain = GetCurrentThreadId();
  ULONG room = 64 * 1024;
  SetThreadStackGuarantee(&room);  // enough is left to write when the stack is used up
  gBefore = SetUnhandledExceptionFilter(onFault);
  std::signal(SIGABRT, onAbort);
}

#else  // ---- Mac and Linux

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP};
struct sigaction gBefore[std::size(kSignals)];
pthread_t gMain;
pid_t gPid = 0;

bool runs(uint64_t pid) { return pid && pid != (uint64_t)getpid() && (kill((pid_t)pid, 0) == 0 || errno == EPERM); }

Trail* map(const std::filesystem::path& p) {
  ::unlink(p.c_str());  // a second copy of the app gets a file of its own, the first one keeps what it has
  const int f = ::open(p.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (f < 0) return nullptr;
  void* v = ::ftruncate(f, sizeof(Trail)) == 0 ? ::mmap(nullptr, sizeof(Trail), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0) : MAP_FAILED;
  ::close(f);
  return v == MAP_FAILED ? nullptr : static_cast<Trail*>(v);
}

#ifdef __APPLE__
struct Module { uint64_t from, to; char name[56]; };
constexpr int kModules = 3000;
Module gMods[kModules];
std::atomic<int> gModules{0};

void onModule(const mach_header* h, intptr_t slide) {  // every library as it is loaded, plug-ins too
  const int i = gModules.load();
  if (i >= kModules) return;
  const auto* m = reinterpret_cast<const mach_header_64*>(h);
  uint64_t size = 0;
  const auto* c = reinterpret_cast<const load_command*>(m + 1);
  for (uint32_t k = 0; k < m->ncmds; ++k, c = reinterpret_cast<const load_command*>((const char*)c + c->cmdsize))
    if (c->cmd == LC_SEGMENT_64 && !std::strcmp(reinterpret_cast<const segment_command_64*>(c)->segname, "__TEXT")) size = reinterpret_cast<const segment_command_64*>(c)->vmsize;
  Dl_info d{};
  dladdr(h, &d);
  gMods[i].from = (uint64_t)h;
  gMods[i].to = (uint64_t)h + size;
  copy(gMods[i].name, sizeof gMods[i].name, m->filetype == MH_EXECUTE ? "Fortuan" : lastPart(d.dli_fname ? d.dli_fname : "?"));
  gModules.store(i + 1);
}

void frameAt(uint64_t pc) {
  pc &= 0x7fffffffffffull;  // without the signature that system code puts on addresses
  for (int i = gModules.load() - 1; i >= 0; --i)
    if (pc >= gMods[i].from && pc < gMods[i].to) return addFrame(pc - gMods[i].from, gMods[i].name);
  addFrame(pc, "?");
}

void walk(void* context) {
  const auto* u = static_cast<const ucontext_t*>(context);
#if defined(__aarch64__)
  const auto& s = u->uc_mcontext->__ss;
  uint64_t pc = (uint64_t)arm_thread_state64_get_pc(s), fp = (uint64_t)arm_thread_state64_get_fp(s);
  const uint64_t lr = (uint64_t)arm_thread_state64_get_lr(s) & 0x7fffffffffffull;
#else
  const auto& s = u->uc_mcontext->__ss;
  uint64_t pc = s.__rip, fp = s.__rbp;
  uint64_t lr = 0;
  if (!pc) {  // a call to nowhere: the caller's address lies on the stack
    vm_size_t got = 0;
    vm_read_overwrite(mach_task_self(), s.__rsp, 8, (vm_address_t)&lr, &got);
  }
#endif
  if (pc) frameAt(pc);
  for (int i = 0; i < kFrames && fp && !(fp & 7); ++i) {
    uint64_t two[2] = {0, 0};
    vm_size_t got = 0;
    if (vm_read_overwrite(mach_task_self(), fp, 16, (vm_address_t)two, &got) != KERN_SUCCESS || got != 16) break;
    const uint64_t back = two[1] & 0x7fffffffffffull;
    if (!i && lr && lr != back) frameAt(lr);  // a function that had not put its caller away yet
    if (!back) break;
    frameAt(back);
    if (two[0] <= fp) break;
    fp = two[0];
  }
}
#else
char gSelf[512];

void walk(void* context) {
  static void* at[kFrames + 16];
  auto* u = static_cast<ucontext_t*>(context);
#if defined(__x86_64__)
  auto& g = u->uc_mcontext.gregs;
  const greg_t rip = g[REG_RIP], rsp = g[REG_RSP];
  if (!rip) {  // a call to nowhere: the caller's address lies on the stack. backtrace() goes on from what stands here
    greg_t back = 0;
    iovec to{&back, sizeof back}, from_{(void*)rsp, sizeof back};
    if (process_vm_readv(getpid(), &to, 1, &from_, 1, 0) == (ssize_t)sizeof back) { g[REG_RIP] = back; g[REG_RSP] = rsp + 8; }
  }
  const uint64_t pc = (uint64_t)g[REG_RIP];
#elif defined(__aarch64__)
  if (!u->uc_mcontext.pc) u->uc_mcontext.pc = u->uc_mcontext.regs[30];
  const uint64_t pc = u->uc_mcontext.pc;
#else
  const uint64_t pc = 0;
#endif
  static uint64_t pcs[kFrames + 1];
  int n = 0;
  if (pc) pcs[n++] = pc;
  const int all = backtrace(at, (int)std::size(at));
#if defined(__x86_64__)
  g[REG_RIP] = rip;  // the program goes on, to its end, as it was
  g[REG_RSP] = rsp;
#endif
  int from = 0;  // the crash itself comes after the frames of this very function and of the system's way here
  for (int i = 0; i < all; ++i) if ((uint64_t)at[i] == pc) from = i + 1;
  if (!from) from = std::min(all, 3);
  for (int i = from; i < all && n < kFrames; ++i) pcs[n++] = (uint64_t)at[i];

  // which library each address is in: the system's own list, read piece by piece
  static uint64_t base[kFrames + 1];
  static char name[kFrames + 1][56];
  for (int i = 0; i < n; ++i) { base[i] = 0; copy(name[i], sizeof name[i], "?"); }
  const int f = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  static char buf[4096], line[700], prev[512];
  size_t len = 0;
  uint64_t start = 0;
  prev[0] = 0;
  auto take = [&] {
    line[len] = 0;
    len = 0;
    uint64_t v[2] = {0, 0};
    const char* p = line;
    for (int k = 0; k < 2; ++k, ++p) for (; *p && *p != '-' && *p != ' '; ++p) v[k] = v[k] * 16 + (uint64_t)(*p <= '9' ? *p - '0' : *p - 'a' + 10);
    const char* file = std::strchr(p, '/');
    if (!file) return;
    if (std::strcmp(file, prev)) { copy(prev, sizeof prev, file); start = v[0]; }
    for (int i = 0; i < n; ++i)
      if (pcs[i] >= v[0] && pcs[i] < v[1]) { base[i] = start; copy(name[i], sizeof name[i], std::strcmp(file, gSelf) ? lastPart(file) : "Fortuan"); }
  };
  if (f >= 0) {
    for (ssize_t got; (got = ::read(f, buf, sizeof buf)) > 0;)
      for (ssize_t i = 0; i < got; ++i) {
        if (buf[i] == '\n') take();
        else if (len + 1 < sizeof line) line[len++] = buf[i];
      }
    ::close(f);
  }
  for (int i = 0; i < n; ++i) addFrame(pcs[i] - base[i], name[i]);
}
#endif

void onSignal(int sig, siginfo_t* info, void* context) {
  size_t k = 0;
  while (k < std::size(kSignals) && kSignals[k] != sig) ++k;
  if (gT && getpid() == gPid) {  // not a child that was forked and has not become another program yet
    if (gIn.fetch_add(1) == 0) {
      char what[80];
      copy(what, sizeof what, sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL" : sig == SIGFPE ? "SIGFPE" : sig == SIGABRT ? "SIGABRT" : "SIGTRAP");
      if (sig == SIGSEGV || sig == SIGBUS) addHex(what, sizeof what, (uint64_t)info->si_addr);
      opens(what);
      if (pthread_equal(pthread_self(), gMain)) copy(gT->thread, sizeof gT->thread, "main");
      else {
        char name[32] = "";
#ifdef __APPLE__
        pthread_getname_np(pthread_self(), name, sizeof name);
#else
        prctl(PR_GET_NAME, name, 0, 0, 0);
#endif
        copy(gT->thread, sizeof gT->thread, name[0] ? name : "another");
      }
      walk(context);
      gIn.fetch_add(1000);
    } else {
      for (int i = 0; i < 200 && gIn.load() < 1000; ++i) usleep(10000);
    }
  }
  // then as if nobody had listened: the system writes its own report, the exit code stays
  if (k < std::size(kSignals)) sigaction(sig, &gBefore[k], nullptr);
  if (info->si_code <= 0 && sig != SIGABRT) raise(sig);  // sent, not caused by the next instruction
}

void watch() {
  gMain = pthread_self();
  gPid = getpid();
  static char room[128 * 1024];  // the crash may be that the stack is used up
  stack_t s{};
  s.ss_sp = room;
  s.ss_size = sizeof room;
  sigaltstack(&s, nullptr);
#ifdef __APPLE__
  _dyld_register_func_for_add_image(onModule);
#else
  void* warm[4];
  backtrace(warm, 4);  // the first call loads a library, which must not happen in a crash
  const ssize_t n = readlink("/proc/self/exe", gSelf, sizeof gSelf - 1);
  gSelf[n > 0 ? n : 0] = 0;
#endif
  struct sigaction a{};
  a.sa_sigaction = onSignal;
  a.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&a.sa_mask);
  for (size_t i = 0; i < std::size(kSignals); ++i) sigaction(kSignals[i], &a, &gBefore[i]);
}
#endif

std::string gRaw;  // the last step as it was given
}  // namespace

void begin(const std::string& dir, const std::string& ver, const std::string& build, const std::string& plat) {
#ifndef __EMSCRIPTEN__
  if (gT) return;
  std::error_code ec;
  std::filesystem::create_directories(path(dir), ec);
  const auto p = path(dir + "/last-steps.bin");
  read(p);
  Trail* t = map(p);
  if (!t) return;
  gT0 = std::chrono::steady_clock::now();
  std::memset(static_cast<void*>(t), 0, sizeof(Trail));
  std::memcpy(t->magic, kMagic, 8);
  t->size = sizeof(Trail);
#ifdef _WIN32
  t->pid = GetCurrentProcessId();
#else
  t->pid = (uint64_t)getpid();
#endif
  put(t->ver, ver);
  put(t->build, build);
  put(t->plat, plat);
  t->state = Running;
  gT = t;
  watch();
#endif
}

const Report* last() { return gLast.get(); }
void setLast(std::unique_ptr<Report> r) { gLast = std::move(r); }

void end() {
  use::end();
  if (gT && gT->state == Running) gT->state = Clean;
}

Report soFar(const std::string& kind, const std::string& what) {
  Report r;
  r.kind = kind; r.what = what; r.thread = "main";
  if (state) r.now = state();
  if (!gT) return r;
  r.ver = get(gT->ver); r.build = get(gT->build); r.plat = get(gT->plat); r.os = get(gT->os); r.gpu = get(gT->gpu);
  stepsOf(*gT, msNow(), r);
  return r;
}

void about(const std::string& os, const std::string& gpu) {
  if (!gT) return;
  put(gT->os, os);
  put(gT->gpu, gpu);
}

std::string without(std::string s, const std::vector<std::string>& given) {
  for (const char* w : {"Delete ", "Remove ", "Rename ", "Archive "}) {  // the thing is gone already, and its name with it
    const size_t at = s.find(w);
    if (at == std::string::npos) continue;
    const size_t end = s.find(' ', at + std::strlen(w));
    if (end != std::string::npos) s.resize(end);
  }
  if (const size_t q = s.find_first_of("\"'"); q != std::string::npos) s.resize(q);
  std::vector<std::string> by;
  for (const std::string& n : given) if (!n.empty() && s.find(n) != std::string::npos) by.push_back(n);
  std::sort(by.begin(), by.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
  auto letter = [](char c) { return (unsigned char)c >= 128 || std::isalnum((unsigned char)c); };
  for (const std::string& n : by)
    for (size_t at = 0; (at = s.find(n, at)) != std::string::npos;) {
      const size_t e = at + n.size();
      if ((at && letter(s[at - 1]) && letter(n[0])) || (e < s.size() && letter(s[e]) && letter(n.back()))) { at = e; continue; }  // a track "A" is not the A of "Add"
      s.replace(at, n.size(), "*");
      ++at;
    }
  return s;
}

void step(std::string_view text) {
  if (use::on() && !text.empty() && text.rfind("edit: ", 0) != 0) use::clean("do", std::string(text));  // an edit has a line of its own, with its values
  if (!gT || text.empty()) return;
  const uint32_t n = gT->count;
  if (n && text == gRaw) {
    Trail::Step& s = gT->steps[(n - 1) % kSteps];
    s.ms = msNow();
    ++s.times;
    return;
  }
  gRaw = text;
  Trail::Step& s = gT->steps[n % kSteps];
  s.ms = msNow();
  s.times = 1;
  put(s.text, without(gRaw, names ? names() : std::vector<std::string>{}));
  gT->count = n + 1;
}

Doing::Doing(std::string_view what) {
  if (!gT) { if (use::on()) step(what); return; }
  if (state) put(gT->now, state());
  step(what);
  fWas = get(gT->busy);
  put(gT->busy, what);
}
Doing::~Doing() {
  if (gT) put(gT->busy, fWas);
}

std::string bodyOf(const Report& r, const std::string& note) {
  using frame::Json;
  Json j = Json::object();
  auto put = [&](const char* k, const std::string& v) { if (!v.empty()) j.set(k, Json(v)); };
  put("kind", r.kind); put("what", r.what); put("thread", r.thread); put("ver", r.ver); put("build", r.build); put("plat", r.plat);
  put("os", r.os); put("gpu", r.gpu); put("now", r.now); put("note", note);
  j.set("up", Json(r.up));
  Json s = Json::array(), t = Json::array();
  for (auto& x : r.stack) s.push(Json(x));
  for (auto& x : r.trail) t.push(Json(x));
  j.set("stack", std::move(s));
  j.set("trail", std::move(t));
  return j.dump();
}

std::string asText(const Report& r) {
  std::string t = "Fortuan " + r.ver + (r.build.empty() ? "" : " (" + r.build + ")") + ", " + r.os + ", " + r.gpu + "\n" + r.what + ", thread " + r.thread +
                  ", after " + std::to_string(r.up / 60) + " min\n" + r.now + "\n\nLast steps, in seconds before:\n";
  for (auto& x : r.trail) t += x + "\n";
  if (!r.stack.empty()) t += "\nWhere in the program:\n";
  for (auto& x : r.stack) t += x + "\n";
  return t;
}

}  // namespace fn::crash
