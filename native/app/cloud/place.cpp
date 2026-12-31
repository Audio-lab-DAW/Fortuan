// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: folders and WebDAV servers as places for songs (place.h).
#include "cloud/place.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>

#include "frame/json.h"

namespace fn::cloud {
namespace fs = std::filesystem;
using frame::Json;
namespace {
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
const char* const kName = "Fortuan Cloud";

std::string low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

// ---------------------------------------------------------------- a folder
class Folder : public Place {
 public:
  explicit Folder(std::string root) : fRoot(u8(root)) {}
  Answer list(const std::string& dir, std::vector<Item>& out) override {
    if (Answer a = there(); !a) return a;
    std::error_code ec;
    const fs::path d = at(dir);
    if (!fs::exists(d, ec)) return {};
    for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code e2;
      if (!it->is_regular_file(e2)) continue;
      const auto size = it->file_size(e2);
      const auto time = it->last_write_time(e2);
      if (e2) continue;
      out.push_back({str(it->path().filename()), std::to_string(size) + "." + std::to_string((long long)time.time_since_epoch().count())});
    }
    if (ec) return {Answer::Failed, "Folder can't be read"};
    return {};
  }
  Answer get(const std::string& name, std::string& data) override {
    if (Answer a = there(); !a) return a;
    std::error_code ec;
    if (!fs::exists(at(name), ec)) return {Answer::Missing, "Not in folder yet"};
    std::ifstream f(at(name), std::ios::binary);
    data.assign(std::istreambuf_iterator<char>(f), {});
    if (!f && !f.eof()) return {Answer::Failed, "Folder can't be read"};
    return {};
  }
  Answer put(const std::string& name, const std::string& data) override {
    if (Answer a = there(); !a) return a;
    std::error_code ec;
    const fs::path to = at(name);
    fs::create_directories(to.parent_path(), ec);
    static std::atomic<unsigned> n{std::random_device{}()};
    const fs::path part = to.parent_path() / (".~" + std::to_string(++n) + ".tmp");  // whole or not at all; sync programs leave such names alone
    bool ok;
    {
      std::ofstream f(part, std::ios::binary | std::ios::trunc);
      f.write(data.data(), (std::streamsize)data.size());
      f.close();
      ok = !f.fail();
    }
    if (ok) { ec.clear(); fs::rename(part, to, ec); }
    if (ok && !ec) return {};
    std::error_code e2;
    fs::remove(part, e2);
    const auto room = fs::space(fRoot, e2);
    if (!e2 && room.available < data.size() + 4096) return {Answer::Full, "Disk is full"};
    return {Answer::Failed, "Folder can't be written"};
  }
  Answer remove(const std::string& name) override {
    if (name.empty()) return {Answer::Failed, ""};
    if (Answer a = there(); !a) return a;
    std::error_code ec;
    fs::remove_all(at(name), ec);
    return ec ? Answer{Answer::Failed, "Folder can't be written"} : Answer{};
  }

