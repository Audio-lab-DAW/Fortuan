// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 15): HTTP through WinHTTP and API keys in the Windows Credential Manager
// (targets "Fortuan Native Assistant/<account>"). Called from worker threads.
#include "ai/net.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>

namespace fn::ai {
namespace {

std::wstring wide(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

struct H {
  HINTERNET h = nullptr;
  ~H() { if (h) WinHttpCloseHandle(h); }
};

struct Req {
  H ses, con, req;  // closed in the reverse order
  std::wstring headers;
};
// Session, connection and request for r, not sent yet. flags: WINHTTP_FLAG_ASYNC or 0.
bool open(const HttpRequest& r, DWORD flags, Req& q, std::string& err) {
  std::wstring url = wide(r.url);
  URL_COMPONENTS u{};
  u.dwStructSize = sizeof(u);
  wchar_t host[256] = {}, path[4096] = {};
  u.lpszHostName = host; u.dwHostNameLength = 256;
  u.lpszUrlPath = path; u.dwUrlPathLength = 4096;
  wchar_t extra[4096] = {};
  u.lpszExtraInfo = extra; u.dwExtraInfoLength = 4096;
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) { err = "bad address"; return false; }
  q.ses.h = WinHttpOpen(L"Fortuan Native", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, flags);
  if (!q.ses.h) { err = "network not available"; return false; }
  int to = (int)(r.timeoutS * 1000);
  WinHttpSetTimeouts(q.ses.h, to, to, to, to);
  q.con.h = WinHttpConnect(q.ses.h, host, u.nPort, 0);
  if (!q.con.h) { err = "could not connect"; return false; }
  std::wstring obj = std::wstring(path) + extra;
  q.req.h = WinHttpOpenRequest(q.con.h, wide(r.method).c_str(), obj.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                               u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (!q.req.h) { err = "could not open the request"; return false; }
  if (!r.allowCookies) {
    DWORD disabled = WINHTTP_DISABLE_COOKIES;
    if (!WinHttpSetOption(q.req.h, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))) {
      err = "could not turn off cookies";
      return false;
    }
  }
  DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
  WinHttpSetOption(q.req.h, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
  for (auto& h : r.headers) q.headers += wide(h.first) + L": " + wide(h.second) + L"\r\n";
  return true;
}

DWORD statusOf(HINTERNET req) {
  DWORD status = 0, sz = sizeof(status);
  WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                      WINHTTP_NO_HEADER_INDEX);
  return status;
}
int64_t lengthOf(HINTERNET req) {
  wchar_t lenBuf[32] = {};
  DWORD lsz = sizeof(lenBuf);
  if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lsz, WINHTTP_NO_HEADER_INDEX))
    return _wtoi64(lenBuf);
  return -1;
}

// Opens the request and sends it; returns the status (0 = failed, err set). sink(bytes, n, total) gets the body.
int run(const HttpRequest& r, const std::function<bool(const char*, size_t, int64_t)>& sink, std::string& err,
        std::vector<std::pair<std::string, std::string>>* headers = nullptr) {
  Req q;
  if (!open(r, 0, q, err)) return 0;
  H& req = q.req;
  if (!WinHttpSendRequest(req.h, q.headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : q.headers.c_str(), (DWORD)-1L,
                          r.body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)r.body.data(), (DWORD)r.body.size(),
                          (DWORD)r.body.size(), 0) ||
      !WinHttpReceiveResponse(req.h, nullptr)) {
    err = "no answer (" + std::to_string(GetLastError()) + ")";
    return 0;
  }
  const DWORD status = statusOf(req.h);
  if (headers) {  // "Name: value" lines after the status line
    DWORD n = 0;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &n, WINHTTP_NO_HEADER_INDEX);
    std::wstring raw(n / sizeof(wchar_t) + 1, 0);
    if (n && WinHttpQueryHeaders(req.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &n, WINHTTP_NO_HEADER_INDEX)) {
      std::string t;
      for (wchar_t c : raw) if (c) t += (char)c;  // header text is plain ASCII
      for (size_t i = 0; i < t.size();) {
        const size_t e = (std::min)(t.find("\r\n", i), t.size()), c = t.find(": ", i);
        if (c != std::string::npos && c < e) headers->push_back({t.substr(i, c - i), t.substr(c + 2, e - c - 2)});
        i = e + 2;
      }
    }
  }
  const int64_t total = lengthOf(req.h);
  std::vector<char> b(1 << 16);
  for (;;) {
    DWORD got = 0;
    if (!WinHttpReadData(req.h, b.data(), (DWORD)b.size(), &got)) { err = "the download broke off"; return 0; }
    if (!got) break;
    if (!sink(b.data(), got, total)) { err = "could not write"; return 0; }
  }
  return (int)status;
}

// ---- a download can be ended at any moment, also while nothing arrives: it runs asynchronous, and this thread waits for
// each step in slices of 0.1 s. (A synchronous request must not be closed from another thread.)
struct Events {
  HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr), closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::atomic<DWORD> error{0}, got{0};
  ~Events() { CloseHandle(done); CloseHandle(closed); }
};
void CALLBACK onStatus(HINTERNET, DWORD_PTR ctx, DWORD code, LPVOID info, DWORD len) {
  if (!ctx) return;
  Events& e = *(Events*)ctx;
  if (code == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE || code == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE) SetEvent(e.done);
  else if (code == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) { e.got = len; SetEvent(e.done); }
  else if (code == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) { e.error = ((WINHTTP_ASYNC_RESULT*)info)->dwError ? ((WINHTTP_ASYNC_RESULT*)info)->dwError : 1; SetEvent(e.done); }
  else if (code == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) SetEvent(e.closed);
}
// Closes the request and waits until WinHTTP has let go of the buffer and the events.
struct Ending {
  H& req;
  Events& e;
  ~Ending() {
    if (!req.h) return;
    WinHttpCloseHandle(req.h);
    req.h = nullptr;
    WaitForSingleObject(e.closed, INFINITE);
  }
};

