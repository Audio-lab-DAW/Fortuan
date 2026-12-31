// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What apart.cpp needs from the system, once for each: a process of our own, a line to it, memory both see, and a wake-up that
// reaches into the other process. Linux: socket, memfd, futex. Mac: socket, shm, __ulock (os_sync since 14.4). Windows: two pipes,
// a file mapping and two events, whose handles the app copies into the process.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <avrt.h>
#include "../../host/proc_win.h"
#else
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <os/workgroup.h>
#include <sys/event.h>
#else
#include <linux/futex.h>
#include <sys/syscall.h>
extern char** environ;
#endif
#endif

namespace al::sys {
using Word = std::atomic<uint32_t>;
static_assert(Word::is_always_lock_free);
constexpr const char* kFlag = "--al-plug-host";

inline void pause() {
#if defined(_MSC_VER) && !defined(__clang__)
    YieldProcessor();
#elif defined(__x86_64__) || defined(_M_X64)
    __builtin_ia32_pause();
#else
    __asm__ __volatile__("yield");
#endif
}

#ifdef _WIN32
// ================================================================ Windows
constexpr bool kOwnWindows = true;   // the plug-ins' windows are windows of their own process, laid over the app's
// a wait with a limit ends at the system's next tick, up to 16 ms late; this timer does not (Windows 10 1803 and later, else null)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
struct FineTimer {
    HANDLE h = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ~FineTimer() { if (h) CloseHandle(h); }
    bool set(int64_t ns) { LARGE_INTEGER t; t.QuadPart = -std::max<int64_t>(1, ns / 100); return h && SetWaitableTimer(h, &t, 0, nullptr, nullptr, FALSE); }
};
struct Gift { uint64_t h[3] = {}; };   // the handles, as numbers the other process can use
struct Mem {
    void* p = nullptr; HANDLE map = nullptr, ev[2] = {};   // ev 0: a block is there, 1: it is done
    bool make(size_t n) {
        map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)n, nullptr);
        for (HANDLE& e : ev) e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return see(n);
    }
    bool see(size_t n) { p = map && ev[0] && ev[1] ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, n) : nullptr; return p != nullptr; }
    bool take(const Gift& g, size_t n) { map = (HANDLE)(uintptr_t)g.h[0]; ev[0] = (HANDLE)(uintptr_t)g.h[1]; ev[1] = (HANDLE)(uintptr_t)g.h[2]; return see(n); }
    void shared() {}
    void end(size_t) { if (p) UnmapViewOfFile(p); if (map) CloseHandle(map); for (HANDLE& e : ev) if (e) { CloseHandle(e); e = nullptr; } p = nullptr; map = nullptr; }
    void wake(Word&, int which, bool = true) { SetEvent(ev[which]); }   // one sleeper
    void wait(Word& a, uint32_t is, int64_t ns, int which) {
        if (a.load(std::memory_order_acquire) != is) return;
        if (ns > 0 && ns < 50000000) {
            static thread_local FineTimer fine;
            if (fine.set(ns)) { const HANDLE both[2] = {ev[which], fine.h}; WaitForMultipleObjects(2, both, FALSE, INFINITE); return; }
        }
        WaitForSingleObject(ev[which], ns > 0 ? (DWORD)std::max<int64_t>(1, ns / 1000000) : INFINITE);
    }
};
struct Line {
    HANDLE r = nullptr, w = nullptr;
    bool open() const { return r != nullptr; }
    bool send(const void* d, size_t n, const Gift*) {
        for (size_t at = 0; at < n;) { DWORD k = 0; if (!WriteFile(w, (const char*)d + at, (DWORD)std::min<size_t>(n - at, 1u << 20), &k, nullptr) || !k) return false; at += k; }
        return true;
    }
    bool read(void* to, size_t n, Gift*) {
        for (size_t at = 0; at < n;) { DWORD k = 0; if (!ReadFile(r, (char*)to + at, (DWORD)std::min<size_t>(n - at, 1u << 20), &k, nullptr) || !k) return false; at += k; }
        return true;
    }
    void cut() { if (w) CloseHandle(w); w = nullptr; }   // the process reads the end of its line and leaves
    void end() { cut(); if (r) CloseHandle(r); r = nullptr; }
};
struct Kid {
    HANDLE h = nullptr; unsigned long pid = 0;
    bool start(Line& mine, const std::string& maker) {
        static HANDLE job = [] {   // the app is gone, whatever happened to it: its processes go too
            HANDLE j = CreateJobObjectW(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{};
            l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (j) SetInformationJobObject(j, JobObjectExtendedLimitInformation, &l, sizeof l);
            return j;
        }();
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE cr = nullptr, cw = nullptr, nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        bool ok = nul != INVALID_HANDLE_VALUE && CreatePipe(&cr, &mine.w, &sa, 1 << 16) && CreatePipe(&mine.r, &cw, &sa, 1 << 16);
        if (ok) {
            SetHandleInformation(mine.r, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(mine.w, HANDLE_FLAG_INHERIT, 0);
            std::wstring exe(32768, L'\0'); exe.resize(GetModuleFileNameW(nullptr, &exe[0], (DWORD)exe.size()));
            std::string who; for (char c : maker) who += (unsigned char)c < 32 || c == '"' || c == '\\' ? ' ' : c;
            const int n = MultiByteToWideChar(CP_UTF8, 0, who.data(), (int)who.size(), nullptr, 0);
            std::wstring w((size_t)n, L'\0'); if (n) MultiByteToWideChar(CP_UTF8, 0, who.data(), (int)who.size(), &w[0], n);
            std::wstring cmd = L"\"" + exe + L"\" --al-plug-host \"" + w + L"\" " + std::to_wstring((uint64_t)(uintptr_t)cr) + L" " + std::to_wstring((uint64_t)(uintptr_t)cw);
            STARTUPINFOEXW si{}; si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            si.StartupInfo.hStdInput = si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = nul;
            HANDLE pass[3] = {cr, cw, nul};   // these and nothing else of the app's
            SIZE_T need = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &need); std::string room(need, '\0');
            si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)&room[0];
            ok = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &need) && UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, sizeof pass, nullptr, nullptr);
            PROCESS_INFORMATION pi{};
            ok = ok && CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED, nullptr, nullptr, &si.StartupInfo, &pi);
            DeleteProcThreadAttributeList(si.lpAttributeList);
            if (ok) { if (job) AssignProcessToJobObject(job, pi.hProcess); ResumeThread(pi.hThread); CloseHandle(pi.hThread); h = pi.hProcess; pid = pi.dwProcessId; }
        }
        if (cr) CloseHandle(cr); if (cw) CloseHandle(cw); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        if (!ok) mine.end();
        return ok;
    }
    bool lives() const { return h != nullptr; }
    Gift give(const Mem& m) const {   // the memory's handles, copied into the process
        Gift g; const HANDLE from[3] = {m.map, m.ev[0], m.ev[1]};
        for (int i = 0; i < 3; i++) { HANDLE to = nullptr; if (DuplicateHandle(GetCurrentProcess(), from[i], h, &to, 0, FALSE, DUPLICATE_SAME_ACCESS)) g.h[i] = (uint64_t)(uintptr_t)to; }
        return g;
    }
    void kill() const { TerminateProcess(h, 0xA1A1); }
    void ended() const { WaitForSingleObject(h, INFINITE); }
    std::string why() {   // after ended()
        DWORD c = 0; GetExitCodeProcess(h, &c);
        char s[40]; std::snprintf(s, sizeof s, "crashed (%08lX)", (unsigned long)c);
        return c >= 0xC0000000u ? s : c == 3 ? "crashed (abort)" : "ended by itself";
    }
    ~Kid() { if (h) CloseHandle(h); }
};
inline bool childLine(int argc, char** argv, Line& l) {
    if (argc < 5) return false;
    l.r = (HANDLE)(uintptr_t)std::strtoull(argv[3], nullptr, 10); l.w = (HANDLE)(uintptr_t)std::strtoull(argv[4], nullptr, 10);
    SetHandleInformation(l.r, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(l.w, HANDLE_FLAG_INHERIT, 0);
    alwinproc::quietChild();
    return true;
}
inline void leave(int code) { TerminateProcess(GetCurrentProcess(), (UINT)code); std::abort(); }   // without the plug-ins' unload code
inline void watchApp(Line&) {}   // the job does it
// how urgent the asking thread is: 0 not at all. The plug-in's thread is made the same
inline int32_t urgency(bool offline) { return offline ? 0 : 1; }
inline void beUrgent(int32_t want, double) {
    static thread_local HANDLE h = nullptr; DWORD task = 0;
    if (want > 0 && !h) { h = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task); if (h) AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH); }
    else if (want <= 0 && h) { AvRevertMmThreadCharacteristics(h); h = nullptr; }
}

