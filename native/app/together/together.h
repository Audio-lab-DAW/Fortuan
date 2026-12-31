// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: several people work on one song through a folder they share anyway (docs/native-ui/together.md). No account, no
// server: File > Work together. Each track has one holder, who alone changes it. "Send" writes what is new into the folder,
// with the finished sound of the changed tracks; what others sent comes into the song under its undo steps.
//   - parts.h: the rules (who has what, which version counts), folder.h: the folder. Here: when it looks, and what the app does.
//   - It costs nothing while idle: no timer, no watcher. It looks when the app comes to the front, after a Send, and at most every
//     30 s (120 s with the energy saver) while somebody uses the app; never in Live or while recording.
//   - Nothing is written over silently: a version that loses stays in Time Machine and is offered in the folder.
//   - The other way of working, "Send and accept": nobody holds a track, and what others send waits as an offer until it is taken.
//   - sound.cpp: finished sounds that play where a plug-in is missing, by choice, or to listen to an offer. They are only in what
//     the engine gets, never in the song. have.cpp: what everybody has.
// Commands: together.open, together.send, together.ask, together.give, together.take.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ai/net.h"
#include "song/song.h"
#include "together/folder.h"
#include "together/outside.h"
#include "together/parts.h"

namespace fn {
class AppCore;
namespace ui { class View; }
}

namespace fn::together {

enum class Sign { None, InPlace, NotSent, New };  // what the song's tab shows

class Together {
 public:
  explicit Together(AppCore& app);
  ~Together();
  // ---- from the app
  void songShown();                   // another song is on screen
  void saved(const song::Song& s);
  void touched();                     // somebody uses the app
  void shown(bool front);
  void pump();                        // AppCore::engineReady
  bool holds(std::function<void()> then);  // closing with changes that are not sent: true = a question is open
  bool mayRecord(const std::string& track);
  Sign sign() const;                  // of the song on screen
  std::string signText() const;

  // ---- from the window
  void open();
  void openOrTake();                  // the sign in the tab: takes what waits, else opens the window
  bool on() const { return fT != nullptr; }
  bool holderIsOther(const std::string& part) const { return fT && !fT->s.holder(part).by.empty() && !fT->s.isMe(fT->s.holder(part).by); }
  bool copy() const { return fCopy; }  // the song says it is shared, but this is not the file that is tied to the folder
  void useThisFile();                 // the copy takes the place of the tied one
  bool busy() const { return fBusy || fSending; }
  bool needsNewer() const { return fT && fT->newer; }
  std::string myName() const;
  void setName(const std::string& n);
  void start(const std::string& shared);     // the song on screen, into a folder everybody has
  void join(const std::string& picked, bool sameName = false);  // sameName: "Ana is me too"
  std::function<void(const std::string& name)> onSameName;      // Join found somebody with my name (the window asks)
  std::string sameFolder() const { return fSameFolder; }
  void leave();                       // this song goes on alone; the folder stays
  void look(bool now);
  void send(std::function<void()> then = nullptr);
  void take(const std::string& part);
  void give(const std::string& part, const std::string& to);  // to: a person, "" = anyone
  void ask(const std::string& part);
  void seize(const std::string& part);  // Take anyway
  void notNow(const std::string& part);
  void takeIn();                      // what waits, now (also while it plays)
  const State* state() const { return fT ? &fT->s : nullptr; }
  std::string folder() const { return fT ? fT->folder : ""; }
  std::vector<std::string> people() const;  // names, me first
  std::string partName(const std::string& part) const;
  std::vector<std::string> unsent() const { return {fUnsent.begin(), fUnsent.end()}; }
  const Plan& plan() const { return fPlan; }
  std::string line() const;           // one sentence: what is going on or went wrong
  bool trouble() const { return fT && !fLast; }
  void finish();                      // tests: until nothing runs
  std::string refusal(const std::string& part) const;  // "Ana has Bass. Ask for it"

  // ---- for the tests
  std::function<double()> now;        // seconds since 1970 (only for old pieces)
  // finished sound of these tracks: gives (track, FLAC file's bytes) back; null = the export
  using Sounds = std::vector<std::pair<std::string, std::string>>;
  std::function<void(const std::vector<std::string>& tracks, std::function<void(bool go, Sounds)>)> render;
  bool runs() const { return fRuns; }

