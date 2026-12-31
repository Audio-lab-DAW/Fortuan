// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how much memory this computer has and what another program of ours uses. For work that runs outside the
// app (unmix.h): it may never take so much that the app or the whole computer goes down with it.
#pragma once
#include <cstdint>
#include <string>

namespace fn::ai {

uint64_t physicalMemory();         // bytes; 0 = not known
uint64_t freeMemory();             // what programs can still get without the disk; 0 = not known
uint64_t memoryOf(int64_t pid);    // what that program uses; 0 = not known, or it has ended
std::string ownProgram();          // full path of the program that runs ("" = in a browser)

// The most a program beside the app may use, and what must stay free for everything else.
uint64_t memoryCap(uint64_t physical);
uint64_t memoryLeft(uint64_t physical);
// true = the program has to stop now. 0 = not known, that part is not judged.
bool tooMuch(uint64_t uses, uint64_t freeNow, uint64_t physical);

}  // namespace fn::ai
