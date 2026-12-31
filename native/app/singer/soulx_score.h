// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: notes and words as SoulX reads them (soulx.h, Score): one row for each sound, and for every 20 ms the row it sings.
// The same rows as DataProcessor.preprocess of SoulX-Singer, checked against it by singer_test.
#pragma once
#include <string>
#include <vector>

#include "singer/soulx.h"

namespace fn::singer {

struct Syl {
  double sec = 0;
  std::string word;  // the sounds of the whole word, "JH-EH1-N-T-L-IY0"; "" = a rest
  int pitch = 0;     // MIDI, 0 = a rest
  int type = 2;      // 1 a rest, 2 a word begins, 3 the word goes on
};

soulx::Score scoreOf(const std::vector<Syl>& notes);
int soundId(const std::string& sound);  // "OW1"; an unknown one = SoulX's own sign for that

}  // namespace fn::singer