  // ---- offers, and the way of working (docs/native-ui/together.md, section 4)
  bool free() const { return fT && fT->s.free(); }  // send and accept
  void setMode(bool free);
  const std::vector<Offer>& offers() const { return fOffers; }
  std::string who(const Offer& o) const;            // "Ben", "Ben and Cem"
  std::string words(const Offer& o) const;          // "notes, mix"; "" = not read yet
  void takeOffer(const Offer& o);
  void leaveOffer(const Offer& o);
  std::string otherwise(const std::string& part) const;  // send and accept: "Differs from Ben", "Ben kept his"; "" = the same everywhere
  // ---- sound.cpp
  void listen(const Offer& o);                      // the same one again: stops
  void stopListening();
  bool listens(const Offer& o) const { return fListen && fListen->part == o.part && fListen->what.rev == o.what.rev && fListen->set == o.set; }
  bool finishedOf(const std::string& part) const;   // it plays its finished sound now
  bool missingHere(const std::string& part) const;  // because a plug-in or a device of it is not here
  bool hasSound(const std::string& part) const;
  bool soundFits(const std::string& part);          // the sound was made of the track as it is, at this tempo
  bool canPlayFinished(const std::string& part);
  bool playsFinished(const std::string& part) const;  // chosen by hand
  void playFinished(const std::string& part, bool on);
  void settled();                                   // Stop, an edit, a value
  // ---- outside.cpp: Save for Live, DAWproject, Sounds and Notes at Send; sets other programs saved into the folder
  bool others() const { return fT && fT->others; }
  void setOthers(bool on);
  struct SetRow { std::string file, name, who; };   // who: "" = nobody said whose it is
  std::vector<SetRow> sets() const;
  void nameSet(const std::string& file, const std::string& who);
  void openSet(const std::string& file);            // as a song of its own
  const std::vector<std::string>& leftOut() const { return fOutLeft; }  // of the last Send: what other programs do not get
  // ---- have.cpp
  std::string lacking(const std::string& part) const;  // "Ben lacks Serum"
  bool sharedOnly() const;
  void setSharedOnly(bool on);
  void plugsChanged();

 private:
  struct Tied {                       // a song that is worked on together, on this computer
    std::string folder, path, name;
    State s;
    std::map<std::string, Rec> saved;  // the notes that belong to the file as it was last saved
    int64_t savedAt = 0;
    bool pending = false;             // my file in the folder is behind
    bool newer = false;               // somebody uses a newer Fortuan: nothing is taken or sent
    fm::Value pieces;                 // Share::notes
    bool shared = false;              // "Shared only"
    std::map<std::string, std::string> play;  // tracks set to their finished sound by hand -> Cut::toneHash
    std::set<std::string> kept;       // the sounds this computer keeps a copy of
    std::string haveSha;              // of the list of plug-ins the folder has from me
    bool others = true;               // "Other programs"
    std::map<std::string, std::string> files, bases, made;  // Drop::known; track -> "03 Bass"; track -> what its WAV was made of
    std::string outKey;               // of what was written last for other programs
    std::vector<std::string> wrote;   // Person::wrote
    std::vector<Faces> froms;         // sets as they left a Fortuan, the newest last
    std::map<std::string, Outside> sets;
  };
  struct Work {                       // for the worker; one job at a time, the song is cut by either thread
    std::mutex m;
    Cutter cutter;
    std::shared_ptr<Share> share;
  };
  struct Snap { fm::Value root; Beside beside; };
  struct Sound { std::string bytes; std::vector<float> L, R; double sr = 48000; std::vector<double> cuts; };
  struct Got { std::map<std::string, fm::Value> pieces; std::map<std::string, std::shared_ptr<Sound>> sounds; };
  struct Out {                        // what my file will name and the folder may not have
    std::map<std::string, std::string> pieces;  // by hash
    std::map<std::string, std::string> sounds;  // by sound id: those the saved file does not hold
  };