 private:
  // the picked folder itself is never made: a drive that is not plugged in must not become a folder on this disk
  Answer there() const {
    std::error_code ec;
    if (fs::is_directory(fRoot, ec) || (fs::is_directory(fRoot.parent_path(), ec) && fs::create_directory(fRoot, ec))) return {};
    return {Answer::Offline, "Folder isn't there"};
  }
  fs::path at(const std::string& name) const { return name.empty() ? fRoot : fRoot / u8(name); }
  fs::path fRoot;
};

// ---------------------------------------------------------------- WebDAV
Answer meaning(const ai::HttpResponse& r) {
  if (r.status / 100 == 2) return {};
  switch (r.status) {
    case 0: return {Answer::Offline, "No connection"};
    case 401: case 403: return {Answer::Refused, "Sign in again"};
    case 404: case 409: case 410: return {Answer::Missing, "Not there yet"};
    case 413: return {Answer::Failed, "Server refuses files of 8 MB"};
    case 507: return {Answer::Full, "Your cloud is full"};
    case 423: case 429: case 502: case 503: case 504: return {Answer::Offline, "Server is busy"};
    default: return {Answer::Failed, "Server answered " + std::to_string(r.status)};
  }
}

class Dav : public Place {
 public:
  Dav(std::unique_ptr<ai::Http> h, const Login& l) : fHttp(std::move(h)), fL(l) {}
  void stop() override { if (fHttp) fHttp->stop = true; }
  Answer list(const std::string& dir, std::vector<Item>& out) override {
    const ai::HttpResponse r = ask("PROPFIND", dir + "/",
        "<?xml version=\"1.0\"?><d:propfind xmlns:d=\"DAV:\"><d:prop><d:getetag/><d:getcontentlength/><d:getlastmodified/><d:resourcetype/></d:prop></d:propfind>",
        {{"Depth", "1"}, {"Content-Type", "application/xml; charset=utf-8"}});
    if (r.status == 404) return {};
    if (Answer a = meaning(r); !a) return a;
    return readListing(r.body, out) ? Answer{} : Answer{Answer::Failed, "This address is no cloud folder"};
  }
  Answer get(const std::string& name, std::string& data) override {
    ai::HttpResponse r = ask("GET", name, "", {{"Cache-Control", "no-cache"}});
    data = std::move(r.body);
    return meaning(r);
  }
  Answer put(const std::string& name, const std::string& data) override {
    ai::HttpResponse r = ask("PUT", name, data, {{"Content-Type", "application/octet-stream"}});
    if (r.status == 404 || r.status == 409 || r.status == 403) {  // its folder is not there: make each one on the way
      const int was = r.status;
      if (Answer a = folders(name); !a) return was == 403 ? meaning(r) : a;
      r = ask("PUT", name, data, {{"Content-Type", "application/octet-stream"}});
    }
    return meaning(r);
  }
  Answer remove(const std::string& name) override {
    if (name.empty()) return {Answer::Failed, ""};
    const ai::HttpResponse r = ask("DELETE", name);
    return r.status == 404 ? Answer{} : meaning(r);
  }

 private:
  Answer folders(const std::string& name) {
    std::vector<std::string> need = {""};
    for (size_t i = 0; (i = name.find('/', i)) != std::string::npos; ++i) need.push_back(name.substr(0, i));
    for (const std::string& dir : need) {
      const ai::HttpResponse r = ask("MKCOL", dir.empty() ? "" : dir + "/");
      if (r.status != 405 && r.status != 301) if (Answer a = meaning(r); !a) return a;  // 405, 301: it is there
    }
    return {};
  }
  ai::HttpResponse ask(const std::string& method, const std::string& name, const std::string& body = "", std::vector<std::pair<std::string, std::string>> headers = {}) {
    if (!fHttp) return {0, "", "no network", {}};
    ai::HttpRequest r;
    r.method = method;
    r.url = fL.url + "/" + urlPart(kName) + "/" + name;
    r.body = body;
    r.headers = std::move(headers);
    r.headers.push_back({"Authorization", "Basic " + base64(fL.user + ":" + fL.key)});
    r.timeoutS = body.size() > 100000 ? 300 : 30;
    return fHttp->send(r);
  }
  std::unique_ptr<ai::Http> fHttp;
  Login fL;
};

std::string unescape(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
      o += (char)std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else o += s[i];
  }
  return o;
}

// the text between <x:tag ...> and </x:tag>, whatever the server calls the namespace; from: where to look, set behind it
bool between(const std::string& s, const std::string& tag, size_t& from, std::string& out) {
  for (size_t i = from; (i = s.find('<', i)) != std::string::npos; ++i) {
    const size_t e = s.find('>', i);
    if (e == std::string::npos) return false;
    if (s[i + 1] == '/' || s[i + 1] == '?' || s[i + 1] == '!') continue;
    size_t n = i + 1;
    while (n < e && !std::isspace((unsigned char)s[n]) && s[n] != '/') ++n;
    const std::string full = s.substr(i + 1, n - i - 1);
    const size_t colon = full.find(':');
    if (low(colon == std::string::npos ? full : full.substr(colon + 1)) != tag) continue;
    if (s[e - 1] == '/') { out.clear(); from = e + 1; return true; }
    const size_t c = s.find("</" + full, e);
    if (c == std::string::npos) return false;
    out = s.substr(e + 1, c - e - 1);
    from = c + full.size() + 3;
    return true;
  }
  return false;
}
}  // namespace

std::string cloudFolder(const std::string& folder) {
  const fs::path p = u8(folder);
  const fs::path last = p.filename().empty() ? p.parent_path() : p;
  std::error_code ec;
  return last.filename() == kName || fs::exists(last / "fortuan.json", ec) ? str(last) : str(last / kName);
}
std::unique_ptr<Place> folderPlace(const std::string& folder) { return std::make_unique<Folder>(cloudFolder(folder)); }
std::unique_ptr<Place> plainPlace(const std::string& folder) { return std::make_unique<Folder>(folder); }
std::unique_ptr<Place> davPlace(std::unique_ptr<ai::Http> http, const Login& l) { return std::make_unique<Dav>(std::move(http), l); }

