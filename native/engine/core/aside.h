// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Work that is too long for one block, done beside the sound: a reverb's new impulse, a drum's new hit while its dial moves.
//
// One thread for all devices, started with the first device that needs it and asleep until somebody asks. A device keeps a
// Slot<Want, Got>: the audio thread asks for a Got (ask), goes on playing what it has, and takes the new one when it is done
// (take); what it has finished with it gives back (drop), so that nothing long is freed on the audio thread either. ask, take
// and drop never lock and never wait. One request at a time: while one is being made, ask answers false and the device asks
// again later with its newest settings.
//
// An export and a test must sound the same every time, so there nothing is done beside: a Slot that was not opened as live
// makes the Got at once, inside ask. The web build has no such thread and does the same.
#pragma once
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include "../mix/node_pool.h"   // Sem, which an audio thread may post

namespace al {

class Aside {
public:
    struct Job { virtual ~Job() = default; virtual void work() = 0; };
    static Aside& get() { static Aside& a = *new Aside; return a; }   // never taken down: a device may still be closed while the program ends
    // both off the audio thread; remove waits for the job when it is being done
    void add(Job* j) { std::lock_guard<std::mutex> g(m_); jobs_.push_back(j); if (!t_.joinable()) t_ = std::thread([this] { loop(); }); }
    void remove(Job* j) { std::lock_guard<std::mutex> g(m_); jobs_.erase(std::remove(jobs_.begin(), jobs_.end(), j), jobs_.end()); }
    void wake() { sem_.post(); }
private:
    void loop() { for (;;) { sem_.wait(); std::lock_guard<std::mutex> g(m_); for (Job* j : jobs_) j->work(); } }
    std::mutex m_; std::vector<Job*> jobs_; std::thread t_; Sem sem_;
};

template <class Want, class Got>
class Slot : Aside::Job {
public:
    using Make = std::function<std::unique_ptr<Got>(const Want&)>;
    explicit Slot(Make make) : make_(std::move(make)) {}
    ~Slot() override { close(); delete old_.load(); }
    void close() { if (live_) Aside::get().remove(this); live_ = false; }   // from here on nothing of the device is read aside
    void open(bool live) {   // off the audio thread
#ifdef __EMSCRIPTEN__
        live = false;
#endif
        if (live == live_) return;
        if (live) { live_ = true; Aside::get().add(this); } else close();
    }
    bool live() const { return live_; }
    template <class F> void prime(F fill) { if (!busy()) fill(want_); }   // off the audio thread: the places in the wish are there before the first ask

    // ---- the audio thread ----
    bool busy() const { return st_.load(std::memory_order_acquire) != Idle; }
    // the wish is written in place: fill(want) changes what the last request left there, so equal sizes allocate nothing
    template <class F> bool ask(F fill) {
        if (busy()) return false;
        fill(want_);
        if (!live_) { got_ = make_(want_); st_.store(Done, std::memory_order_release); return true; }
        st_.store(Asked, std::memory_order_release); Aside::get().wake();
        return true;
    }
    std::unique_ptr<Got> take() {
        if (st_.load(std::memory_order_acquire) != Done) return nullptr;
        std::unique_ptr<Got> g = std::move(got_);
        st_.store(Idle, std::memory_order_release);
        return g;
    }
    void drop(std::unique_ptr<Got> g) {
        if (!g || !live_) return;
        Got* none = nullptr;
        if (old_.compare_exchange_strong(none, g.get(), std::memory_order_acq_rel)) { g.release(); Aside::get().wake(); }
    }   // two at once: the second one is freed here

private:
    enum { Idle, Asked, Done };
    void work() override {
        delete old_.exchange(nullptr, std::memory_order_acq_rel);
        if (st_.load(std::memory_order_acquire) != Asked) return;
        got_ = make_(want_);
        st_.store(Done, std::memory_order_release);
    }
    Make make_; Want want_{}; std::unique_ptr<Got> got_; std::atomic<Got*> old_{nullptr}; std::atomic<int> st_{Idle}; bool live_ = false;
};

}  // namespace al
