// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Handing things to the sound thread, which never waits, takes no memory and lets none go (docs/native-ui/stage-safety.md).
//   Shelf    a table made elsewhere, the newest one counts (a drawn wave, a cast): put() anywhere else, look() and get() on the sound thread
//   Brought  a part a device needs only in one of its ways: made in Processor::bring, taken in set()
//   Post     something made for each message, the newest one counts: put() in Processor::bring, take() and done() in set()
//   Keep     holds what was made until nobody else does, so the last one to let go is never the sound thread
#pragma once
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "json_value.h"

namespace al {

class Keep {   // never on the sound thread
public:
    void add(std::shared_ptr<const void> p) {
        std::lock_guard<std::mutex> g(m_);
        all_.erase(std::remove_if(all_.begin(), all_.end(), [](const std::shared_ptr<const void>& x) { return x.use_count() == 1; }), all_.end());
        if (p) all_.push_back(std::move(p));
    }
private:
    std::mutex m_; std::vector<std::shared_ptr<const void>> all_;
};

template <class T> class Shelf {
public:
    using P = std::shared_ptr<const T>;
    void put(P p) {   // not on the sound thread
        keep_.add(p);
        while (busy_.test_and_set(std::memory_order_acquire)) std::this_thread::yield();
        next_.swap(p); fresh_.store(true, std::memory_order_release);
        busy_.clear(std::memory_order_release);
    }
    // ---- the sound thread ----
    void look() {   // the newest one; just being put down: the next block takes it
        if (!fresh_.load(std::memory_order_acquire) || busy_.test_and_set(std::memory_order_acquire)) return;
        now_.swap(next_); fresh_.store(false, std::memory_order_relaxed); off_ = false;
        busy_.clear(std::memory_order_release);
    }
    void off() { look(); off_ = true; }   // none, until another one is put
    const P& now() const { return now_; }
    const T* get() const { return off_ ? nullptr : now_.get(); }
private:
    Keep keep_; P next_, now_; std::atomic<bool> fresh_{false}; std::atomic_flag busy_ = ATOMIC_FLAG_INIT; bool off_ = false;
};

template <class T> class Brought {
public:
    ~Brought() { delete at_.load(); delete had_; }
    template <class F> void bring(F make) { if (made_) return; made_ = true; delete at_.exchange(make().release(), std::memory_order_acq_rel); }   // the thread that sends the settings
    T* take() { if (T* t = at_.exchange(nullptr, std::memory_order_acq_rel)) { delete had_; had_ = t; return t; } return nullptr; }   // the sound thread; it stays owned here: swap out what you need
private:
    std::atomic<T*> at_{nullptr}; T* had_ = nullptr; bool made_ = false;   // made once, so had_ is never let go on the way
};

template <class T> class Post {
    struct Box { std::unique_ptr<T> what; Box* next = nullptr; };
public:
    ~Post() { delete at_.load(); clean(); }
    void put(std::unique_ptr<T> t) { clean(); Box* b = new Box; b->what = std::move(t); delete at_.exchange(b, std::memory_order_acq_rel); }   // not on the sound thread
    // the sound thread: f(what) with the newest one; nothing there: a newer one than this message's was taken already
    template <class F> bool take(F f) {
        Box* b = at_.exchange(nullptr, std::memory_order_acq_rel); if (!b) return false;
        f(*b->what); b->next = used_.load(std::memory_order_relaxed);
        while (!used_.compare_exchange_weak(b->next, b, std::memory_order_acq_rel)) {}   // let go at the next put
        return true;
    }
private:
    void clean() { for (Box* b = used_.exchange(nullptr, std::memory_order_acq_rel); b;) { Box* n = b->next; delete b; b = n; } }
    std::atomic<Box*> at_{nullptr}, used_{nullptr};
};
// The mark a device puts on a message in bring(): what it needs has been made. A message without it (an export, a test) is worked out in set()
inline void markBrought(const JValue& np) { JValue one; one.t = JValue::Bool; one.b = true; const_cast<JValue&>(np).o.emplace_back("_brought", std::move(one)); }
inline bool wasBrought(const JValue& np) { for (const auto& kv : np.o) if (kv.first == "_brought") return true; return false; }

}  // namespace al