std::string base64(const std::string& s) {
  static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  for (size_t i = 0; i < s.size(); i += 3) {
    unsigned v = 0;
    for (size_t k = 0; k < 3; ++k) v = v << 8 | (i + k < s.size() ? (unsigned char)s[i + k] : 0);
    for (size_t k = 0; k < 4; ++k) o += i + k <= s.size() ? A[v >> (18 - 6 * k) & 63] : '=';
  }
  return o;
}

std::string urlPart(const std::string& s) {
  static const char* H = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : s)
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
    else { o += '%'; o += H[c >> 4]; o += H[c & 15]; }
  return o;
}

bool readListing(const std::string& xml, std::vector<Item>& out) {
  size_t at = 0;
  std::string all, r;
  if (!between(xml, "multistatus", at, all)) return false;
  for (size_t i = 0; between(all, "response", i, r);) {
    auto field = [&](const char* tag) { size_t k = 0; std::string v; between(r, tag, k, v); return v; };
    size_t k = 0;
    std::string kind, inner;
    if (between(r, "resourcetype", k, kind)) { size_t q = 0; if (between(kind, "collection", q, inner)) continue; }
    std::string href = unescape(field("href"));
    if (href.empty() || href.back() == '/') continue;
    if (const size_t s = href.rfind('/'); s != std::string::npos) href.erase(0, s + 1);
    out.push_back({href, field("getetag") + "." + field("getcontentlength") + "." + field("getlastmodified")});
  }
  return true;
}

// ---------------------------------------------------------------- addresses
bool atHome(const std::string& host0) {
  const std::string h = low(host0);
  if (h == "localhost" || h == "[::1]" || (h.find('.') == std::string::npos && h.find(':') == std::string::npos)) return true;
  for (const char* e : {".local", ".lan", ".home.arpa", ".internal"}) if (const std::string s = e; h.size() > s.size() && h.compare(h.size() - s.size(), s.size(), s) == 0) return true;
  int a[4] = {-1, -1, -1, -1}, n = 0;
  for (size_t i = 0; i <= h.size() && n < 4; ++n) {
    size_t e = h.find('.', i);
    if (e == std::string::npos) e = h.size();
    const std::string p = h.substr(i, e - i);
    if (p.empty() || p.size() > 3 || p.find_first_not_of("0123456789") != std::string::npos) return false;
    a[n] = std::atoi(p.c_str());
    if (a[n] > 255) return false;
    i = e + 1;
    if (e == h.size() && n < 3) return false;
    if (n == 3 && e != h.size()) return false;
  }
  return a[0] == 127 || a[0] == 10 || (a[0] == 192 && a[1] == 168) || (a[0] == 172 && a[1] >= 16 && a[1] < 32) || (a[0] == 169 && a[1] == 254) ||
         (a[0] == 100 && a[1] >= 64 && a[1] < 128);  // the last one: a private network over the internet such as Tailscale
}

std::string cleanAddress(const std::string& typed, std::string& err, int port) {
  std::string s = typed;
  while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(0, 1);
  while (!s.empty() && (std::isspace((unsigned char)s.back()) || s.back() == '/')) s.pop_back();
  std::string scheme;
  if (const size_t p = s.find("://"); p != std::string::npos) { scheme = low(s.substr(0, p)); s.erase(0, p + 3); }
  const size_t slash = s.find('/');
  std::string host = low(s.substr(0, slash)), path = slash == std::string::npos ? "" : s.substr(slash), own;
  if (host.empty() || (!scheme.empty() && scheme != "http" && scheme != "https") || host.find('@') != std::string::npos ||
      s.find_first_of(" \"<>\\?#\t\r\n") != std::string::npos) {
    err = "Type an address such as cloud.example.com";
    return "";
  }
  const size_t colon = host.back() == ']' ? std::string::npos : host.rfind(':');
  if (colon != std::string::npos) { own = host.substr(colon); host.erase(colon); }
  const bool home = atHome(host);
  if (scheme.empty()) scheme = home ? "http" : "https";
  if (scheme == "http" && !home) { err = "Only https keeps your password safe"; return ""; }
  if (own.empty() && port && home) own = ":" + std::to_string(port);
  return scheme + "://" + host + own + path;
}

