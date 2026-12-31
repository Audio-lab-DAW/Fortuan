// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see connect.h.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <spawn.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
extern char** environ;
#endif

#include "ai/connect.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <random>
#include <thread>

#include "ai/limits.h"
#include "zip.h"

namespace fs = std::filesystem;

namespace fn::ai {

namespace {

std::string readAll(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), {});
}
bool writeAll(const fs::path& p, const std::string& s, bool own) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  const fs::path part = fs::path(p).concat(".part");
  { std::ofstream f(part, std::ios::binary | std::ios::trunc); if (!f) return false; }
  if (own) fs::permissions(part, fs::perms::owner_read | fs::perms::owner_write, ec);  // before anything secret goes in
  { std::ofstream f(part, std::ios::binary | std::ios::trunc); f << s; if (!f) return false; }
  fs::rename(part, p, ec);
  return !ec;
}

#if !defined(__EMSCRIPTEN__)
#ifdef _WIN32
using Sock = SOCKET;
const Sock kNone = INVALID_SOCKET;
void shut(Sock s) { closesocket(s); }
struct Net {
  Net() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
  ~Net() { WSACleanup(); }
};
#else
using Sock = int;
const Sock kNone = -1;
void shut(Sock s) { ::close(s); }
struct Net {};
#endif

void patienceOf(Sock s, int seconds) {
#ifdef _WIN32
  const DWORD t = (DWORD)seconds * 1000;
#else
  const timeval t{seconds, 0};
#endif
  ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof t);
  ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, sizeof t);
#ifdef SO_NOSIGPIPE
  const int one = 1;
  ::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}
bool sendLine(Sock s, std::string l) {
  l += '\n';
  for (size_t at = 0; at < l.size();) {
#ifdef MSG_NOSIGNAL
    const auto n = ::send(s, l.data() + at, l.size() - at, MSG_NOSIGNAL);
#else
    const auto n = ::send(s, l.data() + at, (int)(l.size() - at), 0);
#endif
    if (n <= 0) return false;
    at += (size_t)n;
  }
  return true;
}
bool readLine(Sock s, std::string& l) {
  char b[4096];
  l.clear();
  while (l.size() < (4u << 20)) {
    const auto n = ::recv(s, b, (int)sizeof b, 0);
    if (n <= 0) return false;
    l.append(b, (size_t)n);
    if (const size_t e = l.find('\n'); e != std::string::npos) { l.resize(e); return true; }
  }
  return false;
}
sockaddr_in here(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}
#endif

std::string newToken() {
  std::random_device r;  // the system's own randomness on every platform we build for
  static const char* x = "0123456789abcdef";
  std::string t;
  for (int i = 0; i < 8; ++i)
    for (uint32_t v = r(), k = 0; k < 8; ++k, v >>= 4) t += x[v & 15];
  return t;
}

}  // namespace

// ---------------------------------------------------------------- the app's end

struct Link::State {
#if !defined(__EMSCRIPTEN__)
  Net net;
  Sock sock = kNone;
#endif
  int port = 0;
  std::string token;
  std::thread thread;
  std::mutex m;
  std::condition_variable cv;
  bool quit = false, pending = false, have = false;  // one call at a time: it runs, or its answer waits to be fetched
  std::string answer;
};

Link::Link(std::string folder, Run run, Post post) : fFolder(std::move(folder)), fRun(std::move(run)), fPost(std::move(post)) {}
Link::~Link() { close(); }

#if defined(__EMSCRIPTEN__)
bool Link::open() { return false; }
void Link::close() {}
#else

bool Link::open() {
  close();
  auto s = std::make_shared<State>();
  s->sock = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s->sock == kNone) return false;
#ifndef _WIN32
  ::fcntl(s->sock, F_SETFD, FD_CLOEXEC);
