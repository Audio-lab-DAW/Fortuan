// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native, Linux: battery, plug and the desktop's power profile from the kernel's files (tests give their own folder).
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace fn::platform {

class PowerFiles {
 public:
  explicit PowerFiles(std::string sys) : fSys(std::move(sys)) {}
  struct Now { int battery = -1, percent = -1, low = -1; };

  const Now& read() {  // the three questions of one look read the files once
    const auto t = std::chrono::steady_clock::now();
    if (fRead && t - fAt < std::chrono::milliseconds(200)) return fNow;
    fAt = t;
    fRead = true;
    return fNow = look();
  }
  Now look() const {
    namespace fs = std::filesystem;
    Now n;
    bool plug = false, plugged = false, draining = false, any = false;
    double sum = 0;
    int packs = 0;
    std::error_code ec;
    for (fs::directory_iterator it(fSys + "/class/power_supply", ec), end; !ec && it != end; it.increment(ec)) {
      const std::string d = it->path().string();
      if (line(d + "/scope") == "Device") continue;  // the battery of a mouse or a keyboard
      const std::string type = line(d + "/type");
      if (type == "Battery") {
        any = true;
        const std::string is = line(d + "/status");
        draining |= is == "Discharging";
        if (const std::string c = line(d + "/capacity"); !c.empty()) { sum += is == "Full" ? 100 : std::atof(c.c_str()); ++packs; }
      } else if (type == "Mains" || type.rfind("USB", 0) == 0) {
        plug = true;
        plugged |= line(d + "/online") == "1";
      }
    }
    if (any) n.battery = plug ? (plugged ? 0 : 1) : draining ? 1 : 0;
    else if (!ec) n.battery = 0;  // the folder is there and holds no battery: a desktop
    if (packs) n.percent = std::clamp((int)std::lround(sum / packs), 0, 100);
    const std::string profile = line(fSys + "/firmware/acpi/platform_profile");  // what the desktop's Power Saver sets
    if (!profile.empty()) n.low = profile == "low-power" || profile == "quiet" ? 1 : 0;
    return n;
  }

 private:
  static std::string line(const std::string& file) {
    std::ifstream f(file);
    std::string s;
    std::getline(f, s);
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
  }
  std::string fSys;
  Now fNow;
  std::chrono::steady_clock::time_point fAt;
  bool fRead = false;
};

}  // namespace fn::platform
