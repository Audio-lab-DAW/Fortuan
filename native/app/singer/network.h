// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a singing network, as the rest of the app sees it (28 Dec 2026, wave 2 of the vocals). SoulX is the first; another one (Scylla's
// Band, one of our own) is another class here and another entry in singer_files.cpp, and nothing else changes. All calls on the UI thread.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "singer/lines.h"

namespace fn::singer {

class Network {
 public:
  // ok: the sound is in the file, 24 kHz. Not ok and no text: it was stopped
  using Done = std::function<void(bool ok, const std::string& why)>;
  virtual ~Network() = default;
  virtual std::string id() const = 0;     // part of a finished line's key: change it when the sound changes
  virtual bool here() const = 0;          // its files are on this computer
  virtual bool fast() const = 0;          // it runs beside a playing song without being in its way
  virtual std::string broken() const = 0; // why it can't sing on this computer, "" = it can
  // one line at a time. With line.along: again, along that pitch; only what differs from line.first is new in the file
  virtual void sing(const Line& line, const std::string& file, Done done) = 0;
  virtual void stop() = 0;                // the line that is sung now is not wanted any more: done() comes soon
  virtual void poll() = 0;                // while a line is sung, a few times a second: this is where done() is called from
  virtual void rest() = 0;                // give the memory and the files back at once; a line that is sung now is dropped
};

// SoulX in fortuan-singer (sing_main.cpp), the program beside this one. file: its network, asked each time (it may be downloaded or removed)
struct SoulxAt { std::string program, logs; bool chip = false; int threads = 2; std::function<std::string()> file; };
std::unique_ptr<Network> makeSoulx(SoulxAt at);
std::string singerProgram();  // where fortuan-singer is, "" = not beside this program

}  // namespace fn::singer
