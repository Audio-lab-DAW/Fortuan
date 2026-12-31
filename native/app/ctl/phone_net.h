// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the phone's way in (ctl/phone.h): a very small web server that gives one page and then talks to it over a
// WebSocket. A thread waits for the network; what came in is taken on the UI thread. It is heard only from this computer (a phone on
// the cable comes in that way) and from addresses of a home or studio network, and only by the page it gave itself: a web site that
// is open in a browser can't talk to it.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fn::ctl::web {

std::string sha1Base64(const std::string& s);  // what a WebSocket answers to its key
bool ownHost(const std::string& host);         // "192.168.1.20:4210", "localhost:4210": numbers or this computer, never a name of the internet

// takes whole frames out of `buf`. false = broken, too long or not masked: hang up
struct Frame { int op = 1; std::string data; };  // 1 text, 2 bytes, 8 end, 9 ping, 10 pong
bool readFrames(std::string& buf, std::string& part, std::vector<Frame>& out);
std::string writeFrame(int op, const std::string& data);

class Port {
 public:
  Port();
  ~Port();
  // page: what "/" gives. wake: from the port's thread, once until take()
  bool open(int port, std::string page, std::function<void()> wake, std::string& err);
  void close();
  bool isOpen() const;
  struct Event { enum Kind { Opened, Text, Closed } kind; int id; uint32_t from; std::string text; };
  std::vector<Event> take();
  bool send(int id, const std::string& text, bool bytes = false);  // false = gone
  size_t waiting(int id) const;                                     // bytes the phone has not taken yet: a picture can wait
  void hangUp(int id);

 private:
  struct Line;
  std::shared_ptr<Line> fLine;
};

}  // namespace fn::ctl::web
