// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: crash reports (Ilja, 28 Dec 2026: "it should also be clear what the person was doing when the application
// crashes"). docs/native-ui/crash-reports.md.
// While the app runs, the last steps (commands, edits, windows) stand in a small file that is mapped into memory: writing one
// costs a copy of a few bytes, and what is in it survives whatever ends the program. A crash adds where in the program it
// happened. The next start reads it; feedback/crash_window.cpp asks and sends.
// Names of songs, tracks and clips never go in (`names`), nor what is typed.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fn::crash {

struct Report {
  std::string kind;                 // "crash", or "froze": ended from outside in the middle of a command; "late", "slow": feedback/trouble.cpp
  std::string what, thread;         // "SIGSEGV at 0x10"; "main", else the thread's name
  std::string ver, build, plat, os, gpu, now;
  int up = 0;                       // seconds the app ran
  std::vector<std::string> stack;   // "module+0x1a2b", the app itself is "Fortuan"
  std::vector<std::string> trail;   // "-12.3s edit: Move clip", the newest last
};

// Starts watching this run, first thing in the app itself (never in tests, self-tests and helpers); `dir` = the settings
// folder. What the last run left is in last() from then on.
void begin(const std::string& dir, const std::string& ver, const std::string& build, const std::string& plat);
const Report* last();               // null: the last run ended well, or nothing is known
void setLast(std::unique_ptr<Report> r);  // null: it was dealt with
Report soFar(const std::string& kind, const std::string& what);  // this run up to now, which goes on: sound gaps, slow pictures
void end();                         // this run ends as it should
std::string bodyOf(const Report& r, const std::string& note);  // what is sent, JSON (feedback/src/worker.js: POST /api/crashes)
std::string asText(const Report& r);  // the same for people

void about(const std::string& os, const std::string& gpu);
void step(std::string_view text);   // UI thread; the same step again only counts up
struct Doing {                      // around a command: if the app is ended in it, it was stuck there
  explicit Doing(std::string_view what);
  ~Doing();
 private:
  std::string fWas;
};
extern std::function<std::string()> state;               // "12 tracks, playing, Mixer open", asked before a command
extern std::function<std::vector<std::string>()> names;  // the names the user gave: taken out of every step
std::string without(std::string text, const std::vector<std::string>& names);

}  // namespace fn::crash
