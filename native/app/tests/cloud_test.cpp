// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: songs in the user's own cloud (cloud/): the rules between two computers without windows, a folder and a
// made-up WebDAV server, signing in, and the whole app with a second computer beside it.
//   fortuan_native_cloud_test --out DIR [--dav URL USER KEY]      (exit 0 = every check passed)
// --dav: the same rules on a real server, over the network
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "cloud/cloud.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "rest/rest_util.h"
#include "zip.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::cloud;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
std::string str(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string readAll(const std::string& p) { std::string s; frame::readFile(p, &s); return s; }
void writeAll(const std::string& p, const std::string& s) {
  fs::create_directories(u8(p).parent_path());
  std::ofstream f(u8(p), std::ios::binary | std::ios::trunc);
  f << s;
  f.close();
  static int later = 0;  // two writes within one tick of the disk's clock are two states all the same
  fs::last_write_time(u8(p), fs::file_time_type::clock::now() + std::chrono::seconds(++later));
}
size_t filesIn(const fs::path& d) { size_t n = 0; std::error_code ec; for (auto& e : fs::recursive_directory_iterator(d, ec)) n += e.is_regular_file(); return n; }

// a song file as a .421 is: small parts and recordings
std::string songOf(const std::string& text, const std::vector<std::pair<std::string, std::string>>& audio) {
  fm::zip::Writer w;
  w.add("song.json", text, true);
  for (auto& [n, d] : audio) w.add("audio/" + n, d, false);
  w.finish();
  return w.bytes();
}
std::string noise(size_t n, unsigned seed) {
  std::string s(n, 0);
  for (char& c : s) { seed = seed * 1664525u + 1013904223u; c = (char)(seed >> 24); }
  return s;
}

// ---- a cloud on the network: WebDAV in memory, Nextcloud's sign-in, Fortuan's own server
struct Server {
  std::mutex m;
  std::map<std::string, std::string> files;
  std::map<std::string, int> tag;
  std::set<std::string> dirs = {"/remote.php/dav/files/ann%20id", "/files"};
  int status = 0;  // an answer for everything; -1 = no connection
  int puts = 0, gets = 0, polls = 0;
  int64_t in = 0;
  std::string user = "ann@example.com", key = "secret", noAuth;
} gS;
struct FakeHttp : ai::Http {
  ai::HttpResponse send(const ai::HttpRequest& r) override {
    std::lock_guard<std::mutex> l(gS.m);
    if (gS.status < 0) return {0, "", "no route", {}};
    if (gS.status) return {gS.status, "", "", {}};
    const std::string base = "https://cloud.test";
    if (r.url.rfind(base, 0) != 0) return {0, "", "not here", {}};
    std::string p = r.url.substr(base.size());
    if (p == "/index.php/login/v2") return {200, R"({"poll":{"token":"tok+1","endpoint":"https://cloud.test/poll"},"login":"https://cloud.test/login/flow?x=1"})", "", {}};
    if (p == "/poll") {
      if (r.body != "token=tok%2B1") return {400, "", "", {}};
      return ++gS.polls < 3 ? ai::HttpResponse{404, "[]", "", {}} : ai::HttpResponse{200, R"({"server":"https://cloud.test","loginName":"ann@example.com","appPassword":"secret"})", "", {}};
    }
    if (p == "/join") return r.body.find("\"ABCD2345\"") != std::string::npos ? ai::HttpResponse{200, R"({"user":"ann@example.com","key":"secret"})", "", {}} : ai::HttpResponse{403, "", "", {}};
    std::string auth;
    for (auto& [k, v] : r.headers) if (k == "Authorization") auth = v;
    if (auth != "Basic " + base64(gS.user + ":" + gS.key)) { gS.noAuth = p; return {401, "", "", {}}; }
    if (p == "/code") return {200, R"({"code":"WXYZ-6789"})", "", {}};
    if (p.rfind("/ocs/v2.php/cloud/user", 0) == 0) return {200, R"({"ocs":{"data":{"id":"ann id"}}})", "", {}};
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    const std::string up = p.substr(0, p.rfind('/'));
    if (r.method == "MKCOL") {
      if (gS.dirs.count(p)) return {405, "", "", {}};
      if (!gS.dirs.count(up)) return {409, "", "", {}};
      gS.dirs.insert(p);
      return {201, "", "", {}};
    }
    if (r.method == "PUT") {
      if (!gS.dirs.count(up)) return {gS.files.size() % 2 ? 404 : 409, "", "", {}};  // servers differ
      gS.files[p] = r.body; ++gS.tag[p]; ++gS.puts; gS.in += (int64_t)r.body.size();
      return {201, "", "", {}};
    }
    if (r.method == "GET") { ++gS.gets; auto i = gS.files.find(p); return i == gS.files.end() ? ai::HttpResponse{404, "", "", {}} : ai::HttpResponse{200, i->second, "", {}}; }
    if (r.method == "DELETE") {
      size_t n = gS.files.erase(p) + gS.dirs.erase(p);
      for (auto i = gS.files.begin(); i != gS.files.end();) if (i->first.rfind(p + "/", 0) == 0) { i = gS.files.erase(i); ++n; } else ++i;
      return {n ? 204 : 404, "", "", {}};
    }
    if (r.method == "PROPFIND") {
      if (!gS.dirs.count(p)) return {404, "", "", {}};
      std::string x = "<?xml version=\"1.0\"?>\n<d:multistatus xmlns:d=\"DAV:\" xmlns:oc=\"http://owncloud.org/ns\">";
      x += "<d:response><d:href>" + p + "/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop></d:propstat></d:response>";
      for (auto& [f, d] : gS.files)
        if (f.substr(0, f.rfind('/')) == p)
          x += "<d:response><d:href>" + f + "</d:href><d:propstat><d:prop><d:resourcetype/><d:getetag>&quot;" + std::to_string(gS.tag[f]) + "&quot;</d:getetag><d:getcontentlength>" + std::to_string(d.size()) + "</d:getcontentlength></d:prop></d:propstat></d:response>";
      return {207, x + "</d:multistatus>", "", {}};
    }
    return {405, "", "", {}};
  }
};
void net(int s) { std::lock_guard<std::mutex> l(gS.m); gS.status = s; }

struct SharedKeys : ai::KeyStore {
  static std::map<std::string, std::string>& all() { static std::map<std::string, std::string> m; return m; }
  static std::mutex& mu() { static std::mutex m; return m; }
  std::string where() const override { return "test"; }
  std::string get(const std::string& a) override { std::lock_guard<std::mutex> l(mu()); return all()[a]; }
  bool set(const std::string& a, const std::string& s) override { std::lock_guard<std::mutex> l(mu()); all()[a] = s; return true; }
  bool remove(const std::string& a) override { std::lock_guard<std::mutex> l(mu()); return all().erase(a) > 0; }
};

// one computer without windows
struct Computer {
  std::string dir;
  std::unique_ptr<Keeper> k;
  std::function<std::shared_ptr<Place>()> place;
  Computer(const std::string& d, const std::string& name, std::function<std::shared_ptr<Place>()> p) : dir(d), place(std::move(p)) {
    fs::create_directories(u8(dir));
    k = std::make_unique<Keeper>(dir + "/cloud.json");
    k->setComputer(name);
    k->use(place(), "x");
  }
  void restart(const std::string& name) { k = std::make_unique<Keeper>(dir + "/cloud.json"); k->setComputer(name); k->use(place(), "x"); }
  // spelled as the program spells it (Windows puts its own stroke before the name)
  std::string path(const std::string& n) const { return str(u8(dir + "/Songs") / u8(n + ".421")); }
  void save(const std::string& n, const std::string& bytes) { writeAll(path(n), bytes); k->saved(path(n)); }
  Report look(std::set<std::string> busy = {}, bool send = true) {
    Keeper::Rules r;
    r.busy = std::move(busy);
    r.send = send;
    Report got = k->sync(r);
    for (auto& a : got.arrivals) { Settled s; if (!k->settle(a, nullptr, s)) got.answer = {Answer::Failed, "not settled"}; }
    return got;
  }
  std::vector<std::string> songs() const {
    std::vector<std::string> v;
    for (auto& e : fs::directory_iterator(u8(dir + "/Songs"))) v.push_back(str(e.path().filename()));
    std::sort(v.begin(), v.end());
    return v;
  }
};

void rules(const std::string& out, const std::string& what, std::function<std::shared_ptr<Place>()> place, std::function<void(bool)> cut) {
  std::printf("---- %s\n", what.c_str());
  const std::string a1 = noise(300000, 1), a2 = noise(20 << 20, 2), a3 = noise(150000, 3);
  Computer A(out + "/a", "MacBook", place), B(out + "/b", "Studio PC", place);
  const std::string v1 = songOf("{\"v\":1}", {{"1", a1}, {"2", a2}});
  A.save("Night bus", v1);
  check(A.k->sign(A.path("Night bus")) == Sign::Waiting, "a saved song waits until it is sent");
  Report r = A.look();
  check(r.answer && r.sent == 1 && A.k->sign(A.path("Night bus")) == Sign::InPlace, "then it is in its place " + r.answer.err);
  check(A.look().sent == 0, "and is not sent again");
  B.look();
  auto list = B.k->songs();
  check(list.size() == 1 && list[0].name == "Night bus" && list[0].path.empty() && list[0].on == "MacBook", "the other computer lists it, with who saved it");
  std::string got;
  Answer f = B.k->fetch(list.empty() ? "" : list[0].song, B.dir + "/Songs", got);
  check(f && got == B.path("Night bus") && readAll(got) == v1, "and gets exactly the same file " + f.err);

  // there and back
  const std::string v2 = songOf("{\"v\":2}", {{"1", a1}, {"2", a2}, {"3", a3}});
  B.save("Night bus", v2);
  B.look();
  r = A.look();
  check(r.arrivals.size() == 1 && readAll(A.path("Night bus")) == v2, "a change comes by itself");
  check(A.k->sign(A.path("Night bus")) == Sign::InPlace && A.look().sent == 0 && B.look().sent == 0, "and goes in no circle");
  const std::string v3 = songOf("{\"v\":3}", {{"1", a1}, {"3", a3}});
  A.save("Night bus", v3);
  A.look();
  r = B.look({B.path("Night bus")});
  check(r.arrivals.empty() && B.k->sign(B.path("Night bus")) == Sign::Newer && readAll(B.path("Night bus")) == v2, "a song that is being worked on is left alone");
  B.look();
  check(readAll(B.path("Night bus")) == v3, "and follows when it is free");

  // changed on both
  const std::string mine = songOf("{\"v\":\"b\"}", {{"1", a1}, {"3", a3}}), theirs = songOf("{\"v\":\"a\"}", {{"1", a1}, {"3", a3}});
  A.save("Night bus", theirs);
  A.look();
  B.save("Night bus", mine);
  r = B.look();
  check(r.arrivals.size() == 1 && r.arrivals[0].kind == Arrival::Both, "changed on both: both are kept");
  check(readAll(B.path("Night bus")) == theirs && readAll(B.path("Night bus (Studio PC)")) == mine, "the first keeps the name, the second stands beside it");
  A.look();
  check(A.k->songs().size() == 2, "the other computer sees both");
  check(A.look().sent + B.look().sent == 0 && A.songs().size() == 1 && B.songs().size() == 2, "and nothing more comes of it");

  // no connection
  if (cut) {
    cut(true);
    const std::string late = songOf("{\"v\":5}", {{"1", a1}, {"3", a3}});
    A.save("Night bus", late);
    r = A.look();
    check(r.answer.kind == Answer::Offline && A.k->sign(A.path("Night bus")) == Sign::Waiting && A.k->unsent(), "no connection: it waits");
    A.restart("MacBook");
    check(A.k->unsent(), "a restart does not forget that");
    cut(false);
    check(A.look().sent == 1 && !A.k->unsent(), "and it goes out later");
    B.look();
    check(readAll(B.path("Night bus")) == late, "to the other computer");
  }

  // both sent at the same moment: neither saw the other
  {
    Computer C(out + "/c", "Old laptop", place);
    C.look();
    std::string id;
    for (auto& s : C.k->songs()) if (s.name == "Night bus") id = s.song;
    std::string p;
    C.k->fetch(id, C.dir + "/Songs", p);
    struct Late : Place {  // lists what was there before
      std::shared_ptr<Place> p;
      std::vector<Item> old;
      Answer list(const std::string&, std::vector<Item>& o) override { o = old; return {}; }
      Answer get(const std::string& n, std::string& d) override { return p->get(n, d); }
      Answer put(const std::string& n, const std::string& d) override { return p->put(n, d); }
      Answer remove(const std::string& n) override { return p->remove(n); }
    };
    auto late = std::make_shared<Late>();
    late->p = place();
    late->p->list("songs", late->old);
    const std::string x = songOf("{\"v\":\"x\"}", {{"1", a1}}), y = songOf("{\"v\":\"y\"}", {{"1", a1}});
    A.save("Night bus", x);
    A.look();
    C.k->use(late, "x");
    writeAll(C.path("Night bus"), y);
    C.k->saved(C.path("Night bus"));
    C.look();
    C.k->use(place(), "x");
    for (int i = 0; i < 2; ++i) { B.look(); A.look(); C.look(); }
    check(readAll(A.path("Night bus")) == x && readAll(B.path("Night bus")) == x && readAll(C.path("Night bus")) == x, "sent at the same moment: the earlier one is the song everywhere");
    check(readAll(C.path("Night bus (Old laptop)")) == y, "the later one is kept beside it where it was made");
    size_t n = 0;
    for (auto& s : A.k->songs()) n += s.name == "Night bus (Old laptop)";
    check(n == 1, "and is one song in the list");
  }

  // renamed on the disk, taken out
  fs::rename(u8(B.path("Night bus")), u8(B.path("Day bus")));
  B.k->saved(B.path("Day bus"));
  r = B.look();
  check(r.sent == 0, "a renamed file is still the same song");
  std::string id;
  for (auto& s : A.k->songs()) if (s.path == A.path("Night bus")) id = s.song;
  check((bool)A.k->takeOut(id), "a song is taken out of the cloud");
  B.look();
  check(fs::exists(u8(A.path("Night bus"))) && fs::exists(u8(B.path("Day bus"))) && B.k->sign(B.path("Day bus")) == Sign::None, "the files stay on both computers");
  check(!A.k->saved(A.path("Night bus")), "and it does not go back by itself");
  bool there = false;
  for (auto& s : B.k->songs()) there |= s.song == id;
  check(!there, "it is gone from the list");
}

struct TestHost : Host {
  std::string dir, clip, folder, opened;
  bool quitted = false;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void openFolderDialog(std::function<void(std::string)> done) override { done(folder); }
  bool openUrl(const std::string& u) override { opened = u; return true; }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override { quitted = true; }
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

template <class F>
ui::View* findIn(ui::View* v, F&& f) {
  if (v->hidden()) return nullptr;
  if (f(v)) return v;
  for (auto& k : v->children()) if (ui::View* r = findIn(k.get(), f)) return r;
  return nullptr;
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "cloud-out";
  Login real;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
    if (std::string(argv[i]) == "--dav" && i + 3 < argc) real = {argv[i + 1], argv[i + 2], argv[i + 3]};
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  out = str(fs::absolute(u8(out)));
  fs::remove_all(u8(out));
  fs::create_directories(u8(out));

  if (!real.url.empty()) {
    rules(out + "/real", "a real server", [real] { return std::shared_ptr<Place>(davPlace(ai::makePlatformHttp(), real)); }, nullptr);
    std::printf("%d failed\n", gFails);
    return gFails ? 1 : 0;
  }
  ai::testHttp = []() -> std::unique_ptr<ai::Http> { return std::make_unique<FakeHttp>(); };
  testKeys = []() -> std::unique_ptr<ai::KeyStore> { return std::make_unique<SharedKeys>(); };

  {  // ---- the parts
    using S = Seen;
    check(orderOf(S{{"a", 1}}, S{{"a", 1}}) == Order::Same && orderOf(S{{"a", 2}}, S{{"a", 1}}) == Order::After && orderOf(S{}, S{{"a", 1}}) == Order::Before &&
              orderOf(S{{"a", 2}, {"b", 1}}, S{{"a", 1}, {"b", 2}}) == Order::Apart, "which state saw which");
    const std::string rec = noise(20 << 20, 5), song = songOf("{}", {{"r", rec}, {"s", noise(1000, 6)}});
    std::string all;
    const auto cut = cutSong(song);
    size_t most = 0;
    for (auto v : cut) { all += v; most = std::max(most, v.size()); }
    check(all == song && most <= 8u << 20 && cut.size() == 5, "a song in pieces is the same song again");
    const std::string next = songOf("{\"tempo\":121}", {{"r", rec}, {"s", noise(1000, 6)}});  // the pieces point into it
    const auto other = cutSong(next);
    check(cut[1] == other[1] && cut[3] == other[3] && cut[0] != other[0], "a change in the notes leaves the recordings' pieces alone");
    check(cutSong("no zip").size() == 1, "anything else is one piece");
    Head h{"0123456789abcdef", "fedcba9876543210", "../../a:b", "Studio", std::string(64, 'a'), 5, 7, false, {{"fedcba9876543210", 3}}, {{std::string(64, 'b'), 7}}}, g;
    check(readHead(headText(h), g) && g.seen == h.seen && g.size == 7 && g.name.find('/') == std::string::npos && g.name[0] != '.', "a state is written and read; its name is a safe file name");
    h.pieces[0].hash = "../../../etc/passwd";
    check(!readHead(headText(h), g), "a piece that is no fingerprint is refused");
    check(safeFileName("CON") == "_CON" && safeFileName("  ..") == "Song" && safeFileName("Bass: \"live\"?") == "Bass- -live--", "file names for every system");
    std::string e;
    check(cleanAddress(" cloud.Example.com/ ", e) == "https://cloud.example.com" && cleanAddress("192.168.1.9", e, 4210) == "http://192.168.1.9:4210" &&
              cleanAddress("https://x.org/dav/Me", e) == "https://x.org/dav/Me" && cleanAddress("nas.local:5005/dav", e, 4210) == "http://nas.local:5005/dav", "addresses as people type them");
    check(cleanAddress("http://example.com", e).empty() && cleanAddress("ftp://x.org", e).empty() && cleanAddress("", e).empty() && cleanAddress("https://a@b.com", e).empty(), "no password goes out unprotected");
    check(atHome("10.0.0.2") && atHome("100.80.1.1") && !atHome("100.200.1.1") && !atHome("172.32.0.1") && !atHome("8.8.8.8") && !atHome("10.0.0.2.evil.com"), "what is at home");
    check(base64("a:b") == "YTpi" && base64("ab") == "YWI=" && base64("abc1") == "YWJjMQ==", "base64");
    std::vector<Item> it;
    check(readListing("<D:multistatus><D:response><D:href>/x/</D:href><D:propstat><D:prop><D:resourcetype><D:collection/></D:resourcetype></D:prop></D:propstat></D:response>"
                      "<D:response><D:href>http://h/x/a%2Db.json</D:href><D:propstat><D:prop><D:resourcetype/><D:getetag>1</D:getetag></D:prop></D:propstat></D:response></D:multistatus>", it) &&
              it.size() == 1 && it[0].name == "a-b.json", "a listing of another server");
    check(!readListing("<html><body>Hello</body></html>", it), "a web page is no listing");
  }

  fs::create_directories(u8(out + "/dropbox"));
  rules(out + "/folder", "a folder", [&] { return std::shared_ptr<Place>(folderPlace(out + "/dropbox")); }, [&](bool cut) {
    std::error_code ec;
    if (cut) fs::rename(u8(out + "/dropbox"), u8(out + "/away"), ec); else fs::rename(u8(out + "/away"), u8(out + "/dropbox"), ec);
  });
  check(!fs::exists(u8(out + "/dropbox/Fortuan Cloud/.~")) && filesIn(u8(out + "/dropbox")) > 3, "it all lies in one folder");

  const Login dav{"https://cloud.test/remote.php/dav/files/ann%20id", "ann@example.com", "secret"};
  rules(out + "/dav", "a WebDAV server", [&] { return std::shared_ptr<Place>(davPlace(ai::makePlatformHttp(), dav)); }, [](bool cut) { net(cut ? -1 : 0); });
  {
    Computer A(out + "/few", "MacBook", [&] { return std::shared_ptr<Place>(davPlace(ai::makePlatformHttp(), dav)); });
    const std::string rec = noise(3 << 20, 9);
    A.save("Few", songOf("{\"v\":1}", {{"r", rec}}));
    A.look();
    const int64_t before = gS.in;
    A.save("Few", songOf("{\"v\":2}", {{"r", rec}}));
    check(A.look().sent == 1 && gS.in - before < 20000, "after a change only the change is sent: " + std::to_string(gS.in - before) + " bytes of 3 MB");
    net(507);
    A.save("Few", songOf("{\"v\":3}", {{"r", rec}}));
    check(A.look().answer.kind == Answer::Full && A.k->unsent(), "a full cloud says so");
    net(0);
    A.look();
    const std::string a = readAll(A.dir + "/cloud.json");
    // a settings folder that was copied to a second computer: two with one name
    fs::create_directories(u8(out + "/twin"));
    std::string t = a;
    for (size_t i; (i = t.find("/few/")) != std::string::npos;) t.replace(i, 5, "/twin/");
    writeAll(out + "/twin/cloud.json", t);
    writeAll(out + "/twin/Songs/Few.421", readAll(A.path("Few")));
    Computer T(out + "/twin", "MacBook", A.place);
    const std::string one = songOf("{\"v\":\"one\"}", {{"r", rec}}), two = songOf("{\"v\":\"two\"}", {{"r", rec}});
    A.save("Few", one);
    A.look();
    T.save("Few", two);
    T.look();
    A.look();
    check(readAll(T.path("Few")) == one && readAll(T.path("Few (MacBook)")) == two && readAll(A.path("Few")) == one, "a copied settings folder loses nothing either");
  }
  {
    FakeHttp h;
    Login l;
    std::atomic<bool> no{false};
    std::string page;
    Answer a = nextcloudLogin(h, "https://cloud.test", [&](const std::string& u) { page = u; }, no, l, 0.05);
    check(a && page == "https://cloud.test/login/flow?x=1" && l.url == dav.url && l.user == dav.user && l.key == "secret", "Nextcloud: yes in the web browser is enough");
    check(ownServerJoin(h, "https://cloud.test", "abcd-2345", "Studio", l) && l.url == "https://cloud.test/files", "own server: a short code");
    check(ownServerJoin(h, "https://cloud.test", "nope", "Studio", l).kind == Answer::Refused, "a wrong one is refused");
  }

  // ---------------------------------------------------------------- the whole app, with a second computer beside it
  std::printf("---- the app\n");
  const std::string box = out + "/box";
  fs::create_directories(u8(box));
  TestHost host;
  host.dir = out + "/state";
  host.folder = box;
  fs::create_directories(u8(host.dir));
  const int W = 1280, H = 800;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
  double now = 0;
  auto app = std::make_unique<AppCore>(host, 0, false);
  auto settle = [&](double s) {
    for (double t = 0; t < s; t += 1 / 30.0) {
      now += 1 / 30.0;
      if (app->needsFrame(now)) { app->draw(surf->getCanvas(), W * 2, H * 2, 2, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
    }
  };
  auto shot = [&](const std::string& name) {
    settle(0.5);
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now, true);
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPixmap pm;
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  auto ptr = [&](PointerEvent::Kind k, SkPoint p) { PointerEvent e; e.kind = k; e.x = p.x(); e.y = p.y(); e.button = 0; e.clicks = 1; app->pointer(e); settle(0.04); };
  auto clickAt = [&](SkPoint p) { ptr(PointerEvent::Move, p); ptr(PointerEvent::Down, p); ptr(PointerEvent::Up, p); settle(0.1); };
  auto type = [&](const std::string& s) { for (char c : s) { TextEvent e; e.utf8 = std::string(1, c); app->text(e); } settle(0.1); };
  auto win = [&]() -> ui::View* { return rest::findSheet("cloud"); };
  auto named = [&](const std::string& n) -> ui::View* {
    ui::View* w = win();
    for (ui::View* l : app->ui().layers()) if (l != w) if (ui::View* v = findIn(l, [&](ui::View* x) { return x->describe() == n; })) return v;
    return w ? findIn(w, [&](ui::View* v) { return v->describe() == n; }) : nullptr;
  };
  auto press = [&](const std::string& n) { ui::View* v = named(n); check(v != nullptr, "button: " + n); if (v) { const SkRect r = v->winRect(); clickAt({r.centerX(), r.centerY()}); } settle(0.2); };
  auto done = [&] { app->cloudIf()->finish(); settle(0.3); };
  settle(0.2);
  app->newSong("");
  settle(0.3);
  Cloud* C = app->cloudIf();
  ui::ArrangeScreen* A = app->arrangement();
  std::string err;
  const std::string songs = out + "/Songs", mine = songs + "/Night bus.421";
  fs::create_directories(u8(songs));
  app->frame().prefs.set("project.folder", frame::Json(songs));
  check(A->song()->save(mine, err), "a song is saved " + err);
  A->song()->name = "Night bus";
  check(A->tabCloudBox(0).isEmpty() && !fs::exists(u8(host.dir + "/cloud.json")), "without a cloud: no sign, nothing kept");
  app->frame().cmds.run("cloud.open");
  settle(0.3);
  check(win() && named("Use a Folder You Already Have") && named("More ▾"), "the window offers the places");
  press("More ▾");
  check(named("Fortuan account") && named("Soon"), "what is coming is there too, marked Soon");
  press("Less ▴");
  shot("1-places");
  {  // a menu says it the same way: shown, nothing to choose
    bool ran = false;
    ui::MenuItem ready, later;
    ready.label = "Ready";
    later.label = "Later";
    later.soon = true;
    later.run = [&] { ran = true; };
    ui::View* menu = ui::openMenu(app->ui(), {ready, later}, {300, 300});
    settle(0.3);
    shot("1-menu-soon");
    ui::View* row = findIn(menu, [](ui::View* x) { return x->describe() == "Later"; });
    check(row != nullptr, "a menu shows what is coming");
    if (row) { const SkRect r = row->winRect(); clickAt({r.centerX(), r.centerY()}); }
    const auto& ls = app->ui().layers();
    const bool open = std::find(ls.begin(), ls.end(), menu) != ls.end();
    check(!ran && open, "a click on it does nothing");
    if (open) { app->ui().closeLayer(menu); settle(0.2); }
  }
  press("Use a Folder You Already Have");
  done();
  check(C->on() && C->last() && fs::exists(u8(box + "/Fortuan Cloud/fortuan.json")), "a folder is picked");
  check(C->sign(mine) == Sign::InPlace && !A->tabCloudBox(0).isEmpty(), "the open song went along, its tab has the sign");
  C->rename("MacBook");
  shot("2-songs");
  app->frame().cmds.run("cloud.open");
  settle(0.3);
  check(!win(), "the same command closes it");

  Computer B(out + "/pc", "Studio PC", [&] { return std::shared_ptr<Place>(folderPlace(box)); });
  B.look();
  std::string there;
  auto list = B.k->songs();
  check(list.size() == 1 && B.k->fetch(list[0].song, B.dir + "/Songs", there), "the other computer gets it");
  auto changeThere = [&](double bpm) {  // the other computer opens it, changes the tempo and saves
    song::Song s;
    std::string e;
    const auto before = song::Song::beforeSave; const auto after = song::Song::afterSave; const auto vers = song::Song::versionsForFile;
    song::Song::beforeSave = nullptr; song::Song::afterSave = nullptr; song::Song::versionsForFile = nullptr;
    bool ok = s.open(there, e);
    s.setSongKey("bpm", fm::Value::num(bpm), "Tempo");
    ok = ok && s.save("", e);
    song::Song::beforeSave = before; song::Song::afterSave = after; song::Song::versionsForFile = vers;
    check(ok, "changed on the other computer " + e);
    B.k->saved(there);
    B.look();
  };
  changeThere(133);
  app->appShown(true);
  done();
  check(std::fabs(A->song()->bpm - 133) < 1e-6 && A->song()->path == mine && !A->song()->dirty(), "back in front: the open song is the newer one");
  check(app->tabCount() == 1, "in the same tab");
  shot("3-updated");

  // unsaved changes here while a newer one comes
  A->song()->setSongKey("bpm", fm::Value::num(90), "Tempo");
  A->edited(true);
  check(A->song()->dirty(), "a change here, not saved");
  changeThere(150);
  C->look(true);
  done();
  check(std::fabs(A->song()->bpm - 90) < 1e-6 && C->sign(mine) == Sign::Newer, "nothing is taken away under the hands");
  shot("4-newer");
  app->frame().cmds.run("project.save");
  done();
  const std::string both = str(u8(songs) / u8("Night bus (MacBook).421"));  // made by the program
  check(A->song()->path == both && A->song()->name == "Night bus (MacBook)" && std::fabs(A->song()->bpm - 90) < 1e-6, "saved: both are kept, the open one goes on under a new name");
  check(app->openSong(mine) && std::fabs(A->song()->bpm - 150) < 1e-6 && app->tabCount() == 2, "the other one has the old name");
  shot("5-both");
  // the versions of the song go with it
  A->song()->setSongKey("bpm", fm::Value::num(151), "Tempo");
  A->edited(true);
  app->frame().cmds.run("project.save");
  done();
  check(C->sign(mine) == Sign::InPlace && C->sign(both) == Sign::InPlace, "and both go on being sent");
  B.look();
  { song::Song s; std::string e; check(s.open(there, e) && std::fabs(s.bpm - 151) < 1e-6, "the next save arrives there"); }

  // playing: nothing is exchanged under it
  changeThere(152);
  A->play(0);
  settle(0.2);
  if (A->playing()) {
    C->look(true);
    done();
    check(std::fabs(A->song()->bpm - 151) < 1e-6, "a playing song stays as it is");
    A->stop();
  }
  C->look(true);
  done();
  check(std::fabs(A->song()->bpm - 152) < 1e-6, "and is the newer one after Stop");

  // out of the cloud
  app->frame().cmds.run("cloud.keepOut");
  settle(0.2);
  check(C->sign(mine) == Sign::None && C->keeper().isOut(mine), "one song can stay out");
  app->frame().cmds.run("cloud.keepOut");
  done();
  check(C->sign(mine) == Sign::InPlace, "and come back");

  // the cloud in the tab opens the window; a song from the other computer
  B.save("Salt flats", readAll(there));
  B.look();
  { const SkRect r = A->tabCloudBox(app->tab()); clickAt({r.centerX(), r.centerY()}); }
  done();
  check(win() != nullptr, "a click on the cloud opens the window");
  shot("6-list");
  press("Get");
  done();
  settle(0.3);
  check(A->song()->name == "Salt flats" && fs::exists(u8(songs + "/Salt flats.421")), "Get brings a song and opens it");

  // Quit
  auto edit = [&](double bpm) { A->song()->setSongKey("bpm", fm::Value::num(bpm), "Tempo"); A->edited(true); app->frame().cmds.run("project.save"); };
  edit(99);
  check(!app->closeAsked() && !host.quitted, "Quit waits while a song goes out");
  check(named("Close now") != nullptr, "and says so");
  shot("7-quit");
  done();
  check(host.quitted, "then the app closes by itself");
  app.reset();
  host.quitted = false;

  // the next start
  app = std::make_unique<AppCore>(host, 0, false);
  settle(0.2);
  app->reopenLast();
  done();
  check(app->cloudIf()->on() && app->cloudIf()->sign(str(u8(songs) / u8("Salt flats.421"))) == Sign::InPlace, "after a restart it goes on");
  app->cloudIf()->open();
  settle(0.3);
  press("Disconnect");
  done();
  check(!app->cloudIf()->on() && fs::exists(u8(songs + "/Salt flats.421")) && named("Use a Folder You Already Have"), "Disconnect: songs stay, the places are offered again");

  // Nextcloud and the own server in the window
  auto into = [&](const std::string& hint, const std::string& t) { ui::View* v = named(hint); check(v != nullptr, "field: " + hint); if (!v) return; const SkRect r = v->winRect(); clickAt({r.centerX(), r.centerY()}); type(t); };
  auto row = [&](const std::string& n) { if (!named(n)) press("More ▾"); ui::View* v = named(n); if (v) v = findIn(v->parent()->parent(), [](ui::View* x) { return x->describe() == "Sign in"; }); check(v != nullptr, "row: " + n); if (v) { const SkRect r = v->winRect(); clickAt({r.centerX(), r.centerY()}); } settle(0.2); };
  row("Your own server");
  shot("8-own-server");
  into("Address", "http://cloud.test");
  into("Code", "abcd2345");
  press("Connect");
  done();
  check(named("Only https keeps your password safe") != nullptr, "an open line is refused, in words");
  shot("9-refused");
  press("Back");
  row("Your own server");
  into("Address", "cloud.test");
  into("Code", "wrong");
  press("Connect");
  done();
  check(named("Code is wrong or too old") != nullptr, "a wrong code is said");
  press("Back");
  row("Your own server");
  into("Address", "cloud.test");
  into("Code", "abcd-2345");
  press("Connect");
  done();
  check(app->cloudIf()->on() && app->cloudIf()->setup().kind == "own" && SharedKeys::all()["cloud"] == "secret", "address and code connect");
  check(readAll(host.dir + "/settings.json").find("secret") == std::string::npos && readAll(host.dir + "/cloud.json").find("secret") == std::string::npos, "the key is in the Keychain, not in the settings");
  press("Add a computer");
  done();
  check(app->cloudIf()->code() == "WXYZ-6789", "a code for the next computer");
  shot("10-code");
  app->cloudIf()->disconnect();
  done();
  check(SharedKeys::all()["cloud"].empty(), "Disconnect forgets the key");
  row("Nextcloud");
  into("cloud.example.com", "cloud.test");
  gS.polls = 0;
  press("Connect");
  done();
  check(host.opened == "https://cloud.test/login/flow?x=1" && app->cloudIf()->on() && app->cloudIf()->setup().kind == "nextcloud", "Nextcloud through the web browser");
  shot("11-nextcloud");
  app.reset();
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
