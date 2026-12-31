// Handing things to the sound thread, which never waits, takes no memory and lets none go (docs/native-ui/stage-safety.md).
//   Shelf    a table made elsewhere, the newest one counts (a drawn wave, a cast): put() anywhere else, look() and get() on the sound thread
//   Brought  a part a device needs only in one of its ways: made in Processor::bring, taken in set()
//   Keep     holds what was made until nobody else does, so the last one to let go is never the sound thread
#pragma once
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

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

}  // namespace al