#else
// ================================================================ Linux and the Mac
constexpr int kSock = 3;
#ifdef __APPLE__
constexpr bool kOwnWindows = true;
#else
constexpr bool kOwnWindows = false;   // an X11 window works across processes
#endif
struct Gift { int fd = -1; };
inline void own(int fd) { fcntl(fd, F_SETFD, FD_CLOEXEC); }

#ifdef __APPLE__
// The sound card's workgroup reaches the other process as a Mach port, so that macOS plans its sound threads together with the sound
// card's own (the same deadline, on fast cores). `ask` is born with the process: it sends the app a port of its own through it, and
// gets the group's port there, again whenever it is another one.
struct PortMsg { mach_msg_header_t h; mach_msg_body_t b; mach_msg_port_descriptor_t p; };
struct PortGot { PortMsg m; mach_msg_trailer_t t; };
inline bool sendPort(mach_port_t to, mach_port_t port, mach_msg_type_name_t how) {
    PortMsg m{}; m.h.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0); m.h.msgh_size = sizeof m; m.h.msgh_remote_port = to; m.h.msgh_id = 421;
    m.b.msgh_descriptor_count = 1; m.p.name = port; m.p.disposition = how; m.p.type = MACH_MSG_PORT_DESCRIPTOR;
    const kern_return_t k = mach_msg(&m.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
    if (k != KERN_SUCCESS && how == MACH_MSG_TYPE_MOVE_SEND) mach_port_deallocate(mach_task_self(), port);
    return k == KERN_SUCCESS;
}
inline mach_port_t gotPort(mach_port_t at, bool waits) {
    PortGot g{}; const kern_return_t k = mach_msg(&g.m.h, MACH_RCV_MSG | (waits ? 0 : MACH_RCV_TIMEOUT), 0, sizeof g, at, 0, MACH_PORT_NULL);
    if (k != KERN_SUCCESS) return MACH_PORT_NULL;
    const mach_port_t p = g.m.h.msgh_id == 421 && (g.m.h.msgh_bits & MACH_MSGH_BITS_COMPLEX) && g.m.b.msgh_descriptor_count == 1 ? g.m.p.name : MACH_PORT_NULL;
    if (!p) mach_msg_destroy(&g.m.h);
    return p;
}
inline mach_port_t newPort() { mach_port_t p = MACH_PORT_NULL; return mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p) == KERN_SUCCESS ? p : MACH_PORT_NULL; }
// the process's side
struct Group {
    std::mutex m; os_workgroup_t now = nullptr; std::atomic<uint32_t> no{0}, joined{0};   // no: counts the groups that came; joined: threads in one
};
inline Group& group() { static Group g; return g; }
inline void groupListen() {
    if (__builtin_available(macOS 11.0, *)) {
        mach_port_array_t born = nullptr; mach_msg_type_number_t n = 0;
        if (mach_ports_lookup(mach_task_self(), &born, &n) != KERN_SUCCESS || !born) return;
        const mach_port_t app = n ? born[0] : MACH_PORT_NULL;
        vm_deallocate(mach_task_self(), (vm_address_t)born, n * sizeof *born);
        const mach_port_t mine = app ? newPort() : MACH_PORT_NULL;
        if (!mine || !sendPort(app, mine, MACH_MSG_TYPE_MAKE_SEND)) return;
        std::thread([mine] {
            if (__builtin_available(macOS 11.0, *)) for (;;) {
                const mach_port_t p = gotPort(mine, true); if (!p) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }
                os_workgroup_t w = os_workgroup_create_with_port("Fortuan plug-ins", p); mach_port_deallocate(mach_task_self(), p);
                if (!w) continue;
                Group& g = group(); { std::lock_guard<std::mutex> l(g.m); std::swap(g.now, w); } ++g.no;
                if (w) os_release(w);
            }
        }).detach();
    }
}
// a sound thread's place in it. follow() before a block: one load while nothing changed
struct InGroup {
    os_workgroup_t in = nullptr; uint32_t no = 0; alignas(16) unsigned char token[64] = {};
    void follow(bool urgent) {
        Group& g = group(); const uint32_t is = urgent ? g.no.load(std::memory_order_acquire) : 0; if (is == no) return;
        if (__builtin_available(macOS 11.0, *)) {
            static_assert(sizeof(os_workgroup_join_token_s) <= sizeof token);
            os_workgroup_t next = nullptr;
            if (is) { if (!g.m.try_lock()) return; next = g.now; if (next) os_retain(next); g.m.unlock(); }
            if (in) { os_workgroup_leave(in, (os_workgroup_join_token_t)token); os_release(in); in = nullptr; --g.joined; }
            no = is;
            if (next && os_workgroup_join(next, (os_workgroup_join_token_t)token) == 0) { in = next; ++g.joined; } else if (next) os_release(next);
        }
    }
};
// macOS 14.4 has a public call; the one below it is what the C++ library itself waits with
extern "C" int __ulock_wait(uint32_t op, void* addr, uint64_t value, uint32_t us);
extern "C" int __ulock_wake(uint32_t op, void* addr, uint64_t value);
struct Waits {
    int (*wait)(void*, uint64_t, size_t, uint32_t) = nullptr;
    int (*waitFor)(void*, uint64_t, size_t, uint32_t, uint32_t, uint64_t) = nullptr;
    int (*wake)(void*, size_t, uint32_t) = nullptr; int (*wakeOne)(void*, size_t, uint32_t) = nullptr;
    Waits() {
        wait = (decltype(wait))dlsym(RTLD_DEFAULT, "os_sync_wait_on_address");
        waitFor = (decltype(waitFor))dlsym(RTLD_DEFAULT, "os_sync_wait_on_address_with_timeout");
        wake = (decltype(wake))dlsym(RTLD_DEFAULT, "os_sync_wake_by_address_all");
        wakeOne = (decltype(wakeOne))dlsym(RTLD_DEFAULT, "os_sync_wake_by_address_any");
        if (!wait || !waitFor || !wake || !wakeOne) wait = nullptr;
    }
};
inline const Waits& waits() { static const Waits w; return w; }
inline void wordWake(Word& a, bool all) {
    if (waits().wait) (all ? waits().wake : waits().wakeOne)(&a, 4, 1 /* shared */); else __ulock_wake(3 /* compare and wait, shared */ | (all ? 0x100 : 0), &a, 0);
}
inline void wordWait(Word& a, uint32_t is, int64_t ns) {
    if (waits().wait) { if (ns > 0) waits().waitFor(&a, is, 4, 1, 32 /* mach time */, (uint64_t)ns); else waits().wait(&a, is, 4, 1); }
    else __ulock_wait(3, &a, is, ns > 0 ? (uint32_t)std::max<int64_t>(1, ns / 1000) : 0);
}
#else
inline void wordWake(Word& a, bool all) { syscall(SYS_futex, (uint32_t*)&a, FUTEX_WAKE, all ? INT_MAX : 1, nullptr, nullptr, 0); }
inline void wordWait(Word& a, uint32_t is, int64_t ns) {
    timespec t{(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
    syscall(SYS_futex, (uint32_t*)&a, FUTEX_WAIT, is, ns > 0 ? &t : nullptr, nullptr, 0);
}
#endif
struct Mem {
    void* p = nullptr; int fd = -1;
    bool make(size_t n) {
#ifdef __APPLE__
        static std::atomic<uint32_t> no{0};
        const std::string name = "/fortuan-" + std::to_string(getpid()) + "-" + std::to_string(++no);
        fd = shm_open(name.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) { shm_unlink(name.c_str()); own(fd); }
#else
        fd = memfd_create("fortuan-plug", MFD_CLOEXEC);
#endif
        if (fd < 0 || ftruncate(fd, (off_t)n)) return false;
        return see(n);
    }
    bool see(size_t n) { p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (p == MAP_FAILED) p = nullptr; return p != nullptr; }
    bool take(const Gift& g, size_t n) { fd = g.fd; const bool ok = fd >= 0 && see(n); shared(); return ok; }
    void shared() { if (fd >= 0) close(fd); fd = -1; }   // both have it mapped
    void end(size_t n) { if (p) munmap(p, n); shared(); p = nullptr; }
    void wake(Word& a, int, bool all = true) { wordWake(a, all); }
    void wait(Word& a, uint32_t is, int64_t ns, int) { wordWait(a, is, ns); }
};
struct Line {
    int fd = -1;
    bool open() const { return fd >= 0; }
    bool send(const void* d, size_t n, const Gift* g) {
        for (size_t at = 0; at < n;) {
            iovec io{(char*)d + at, n - at};
            msghdr m{}; m.msg_iov = &io; m.msg_iovlen = 1;
            alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
            if (g && g->fd >= 0 && at == 0) {   // the shared memory goes along with the first byte
                m.msg_control = ctl; m.msg_controllen = sizeof ctl;
                cmsghdr* c = CMSG_FIRSTHDR(&m); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
                std::memcpy(CMSG_DATA(c), &g->fd, sizeof g->fd);
            }
#ifdef __APPLE__
            const ssize_t k = sendmsg(fd, &m, 0);   // (SO_NOSIGPIPE)
#else
            const ssize_t k = sendmsg(fd, &m, MSG_NOSIGNAL);
#endif
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) return false;
            at += (size_t)k;
        }
        return true;
    }
    bool read(void* to, size_t n, Gift* g) {
        for (size_t at = 0; at < n;) {
            iovec io{(char*)to + at, n - at};
            msghdr m{}; m.msg_iov = &io; m.msg_iovlen = 1;
            alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
            m.msg_control = ctl; m.msg_controllen = sizeof ctl;
            const ssize_t k = recvmsg(fd, &m, 0);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) return false;
            for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
                if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) { int f = -1; std::memcpy(&f, CMSG_DATA(c), sizeof f); own(f); if (g) g->fd = f; else close(f); }
            at += (size_t)k;
        }
        return true;
    }
    void cut() { if (fd >= 0) shutdown(fd, SHUT_RDWR); }
    void end() { if (fd >= 0) close(fd); fd = -1; }
};
struct Kid {
    pid_t pid = -1; int st = 0;
#ifdef __APPLE__
    mach_port_t ask = MACH_PORT_NULL, to = MACH_PORT_NULL; uint32_t told = 0;   // told: the number of the group it was given last
    void tellGroup(os_workgroup_t wg, uint32_t no) {
        if (told == no || !ask) return;
        if (__builtin_available(macOS 11.0, *)) {
            if (!to) to = gotPort(ask, false);
            mach_port_t p = MACH_PORT_NULL; if (!to || os_workgroup_copy_port(wg, &p) != 0) return;
            if (sendPort(to, p, MACH_MSG_TYPE_MOVE_SEND)) told = no;
        }
    }
    ~Kid() { if (to) mach_port_deallocate(mach_task_self(), to); if (ask) mach_port_mod_refs(mach_task_self(), ask, MACH_PORT_RIGHT_RECEIVE, -1); }
#endif
    bool start(Line& mine, const std::string& maker) {
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv)) return false;
        own(sv[0]); own(sv[1]);
        int theirs = sv[1];
        if (theirs == kSock) { theirs = fcntl(sv[1], F_DUPFD_CLOEXEC, 10); close(sv[1]); }   // dup2 onto itself would keep it closed for the child
        posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, theirs, kSock);
        std::string name = kFlag, who = maker;   // the maker's name shows in a list of processes
        char self[4096] = {}; int e = -1;
