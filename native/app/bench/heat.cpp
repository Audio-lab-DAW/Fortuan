// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: see heat.h.
#include "bench/heat.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "frame/json.h"
#include "frame/store.h"

namespace fn::bench {
namespace fs = std::filesystem;

namespace {
std::string root() { const char* t = std::getenv("FORTUAN_OS_STATE"); return t && *t ? t : "/run/fortuan"; }  // tests have their own
std::string text(const std::string& path) { std::string s; frame::readFile(path, &s); return s; }
}  // namespace

bool fortuanOS() { static const bool o = std::getenv("FORTUAN_SYSTEM") != nullptr; return o; }
bool paceThere() { std::error_code ec; return fortuanOS() && fs::is_directory(root() + "/pace.d", ec); }

void paceSay(const std::string& w) {
  if (!paceThere()) return;
  std::ofstream f(root() + "/pace.d/say", std::ios::trunc);
  f << w << "\n";
}

Heat parseHeat(const std::string& s) {
  Heat h;
  const std::pair<const char*, double*> at[] = {
      {"secs", &h.secs}, {"cpu_j", &h.cpuJ}, {"gpu_j", &h.gpuJ}, {"battery_j", &h.batteryJ}, {"gpu_busy_s", &h.gpuBusy}, {"cpu_mhz_s", &h.cpuMhz}, {"gpu_mhz_s", &h.gpuMhz},
      {"cores_s", &h.cores}, {"switches", &h.switches}, {"interrupts", &h.interrupts}, {"acpi", &h.acpi}, {"slowed", &h.slowed}, {"idle_us", &h.idleUs}, {"deep_us", &h.deepUs},
      {"cpu_c", &h.cpuC}, {"gpu_c", &h.gpuC}, {"fan", &h.fan}, {"limit_w", &h.limitW}, {"short_w", &h.shortW}};
  std::istringstream in(s);
  for (std::string l; std::getline(in, l);) {
    const size_t sp = l.find(' ');
    if (sp == std::string::npos) continue;
    const std::string k = l.substr(0, sp);
    if (k == "set") h.set = l.substr(sp + 1);
    for (const auto& [name, to] : at) if (k == name) *to = std::atof(l.c_str() + sp + 1);
  }
  return h;
}

Heat heatNow() { return fortuanOS() ? parseHeat(text(root() + "/heat")) : Heat{}; }

HeatStep between(const Heat& a, const Heat& b) {
  HeatStep r;
  if (!a.ok() || !b.ok() || b.secs - a.secs < 0.5) return r;
  r.secs = b.secs - a.secs;
  auto per = [&](double x, double y) { return x < 0 || y < x ? -1 : (y - x) / r.secs; };
  r.cpuW = per(a.cpuJ, b.cpuJ); r.gpuW = per(a.gpuJ, b.gpuJ); r.batteryW = per(a.batteryJ, b.batteryJ);
  r.gpuBusy = per(a.gpuBusy, b.gpuBusy); r.cpuMhz = per(a.cpuMhz, b.cpuMhz); r.gpuMhz = per(a.gpuMhz, b.gpuMhz); r.cores = per(a.cores, b.cores);
  r.switches = per(a.switches, b.switches); r.interrupts = per(a.interrupts, b.interrupts); r.acpi = per(a.acpi, b.acpi);
  r.slowed = a.slowed < 0 ? -1 : b.slowed - a.slowed;
  r.deep = a.deepUs < 0 || b.idleUs <= a.idleUs ? -1 : (b.deepUs - a.deepUs) / (b.idleUs - a.idleUs) * 100;
  r.cpuC = b.cpuC; r.gpuC = b.gpuC; r.fan = b.fan;
  return r;
}

std::string heatPlace() {
  std::error_code ec;
  if (fortuanOS())
    for (const auto& e : fs::directory_iterator(root() + "/drives", ec)) {  // fortuan-system/drives writes one file per drive
      if (e.path().extension() != ".json") continue;
      bool ok = false;
      const frame::Json j = frame::Json::parse(text(e.path().string()), &ok);
      const frame::Json *w = j.find("write"), *s = j.find("shared");
      if (!ok || !w || !w->boolean() || !s || !s->boolean() || j.get("path").empty()) continue;
      const std::string d = j.get("path") + "/Fortuan performance reports";
      fs::create_directories(d, ec);
      if (!ec) return d;
    }
  return "";
}

std::string systemLines() {
  std::string o;
#if defined(__linux__)
  auto first = [](const std::string& p) { std::string s = text(p); return s.substr(0, s.find('\n')); };
  o += "computer: " + first("/sys/class/dmi/id/product_name") + " · kernel " + first("/proc/sys/kernel/osrelease") + "\n";
  std::error_code ec;
  o += "graphics drivers:";
  for (const auto& e : fs::directory_iterator("/sys/class/drm", ec)) {
    const std::string n = e.path().filename().string();
    if (n.rfind("card", 0) != 0 || n.find('-') != std::string::npos) continue;
    o += " " + n + " " + fs::read_symlink(e.path() / "device" / "driver", ec).filename().string();
  }
  // the interrupts since the start, the most frequent first
  std::vector<std::pair<double, std::string>> all;
  std::istringstream in(text("/proc/interrupts"));
  std::string l;
  std::getline(in, l);
  while (std::getline(in, l)) {
    std::istringstream w(l);
    std::string name, x, last;
    double n = 0;
    w >> name;
    while (w >> x) { if (x.find_first_not_of("0123456789") == std::string::npos) n += std::atof(x.c_str()); else { std::getline(w, last); last = x + last; break; } }
    all.push_back({n, name + " " + last});
  }
  std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  o += "\ninterrupts since the start:\n";
  for (size_t i = 0; i < std::min<size_t>(all.size(), 8); ++i) o += "  " + std::to_string((long long)all[i].first) + "  " + all[i].second + "\n";
#endif
  return o;
}

}  // namespace fn::bench
