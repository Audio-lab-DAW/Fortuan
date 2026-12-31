// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include "ctl/phone_net.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

#include "ctl/osc.h"  // nearby()

#ifndef __EMSCRIPTEN__
#ifndef _WIN32
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#endif

namespace fn::ctl::web {

std::string sha1Base64(const std::string& s) {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  std::string m = s;
  m += (char)0x80;
  while (m.size() % 64 != 56) m += '\0';
  const uint64_t bits = (uint64_t)s.size() * 8;
  for (int i = 7; i >= 0; --i) m += (char)(bits >> (8 * i) & 255);
  auto rol = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
  for (size_t p = 0; p < m.size(); p += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) { const auto* b = (const uint8_t*)&m[p + (size_t)i * 4]; w[i] = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
      const uint32_t k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  std::array<uint8_t, 21> o{};
  for (int i = 0; i < 20; ++i) o[(size_t)i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
  static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string r;
  for (size_t i = 0; i < 21; i += 3) {
    const uint32_t v = (uint32_t)o[i] << 16 | (uint32_t)o[i + 1] << 8 | o[i + 2];
    for (int k = 3; k >= 0; --k) r += A[v >> (6 * k) & 63];
  }
  r.back() = '=';
  return r;
}

bool ownHost(const std::string& host) {
  std::string h = host.substr(0, host.find(':'));
  uint32_t ip = 0;
  return h == "localhost" || (osc::ipOf(h, ip) && osc::nearby(ip));
}

bool readFrames(std::string& buf, std::string& part, std::vector<Frame>& out) {
  constexpr size_t kMost = 65536;
  size_t at = 0;
  for (;;) {
    const size_t have = buf.size() - at;
    if (have < 2) break;
    const auto* b = (const uint8_t*)buf.data() + at;
    const bool end = b[0] & 0x80;
    const int op = b[0] & 15;
    size_t n = b[1] & 127, head = 2;
    if (!(b[1] & 0x80) || (b[0] & 0x70)) return false;
    if (n == 126) { if (have < 4) break; n = (size_t)b[2] << 8 | b[3]; head = 4; }
    else if (n == 127) return false;  // longer than anything the page says
    if (have < head + 4 + n) break;
    std::string d(buf, at + head + 4, n);
    for (size_t i = 0; i < n; ++i) d[i] = (char)((uint8_t)d[i] ^ b[head + (i & 3)]);
    at += head + 4 + n;
    if (op >= 8) { if (!end || n > 125) return false; out.push_back({op, std::move(d)}); continue; }
    if (part.size() + d.size() > kMost) return false;
    part += d;
    if (end) { out.push_back({op ? op : 1, std::move(part)}); part.clear(); }
  }
  buf.erase(0, at);
  return true;
}

std::string writeFrame(int op, const std::string& d) {
  std::string o(1, (char)(0x80 | op));
  if (d.size() < 126) o += (char)d.size();
  else if (d.size() < 65536) { o += (char)126; o += (char)(d.size() >> 8); o += (char)(d.size() & 255); }
  else { o += (char)127; for (int i = 7; i >= 0; --i) o += (char)((uint64_t)d.size() >> (8 * i) & 255); }
  return o + d;
}

#ifdef __EMSCRIPTEN__
struct Port::Line {};
Port::Port() = default;
Port::~Port() = default;
bool Port::open(int, std::string, std::function<void()>, std::string& err) { err = "A web page can't listen to the network."; return false; }
void Port::close() {}
bool Port::isOpen() const { return false; }
std::vector<Port::Event> Port::take() { return {}; }
bool Port::send(int, const std::string&, bool) { return false; }
size_t Port::waiting(int) const { return 0; }
void Port::hangUp(int) {}
#else

namespace {
#ifdef _WIN32
using Sock = SOCKET;
const Sock kNone = INVALID_SOCKET;
void shut(Sock s) { closesocket(s); }
bool later() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void nonBlocking(Sock s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
struct Net {
  WSADATA d;
  Net() { WSAStartup(MAKEWORD(2, 2), &d); }
  ~Net() { WSACleanup(); }
};
constexpr int kSend = 0;
#else
using Sock = int;
const Sock kNone = -1;
void shut(Sock s) { ::close(s); }
bool later() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
void nonBlocking(Sock s) { ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK); ::fcntl(s, F_SETFD, FD_CLOEXEC); }
struct Net {};
#ifdef MSG_NOSIGNAL
constexpr int kSend = MSG_NOSIGNAL;
#else
constexpr int kSend = 0;
#endif
#endif

std::string field(const std::string& head, const char* name) {  // a line of the request, "" = none
  const std::string want = std::string("\r\n") + name + ":";
  auto low = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
  auto it = std::search(head.begin(), head.end(), want.begin(), want.end(), [&](char a, char b) { return low(a) == low(b); });
  if (it == head.end()) return {};
  size_t a = (size_t)(it - head.begin()) + want.size(), e = head.find("\r\n", a);
  while (a < e && head[a] == ' ') ++a;
  while (e > a && head[e - 1] == ' ') --e;
  return head.substr(a, e - a);
}
}  // namespace

struct Port::Line {
  Net net;
  Sock sock = kNone;
  int port = 0;
  std::thread thread;
  std::function<void()> wake;
  std::string page;
  mutable std::mutex m;
  bool run = true, woken = false;
  struct Con { Sock s; uint32_t from; bool ws = false, ending = false; std::string in, part, out; std::chrono::steady_clock::time_point at; };
  std::map<int, Con> cons;
  std::vector<Event> events;
  int next = 0;

  void push(Con& c) {  // as much as the network takes now
    while (!c.out.empty()) {
      const auto n = ::send(c.s, c.out.data(), (int)std::min<size_t>(c.out.size(), 1 << 16), kSend);
      if (n > 0) { c.out.erase(0, (size_t)n); continue; }
      if (n < 0 && later()) return;
      c.out.clear();
      c.ending = true;
    }
  }
  void tell(Event e) {
    if (events.size() >= 4096) return;
    events.push_back(std::move(e));
    if (!woken) { woken = true; if (wake) wake(); }
  }
  static std::string answer(const char* state, const std::string& kind, const std::string& body) {
    return std::string("HTTP/1.1 ") + state + "\r\nContent-Type: " + kind + "\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
           "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data: blob:; connect-src 'self' ws:; manifest-src data:\r\n"
           "Connection: close\r\n\r\n" + body;
  }
  void request(int id, Con& c) {
    const size_t e = c.in.find("\r\n\r\n");
    if (e == std::string::npos) { if (c.in.size() > 8192) c.ending = true; return; }
    const std::string head = c.in.substr(0, e + 2);
    c.in.erase(0, e + 4);
    const std::string host = field(head, "Host");
    const std::string path = head.compare(0, 4, "GET ") == 0 ? head.substr(4, head.find(' ', 4) - 4) : "";
    if (!ownHost(host)) { c.out += answer("403 Forbidden", "text/plain", "Open address that Fortuan shows."); c.ending = true; }
    else if (path == "/ws") {
      const std::string key = field(head, "Sec-WebSocket-Key");
      if (key.empty() || field(head, "Origin") != "http://" + host) { c.out += answer("403 Forbidden", "text/plain", "Not from here."); c.ending = true; }
      else {
        c.out += "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + sha1Base64(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11") + "\r\n\r\n";
        c.ws = true;
        tell({Event::Opened, id, c.from, {}});
      }
    } else if (path == "/" || path.compare(0, 2, "/?") == 0) { c.out += answer("200 OK", "text/html; charset=utf-8", page); c.ending = true; }
    else { c.out += answer("404 Not Found", "text/plain", "Nothing here."); c.ending = true; }
    push(c);
  }
  void got(int id, Con& c) {
    if (!c.ws) request(id, c);
    if (!c.ws) return;
    std::vector<Frame> fs;
    if (!readFrames(c.in, c.part, fs)) { c.ending = true; c.out.clear(); return; }
    for (Frame& f : fs) {
      if (f.op == 8) { c.out += writeFrame(8, {}); push(c); c.ending = true; return; }
      if (f.op == 9) { c.out += writeFrame(10, f.data); push(c); }
      if (f.op == 1) tell({Event::Text, id, c.from, std::move(f.data)});
    }
  }

  void loop() {
    std::vector<char> buf(65536);
    for (;;) {
      fd_set r, w;
      FD_ZERO(&r);
      FD_ZERO(&w);
      FD_SET(sock, &r);
      Sock top = sock;
      bool more = false;
      {
        std::lock_guard<std::mutex> l(m);
        if (!run) return;
        for (auto& [id, c] : cons) {
          FD_SET(c.s, &r);
          if (!c.out.empty()) { FD_SET(c.s, &w); more = true; }
          top = std::max(top, c.s);
        }
      }
      timeval t{0, more ? 5000 : 250000};  // what a send() left behind is seen after this at the latest
      const int n = ::select((int)top + 1, &r, &w, nullptr, &t);
      std::lock_guard<std::mutex> l(m);
      if (!run) return;
      if (n > 0 && FD_ISSET(sock, &r)) {
        sockaddr_in a{};
        socklen_t len = sizeof a;
        const Sock s = ::accept(sock, (sockaddr*)&a, &len);
        if (s != kNone) {
          const uint32_t from = ntohl(a.sin_addr.s_addr);
#ifndef _WIN32
          const bool fits = s < FD_SETSIZE;
#else
          const bool fits = true;
#endif
          if (!fits || !osc::nearby(from) || cons.size() >= 24) shut(s);
          else {
            nonBlocking(s);
            int on = 1;
            ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on);
#ifdef SO_NOSIGPIPE
            ::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            Con c{};
            c.s = s;
            c.from = from;
            c.at = std::chrono::steady_clock::now();
            cons.emplace(++next, std::move(c));
          }
        }
      }
      for (auto it = cons.begin(); it != cons.end();) {
        Con& c = it->second;
        bool gone = false;
        if (n > 0 && FD_ISSET(c.s, &r)) {
          const auto k = ::recv(c.s, buf.data(), (int)buf.size(), 0);
          if (k > 0) { if (!c.ending) { c.in.append(buf.data(), (size_t)k); got(it->first, c); } }
          else if (k == 0 || !later()) gone = true;
        }
        push(c);
        if (!c.ws && std::chrono::steady_clock::now() - c.at > std::chrono::seconds(10)) gone = true;  // asks for nothing
        if (gone || (c.ending && c.out.empty())) {
          if (c.ws) tell({Event::Closed, it->first, c.from, {}});
          shut(c.s);
          it = cons.erase(it);
        } else ++it;
      }
    }
  }
};

Port::Port() = default;
Port::~Port() { close(); }
bool Port::isOpen() const { return fLine != nullptr; }

bool Port::open(int port, std::string page, std::function<void()> wake, std::string& err) {
  close();
  auto l = std::make_shared<Line>();
  l->wake = std::move(wake);
  l->page = std::move(page);
  l->port = port;
  l->sock = ::socket(AF_INET, SOCK_STREAM, 0);
  if (l->sock == kNone) { err = "This computer gave no network connection."; return false; }
#ifndef _WIN32
  int on = 1;  // open again right after a restart. Windows would let two programs share the port, so not there
  ::setsockopt(l->sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
  nonBlocking(l->sock);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (::bind(l->sock, (const sockaddr*)&a, sizeof a) != 0 || ::listen(l->sock, 8) != 0) {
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
  if (fLine->thread.joinable()) fLine->thread.join();  // a quarter of a second at most
  for (auto& [id, c] : fLine->cons) shut(c.s);
  shut(fLine->sock);
  fLine.reset();
}

std::vector<Port::Event> Port::take() {
  if (!fLine) return {};
  std::lock_guard<std::mutex> l(fLine->m);
  fLine->woken = false;
  return std::exchange(fLine->events, {});
}

bool Port::send(int id, const std::string& text, bool bytes) {
  if (!fLine) return false;
  std::lock_guard<std::mutex> l(fLine->m);
  const auto it = fLine->cons.find(id);
  if (it == fLine->cons.end() || it->second.ending) return false;
  if (it->second.out.size() > (8u << 20)) { it->second.out.clear(); it->second.ending = true; return false; }  // it takes nothing any more
  it->second.out += writeFrame(bytes ? 2 : 1, text);
  fLine->push(it->second);
  return true;
}
size_t Port::waiting(int id) const {
  if (!fLine) return 0;
  std::lock_guard<std::mutex> l(fLine->m);
  const auto it = fLine->cons.find(id);
  return it == fLine->cons.end() ? 0 : it->second.out.size();
}
void Port::hangUp(int id) {
  if (!fLine) return;
  std::lock_guard<std::mutex> l(fLine->m);
  if (const auto it = fLine->cons.find(id); it != fLine->cons.end()) it->second.ending = true;
}
#endif

}  // namespace fn::ctl::web
