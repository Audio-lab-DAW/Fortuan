// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: OSC (Open Sound Control 1.0), the messages and the network port. What they do: ctl/osc_remote.h.
// A port listens in a thread that only waits for the network. What a device sends that nobody allowed is thrown away there: the
// app gets its address, never its messages.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fn::ctl::osc {

struct Arg {
  double num = 0;
  std::string text;
  bool isText = false;
};
struct Msg {
  std::string addr;
  std::vector<Arg> args;
  Msg() = default;
  explicit Msg(std::string a) : addr(std::move(a)) {}
  Msg(std::string a, double v) : addr(std::move(a)), args{{v, {}, false}} {}
  Msg(std::string a, const std::string& t) : addr(std::move(a)), args{{0, t, true}} {}
};

// the messages of a packet, bundles opened. A broken packet gives the ones before the fault; numbers that are none (NaN) are left out
std::vector<Msg> parse(const uint8_t* b, size_t n);
std::string write(const Msg& m);                               // numbers go out as floats
std::vector<std::string> bundles(const std::vector<Msg>& ms);  // packets that fit through any network

std::string ipText(uint32_t ip);                    // "192.168.1.20"
bool ipOf(const std::string& text, uint32_t& ip);   // numbers only
bool nearby(uint32_t ip);                           // an address of a home or studio network, or this computer; never the internet
std::string ownAddress();                           // of this computer in its network, "" = none

class Port {
 public:
  Port();
  ~Port();
  // wake: from the port's thread, once until take() (an empty one is fine)
  bool open(int port, std::function<void()> wake, std::string& err);
  void close();
  bool isOpen() const;
  void allow(const std::set<uint32_t>& ips);        // only these are heard
  bool send(uint32_t ip, int port, const std::string& packet);
  struct Packet { uint32_t from = 0; std::string bytes; };
  // what came in since the last call, and who else knocked (each one once, until the next allow())
  std::vector<Packet> take(std::set<uint32_t>& strangers);

 private:
  struct Line;
  std::shared_ptr<Line> fLine;
};

}  // namespace fn::ctl::osc
