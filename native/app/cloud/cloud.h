// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: "Cloud" in the app. The user's own place for songs (place.h, keeper.h) with the tabs, the window and Quit.
// Never asks by itself: nothing goes anywhere until the user picks a place in File > Cloud.
// It looks at the place when a song is saved, when the app comes to the front and at most every 30 s while somebody uses
// the app: no timer of its own while all is sent, and nothing at all in Live or while recording.
// Commands: cloud.open, cloud.sendNow, cloud.keepOut.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ai/net.h"
#include "cloud/keeper.h"

namespace fn {
class AppCore;
namespace ui { class View; }
}

namespace fn::cloud {

struct Setup {  // the setting cloud.place
  std::string kind, url, user;  // "folder" (url = the folder), "nextcloud", "dav", "own"
  std::string name() const;     // "Folder “Dropbox”", "cloud.example.com"
};

class Cloud {
 public:
  explicit Cloud(AppCore& app);
  ~Cloud();
  bool on() const { return !fSetup.kind.empty(); }
  const Setup& setup() const { return fSetup; }
  Keeper& keeper() { return fKeeper; }
  // ---- from the app
  void saved(const std::string& path);
  void touched();   // somebody uses the app
  void shown(bool front);
  void timeUp();
  void pump();      // AppCore::engineReady
  Sign sign(const std::string& path) const { return fKeeper.sign(path); }
  std::string signText(const std::string& path) const;
  // Quit while a song is still going out: true = a question is open; then() runs when it is sent, or at "Close now"
  bool holdsQuit(std::function<void()> then);
  // ---- from the window
  void open();
  void look(bool now);
  void connectFolder(const std::string& folder);
  void connect(const Setup& s, const std::string& key);  // looks whether it works first
  void signInNextcloud(const std::string& address);
  void joinOwn(const std::string& address, const std::string& code);
  void cancel();
  void disconnect();
  void addComputer();
  void get(const std::string& song);        // to this computer, and open it
  void openSong(const std::string& path);
  void takeOut(const std::string& song);
  void add(const std::vector<std::string>& paths);
  void rename(const std::string& computer);
  bool busy() const { return fTrying || fGetting; }
  const std::string& said() const { return fSaid; }  // one line for the window: what went wrong, or what is going on
  const Answer& last() const { return fLast; }
  const std::string& code() const { return fCode; }  // for the next computer
  std::string songFolder() const;
  void finish();  // tests: until nothing runs

 private:
  friend class CloudWindow;
  void work(std::unique_ptr<ai::Jobs>& on, std::function<std::function<void()>()> f);
  void begin(const Setup& s, std::shared_ptr<Place> p);
  void arrived(Report r);
  void freshTab(const std::string& path);
  void movedTab(const std::string& from, const std::string& to);
  void changed();  // tabs and window
  void letGo();
  bool quiet() const;  // Live or recording
  static std::shared_ptr<Place> placeOf(const Setup& s, const std::string& key);

  AppCore& fA;
  Keeper fKeeper;
  Setup fSetup;
  Answer fLast;
  std::string fSaid, fCode;
  bool fRuns = false, fAgain = false, fTrying = false, fGetting = false, fReady = false, fFront = true;
  double fNext = 0, fRetry = 0;
  ui::View* fAsk = nullptr;
  std::function<void()> fThen;
  bool fGo = false;
  std::atomic<bool> fMoved{false}, fCancel{false};
  std::unique_ptr<ai::Http> fNet;            // for signing in
  std::unique_ptr<ai::Jobs> fJobs, fSignIn;  // made with the first use
};

extern std::unique_ptr<ai::KeyStore> (*testKeys)();  // tests: instead of the Keychain

}  // namespace fn::cloud