// ---------------------------------------------------------------- signing in
Answer nextcloudLogin(ai::Http& http, const std::string& address, const std::function<void(const std::string&)>& openUrl,
                      const std::atomic<bool>& cancel, Login& out, double pollS) {
  ai::HttpRequest q;
  q.method = "POST";
  q.url = address + "/index.php/login/v2";
  q.timeoutS = 20;
  q.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
  q.body = "a=1";  // some servers refuse a POST without one
  const ai::HttpResponse r = http.send(q);
  if (!r.status) return {Answer::Offline, "No connection"};
  const Json j = Json::parse(r.body);
  const Json* poll = j.find("poll");
  std::string page = j.get("login"), token = poll ? poll->get("token") : "", end = poll ? poll->get("endpoint") : "", err;
  if (r.status / 100 != 2 || page.empty() || token.empty() || end.empty()) return {Answer::Failed, "No Nextcloud at this address"};
  if (cleanAddress(page.substr(0, page.find('?')), err).empty() || cleanAddress(end, err).empty()) return {Answer::Failed, err};
  openUrl(page);
  q.url = end;
  q.body = "token=" + urlPart(token);
  for (double t = 0; t < 600; t += pollS) {
    for (double w = 0; w < pollS; w += 0.05) {
      if (cancel || http.stop) return {Answer::Failed, ""};
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    const ai::HttpResponse a = http.send(q);
    if (a.status / 100 != 2) continue;  // 404: not yet
    const Json got = Json::parse(a.body);
    const std::string server = cleanAddress(got.get("server", address), err);
    out.user = got.get("loginName");
    out.key = got.get("appPassword");
    if (server.empty() || out.user.empty() || out.key.empty()) return {Answer::Failed, err.empty() ? "Nextcloud's answer can't be read" : err};
    // the folder has the user's id in it, which is not always the name one signs in with
    ai::HttpRequest me;
    me.url = server + "/ocs/v2.php/cloud/user?format=json";
    me.timeoutS = 20;
    me.headers = {{"OCS-APIRequest", "true"}, {"Accept", "application/json"}, {"Authorization", "Basic " + base64(out.user + ":" + out.key)}};
    std::string id = out.user;
    const Json u = Json::parse(http.send(me).body);
    if (const Json* o = u.find("ocs")) if (const Json* d = o->find("data")) id = d->get("id", id);
    out.url = server + "/remote.php/dav/files/" + urlPart(id);
    return {};
  }
  return {Answer::Failed, "Nobody signed in"};
}

Answer ownServerJoin(ai::Http& http, const std::string& address, const std::string& code, const std::string& computer, Login& out) {
  ai::HttpRequest q;
  q.method = "POST";
  q.url = address + "/join";
  q.timeoutS = 20;
  q.headers = {{"Content-Type", "application/json"}};
  std::string plain;
  for (char c : code) if (std::isalnum((unsigned char)c)) plain += (char)std::toupper((unsigned char)c);
  q.body = Json::object().set("code", Json(plain)).set("name", Json(computer)).dump();
  const ai::HttpResponse r = http.send(q);
  if (!r.status) return {Answer::Offline, "No answer from that address"};
  const Json j = Json::parse(r.body);
  if (r.status == 403) return {Answer::Refused, "Code is wrong or too old"};
  if (r.status == 429) return {Answer::Refused, "Too many tries. Ask for a new code"};
  out = {address + "/files", j.get("user"), j.get("key")};
  if (r.status / 100 != 2 || out.user.empty() || out.key.empty()) return {Answer::Failed, "No Fortuan server at this address"};
  return {};
}

Answer ownServerCode(ai::Http& http, const Login& l, std::string& code) {
  ai::HttpRequest q;
  q.method = "POST";
  q.url = l.url.substr(0, l.url.rfind('/')) + "/code";
  q.timeoutS = 20;
  q.body = "{}";
  q.headers = {{"Content-Type", "application/json"}, {"Authorization", "Basic " + base64(l.user + ":" + l.key)}};
  const ai::HttpResponse r = http.send(q);
  code = Json::parse(r.body).get("code");
  if (Answer a = meaning(r); !a) return a;
  return code.empty() ? Answer{Answer::Failed, "No code came"} : Answer{};
}

}  // namespace fn::cloud
