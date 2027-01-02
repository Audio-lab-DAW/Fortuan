// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the folder that goes along to Fortuan OS, see os_bag.h.
#include "plugins/os_bag.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "frame/json.h"

namespace fn::plug {
namespace fs = std::filesystem;
using frame::Json;

namespace {
fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string textOf(const fs::path& p) { const auto s = p.generic_u8string(); return {s.begin(), s.end()}; }
std::vector<std::string> filesIn(const fs::path& d, const char* end) {
  std::vector<std::string> v;
  std::error_code ec;
  for (fs::directory_iterator it(d, ec), e; !ec && it != e; it.increment(ec)) {
    const std::string n = textOf(it->path().filename());
    if (n.empty() || n[0] == '.' || (n.size() > 5 && n.compare(n.size() - 5, 5, ".part") == 0)) continue;
    if (*end && textOf(it->path().extension()) != end) continue;
    v.push_back(textOf(it->path()));
  }
  std::sort(v.begin(), v.end());
  return v;
}
}  // namespace

std::string bagIn(const std::string& place) { return textOf(pathOf(place) / "For Fortuan OS"); }

Bag readBag(const std::string& place) {
  Bag b;
  const fs::path d = pathOf(bagIn(place));
  b.plugins = filesIn(d / "Plug-ins", "");
  b.songs = filesIn(d / "Songs", ".421");
  std::ifstream f(d / "free.json", std::ios::binary);
  const std::string s{std::istreambuf_iterator<char>(f), {}};
  bool ok = false;
  const Json j = Json::parse(s, &ok);
  if (ok) for (const Json& x : j.a) if (const std::string id = x.get("id"); !id.empty() && b.free.size() < 100) b.free.push_back({id, x.get("name")});
  return b;
}

bool writeFree(const std::string& place, const std::vector<BagFree>& v) {
  std::error_code ec;
  const fs::path d = pathOf(bagIn(place)), at = d / "free.json", part = d / "free.json.part";
  if (v.empty()) { fs::remove(at, ec); return !ec; }
  fs::create_directories(d, ec);
  Json j = Json::array();
  for (const BagFree& f : v) {
    Json x = Json::object();
    x.set("id", Json(f.id)).set("name", Json(f.name));
    j.push(std::move(x));
  }
  {
    std::ofstream o(part, std::ios::binary);
    o << j.dump();
    o.close();
    if (!o) return false;
  }
  fs::rename(part, at, ec);
  return !ec;
}

std::string putInBag(const std::string& place, const std::string& file, bool song) {
  std::error_code ec;
  const fs::path from = pathOf(file), d = pathOf(bagIn(place)) / (song ? "Songs" : "Plug-ins"), at = d / from.filename();
  fs::path part = at, old = at;
  part += ".part";
  old += ".old.part";
  if (!fs::exists(from, ec)) return "File is gone";
  fs::create_directories(d, ec);
  if (ec) return "This place can't be written";
  fs::remove_all(part, ec);  // of a copy that was cut off
  ec.clear();
  fs::copy(from, part, fs::copy_options::recursive, ec);
  if (ec) {
    const bool full = ec == std::errc::no_space_on_device;
    std::error_code no;
    fs::remove_all(part, no);
    return full ? "This place is full" : "It could not be copied";
  }
  // the one before stays until the new one is in its place
  fs::remove_all(old, ec);
  ec.clear();
  const bool had = fs::exists(at, ec);
  if (had) fs::rename(at, old, ec);
  if (!ec) fs::rename(part, at, ec);
  if (ec) {
    std::error_code no;
    if (had && !fs::exists(at, no)) fs::rename(old, at, no);
    fs::remove_all(part, no);
    return "It could not be copied";
  }
  fs::remove_all(old, ec);
  return {};
}

std::string sharedPart() {
#ifdef __APPLE__
  std::error_code ec;
  if (fs::is_directory("/Volumes/FORTUANSWAP", ec)) return "/Volumes/FORTUANSWAP";
#endif
  return {};
}

}  // namespace fn::plug
