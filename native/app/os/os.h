// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS (tools/own-system): files without a desktop around it. docs/native-ui/own-system-files.md.
// This file: the ready-made folders, the drives that are plugged in, and copying. Nothing here draws.
//   Drives: the system opens them (fortuan-system/drives) and writes what they are into /run/fortuan/drives. One thread sleeps
//   until that folder changes. Copying: one thread, a file at a time, written beside its place and renamed when it is whole.
#pragma once
#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fn::os {

bool here();                  // Fortuan OS (FORTUAN_SYSTEM)
std::string stateDir();       // what the system tells: /run/fortuan (FORTUAN_OS_STATE in tests)
std::string systemTool(const std::string& name);  // /usr/lib/fortuan-system/<name>

// ---- the folders every Fortuan OS has
struct Folder { std::string id, name, path, glyph; };
const std::vector<Folder>& folders();            // Songs, Samples, Recordings, Exports, Pictures, Plug-ins
std::string folder(const std::string& id);       // "songs", "samples", "recordings", "exports", "pictures", "plugins"
void makeFolders();                              // and ~/.vst3, ~/.clap, ~/.lv2 as other names of Plug-ins
enum class Kind : uint8_t { Folder, Song, Sound, Plugin, Other };
Kind kindOf(const std::string& path, bool dir);  // a .vst3 is a plug-in, also when it is a folder
std::string folderFor(Kind k);                   // where a thing of this kind belongs
std::string sizeText(uint64_t bytes);            // "84 MB"

// ---- drives
struct Drive {
  std::string part, disk, name, path, kind, uuid, why;  // path "" = it does not open, why says why
  uint64_t size = 0;
  bool write = false, shared = false;                   // shared: the part macOS and Fortuan OS both open
  bool open() const { return !path.empty(); }
};
struct Room { uint64_t free = 0, all = 0; };
Room roomOf(const std::string& path);
class Drives {
 public:
  Drives(std::string dir, std::function<void()> wake);  // wake: from the thread, look at pump()
  ~Drives();
  const std::vector<Drive>& list() const { return fList; }
  const Drive* of(const std::string& path) const;       // the drive a file lies on
  void pump();                                          // UI thread: reads the folder if it changed
  std::function<void(const Drive&)> onCame;             // plugged in after the start
  std::function<void(const Drive&)> onGone;
  std::function<void()> onChange;

 private:
  void read(bool first);
  std::string fDir;
  std::function<void()> fWake;
  std::vector<Drive> fList;
  std::atomic<bool> fChanged{false};
  int fStop[2] = {-1, -1};
  std::thread fThread;
};

// ---- copying
struct CopyState {
  bool on = false;
  std::string name, to;      // what is being written now
  uint64_t done = 0, all = 0;
  int left = 0;
};
class Copier {
 public:
  explicit Copier(std::function<void()> wake);
  ~Copier();
  enum class Taken { Beside, Newer };  // a name that is taken: "Song 2" beside it, or it is replaced when the copy is another one
  struct Result { int copied = 0, same = 0; std::string err; std::vector<std::string> made; bool stopped = false; };
  // files and folders into the folder `to`
  void copy(std::vector<std::string> from, std::string to, Taken t, std::function<void(Result)> done);
  void stop();               // the running one ends; what is whole stays
  CopyState state() const;
  void pump();               // UI thread: the answers
  bool busy() const;
  void finish();             // tests

 private:
  struct Job { std::vector<std::string> from; std::string to; Taken t; std::function<void(Result)> done; };
  void loop();
  Result run(const Job& j);
  bool one(const std::string& from, const std::string& to, std::string& err);
  std::function<void()> fWake;
  mutable std::mutex fM;
  std::condition_variable fCv;
  std::deque<Job> fJobs;
  std::vector<std::pair<std::function<void(Result)>, Result>> fDone;
  CopyState fState;
  std::atomic<bool> fEnd{false}, fStopNow{false};
  bool fWorking = false;
  double fWokeAt = 0;
  std::thread fThread;
};

// one of the system's root commands, beside the app; done gets what it wrote and whether it went well (any thread's answer comes on the UI thread)
void runTool(const std::vector<std::string>& args, bool root, std::function<void(bool ok, std::string out)> done);

}  // namespace fn::os