#ifdef __APPLE__
        const int on = 1; setsockopt(sv[0], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        uint32_t n = sizeof self; _NSGetExecutablePath(self, &n);
        posix_spawnattr_t at; posix_spawnattr_init(&at); posix_spawnattr_setflags(&at, POSIX_SPAWN_CLOEXEC_DEFAULT);   // none of the app's files
        for (int i = 0; i < 3; i++) posix_spawn_file_actions_addinherit_np(&fa, i);
        char* av[] = {self, &name[0], &who[0], nullptr};
        // (in the system since macOS 11, without a line in the SDK's headers; without it the process only misses the workgroup)
        static const auto setPorts = (int (*)(posix_spawnattr_t*, mach_port_t*, uint32_t))dlsym(RTLD_DEFAULT, "posix_spawnattr_set_registered_ports_np");
        if (setPorts && (ask = newPort()) && mach_port_insert_right(mach_task_self(), ask, ask, MACH_MSG_TYPE_MAKE_SEND) == KERN_SUCCESS) setPorts(&at, &ask, 1);
        e = posix_spawn(&pid, self, &fa, &at, av, *_NSGetEnviron());
        if (ask) mach_port_mod_refs(mach_task_self(), ask, MACH_PORT_RIGHT_SEND, -1);   // (the process has its own)
        posix_spawnattr_destroy(&at);
#else
        const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1); self[n > 0 ? n : 0] = 0;
        char* av[] = {self, &name[0], &who[0], nullptr};
        e = posix_spawn(&pid, "/proc/self/exe", &fa, nullptr, av, environ);
