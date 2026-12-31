// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the keyboard for the keyboard piano, straight from the kernel on a thread of its own
// (keyboard/quick_keys.h): past the X server and the window. On other systems a program may not read the keyboard, and does not try.
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "keyboard/quick_keys.h"
#include "platform/quick_keys.h"

namespace {

constexpr const char* kDir = "/dev/input";

struct Keyboard { std::string name; int fd; };

bool hasLetters(int fd) {
  unsigned long k[KEY_MAX / (8 * sizeof(long)) + 1] = {};
  if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof k), k) < 0) return false;
  auto has = [&](int c) { return (k[c / (8 * sizeof(long))] >> (c % (8 * sizeof(long)))) & 1; };
  return has(KEY_A) && has(KEY_Z) && has(KEY_M);
}

void look(std::vector<Keyboard>& all) {
  for (int i = 0; i < 64; ++i) {
    const std::string name = std::string(kDir) + "/event" + std::to_string(i);
    bool there = false;
    for (auto& k : all) there |= k.name == name;
    if (there) continue;
    const int fd = open(name.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    if (hasLetters(fd)) all.push_back({name, fd}); else close(fd);
  }
}

void run() {
  sched_param p{};
  p.sched_priority = 10;  // under the sound's own threads
  pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
  const int news = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  inotify_add_watch(news, kDir, IN_CREATE | IN_ATTRIB);  // a keyboard that is plugged in (ATTRIB: it may be read now)
  std::vector<Keyboard> all;
  look(all);
  fn::ui::QuickKeys& q = fn::ui::quickKeys();
  for (;;) {
    std::vector<pollfd> f{{news, POLLIN, 0}};
    for (auto& k : all) f.push_back({k.fd, POLLIN, 0});
    if (poll(f.data(), f.size(), -1) < 0) continue;
    for (size_t i = f.size(); --i > 0;) {
      if (!f[i].revents) continue;
      input_event e[32];
      const ssize_t n = read(f[i].fd, e, sizeof e);
      if (n <= 0) { if (f[i].revents & (POLLHUP | POLLERR)) { close(f[i].fd); all.erase(all.begin() + (long)i - 1); } continue; }
      for (size_t j = 0; j < (size_t)n / sizeof *e; ++j) {
        if (e[j].type != EV_KEY || e[j].value > 1) continue;  // 2 = it repeats
        const bool down = e[j].value;
        static constexpr int mods[] = {KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTALT, KEY_RIGHTALT, KEY_LEFTMETA, KEY_RIGHTMETA};
        int m = 0;
        while (m < 8 && mods[m] != e[j].code) ++m;
        if (m < 8) q.mod(m, down); else q.key(fn::ui::QuickKeys::placeOfScan(e[j].code), down);
      }
    }
    if (f[0].revents) {
      char drop[4096];
      while (read(news, drop, sizeof drop) > 0) {}
      look(all);
    }
  }
}

}  // namespace

void fn::platform::readQuickKeys() {
  if (std::getenv("FORTUAN_OS_SETTINGS")) std::thread(run).detach();
}
