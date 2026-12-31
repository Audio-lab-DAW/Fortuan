// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the web (Ilja's pick, 27 Dec 2026; docs/native-ui/own-system-web.md). The browser is Firefox,
// a program of its own beside the app; the system's tool "web" starts, shows and ends it. Here: its button and volume, its
// sound beside the song (common/web_in.h), the video that pauses while the song plays, Live, and where downloads go.
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace fn::os {

class System;
class WebWatch;

class Web {
 public:
  explicit Web(System& s);
  ~Web();
  void step();                          // cheap: looks if the song or Live started or stopped
  void press();                         // the button
  bool runs() const { return fRuns; }
  bool open() const { return fOpen; }
  bool small() const { return fSmall; }
  void setVolume(float v);              // 0 to 1, also from the Outputs window
  float volume() const;

 private:
  void readState();
  void show();
  void tool(const std::string& what);
  void lookDownloads();
  void arrived(const std::string& path);
  void looked(const std::string& path, const std::string& answer);
  void into(const std::string& path, const std::string& folderId, const std::string& press, void (Web::*then)(const std::string&));
  void hear(const std::string& path);
  void openSong(const std::string& path);
  System& s;
  bool fThere = false, fRuns = false, fOpen = false, fSmall = false, fPlaying = false, fLive = false, fPaused = false, fWaits = false;
  int fGets = -1;                       // per cent of Firefox that is here while it is fetched, else -1
  std::string fDir, fDown;
  std::vector<std::string> fSeen;       // what lies in Downloads already
  std::unique_ptr<WebWatch> fState, fFiles;
};

}  // namespace fn::os