#endif
  sockaddr_in a = here(0);
  socklen_t n = sizeof a;
  if (::bind(s->sock, (sockaddr*)&a, sizeof a) != 0 || ::listen(s->sock, 4) != 0 || ::getsockname(s->sock, (sockaddr*)&a, &n) != 0) {
    shut(s->sock);
    return false;
  }
  s->port = ntohs(a.sin_port);
  s->token = newToken();
  Json j = Json::object();
  j.set("port", s->port).set("token", s->token);
  if (!writeAll(fs::u8path(fFolder) / "link.json", j.dump(), true)) { shut(s->sock); return false; }
  s->thread = std::thread([s = s.get(), w = std::weak_ptr<State>(s), run = fRun, post = fPost, wait = &patience] {
    for (;;) {
      const Sock c = ::accept(s->sock, nullptr, nullptr);
      { std::lock_guard<std::mutex> l(s->m); if (s->quit) { if (c != kNone) shut(c); return; } }
      if (c == kNone) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); continue; }
      patienceOf(c, 5);
      std::string line;
      Json q;
      if (readLine(c, line)) q = Json::parse(line);
      if (q.get("token") != s->token) { shut(c); continue; }  // not ours: not a word
      const std::string name = q.get("name");
      const Json* in = q.find("input");
      std::string text;
      bool ok = true;
      std::unique_lock<std::mutex> l(s->m);
      if (name != "get_result") {
        if (s->pending) { text = "Fortuan is still working on the last request. Call get_result."; ok = false; }
        else {
          s->pending = true;
          s->have = false;
          l.unlock();
          post([w, run, name, input = in ? *in : Json::object()] {
            const std::shared_ptr<State> s = w.lock();
            if (!s) return;
            run(name, input, [w](std::string out) {
              const std::shared_ptr<State> s = w.lock();
              if (!s) return;
              std::lock_guard<std::mutex> l(s->m);
              s->answer = std::move(out);
              s->have = true;
              s->pending = false;
              s->cv.notify_all();
            });
          });
          l.lock();
        }
      } else if (!s->pending && !s->have) { text = "Nothing is waiting."; ok = false; }
      if (ok) {
        if (s->cv.wait_for(l, std::chrono::duration<double>(*wait), [s] { return s->have || s->quit; }) && s->have) {
          text = std::move(s->answer);
          s->have = false;
        } else text = "Fortuan is still working on it (listening to a song takes a while). Call get_result to fetch the answer.";
      }
      l.unlock();
      Json r = Json::object();
      r.set("ok", ok).set("text", text);
      sendLine(c, r.dump());
      shut(c);
    }
  });
  fS = std::move(s);
  return true;
}

void Link::close() {
  if (!fS) return;
  { std::lock_guard<std::mutex> l(fS->m); fS->quit = true; }
  fS->cv.notify_all();
  // one connection to ourselves wakes accept()
  if (const Sock c = ::socket(AF_INET, SOCK_STREAM, 0); c != kNone) {
    const sockaddr_in a = here(fS->port);
    ::connect(c, (const sockaddr*)&a, sizeof a);
    shut(c);
  }
  if (fS->thread.joinable()) fS->thread.join();
  shut(fS->sock);
  fS.reset();
  std::error_code ec;
  fs::remove(fs::u8path(fFolder) / "link.json", ec);
}
#endif

bool linkAsk(const std::string& folder, const std::string& name, const Json& input, std::string& text, bool& ok) {
#if defined(__EMSCRIPTEN__)
  return false;
#else
  const Json j = Json::parse(readAll(fs::u8path(folder) / "link.json"));
  const int port = (int)j.getNum("port");
  if (port <= 0) return false;
  [[maybe_unused]] Net net;
  const Sock s = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s == kNone) return false;
  const sockaddr_in a = here(port);
  if (::connect(s, (const sockaddr*)&a, sizeof a) != 0) { shut(s); return false; }
  patienceOf(s, 58);
  Json q = Json::object();
  q.set("token", j.get("token")).set("name", name).set("input", input);
  std::string line;
  if (!sendLine(s, q.dump()) || !readLine(s, line)) { shut(s); return false; }
  shut(s);
  const Json r = Json::parse(line);
  text = r.get("text");
  const Json* k = r.find("ok");
  ok = k && k->boolean();
  return true;
#endif
}

// ---------------------------------------------------------------- the program Claude starts (MCP over stdin/stdout)