int fetch(const HttpRequest& r, const std::function<bool(const char*, size_t, int64_t)>& sink, const std::function<bool()>& halted,
          std::string& err) {
  Events e;
  std::vector<char> b(1 << 16);
  Req q;
  if (!open(r, WINHTTP_FLAG_ASYNC, q, err)) return 0;
  DWORD_PTR ctx = (DWORD_PTR)&e;
  if (!WinHttpSetOption(q.req.h, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof(ctx)) ||
      WinHttpSetStatusCallback(q.req.h, onStatus, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) ==
          WINHTTP_INVALID_STATUS_CALLBACK) {
    err = "network not available";
    return 0;
  }
  Ending ending{q.req, e};
  auto step = [&](BOOL started) {
    if (!started) { e.error = GetLastError(); return false; }
    while (WaitForSingleObject(e.done, 100) == WAIT_TIMEOUT)
      if (halted()) return false;
    return !e.error && !halted();
  };
  auto failed = [&](const char* what) { err = halted() ? std::string("stopped") : what + std::to_string(e.error.load()) + ")"; return 0; };
  if (!step(WinHttpSendRequest(q.req.h, q.headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : q.headers.c_str(), (DWORD)-1L,
                               WINHTTP_NO_REQUEST_DATA, 0, 0, ctx)) ||
      !step(WinHttpReceiveResponse(q.req.h, nullptr)))
    return failed("no answer (");
  const DWORD status = statusOf(q.req.h);
  const int64_t total = lengthOf(q.req.h);
  for (;;) {
    e.got = 0;
    if (!step(WinHttpReadData(q.req.h, b.data(), (DWORD)b.size(), nullptr))) return failed("the download broke off (");
    if (!e.got) break;
    if (!sink(b.data(), e.got, total)) { err = halted() ? "stopped" : "could not write"; return 0; }
  }
  return (int)status;
}

class WinHttp : public Http {
 public:
  HttpResponse send(const HttpRequest& r) override {
    HttpResponse out;
    out.status = run(r, [&](const char* p, size_t n, int64_t) { out.body.append(p, n); return !stop; }, out.err, &out.headers);
    return out;
  }
  HttpResponse download(const std::string& url, const std::string& path,
                        const std::function<void(int64_t, int64_t)>& progress, const std::atomic<bool>* cancel) override {
    HttpResponse out;
    auto halted = [&] { return stop || (cancel && *cancel); };
    if (halted()) { out.err = "stopped"; return out; }
    const std::string part = path + ".part";
    FILE* f = _wfopen(wide(part).c_str(), L"wb");
    if (!f) { out.err = "could not write " + part; return out; }
    int64_t got = 0;
    HttpRequest r;
    r.url = url;
    r.timeoutS = 30;  // of silence, not of the whole download
    out.status = fetch(r, [&](const char* p, size_t n, int64_t total) {
      got += (int64_t)n;
      if (progress) progress(got, total);
      return !halted() && std::fwrite(p, 1, n, f) == n;
    }, halted, out.err);
    if (std::fclose(f) != 0 && out.status) { out.status = 0; out.err = "could not write"; }
    std::error_code ec;
    if (out.status / 100 == 2) {
      std::filesystem::rename(std::filesystem::u8path(part), std::filesystem::u8path(path), ec);
      if (ec) { out.status = 0; out.err = ec.message(); }
    } else {
      std::filesystem::remove(std::filesystem::u8path(part), ec);
    }
    return out;
  }
};

class WinKeys : public KeyStore {
 public:
  std::string where() const override { return "Windows Credential Manager"; }
  static std::wstring target(const std::string& a) { return wide("Fortuan Native Assistant/" + a); }
  std::string get(const std::string& a) override {
    PCREDENTIALW c = nullptr;
    if (!CredReadW(target(a).c_str(), CRED_TYPE_GENERIC, 0, &c)) return {};
    std::string s((const char*)c->CredentialBlob, c->CredentialBlobSize);
    CredFree(c);
    return s;
  }
  bool set(const std::string& a, const std::string& s) override {
    std::wstring t = target(a), user = wide(a);
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = t.data();
    c.CredentialBlobSize = (DWORD)s.size();
    c.CredentialBlob = (LPBYTE)s.data();
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.UserName = user.data();
    return CredWriteW(&c, 0) != FALSE;
  }
  bool remove(const std::string& a) override { return CredDeleteW(target(a).c_str(), CRED_TYPE_GENERIC, 0) != FALSE; }
};

}  // namespace

std::unique_ptr<Http> makePlatformHttp() { return testHttp ? testHttp() : std::make_unique<WinHttp>(); }
std::unique_ptr<KeyStore> makePlatformKeyStore() { return std::make_unique<WinKeys>(); }

}  // namespace fn::ai
