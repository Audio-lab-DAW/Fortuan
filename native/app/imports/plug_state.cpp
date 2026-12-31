// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "imports/plug_state.h"

#include <cstdio>
#include <cstdlib>

#include "imports/daw_read.h"

namespace fn::imports {
namespace {
void be32(std::string& o, uint32_t v) { for (int i = 3; i >= 0; --i) o.push_back((char)(v >> (8 * i))); }
uint32_t rd(const std::string& s, size_t at) { uint32_t v = 0; for (size_t i = at; i < at + 4; ++i) v = v << 8 | (uint8_t)s[i]; return v; }
}  // namespace

void readPlugState(const std::string& f, FDevice& d) {
  if (f.empty()) return;
  if (!f.compare(0, 4, "VST3")) {
    std::string id;
    if (readVstPreset(f, id, d.plugState, d.plugControl) && d.plugId.empty()) d.plugId = id;
  } else if (f.size() >= 8 && !f.compare(0, 4, "clap")) {            // "clap", its id with its length, then what the plug-in wrote
    const uint32_t n = rd(f, 4);
    if (n < 1024 && 8 + (size_t)n <= f.size()) {
      if (d.plugId.empty()) d.plugId = f.substr(8, n);
      d.plugState = f.substr(8 + n);
    }
  } else d.plugState = f;
  if (d.plugState.empty() && d.plugControl.empty()) d.text["state"] = "unread";
}

uint32_t vst2Code(const std::string& id) {
  char* e = nullptr;
  const long long v = std::strtoll(id.c_str(), &e, 10);
  return id.empty() || *e ? 0 : (uint32_t)v;
}

std::string vst2Bank(uint32_t code, uint32_t version, const std::string& chunk) {
  std::string o;
  o += "CcnK";
  be32(o, (uint32_t)(152 + chunk.size()));
  o += "FBCh";
  be32(o, 2);
  be32(o, code);
  be32(o, version);
  be32(o, 1);
  o.append(128, '\0');
  be32(o, (uint32_t)chunk.size());
  return o + chunk;
}

bool vst3Follows(const std::string& hex, uint32_t code) {
  if (!code || hex.size() != 32) return false;
  char b[16];
  std::snprintf(b, sizeof b, "565354%08X", (unsigned)code);
  return hex.compare(0, 14, b) == 0;
}

std::string vst2ForVst3(const std::string& bank) {
  if (bank.size() < 60 || bank.compare(0, 4, "CcnK")) return "";
  std::string o = "VstW";
  be32(o, 8);
  be32(o, 1);
  be32(o, 0);
  return o + bank;
}

}  // namespace fn::imports