std::string mcpReply(const std::string& line, const std::string& folder,
                     const std::function<bool(const std::string&, const Json&, std::string&)>& call) {
  bool good = false;
  const Json q = Json::parse(line, &good);
  const Json* id = good ? q.find("id") : nullptr;
  if (!id) return "";  // a notification, or noise
  const std::string method = q.get("method");
  const Json* p = q.find("params");
  Json out = Json::object(), res = Json::object();
  out.set("jsonrpc", "2.0").set("id", *id);
  const Json list = Json::parse(readAll(fs::u8path(folder) / "tools.json"));
  if (method == "initialize") {
    const std::string v = p ? p->get("protocolVersion") : "";
    Json caps = Json::object(), info = Json::object();
    caps.set("tools", Json::object());
    info.set("name", "fortuan").set("version", "1");
    res.set("protocolVersion", v.empty() ? "2025-06-18" : v).set("capabilities", caps).set("serverInfo", info);
    if (!list.get("instructions").empty()) res.set("instructions", list.get("instructions"));
  } else if (method == "ping") {
  } else if (method == "tools/list") {
    const Json* t = list.find("tools");
    res.set("tools", t ? *t : Json::array());
  } else if (method == "tools/call") {
    const Json* in = p ? p->find("arguments") : nullptr;
    std::string text;
    const bool ok = call(p ? p->get("name") : "", in ? *in : Json::object(), text);
    Json c = Json::array(), t = Json::object();
    t.set("type", "text").set("text", text);
    c.push(t);
    res.set("content", c).set("isError", !ok);
  } else {
    Json e = Json::object();
    e.set("code", -32601).set("message", "unknown method");
    out.set("error", e);
    return out.dump();
  }
  out.set("result", res);
  return out.dump();
}

