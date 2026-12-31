// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A recording reaches the disk itself, not only the system's memory, every two seconds: a power cut costs two seconds at
// most (Ilja's list, 30 Dec 2026). fsync waits for the disk, on a slow one for a long time, so it has a thread of its own:
// the writer (record.inc) goes on emptying the input's ring meanwhile.
#ifndef __EMSCRIPTEN__
struct RecSync {
    std::mutex m; std::condition_variable cv; std::vector<int> fds; bool end = false; std::thread t;
    static void toDisk(int fd) {
#ifdef _WIN32
        _commit(fd);
#elif defined(__APPLE__)
        if (fcntl(fd, F_FULLFSYNC) != 0) fsync(fd);   // fsync alone leaves it in the drive's own memory on a Mac
#else
        fsync(fd);
#endif
    }
    static void shut(int fd) {
#ifdef _WIN32
        _close(fd);
#else
        close(fd);
#endif
    }
    // the file's name is on the disk too once its folder is
    static void folder(const std::string& dir) {
#ifndef _WIN32
        const int fd = open(dir.c_str(), O_RDONLY); if (fd < 0) return; toDisk(fd); close(fd);
#else
        (void)dir;
#endif
    }
    static int twin(FILE* f) {
#ifdef _WIN32
        return _dup(_fileno(f));
#else
        return fcntl(fileno(f), F_DUPFD_CLOEXEC, 0);
#endif
    }
    void put(int fd, std::vector<int>& to) {
        to.push_back(fd);
        if (!t.joinable()) t = std::thread([this] { run(); });
        cv.notify_one();
    }
    void add(FILE* f, const std::string& dir) {   // a take that is being written
        const int fd = twin(f); if (fd < 0) return;
        std::lock_guard<std::mutex> l(m); dirs.push_back(dir); put(fd, fds);
    }
    void once(FILE* f) { const int fd = twin(f); if (fd < 0) return; std::lock_guard<std::mutex> l(m); put(fd, last); }   // written already
    // the takes that ran have ended: a last time for each, then the files are let go
    void done() { std::lock_guard<std::mutex> l(m); for (int fd : fds) last.push_back(fd); fds.clear(); cv.notify_one(); }
    void run() {
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            std::vector<int> now = fds, off = std::move(last); last.clear(); std::vector<std::string> d = std::move(dirs); dirs.clear(); const bool stop = end;
            l.unlock();
            for (int fd : now) toDisk(fd);
            for (int fd : off) { toDisk(fd); shut(fd); }
            for (auto& x : d) folder(x);
            l.lock();
            if (stop && last.empty()) return;
            cv.wait_for(l, std::chrono::seconds(2), [this] { return end || !last.empty(); });
        }
    }
    ~RecSync() { done(); { std::lock_guard<std::mutex> l(m); end = true; } cv.notify_one(); if (t.joinable()) t.join(); }
private:
    std::vector<int> last; std::vector<std::string> dirs;
};
#else
struct RecSync { void add(FILE*, const std::string&) {} void once(FILE*) {} void done() {} };   // the browser preview
#endif
