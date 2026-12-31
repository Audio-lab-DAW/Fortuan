// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: the two words between Fortuan and fortuan-pace (tools/own-system/programs/fortuan-pace.c), which decides how
// fast the computer runs. Two small files in memory; on any other computer there is nobody to talk to and nothing happens.
#pragma once
#include <string>

namespace fn::bench {

bool fortuanOS();                    // this is Fortuan OS
bool paceThere();                    // and fortuan-pace runs (it may start after Fortuan)
void paceSay(const std::string& w);  // "busy" = plays or records, "busy live" = Live is on, "" = neither; "test <processor> <graphics>" = hold this setting

// what it has read so far: sums since it began to measure, and what is now. Below 0 = this computer does not say
struct Heat {
  double secs = -1, cpuJ = -1, gpuJ = -1, batteryJ = -1, gpuBusy = -1, cpuMhz = -1, gpuMhz = -1, cores = -1;
  double switches = -1, interrupts = -1, acpi = -1, slowed = -1, idleUs = -1, deepUs = -1;
  double cpuC = -1, gpuC = -1, fan = -1, limitW = -1, shortW = -1;
  std::string set;                   // the setting it was read with
  bool ok() const { return secs >= 0; }
};
Heat parseHeat(const std::string& text);
Heat heatNow();
// the averages between two readings: watts, MHz, percent, times a second; the last group is that of the second reading
struct HeatStep { double secs = 0, cpuW = -1, gpuW = -1, batteryW = -1, gpuBusy = -1, cpuMhz = -1, gpuMhz = -1, cores = -1, switches = -1, interrupts = -1, acpi = -1, slowed = -1, deep = -1, cpuC = -1, gpuC = -1, fan = -1; };
HeatStep between(const Heat& a, const Heat& b);

std::string heatPlace();             // a folder of the part macOS reads too, "" = there is none
std::string systemLines();           // kernel, graphics driver, what interrupts most: for the report

}  // namespace fn::bench