namespace {
// opens Fortuan on its own: it must not hold Claude's pipes, and it goes on when Claude closes this program
void startApp() {
  const std::string me = ownProgram();
  if (me.empty()) return;
#if defined(_WIN32)
  std::wstring w = L"\"" + fs::u8path(me).wstring() + L"\"";
  STARTUPINFOW si = {};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi = {};
  if (CreateProcessW(nullptr, w.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
#elif !defined(__EMSCRIPTEN__)
  std::vector<std::string> args{me};
#if defined(__APPLE__)
  if (const size_t at = me.rfind(".app/Contents/MacOS/"); at != std::string::npos) args = {"/usr/bin/open", "-g", me.substr(0, at + 4)};
#endif
  std::vector<char*> av;
  for (auto& a : args) av.push_back(a.data());
  av.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  for (int i = 0; i < 3; ++i) posix_spawn_file_actions_addopen(&fa, i, "/dev/null", i ? O_WRONLY : O_RDONLY, 0);
  pid_t pid = 0;
  posix_spawn(&pid, av[0], &fa, nullptr, av.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
#endif
}
}  // namespace

bool mcpChild(int argc, const char* const* argv, int& code) {
  if (argc < 3 || std::string(argv[1]) != "--mcp") return false;
  const std::string folder = argv[2];
  code = 0;
  auto call = [&folder](const std::string& name, const Json& in, std::string& text) {
    bool ok = false;
    if (linkAsk(folder, name, in, text, ok)) return ok;
    std::error_code ec;
    if (!fs::exists(fs::u8path(folder) / "tools.json", ec)) { text = "Open Fortuan and press Connect Claude first."; return false; }
    startApp();
    for (int i = 0; i < 90; ++i) {  // it may take a while to open
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      if (linkAsk(folder, name, in, text, ok)) return ok;
    }
    text = "Fortuan did not answer. Open it, then ask again. (If it is open: Help > Connect Claude.)";
    return false;
  };
#if defined(_WIN32)
  // a program with windows has no console: the pipes Claude gave are read and written as they are
  const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), outH = GetStdHandle(STD_OUTPUT_HANDLE);
  std::string buf;
  char b[4096];
  DWORD n = 0;
  while (ReadFile(in, b, sizeof b, &n, nullptr) && n) {
    buf.append(b, n);
    for (size_t e; (e = buf.find('\n')) != std::string::npos; buf.erase(0, e + 1)) {
      std::string r = mcpReply(buf.substr(0, e), folder, call);
      if (r.empty()) continue;
      r += '\n';
      DWORD w = 0;
      if (!WriteFile(outH, r.data(), (DWORD)r.size(), &w, nullptr)) return true;
    }
  }
#else
  std::string line;
  while (std::getline(std::cin, line)) {
    const std::string r = mcpReply(line, folder, call);
    if (!r.empty()) std::cout << r << "\n" << std::flush;
  }
#endif
  return true;
}

// ---------------------------------------------------------------- setting Claude up

bool writeToolList(const std::string& folder, const std::string& instructions, const Json& tools) {
  Json all = tools, j = Json::object(), t = Json::object(), schema = Json::object();
  schema.set("type", "object").set("properties", Json::object());
  t.set("name", "get_result").set("description", "Fetch the answer of a call that said Fortuan is still working.").set("inputSchema", schema);
  all.push(t);
  j.set("instructions", instructions).set("tools", all);
  return writeAll(fs::u8path(folder) / "tools.json", j.dump(), false);
}

bool writeExtension(const std::string& path, const std::string& folder, const std::string& program, const std::string& version) {
  // Claude's desktop app brings its own Node: this only passes the pipes on to Fortuan, which does the work. It reads where
  // Fortuan is from a file the app rewrites at every start, so a moved or updated app needs no new extension.
  static const char* kShim =
      "const { spawn } = require('child_process');\n"
      "const fs = require('fs'), path = require('path');\n"
      "const folder = process.env.FORTUAN_FOLDER;\n"
      "let app = process.env.FORTUAN_APP;\n"
      "try { const p = fs.readFileSync(path.join(folder, 'program.txt'), 'utf8').trim(); if (fs.existsSync(p)) app = p; } catch (e) {}\n"
      "const child = spawn(app, ['--mcp', folder], { stdio: ['pipe', 'pipe', 'ignore'], windowsHide: true });\n"
      "process.stdin.pipe(child.stdin);\n"
      "child.stdout.pipe(process.stdout);\n"
      "child.on('error', (e) => { process.stderr.write(String(e)); process.exit(1); });\n"
      "child.on('exit', (code) => process.exit(code === null ? 1 : code));\n";
  int a = 1, b = 0, c = 0;
  std::sscanf(version.c_str(), "%d.%d.%d", &a, &b, &c);
  Json m = Json::object(), author = Json::object(), server = Json::object(), mcp = Json::object(), env = Json::object(), args = Json::array(), comp = Json::object(), pf = Json::array();
  author.set("name", "Fortuan");
  env.set("FORTUAN_FOLDER", folder).set("FORTUAN_APP", program);
  args.push(Json("${__dirname}/server/index.js"));
  mcp.set("command", "node").set("args", args).set("env", env);
  server.set("type", "node").set("entry_point", "server/index.js").set("mcp_config", mcp);
  pf.push(Json("darwin"));
  pf.push(Json("win32"));
  comp.set("platforms", pf);
  m.set("manifest_version", "0.3").set("name", "fortuan").set("display_name", "Fortuan")
      .set("version", std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c))
      .set("description", "Lets Claude work on the song that is open in Fortuan.")
      .set("author", author).set("server", server).set("tools_generated", Json(true)).set("compatibility", comp);
  fm::zip::Writer z;
  if (!z.add("manifest.json", m.dump(), true) || !z.add("server/index.js", kShim, true)) return false;
  z.finish();
  return writeAll(fs::u8path(path), z.bytes(), false);
}

std::string claudeCodeProgram() {
  std::vector<fs::path> at;
#if defined(_WIN32)
  if (const wchar_t* h = _wgetenv(L"USERPROFILE")) at.push_back(fs::path(h) / ".local" / "bin" / "claude.exe");
#else
  if (const char* h = std::getenv("HOME")) {
    at.push_back(fs::path(h) / ".local" / "bin" / "claude");
    at.push_back(fs::path(h) / ".claude" / "local" / "claude");
  }
  at.push_back("/opt/homebrew/bin/claude");
  at.push_back("/usr/local/bin/claude");
  at.push_back("/usr/bin/claude");
#endif
  std::error_code ec;
  for (const fs::path& p : at)
    if (fs::is_regular_file(p, ec)) { auto u = p.u8string(); return std::string(u.begin(), u.end()); }
  return "";
}

std::vector<std::string> claudeCodeAdd(const std::string& claude, const std::string& program, const std::string& folder) {
  return {claude, "mcp", "add", "--scope", "user", "fortuan", "--", program, "--mcp", folder};
}
std::vector<std::string> claudeCodeRemove(const std::string& claude) { return {claude, "mcp", "remove", "--scope", "user", "fortuan"}; }

}  // namespace fn::ai
