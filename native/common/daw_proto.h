// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge: what the plug-in inside another DAW (native/bridge) and Fortuan (common/daw_bridge_dev.cpp) share on one
// computer. One block of shared memory and three signals. The other DAW is the clock: Fortuan makes exactly one frame of
// output for every frame the DAW sends, on the DAW's own sample positions, so nothing is resampled and nothing drifts.
// Positions count frames from the first plug-in of this login and never start again. All zero is a valid start, so whoever
// comes first only has to make the memory. A change of the layout takes a new VERSION (part of the names).
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace al::daw {

constexpr int VERSION = 1;
constexpr uint32_t N = 1u << 16;          // frames in the audio rings
constexpr uint32_t BLOCKS = 4096;         // block records
constexpr uint32_t MIDIS = 1024;          // messages each way
constexpr uint32_t MAX_BLOCK = 16384;     // the largest block a DAW may use
constexpr int IN_CH = 2, OUT_CH = 8;      // to Fortuan: a stereo pair. From Fortuan: the mix and three more pairs

struct Block {
    uint64_t start = 0;    // position of its first frame
    uint32_t frames = 0;
    uint32_t playing = 0;  // the DAW's transport
    double beat = 0;       // the DAW's place at the first frame, in quarter notes
    double bpm = 0;        // 0: the DAW does not say
    double rate = 0;
};
struct Midi { uint64_t frame = 0; uint8_t n = 0, b[3] = {}; };

struct Shared {
    std::atomic<uint32_t> appPid, plugPid, plugOwner, plugLive;   // plugLive: the plug-in really processes (not only looked at by a scan)
    std::atomic<uint64_t> plugBeatNs, appBeatNs;
    std::atomic<uint32_t> maxBlock, appLead;                      // appLead: Fortuan's own delay compensation, frames
    std::atomic<double> rate;
    // the DAW's side
    std::atomic<uint64_t> posted;                                 // frames sent
    std::atomic<uint32_t> blockW, blockR, midiInW, midiInR;
    // Fortuan's side
    std::atomic<uint64_t> validFrom, done;                        // output frames [validFrom, done) are Fortuan's
    std::atomic<uint32_t> midiOutW, midiOutR;
    Block block[BLOCKS];
    Midi midiIn[MIDIS], midiOut[MIDIS];
    float in[N][IN_CH], echo[N][IN_CH], out[N][OUT_CH];           // echo: the input as Fortuan read it (the bit-exact check)
    uint32_t sum[N];                                              // a check word of each output frame
};
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<double>::is_always_lock_free, "shared between processes");

inline uint32_t checkWord(const float* f, int n) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { uint32_t v; std::memcpy(&v, f + i, 4); h = (h ^ v) * 16777619u; }
    return h;
}
inline int64_t nowNs() { return (int64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline uint32_t myPid() {
#ifdef _WIN32
    return (uint32_t)GetCurrentProcessId();
#else
    return (uint32_t)getpid();
#endif
}
inline bool alive(uint32_t pid) {
    if (!pid) return false;
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid); if (!h) return false;
    const bool a = WaitForSingleObject(h, 0) == WAIT_TIMEOUT; CloseHandle(h); return a;
#else
    return kill((pid_t)pid, 0) == 0 || errno == EPERM;
#endif
}
// FORTUAN_DAW_NAME: a pair of its own, for the checks
inline std::string baseName() {
    const char* own = std::getenv("FORTUAN_DAW_NAME");
    std::string n = own && *own ? own : "fortuan-daw";
    n += std::to_string(VERSION);
#ifndef _WIN32
    n += "-" + std::to_string((unsigned)getuid());
#endif
    return n;
}

class Memory {
public:
    ~Memory() { close(); }
    Shared* open() {
        if (p) return p;
#ifdef _WIN32
        h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)sizeof(Shared), ("Local\\" + baseName()).c_str());
        if (!h) return nullptr;
        p = (Shared*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
        if (!p) { CloseHandle(h); h = nullptr; }
#else
        const int fd = shm_open(("/" + baseName()).c_str(), O_CREAT | O_RDWR, 0600);
        if (fd < 0) return nullptr;
        struct stat st{};
        if (fstat(fd, &st) == 0 && (st.st_size >= (off_t)sizeof(Shared) || ftruncate(fd, sizeof(Shared)) == 0)) {   // macOS sizes it once only
            void* m = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (m != MAP_FAILED) p = (Shared*)m;
        }
        ::close(fd);
#endif
        return p;
    }
    void close() {
#ifdef _WIN32
        if (p) UnmapViewOfFile(p);
        if (h) CloseHandle(h);
        h = nullptr;
#else
        if (p) munmap((void*)p, sizeof(Shared));
#endif
        p = nullptr;
    }
    Shared* p = nullptr;
private:
#ifdef _WIN32
    HANDLE h = nullptr;
#endif
};

// A wake-up between two programs: "go" (a block was sent), "done" (a block was made), "hello" (a plug-in came or went).
// set() never waits. Both ends open a pipe for reading and writing, so a program that ends raises no signal in the other.
class Signal {
public:
    ~Signal() { close(); }
    bool open(const char* what) {
        close();
#ifdef _WIN32
        h = CreateEventA(nullptr, FALSE, FALSE, ("Local\\" + baseName() + "-" + what).c_str());
        return h != nullptr;
#else
        const std::string path = "/tmp/" + baseName() + "." + what;
        mkfifo(path.c_str(), 0600);
        fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_NOFOLLOW);
        struct stat st{};
        if (fd >= 0 && (fstat(fd, &st) != 0 || !S_ISFIFO(st.st_mode) || st.st_uid != getuid())) close();   // somebody else's file
        return fd >= 0;
#endif
    }
    void close() {
#ifdef _WIN32
        if (h) CloseHandle(h);
        h = nullptr;
#else
        if (fd >= 0) ::close(fd);
        fd = -1;
#endif
    }
    void set() {
#ifdef _WIN32
        if (h) SetEvent(h);
#else
        const char c = 1;
        if (fd >= 0) { [[maybe_unused]] const auto r = ::write(fd, &c, 1); }
#endif
    }
    bool wait(int ms) {   // ms < 0: until set
#ifdef _WIN32
        if (!h) { Sleep(ms < 0 ? 100 : (DWORD)ms); return false; }
        return WaitForSingleObject(h, ms < 0 ? INFINITE : (DWORD)ms) == WAIT_OBJECT_0;
#else
        if (fd < 0) { ::poll(nullptr, 0, ms < 0 ? 100 : ms); return false; }
        pollfd f{fd, POLLIN, 0};
        if (::poll(&f, 1, ms) <= 0) return false;
        char b[256];
        while (::read(fd, b, sizeof b) > 0) {}
        return true;
#endif
    }
private:
#ifdef _WIN32
    HANDLE h = nullptr;
#else
    int fd = -1;
#endif
};

}  // namespace al::daw
