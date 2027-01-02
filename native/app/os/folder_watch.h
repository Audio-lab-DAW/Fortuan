// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: sleeps until something in a folder was written, and calls (from its own thread) once it has been quiet there for a while.
#pragma once
#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <cerrno>
#include <functional>
#include <string>
#include <thread>

namespace fn::os {

class FolderWatch {
 public:
  FolderWatch(const std::string& dir, int quiet, std::function<void()> f) : fF(std::move(f)) {
    if (pipe2(fStop, O_CLOEXEC)) return;
    fT = std::thread([this, dir, quiet] {
      const int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
      if (fd < 0) return;
      inotify_add_watch(fd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_ONLYDIR);
      bool hit = false;
      for (;;) {
        pollfd p[2] = {{fd, POLLIN, 0}, {fStop[0], POLLIN, 0}};
        const int n = poll(p, 2, hit ? quiet : -1);
        if (p[1].revents) break;
        if (n == 0) { hit = false; fF(); continue; }
        if (n < 0 && errno != EINTR) break;
        char b[4096];
        while (::read(fd, b, sizeof b) > 0) hit = true;
      }
      close(fd);
    });
  }
  ~FolderWatch() {
    if (fT.joinable()) { [[maybe_unused]] auto n = write(fStop[1], "x", 1); fT.join(); }
    for (int f : fStop) if (f >= 0) close(f);
  }

 private:
  std::function<void()> fF;
  int fStop[2] = {-1, -1};
  std::thread fT;
};

}  // namespace fn::os
