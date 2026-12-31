// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/soulx_score.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fn::singer {

namespace {
enum { PAD = 0, REST = 1, UNKNOWN = 3, BOW = 4, EOW = 5, SEP = 9, FIRST = 10 };
// the English part of SoulX's sound list, in its order: a vowel with stress 0 to 2 takes three places
const char* const kSounds[] = {"AA0", "AA1", "AA2", "AE0", "AE1", "AE2", "AH0", "AH1", "AH2", "AO0", "AO1", "AO2", "AW0", "AW1", "AW2", "AY0", "AY1", "AY2", "B", "CH", "D", "DH", "EH0", "EH1", "EH2", "ER0", "ER1", "ER2", "EY0", "EY1", "EY2", "F", "G", "HH",
                               "IH0", "IH1", "IH2", "IY0", "IY1", "IY2", "JH", "K", "L", "M", "N", "NG", "OW0", "OW1", "OW2", "OY0", "OY1", "OY2", "P", "R", "S", "SH", "T", "TH", "UH0", "UH1", "UH2", "UW", "UW0", "UW1", "UW2", "V", "W", "Y", "Z", "ZH"};
static_assert(sizeof kSounds / sizeof *kSounds == 70);
}  // namespace

int soundId(const std::string& s) {
  for (int i = 0; i < 70; ++i) if (s == kSounds[i]) return FIRST + i;
  for (int i = 0; i < 70; ++i) if (s.size() == 2 && !std::strncmp(kSounds[i], s.c_str(), 2) && kSounds[i][2] == '1') return FIRST + i;  // a vowel without its stress
  return UNKNOWN;
}

soulx::Score scoreOf(const std::vector<Syl>& in) {
  std::vector<Syl> N;
  for (const Syl& s : in)
    if (s.word.empty() && !N.empty() && N.back().word.empty()) N.back().sec += s.sec;  // rests in a row are one
    else { N.push_back(s); if (s.word.empty()) { N.back().pitch = 0; N.back().type = 1; } }
  soulx::Score r;
  auto row = [&](int ph, int pitch, int type) { r.phoneme.push_back(ph); r.pitch.push_back(pitch); r.type.push_back(type); };
  double all = 0;
  for (const Syl& s : N) all += s.sec;
  const int F = (int)(all * soulx::kRate / soulx::kHop);
  if (F < 1) return r;
  r.frame.assign((size_t)F, 0);
  row(PAD, 0, 1);
  struct At { int frame, sounds; };
  std::vector<At> at;
  double t = 0;
  for (const Syl& s : N) {
    const int f = std::min((int)std::nearbyint(t * soulx::kRate / soulx::kHop), F - 1);
    row(BOW, s.pitch, s.type);
    int n = 0;
    if (s.word.empty()) { row(REST, s.pitch, s.type); n = 1; }
    else {
      for (size_t i = 0; i <= s.word.size();) {
        const size_t j = std::min(s.word.find('-', i), s.word.size());
        row(soundId(s.word.substr(i, j - i)), s.pitch, s.type);
        i = j + 1;
        ++n;
      }
      row(SEP, s.pitch, s.type);
      ++n;
    }
    row(EOW, s.pitch, s.type);
    at.push_back({f, n});
    t += s.sec;
  }
  // a note's frames: its beginning, its sounds round and round, its end; the frames that do not fill a round stay 0
  int first = 1;
  for (size_t q = 0; q < at.size(); ++q) {
    int i = at[q].frame;
    const int j = at[q].sounds, next = q + 1 < at.size() ? at[q + 1].frame : F;
    if (i + j > F) break;
    while (i < F && r.frame[(size_t)i] > 0) ++i;
    if (i >= F) break;
    r.frame[(size_t)i] = first;
    for (int k = i + 1; k + j < next; k += j)
      for (int m = 0; m < j; ++m) r.frame[(size_t)(k + m)] = first + 1 + m;
    r.frame[(size_t)std::max(0, next - 1)] = first + j + 1;
    first += j + 2;
  }
  return r;
}

}  // namespace fn::singer
