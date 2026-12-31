// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The memory that sound is made of stays in memory. When a computer runs short of it, the system puts away what was not used for a
// while (compressed, or on the disk), and a sample that is played for the first time in ten minutes then has to come back while the
// sound card waits. Here the engine says which memory must stay: the queue of what is rendered ahead, the shield's own, and the
// samples. A thread of its own does it, the sound threads never see it. Never more than a quarter of the computer's memory, the most
// important first. What the system refuses is counted, nothing else changes.
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include "../plat_win.h"
#elif !defined(__EMSCRIPTEN__)
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
#endif

namespace al {

class MemLock {
public:
    using Part = std::pair<uintptr_t, uintptr_t>;   // [from, to)
    static Part part(const void* p, size_t bytes) { return {(uintptr_t)p, (uintptr_t)p + bytes}; }
    template <class T> static Part part(const std::vector<T>& v) { return part(v.data(), v.size() * sizeof(T)); }
    ~MemLock() { end(); }
    // everything that is to stay from now on, the most important first; what was asked for before and is not in it is let go
    void want(std::vector<Part> parts) {
        std::lock_guard<std::mutex> l(m_); next_ = std::move(parts); fresh_ = true;
        if (!t_.joinable()) t_ = std::thread([this] { run(); });
        cv_.notify_one();
    }
    void end() { { std::lock_guard<std::mutex> l(m_); quit_ = true; } cv_.notify_one(); if (t_.joinable()) t_.join(); { std::lock_guard<std::mutex> l(m_); quit_ = false; } }
    std::atomic<uint64_t> locked{0}, asked{0}, refused{0}, rounds{0};   // bytes; rounds: how often a list was worked through
    // whole pages, in order, without overlap; at most `most` bytes of them, the first parts first
    static std::vector<Part> pages(const std::vector<Part>& in, size_t page, uint64_t most) {
        std::vector<Part> v; uint64_t sum = 0;
        for (auto& p : in) {
            if (p.second <= p.first) continue;
            const Part q{p.first / page * page, (p.second + page - 1) / page * page}; const uint64_t n = q.second - q.first;
            if (sum + n > most) continue;   // too large for what is left: a smaller one may still fit
            sum += n; v.push_back(q);
        }
        std::sort(v.begin(), v.end()); std::vector<Part> o;
        for (auto& p : v) { if (!o.empty() && p.first <= o.back().second) o.back().second = std::max(o.back().second, p.second); else o.push_back(p); }
        return o;
    }
    static std::vector<Part> without(const std::vector<Part>& a, const std::vector<Part>& b) {   // a less b, both as pages() gives them
        std::vector<Part> o; size_t j = 0;
        for (Part p : a) {
            while (j < b.size() && b[j].second <= p.first) j++;
            for (size_t k = j; k < b.size() && b[k].first < p.second && p.first < p.second; k++) { if (b[k].first > p.first) o.push_back({p.first, b[k].first}); p.first = std::max(p.first, b[k].second); }
            if (p.first < p.second) o.push_back(p);
        }
        return o;
    }
private:
#if defined(_WIN32)
    static size_t pageSize() { return alwin::pageSize(); }
    static uint64_t memory() { return alwin::memoryBytes(); }
    static uint64_t room(uint64_t n) { return alwin::lockRoom(n) ? n : 0; }
    static bool hold(uintptr_t a, size_t n) { return alwin::lockMemory((void*)a, n); }
    static void drop(uintptr_t a, size_t n) { alwin::unlockMemory((void*)a, n); }
#elif defined(__EMSCRIPTEN__)
    static size_t pageSize() { return 65536; }
    static uint64_t memory() { return 0; }
    static uint64_t room(uint64_t) { return 0; }
    static bool hold(uintptr_t, size_t) { return false; }
    static void drop(uintptr_t, size_t) {}
#else
    static size_t pageSize() { return (size_t)sysconf(_SC_PAGESIZE); }
    static uint64_t memory() {
#ifdef __APPLE__
        uint64_t v = 0; size_t s = sizeof v; return sysctlbyname("hw.memsize", &v, &s, nullptr, 0) == 0 ? v : 0;
#else
        return (uint64_t)std::max(0L, sysconf(_SC_PHYS_PAGES)) * pageSize();
#endif
    }
    static uint64_t room(uint64_t n) {   // what the system lets a program keep: as much of it as we may ask for
        rlimit r{}; if (getrlimit(RLIMIT_MEMLOCK, &r) != 0) return n;
        if (r.rlim_cur != RLIM_INFINITY && r.rlim_cur < r.rlim_max) { const rlimit was = r; r.rlim_cur = r.rlim_max; if (setrlimit(RLIMIT_MEMLOCK, &r) != 0) r = was; }
        return r.rlim_cur == RLIM_INFINITY ? n : std::min<uint64_t>(n, r.rlim_cur);
    }
    static bool hold(uintptr_t a, size_t n) { return mlock((const void*)a, n) == 0; }
    static void drop(uintptr_t a, size_t n) { munlock((const void*)a, n); }
#endif
    void run() {
        const size_t page = pageSize(); const uint64_t most = room(memory() / 4); std::vector<Part> have;
        for (;;) {
            std::vector<Part> list; bool stop;
            { std::unique_lock<std::mutex> l(m_); cv_.wait(l, [this] { return fresh_ || quit_; }); stop = quit_; if (!stop) { list = std::move(next_); next_.clear(); } fresh_ = false; }
            uint64_t n = 0; for (auto& p : list) n += p.second > p.first ? p.second - p.first : 0;
            const std::vector<Part> now = pages(list, page, most);
            for (auto& p : without(have, now)) drop(p.first, p.second - p.first);   // first, so that there is room
            std::vector<Part> held; uint64_t no = 0;   // all of it again: what was given back to the system and handed out anew is no longer held; asking twice counts once
            for (auto& p : now) for (uintptr_t a = p.first; a < p.second; a += STEP) {   // in pieces: no long hold of the system's list of our memory
                const size_t k = (size_t)std::min<uintptr_t>(STEP, p.second - a);
                if (hold(a, k)) held.push_back({a, a + k}); else no += k;
            }
            have = pages(held, page, ~0ull); uint64_t sum = 0; for (auto& p : have) sum += p.second - p.first;
            locked = sum; asked = n; refused = no; rounds++;
            if (stop) return;
        }
    }
    static constexpr uintptr_t STEP = 4 << 20;
    std::mutex m_; std::condition_variable cv_; std::vector<Part> next_; bool fresh_ = false, quit_ = false; std::thread t_;
};

}  // namespace al