#endif
        posix_spawn_file_actions_destroy(&fa); close(theirs);
        if (e) { close(sv[0]); pid = -1; return false; }
        mine.fd = sv[0];
        return true;
    }
    bool lives() const { return pid > 0; }
    Gift give(const Mem& m) const { return {m.fd}; }
    void kill() const { ::kill(pid, SIGKILL); }
    void ended() const { siginfo_t si{}; while (waitid(P_PID, (id_t)pid, &si, WEXITED | WNOWAIT) < 0 && errno == EINTR) {} }   // its number stays its own until why()
    std::string why() {
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        const int sig = WIFSIGNALED(st) ? WTERMSIG(st) : WIFEXITED(st) && WEXITSTATUS(st) > 128 ? WEXITSTATUS(st) - 128 : 0;
        return sig ? "crashed (signal " + std::to_string(sig) + ")" : "ended by itself";
    }
};
inline bool childLine(int, char**, Line& l) {
    rlimit none{0, 0}; setrlimit(RLIMIT_CORE, &none);
    l.fd = kSock; own(kSock);
#ifdef __APPLE__
    const int on = 1; setsockopt(kSock, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    // macOS would say "Fortuan quit unexpectedly" for a plug-in that crashed. It ends by itself instead; the app tells what happened
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS}) { struct sigaction a{}; a.sa_handler = [](int g) { _exit(128 + g); }; a.sa_flags = SA_ONSTACK; sigaction(s, &a, nullptr); }
#endif
    return true;
}
inline void leave(int code) { _exit(code); }
// the app is gone, whatever a plug-in is doing: this process goes too
inline void watchApp(Line&) {
#ifdef __APPLE__
    std::thread([] {
        const pid_t app = getppid(); const int q = kqueue(); struct kevent e, got;
        EV_SET(&e, app, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
        if (app > 1 && q >= 0 && kevent(q, &e, 1, nullptr, 0, nullptr) == 0) while (kevent(q, nullptr, 0, &got, 1, nullptr) < 0 && errno == EINTR) {}
        _exit(0);
    }).detach();
#endif
}
#ifdef __APPLE__
inline int32_t urgency(bool offline) {
    if (offline) return 0;
    thread_time_constraint_policy_data_t p{}; mach_msg_type_number_t n = THREAD_TIME_CONSTRAINT_POLICY_COUNT; boolean_t plain = FALSE;
    const mach_port_t me = pthread_mach_thread_np(pthread_self());
    return thread_policy_get(me, THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&p, &n, &plain) == KERN_SUCCESS && !plain ? 1 : 0;
}
inline void beUrgent(int32_t want, double blockSeconds) {
    const mach_port_t me = pthread_mach_thread_np(pthread_self());
    if (want > 0) {
        mach_timebase_info_data_t tb; mach_timebase_info(&tb);
        const double tick = 1e9 * tb.denom / tb.numer, b = std::max(0.0005, std::min(0.05, blockSeconds));
        thread_time_constraint_policy_data_t p{(uint32_t)(b * tick), (uint32_t)(b * tick * 0.5), (uint32_t)(b * tick), TRUE};
        thread_policy_set(me, THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&p, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
    } else { thread_standard_policy_data_t p{}; thread_policy_set(me, THREAD_STANDARD_POLICY, (thread_policy_t)&p, THREAD_STANDARD_POLICY_COUNT); }
}
#else
inline int32_t urgency(bool) { int pol = 0; sched_param sp{}; pthread_getschedparam(pthread_self(), &pol, &sp); return pol == SCHED_FIFO || pol == SCHED_RR ? sp.sched_priority : 0; }
inline void beUrgent(int32_t want, double) { sched_param sp{}; sp.sched_priority = want > 0 ? want : 0; pthread_setschedparam(pthread_self(), want > 0 ? SCHED_FIFO : SCHED_OTHER, &sp); }
#endif
#endif
}  // namespace al::sys
