// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: keeps songs the same in a cloud of the user's own and on this computer (place.h). No account and no
// server that knows anything: each computer writes only files of its own, and every state of a song says which saves it
// has seen. So two computers can never write over each other: whoever finds two states that did not see each other
// keeps both. A song travels in pieces named by what is in them, so after a save only the new ones are sent.
// docs/native-ui/cloud.md has the layout and the rules. This file knows nothing about windows: cloud/cloud.cpp does.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cloud/place.h"
#include "frame/json.h"

namespace fn::cloud {

using Seen = std::map<std::string, int64_t>;  // computer -> its newest save that went into this state
enum class Order { Same, Before, After, Apart };
Order orderOf(const Seen& a, const Seen& b);  // a against b: After = a has seen all of b and more

struct Piece { std::string hash; int64_t size = 0; };
// one state of a song, as a computer left it: songs/<song>.<by>.json
struct Head {
  std::string song, by, name, on, sha;  // by: the computer's id; on: its name; sha: of the whole file
  double time = 0;                      // of the save
  int64_t size = 0;
  bool gone = false;                    // taken out of the cloud
  Seen seen;
  std::vector<Piece> pieces;            // in the file's order; one can come twice
};
std::string headText(const Head& h);
bool readHead(const std::string& text, Head& h);  // false = damaged, or not a safe one
// where a song file is cut: big parts of the .421 (recordings) on their own, what lies between them together, 8 MB at most
std::vector<std::string_view> cutSong(std::string_view file);
std::string safeFileName(const std::string& name);  // on every system

enum class Sign { None, InPlace, Sending, Waiting, Newer };  // Waiting: saved here, not sent; Newer: a newer one waits in the cloud
struct SongLine {
  std::string song, name, path, on;  // path "" = not on this computer; on: who saved it last
  double time = 0;
  int64_t size = 0;
  Sign sign = Sign::None;
};

// a song file that has come and waits for its place (settle, on the UI thread)
struct Arrival {
  enum Kind { Newer, Both } kind = Newer;  // Both: it was changed here too; the one of this computer becomes a song of its own
  std::string song, name, on, path, part;  // part: the file that came, beside `path`
  std::string stamp;                       // the file at `path` when this was decided ("" = none there)
  std::string copySong, copyName;          // Both
  Seen seen, copySeen;
  std::string sha, copySha;
};
struct Settled { bool ok = false; std::string path, copyPath; };

struct Report {
  Answer answer;
  int sent = 0;
  std::vector<Arrival> arrivals;
};

class Keeper {
 public:
  explicit Keeper(std::string file);  // <settings>/cloud.json: what was sent and seen, by place
  void setComputer(const std::string& name);
  std::string computer() const;
  void use(std::shared_ptr<Place> p, const std::string& key = "");  // null = none; key: its address, to know it again before it answers
  bool on() const;
  void stop();                         // the app closes

  // ---- what the user does, UI thread
  bool saved(const std::string& path);     // a song was saved: it goes along (false = it stays out)
  void keepOut(const std::string& path, bool out);
  bool isOut(const std::string& path) const;
  bool settle(const Arrival& a, const std::function<void(const std::string& path)>& backup, Settled& out);
  void drop(const Arrival& a);             // not now
  Sign sign(const std::string& path) const;
  std::vector<SongLine> songs() const;     // newest first
  double progress() const;                 // 0..1 of the song that is going out
  std::string sending() const;             // its path; "" = none
  bool unsent() const;                     // something saved here still has to go

  // ---- on a worker, one at a time
  struct Rules { std::set<std::string> busy; bool send = true; };  // busy: files that may not be replaced now; send: false = only songs asked for with sendNow
  Report sync(const Rules& r);
  void sendNow(const std::string& path) { std::lock_guard<std::mutex> l(fM); fAsked.insert(path); }
  Answer fetch(const std::string& song, const std::string& folder, std::string& path);  // a song that is not here yet
  Answer takeOut(const std::string& song);                                              // out of the cloud; the files on the computers stay
  std::function<void()> moved;             // from the worker: signs or progress changed

 private:
  struct Entry {
    std::string song, sha, stamp;  // stamp: size and time of the file when it was the cloud's
    Seen seen;
    std::map<std::string, double> old;  // pieces nobody needs any more, since when
  };
  using Heads = std::map<std::string, Head>;  // by computer
  Answer heads();
  Answer findPlace();
  Answer push(const std::string& path, const std::string& bytes, const std::string& song, const std::string& name, const Seen& seen, Head& done);
  Answer bring(const Head& h, const std::string& like, const std::string& to, std::string& part);
  Answer keepBoth(const std::string& song, std::vector<Head> tops);
  Answer writeHead(const Head& h);
  void sweep(const std::string& path);
  std::vector<Head> topsOf(const std::string& song) const;
  int64_t nextOf(const std::string& song) const;
  void say(const std::string& path, Sign s);
  void load();
  void readSongs();
  void store();

  std::string fFile;
  std::shared_ptr<Place> fP;
  mutable std::mutex fM;    // the maps below
  std::mutex fRun;          // one sync at a time
  std::string fMe, fName, fKey, fPlaceId;
  bool fKnown = false;      // the place said who it is
  frame::Json fAll;         // the file: other places' songs stay in it
  std::map<std::string, Entry> fSongs;  // by path
  std::set<std::string> fOut, fAsked;
  std::map<std::string, Sign> fSigns;
  std::map<std::string, Heads> fHeads;  // by song
  // Some servers count a file's time in whole seconds: two saves in one second look the same. So a tag is trusted only when
  // the file was read again some seconds after the tag was first seen.
  struct Tag { std::string tag; double first = 0; bool sure = false; };
  std::map<std::string, Tag> fTags;
  std::string fSending;
  std::atomic<double> fPart{0};
  std::atomic<bool> fStop{false};
};

}  // namespace fn::cloud
