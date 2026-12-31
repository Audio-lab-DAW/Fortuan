// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Wait for another thread until a moment, to well under a millisecond: the dropout shield (thalamus/parts/shield.inc). One thread
// waits, another one opens; opening never waits.
#pragma once
#include <chrono>
#include <cstdint>
#include "node_pool.h"
#ifdef _WIN32
#include "../plat_win.h"
#endif

namespace al {

class DueGate {
public:
#if defined(_WIN32)
    void open() { g_.open(); }
    void waitNs(int64_t ns) { g_.wait(ns); }   // a timer of its own: Windows' usual waits end on the system's tick, up to 15 ms late
    static constexpr int64_t SLACK = 700000;   // how much too late such a wait may end
private:
    alwin::DueGate g_;
#elif defined(__APPLE__)
    DueGate() : s_(dispatch_semaphore_create(0)) {}
    ~DueGate() { dispatch_release(s_); }
    DueGate(const DueGate&) = delete;
    DueGate& operator=(const DueGate&) = delete;
    void open() { dispatch_semaphore_signal(s_); }
    void waitNs(int64_t ns) { if (ns > 0) dispatch_semaphore_wait(s_, dispatch_time(DISPATCH_TIME_NOW, ns)); }
    static constexpr int64_t SLACK = 80000;
private:
    dispatch_semaphore_t s_;
#else
    DueGate() { sem_init(&s_, 0, 0); }
    ~DueGate() { sem_destroy(&s_); }
    DueGate(const DueGate&) = delete;
    DueGate& operator=(const DueGate&) = delete;
    void open() { sem_post(&s_); }
    void waitNs(int64_t ns) {
        if (ns <= 0) return;
        timespec t; clock_gettime(CLOCK_REALTIME, &t); const int64_t e = t.tv_nsec + ns; t.tv_sec += (time_t)(e / 1000000000); t.tv_nsec = (long)(e % 1000000000);
        sem_timedwait(&s_, &t);
    }
    static constexpr int64_t SLACK = 80000;
private:
    sem_t s_;
#endif
};

}  // namespace al
