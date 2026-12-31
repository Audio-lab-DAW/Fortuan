// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the ways to Fortuan OS, see os_ways.h.
#include "plugins/os_ways.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

#include "core/ui/resources.h"

namespace fn::plug {
namespace fs = std::filesystem;

namespace {
fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string plain(const std::string& s) {
  std::string o;
  for (unsigned char c : s) if (std::isalnum(c) || c >= 128) o += (char)std::tolower(c);
  return o;
}
std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
struct Entry { std::string head, way; bool wild = false; };
struct Maker { std::vector<std::string> names; std::string page; std::vector<Entry> list; };

std::vector<Maker> parse(const std::string& t) {
  std::vector<Maker> out;
  for (size_t at = 0; at < t.size();) {
    const size_t e = std::min(t.find('\n', at), t.size());
    const std::string l = trim(t.substr(at, e - at));
    at = e + 1;
    if (l.empty() || l[0] == '#') continue;
    if (l[0] == '@') {
      const size_t bar = l.find('|');
      Maker m;
      if (bar != std::string::npos) m.page = trim(l.substr(bar + 1));
      std::string n = l.substr(1, bar == std::string::npos ? bar : bar - 1);
      for (size_t a = 0; a <= n.size();) {
        const size_t b = std::min(n.find(',', a), n.size());
        if (const std::string p = plain(n.substr(a, b - a)); !p.empty()) m.names.push_back(p);
        a = b + 1;
      }
      out.push_back(std::move(m));
      continue;
    }
    const size_t eq = l.rfind('=');
    if (eq == std::string::npos || out.empty()) continue;
    const std::string name = trim(l.substr(0, eq));
    out.back().list.push_back({plain(name), trim(l.substr(eq + 1)), !name.empty() && name.back() == '*'});
  }
  return out;
}
const std::vector<Maker>& makers() {
  static const std::vector<Maker> M = [] {
    const res::Blob* b = res::find("plugins/os_ways.txt");
    return b ? parse(std::string((const char*)b->data, b->size)) : std::vector<Maker>();
  }();
  return M;
}
}  // namespace

OsWay osWayOf(const std::string& name, const std::string& maker) {
  const std::string n = plain(name), who = plain(maker);
  for (const Maker& m : makers()) {
    const bool same = std::any_of(m.names.begin(), m.names.end(), [&](const std::string& x) { return !who.empty() && (who == x || who.rfind(x, 0) == 0); });
    if (!same && !who.empty()) continue;
    for (const Entry& e : m.list) {
      if (!(e.wild ? n.rfind(e.head, 0) == 0 : n == e.head)) continue;
      if (who.empty() && e.head.empty()) continue;  // its maker isn't known: only a name of its own tells
      OsWay w;
      w.page = m.page;
      if (e.way == "linux") w.way = Way::Linux;
      else if (e.way == "windows") w.way = Way::Windows;
      else if (e.way == "untried") w.way = Way::Untried;
      else if (e.way == "none") w.way = Way::None;
      else if (e.way.rfind("free:", 0) == 0) { w.way = Way::Free; w.id = e.way.substr(5); }
      return w;
    }
  }
  return {};
}

const char* wayWords(Way w) {
  switch (w) {
    case Way::Free: return "Free Linux version";
    case Way::Linux: return "Linux version";
    case Way::Windows: return "Windows version, reported to work";
    case Way::Untried: return "Windows version, no reports";
    case Way::None: return "Doesn't run there";
    case Way::Unknown: break;
  }
  return "Not known";
}

bool holdsLinux(const std::string& path) {
  std::error_code ec;
  return fs::is_directory(pathOf(path) / "Contents" / "x86_64-linux", ec);
}

bool canTake(const std::string& path, std::string& why) {
  std::error_code ec;
  const fs::path p = pathOf(path);
  std::string x = p.extension().string();
  for (char& c : x) c = (char)std::tolower((unsigned char)c);
  if (x == ".pkg" || x == ".dmg" || x == ".component") { why = "is for the Mac"; return false; }
  if (x == ".exe" || x == ".msi") { why = "is an installer. Take the .vst3 file it installs"; return false; }
  if (x == ".vst3" || x == ".clap") {
    if (fs::is_directory(p, ec)) {
      if (holdsLinux(path) || fs::is_directory(p / "Contents" / "x86_64-win", ec)) return true;
      why = fs::is_directory(p / "Contents" / "MacOS", ec) ? "is for the Mac" : "is for another processor";
      return false;
    }
    char h[4] = {};
    std::ifstream f(p, std::ios::binary);
    f.read(h, 4);
    const std::string head(h, 4);
    if (head == "\x7f" "ELF" || head.compare(0, 2, "MZ") == 0) return true;
    why = "is no plug-in for Linux or Windows";
    return false;
  }
  for (const char* a : {".zip", ".deb", ".tar", ".gz", ".tgz", ".xz", ".zst"}) if (x == a) return true;
  why = "is no plug-in";
  return false;
}

}  // namespace fn::plug