  void load();
  void store();
  song::Song* song() const;
  static Snap snapOf(const song::Song& s);
  const Cuts& cuts();                 // of the song as it is now
  void run(std::function<std::function<void()>()> f);
  void detach();
  void attach(Tied& t, song::Song& s, bool fits);
  void tie(song::Song& s);            // the song carries the id and how often something was taken in
  bool quiet() const;
  bool mayTakeNow(bool asked) const;
  void arrived(const std::string& id, Look r, std::shared_ptr<Cuts> c);
  void proceed();
  bool fetched() const;
  void fetch();
  bool takeInNow();
  void sendNow();
  void soundsCame(bool go, Sounds s);
  void publish();
  void refresh();                     // holders, signs, window
  void changed();
  void said(const std::string& part, const char* kind, const std::string& to = "");
  bool allow(const fm::Value& now, const fm::Value& next);
  bool mine(const std::string& part) const { return !fLocked.count(part); }
  void newPerson(Tied& t);
  void endSend(bool ok);
  void left();
  void other();
  std::string soundHash(const std::string& id);
  void tellAsks();
  fm::Value have() const;
  std::map<std::string, std::set<std::string>> theyHave() const;
  void share();
  void readOffers();                  // what is offered: the words for it, and who hears of it
  struct Stand { std::string wav; double secs = 0; };
  std::string cacheDir() const;
  const Part* soundFor(const std::string& track) const;
  void getSound(const std::string& sha, bool keep, std::function<void()> then);
  const Stand* heard(const std::string& sha) const;
  void stand();
  void sweep();
  struct SetsCame {
    struct One { std::string file, tag; bool ok = false; SetRead read; };
    bool looked = false;
    std::set<std::string> there;
    std::vector<One> came;
  };
  std::string outKey();
  std::vector<std::string> returnsToRender();
  void writeOthers(std::function<void()> then);
  void remember(Faces f);
  std::function<SetsCame()> looksForSets() const;   // for the worker; null = not wanted
  void setsCame(SetsCame r);
  std::string setName(const Outside& o) const;
  const Faces* basis(const Outside& o) const;
  const Faces& songFaces();
  void readSets();
  void accept(const Offer& o);
  void takeSet(const Offer& o);
  void leaveSet(const Offer& o);
  bool layInSet(const Offer& o, const std::map<std::string, Face>& faces, const std::string& file, const fm::Value& tempo,
                const std::map<int, std::vector<std::pair<double, std::string>>>& tokens);
  void listenWav(const Offer& o);

  AppCore& fA;
  std::map<std::string, Tied> fSongs;  // by the song's id
  bool fLoaded = false;
  Tied* fT = nullptr;                 // the song on screen
  song::Song* fSong = nullptr;        // the one whose edits are asked about
  bool fCopy = false, fHeal = false;
  std::shared_ptr<Work> fW;
  Cuts fCuts;
  Snap fCutOf;
  uint64_t fCutPlugs = ~0ull;
  Plan fPlan;
  Got fGot;
  Out fOut;
  Answer fLast;
  int fWaiting = 0, fHalves = 0;
  std::string fSaid;
  std::set<std::string> fLocked, fUnsent, fTold;  // fTold: asks that were said already
  std::string fNewsTold;
  bool fRuns = false, fAgain = false, fBusy = false, fSending = false, fRendering = false, fTakeAsked = false, fTakeWaits = false, fGo = false, fFetchFailed = false;
  bool fRefused = false, fLeaving = false;
  std::string fSameFolder;
  double fNext = 0, fSaidAt = -100;
  std::string fSaidText;
  std::vector<std::function<void()>> fThen;
  ui::View* fAsk = nullptr;
  std::map<std::string, std::string> fShas;
  std::vector<Offer> fOffers;
  std::map<std::string, fm::Value> fPieces;       // of the offers, by hash
  std::set<std::string> fNoPiece;
  std::optional<Offer> fListen;
  bool fListenPlays = false, fStandLate = false;
  std::map<std::string, Stand> fHeard;            // sound files made in this run, by folder and hash
  std::set<std::string> fGetting, fNoSound;
  std::map<std::string, fm::Value> fBase;         // the song as it was when a track was set to its finished sound
  int fExtra = 0;                                 // reads on the side (words, sounds)
  std::map<std::string, std::set<std::string>> fTheirs;
  std::shared_ptr<std::map<std::string, std::set<std::string>>> fShared;  // what the lists are cut down to now
  std::map<std::string, std::string> fReturns;    // rendered for this Send, for other programs alone
  std::map<std::string, std::string> fBadSets;    // sets that could not be read, as they were
  std::vector<std::string> fOutLeft;
  Faces fFaces;                                   // of the song, as a set would have it
  fm::Value fFacesOf;
  bool fSetTaking = false;
  std::unique_ptr<ai::Jobs> fJobs;    // made with the first use; goes first
};

}  // namespace fn::together
