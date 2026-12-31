// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The sound card is pulled out while the song plays (Ilja's list, 30 Dec 2026): nothing calls render() any more, so the song
// stood still, and Live, the lights and everything that follows the beat with it. This thread calls it in the card's place,
// into nothing, from the last callback on: the song keeps its time. It ends when an output opens, and what opening took is
// made up for, so the sound comes back where the song would be. Included after shield.inc and before device.inc.
struct StandIn {
    std::thread t; std::atomic<bool> run{false};
    int64_t at = 0;            // the song is rendered up to this moment (steadyNs); the thread's own while it runs
    static constexpr int N = 256;
    std::vector<float> l = std::vector<float>(N), r = std::vector<float>(N);
    // (renderBlock, not render: nobody hears it, so there is nothing for the dropout shield to cover)
    void one(double rate) { float* out[2] = {l.data(), r.data()}; if (!shieldBusy()) renderBlock(out, N); at += (int64_t)(N / rate * 1e9); }
    // with E.devLock held, and no stream running
    void start() {
        if (E.standing.load()) return;
        shieldForget();
        const int64_t now = steadyNs(), last = E.cbAtNs.load();
        at = last > 0 && now - last < 5000000000LL ? last + (int64_t)(E.cbFrames.load() / std::max(8000.0, E.rate.load()) * 1e9) : now;
        run = true; E.standing = true;
        t = std::thread([this] {
            while (run.load()) {
                if (at > steadyNs()) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
                one(std::max(8000.0, E.rate.load()));
            }
        });
    }
    bool stop() { if (!E.standing.load()) return false; run = false; if (t.joinable()) t.join(); E.standing = false; return true; }
    // after stop(), just before the new output starts: the time it took to open
    void catchUp() {
        if (!E.playing.load()) return;
        const int64_t t0 = steadyNs();
        while (at < steadyNs() && steadyNs() - t0 < 2000000000LL) one(std::max(8000.0, E.rate.load()));
    }
    ~StandIn() { stop(); }
} STAND;
// the output is gone (or none is open) and the song plays, or is about to
static void standIn() {
    std::lock_guard<std::mutex> g(E.devLock);
    if (E.source.load() != 4 || (E.isOpen.load() && !E.devGone.load()) || E.standing.load()) return;
    if (E.isOpen.load()) { E.stream.stop(); shieldIdle(); E.isOpen = false; }
    STAND.start();
    say("{\"ev\":\"standin\",\"on\":true}");
}
