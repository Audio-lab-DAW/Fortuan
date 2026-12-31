// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: "Keep going into the drop" (song/carry.h).
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "json.h"
#include "song/carry.h"
#include "song/shape.h"
#include "song/song.h"

using namespace fn::song;

namespace {
int gFails = 0;
void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++gFails;
}
}  // namespace

int main() {
  // A synth: an 8 bar build (a 1 bar riff, its last beat silent, the filter climbing and then reset by the drop), and a
  // drop with other notes
  std::string notes;
  for (int beat = 0; beat < 31; ++beat) notes += std::string(notes.empty() ? "" : ",") + "{\"p\":" + std::to_string(60 + beat % 4) + ",\"s\":" + std::to_string(beat) + ",\"l\":1,\"v\":0.8}";
  const std::string json =
      "{\"bpm\":128,\"sections\":[{\"name\":\"Build\",\"start\":0,\"len\":32},{\"name\":\"Drop\",\"start\":32,\"len\":32}],"
      "\"tracks\":[{\"id\":\"syn\",\"name\":\"Synth\",\"kind\":\"inst\",\"clips\":["
      "{\"id\":\"c1\",\"name\":\"Build\",\"start\":0,\"len\":32,\"notes\":[" + notes + "]},"
      "{\"id\":\"c2\",\"name\":\"Drop\",\"start\":32,\"len\":32,\"notes\":[{\"p\":40,\"s\":0,\"l\":1,\"v\":1}]}]}],"
      "\"pauto\":{\"t:syn:pan\":[{\"b\":0,\"v\":0.2},{\"b\":32,\"v\":0.9},{\"b\":32.001,\"v\":0.1},{\"b\":64,\"v\":0.1}]}}";
  fm::Value V;
  std::string err;
  if (!fm::json::read(json.c_str(), V, err)) { std::printf("FAIL the test song does not read: %s\n", err.c_str()); return 1; }
  auto load = [&] { auto s = std::make_unique<Song>(); check(s->openValue(V, "carry"), "the song opens"); return s; };

  {
    auto s = load();
    check(std::fabs(carryUntil(*s, 32) - 64) < 1e-9, "it carries to the end of the drop");
    RangeSel r{0, 32, {0}, {"t:syn:pan"}};
    std::string said;
    check(s->carryRange(r, 64, false, said), "carried");
    std::printf("     %s\n", said.c_str());
    const Track& t = s->tracks[0];
    double covered = 28, end = 0;  // from the gap's bar on
    int low = 0;
    for (const Clip& c : t.clips) {
      if (c.start < 64 - 1e-6 && c.start >= 28 - 1e-6) { covered += c.len; for (const Note& n : c.notes) low += n.p == 40; }
      end = std::max(end, c.start + c.len);
    }
    check(std::fabs(covered - 64) < 1e-6 && std::fabs(end - 64) < 1e-6, "no hole from the old gap to the end of the drop");
    check(low == 0, "the drop's own notes on this track gave way");
    const std::vector<Pt>& pan = s->pauto.at("t:syn:pan");
    check(std::fabs(ptsAt(pan, 33, 0) - ptsAt(pan, 31.99, 0)) < 0.02 && std::fabs(ptsAt(pan, 63, 0) - ptsAt(pan, 31.99, 0)) < 0.02, "the knob stays where the build ended");
    check(std::fabs(ptsAt(pan, 16, 0) - 0.55) < 0.02, "the build itself is as it was");
    s->undo();
    check(std::fabs(ptsAt(s->pauto.at("t:syn:pan"), 40, 0) - 0.1) < 0.01 && s->tracks[0].clips.size() == 2, "one undo takes it all back");
  }
  {
    auto s = load();
    std::string said;
    check(s->carryRange({0, 32, {0}, {"t:syn:pan"}}, 64, true, said), "carried, rising");
    const std::vector<Pt>& pan = s->pauto.at("t:syn:pan");
    check(ptsAt(pan, 48, 0) > ptsAt(pan, 33, 0) + 0.02, "rising: the knob goes on climbing");
  }
  {
    auto s = load();
    std::string said;
    check(!s->carryRange({0, 2, {0}, {}}, 64, false, said) && !said.empty(), "less than a bar is refused, in words");
  }
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
