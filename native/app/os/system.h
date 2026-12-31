// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: what stands in for a desktop. One object beside the app (LinuxWindow owns it): the drives and
// the card when one comes, the second copy of the songs, copying, plug-ins that are brought in, and sharing over Wi-Fi.
// Ilja's pick, 26 Dec 2026; docs/native-ui/own-system-files.md. Nothing of it interrupts Live or a recording: cards wait, the
// second copy waits, and sharing is switched off.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "frame/json.h"
#include "os/file_list.h"
#include "os/os.h"
#include "plugins/os_bag.h"

namespace fn { class AppCore; }
namespace fn::os {

class Input;
class Radio;
class Status;
class FolderWatch;
class Screens;
class First;
class Accents;
class Outputs;
class Web;        // the browser: os/web.h

class System {
 public:
  explicit System(AppCore& a);
  ~System();
  void pump();                       // after a wake (AppCore::engineReady comes with it): cheap when nothing happened
  void look();                       // every round of the main loop: cheap (os/input.h)
  void played();                     // the song started or stopped, or a recording
  bool onStage() const;              // Live is on, or something records
  // files
  void openItem(const Item& i);      // a song from the shared part is copied to Songs first: it is not worked on there
  void addSound(const std::string& path);
  // into `to`; here = into this system, where a plug-in always goes to Plug-ins and nothing else goes there
  void copyItems(const std::vector<Item>& v, const std::string& to, bool here, std::function<void(const std::vector<std::string>&)> made = {});
  void eject(const Drive& d);
  // the second copy
  std::string second() const;        // the drive's id, "" = none
  void setSecond(const std::string& uuid);
  void copySecond(bool say);
  // plug-ins
  void addPlugins(const std::vector<std::string>& paths);
  void plugsChanged();               // looks for new ones
  void openShelf();
  bool windowsPlugins() const;
  void windowsWords() const;         // says where Wine lies, for the plug-ins' own processes that start from now on
  // what another computer took along for this one (os/bag.cpp, plugins/os_bag.h): a card asks, nothing comes by itself
  static constexpr const char* kFreeAsk = "os.freeFromMac";  // free plug-ins on its list: off until it is switched on
  void bags();                       // looks on every open drive again
  // another Mac, a phone
  void openShare();
  bool sharing() const { return fShare.getNum("on") > 0; }
  const frame::Json& share() const { return fShare; }
  void setSharing(bool on, std::function<void(std::string err)> done = {});

  Input& input() { return *fInput; }
  Radio& radio() { return *fRadio; }
  Screens& screens() { return *fScreens; }
  First& first() { return *fFirst; }
  Accents& accents() { return *fAccents; }
  Outputs& outputs() { return *fOutputs; }
  Web& web() { return *fWeb; }

  AppCore& app;
  Drives drives;
  Copier copier;

 private:
  void came(const Drive& d);
  void card(const Drive& d);
  void bag(const Drive& d);
  void bagCard(const std::string& part, const plug::Bag& b, const std::string& mark);
  void freeCard(const std::string& part, std::vector<plug::BagFree> v);
  void getFree(std::vector<plug::BagFree> v, std::vector<std::string> got);
  void readShare();
  std::unique_ptr<Radio> fRadio;  // before the other: the settings page asks both
  std::unique_ptr<Input> fInput;
  std::unique_ptr<Screens> fScreens;
  std::unique_ptr<Status> fStatus;  // after the other: it tells the stage page the time
  std::unique_ptr<First> fFirst;
  std::unique_ptr<Accents> fAccents;
  std::unique_ptr<Outputs> fOutputs;  // after Status: DIM stands in the corner
  std::unique_ptr<FolderWatch> fWatch;  // the Songs folder
  std::unique_ptr<Web> fWeb;
  frame::Json fShare;
  std::vector<Drive> fLater;         // came while Live was on
  bool fCopyDue = false, fCopyRuns = false, fBags = false;
};

// the lines the system's plug-in tool answers with: {"added":["Surge XT"],"why":""}
struct Added { std::vector<std::string> names; std::string why; };
Added readAdded(const std::string& out);

}  // namespace fn::os
