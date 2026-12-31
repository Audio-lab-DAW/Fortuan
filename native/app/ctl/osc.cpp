// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: OSC messages and the network port (see osc.h).
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include "ctl/osc.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>

namespace fn::ctl::osc {

namespace {
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void put32(std::string& s, uint32_t v) { for (int i = 3; i >= 0; --i) s += (char)(v >> (8 * i) & 255); }
bool readText(const uint8_t* b, size_t n, size_t& i, std::string& out) {
  const size_t a = i;
  while (i < n && b[i]) ++i;
  if (i >= n) return false;
  out.assign((const char*)b + a, i - a);
  i = (i + 4) & ~(size_t)3;
  return i <= n;
}
void putText(std::string& s, const std::string& t) {
  s.append(t.c_str());  // up to a zero, as the format has it
  do s += '\0'; while (s.size() % 4);
}
void parseInto(const uint8_t* b, size_t n, std::vector<Msg>& out, int depth) {
  if (n < 4 || depth > 4 || out.size() >= 1024) return;
  if (n >= 16 && std::memcmp(b, "#bundle", 8) == 0) {
    for (size_t i = 16; i + 4 <= n;) {
      const uint32_t len = be32(b + i);
      i += 4;
      if (len > n - i) return;
      parseInto(b + i, len, out, depth + 1);
      i += len;
    }
    return;
  }
  size_t i = 0;
  Msg m;
  if (!readText(b, n, i, m.addr) || m.addr.empty() || m.addr[0] != '/') return;
  std::string tags;
  if (i < n && b[i] == ',' && !readText(b, n, i, tags)) return;
  for (size_t k = 1; k < tags.size(); ++k) {
    Arg a;
    const char t = tags[k];
    if (t == 'f' || t == 'i') {
      if (i + 4 > n) return;
      const uint32_t v = be32(b + i);
      i += 4;
      if (t == 'i') a.num = (int32_t)v;
      else { float f; std::memcpy(&f, &v, 4); a.num = f; }
    } else if (t == 'd' || t == 'h' || t == 't') {
      if (i + 8 > n) return;
      const uint64_t v = (uint64_t)be32(b + i) << 32 | be32(b + i + 4);
      i += 8;
      if (t == 'd') std::memcpy(&a.num, &v, 8);
      else a.num = (double)(int64_t)v;
    } else if (t == 's' || t == 'S') {
      a.isText = true;
      if (!readText(b, n, i, a.text)) return;
    } else if (t == 'T') a.num = 1;
    else if (t == 'F' || t == 'N') a.num = 0;
    else return;  // a kind nothing here uses (blobs, arrays)
    if (!std::isfinite(a.num)) return;
    m.args.push_back(std::move(a));
  }
  out.push_back(std::move(m));
}
}  // namespace

std::vector<Msg> parse(const uint8_t* b, size_t n) {
  std::vector<Msg> out;
  parseInto(b, n, out, 0);
  return out;
}

std::string write(const Msg& m) {
  std::string s, tags = ",";
  putText(s, m.addr);
  for (auto& a : m.args) tags += a.isText ? 's' : 'f';
  putText(s, tags);
  for (auto& a : m.args) {
    if (a.isText) { putText(s, a.text); continue; }
    const float f = (float)a.num;
    uint32_t v;
    std::memcpy(&v, &f, 4);
    put32(s, v);
  }
  return s;
}

std::vector<std::string> bundles(const std::vector<Msg>& ms) {
  std::vector<std::string> out;
  std::string cur;
  for (auto& m : ms) {
    const std::string one = write(m);
    if (!cur.empty() && cur.size() + one.size() + 4 > 1200) { out.push_back(std::move(cur)); cur.clear(); }
    if (cur.empty()) {
      cur.assign("#bundle\0", 8);
      put32(cur, 0);
      put32(cur, 1);  // "at once"
    }
    put32(cur, (uint32_t)one.size());
    cur += one;
  }
  if (!cur.empty()) out.push_back(std::move(cur));
  return out;
}

std::string ipText(uint32_t ip) {
  char b[20];
  std::snprintf(b, sizeof b, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
  return b;
}
bool ipOf(const std::string& t, uint32_t& ip) {
  unsigned a, b, c, d;
  char more;
  if (std::sscanf(t.c_str(), "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &more) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
  ip = a << 24 | b << 16 | c << 8 | d;
  return true;
}
bool nearby(uint32_t ip) {
  return ip >> 24 == 127 || ip >> 24 == 10 || ip >> 20 == (172u << 4 | 1) || ip >> 16 == (192u << 8 | 168) || ip >> 16 == (169u << 8 | 254);
}

#ifdef __EMSCRIPTEN__
struct Port::Line {};
Port::Port() = default;
Port::~Port() = default;
bool Port::open(int, std::function<void()>, std::string& err) { err = "A web page can't listen to the network."; return false; }
void Port::close() {}
bool Port::isOpen() const { return false; }
void Port::allow(const std::set<uint32_t>&) {}
bool Port::send(uint32_t, int, const std::string&) { return false; }
std::vector<Port::Packet> Port::take(std::set<uint32_t>&) { return {}; }
std::string ownAddress() { return {}; }
#else

namespace {
#ifdef _WIN32
using Sock = SOCKET;
const Sock kNone = INVALID_SOCKET;
void shut(Sock s) { closesocket(s); }
struct Net {
  WSADATA d;
  Net() { WSAStartup(MAKEWORD(2, 2), &d); }
  ~Net() { WSACleanup(); }
};
#else
using Sock = int;
const Sock kNone = -1;
void shut(Sock s) { ::close(s); }
struct Net {};
#endif
sockaddr_in place(uint32_t ip, int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(ip);
  return a;
}
}  // namespace

struct Port::Line {
  Net net;
  Sock sock = kNone;
  int port = 0;
  std::thread thread;
  std::function<void()> wake;
  std::mutex m;
  bool run = true, woken = false;
  std::set<uint32_t> allowed, strangers, told;  // told: who knocked before (nobody can wake the app by knocking on)
  std::vector<Packet> in;

  void loop() {
    std::vector<char> buf(65536);
    for (;;) {
      sockaddr_in a{};
      socklen_t len = sizeof a;
      const auto n = ::recvfrom(sock, buf.data(), (int)buf.size(), 0, (sockaddr*)&a, &len);
      const uint32_t from = ntohl(a.sin_addr.s_addr);
      {
        std::lock_guard<std::mutex> l(m);
        if (!run) return;
        if (n > 0 && nearby(from)) {
          bool news = false;
          if (allowed.count(from)) {
            if (in.size() < 1024) { in.push_back({from, std::string(buf.data(), (size_t)n)}); news = true; }
          } else if (told.size() < 64 && told.insert(from).second) {
            news = strangers.insert(from).second;
          }
          if (news && !woken) { woken = true; if (wake) wake(); }
        }
      }
      if (n < 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));  // the wait ran out, or Windows says that a device is gone
    }
  }
};

Port::Port() = default;
Port::~Port() { close(); }
bool Port::isOpen() const { return fLine != nullptr; }

bool Port::open(int port, std::function<void()> wake, std::string& err) {
  close();
  auto l = std::make_shared<Line>();
  l->wake = std::move(wake);
  l->port = port;
  l->sock = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (l->sock == kNone) { err = "This computer gave no network connection."; return false; }
#ifdef _WIN32
  DWORD wait = 2000;
#else
  timeval wait{2, 0};
#endif
  ::setsockopt(l->sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&wait, sizeof wait);
  const sockaddr_in a = place(INADDR_ANY, port);
  if (::bind(l->sock, (const sockaddr*)&a, sizeof a) != 0) {
    shut(l->sock);
    err = "Another program uses port " + std::to_string(port) + ". Choose another number.";
    return false;
  }
  l->thread = std::thread([l = l.get()] { l->loop(); });
  fLine = std::move(l);
  return true;
}

void Port::close() {
  if (!fLine) return;
  { std::lock_guard<std::mutex> l(fLine->m); fLine->run = false; }
  const sockaddr_in a = place(INADDR_LOOPBACK, fLine->port);
  ::sendto(fLine->sock, "", 0, 0, (const sockaddr*)&a, sizeof a);  // the thread wakes up and sees that it is over
  if (fLine->thread.joinable()) fLine->thread.join();
  shut(fLine->sock);
  fLine.reset();
}

void Port::allow(const std::set<uint32_t>& ips) {
  if (!fLine) return;
  std::lock_guard<std::mutex> l(fLine->m);
  fLine->allowed = ips;
  fLine->told.clear();
}

bool Port::send(uint32_t ip, int port, const std::string& p) {
  if (!fLine || !nearby(ip) || port < 1 || port > 65535) return false;
  const sockaddr_in a = place(ip, port);
#ifdef _WIN32
  return ::sendto(fLine->sock, p.data(), (int)p.size(), 0, (const sockaddr*)&a, sizeof a) == (int)p.size();
#else
  return ::sendto(fLine->sock, p.data(), p.size(), MSG_DONTWAIT, (const sockaddr*)&a, sizeof a) == (ssize_t)p.size();
#endif
}

std::vector<Port::Packet> Port::take(std::set<uint32_t>& strangers) {
  if (!fLine) return {};
  std::lock_guard<std::mutex> l(fLine->m);
  fLine->woken = false;
  strangers = std::move(fLine->strangers);
  fLine->strangers.clear();
  return std::exchange(fLine->in, {});
}

// the address this computer would send from: nothing is sent for it
std::string ownAddress() {
  [[maybe_unused]] Net net;
  const Sock s = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (s == kNone) return {};
  std::string r;
  uint32_t any = 0;
  ipOf("10.255.255.254", any);
  sockaddr_in to = place(any, 9), me{};
  socklen_t n = sizeof me;
  if (::connect(s, (const sockaddr*)&to, sizeof to) == 0 && ::getsockname(s, (sockaddr*)&me, &n) == 0)
    if (const uint32_t ip = ntohl(me.sin_addr.s_addr); ip >> 24 != 127 && ip) r = ipText(ip);
  shut(s);
  return r;
}
#endif

}  // namespace fn::ctl::osc
