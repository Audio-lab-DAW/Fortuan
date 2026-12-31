// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: one song, several people (docs/native-ui/together.md). A song in parts: each track is one, and "song" is what
// is left (tempo, sections, master, chords, launcher scenes). Every part has one holder, who alone changes it, and says which
// versions went into it (cloud::Seen), so every computer that has the same files comes to the same answer: no server, no clock.
// This file knows no folders and no windows: folder.h reads and writes, together.cpp is the app's side.
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../model/value.h"
#include "cloud/keeper.h"

namespace fn::together {

using cloud::Order;
using cloud::Seen;
using cloud::orderOf;
inline void merge(Seen& into, const Seen& s) { for (auto& [k, n] : s) into[k] = std::max(into[k], n); }

extern const std::string kSong;  // the id of the part that is no track
bool personId(const std::string& s);  // 10 of a-z and 0-9
bool partId(const std::string& s);    // a track's id, or kSong
bool pieceName(const std::string& s);  // a SHA-256 in hex
std::string newPersonId();

// ---- what a person says about who has a part. The highest (n, person) counts
struct Say {
  int64_t n = 0;
  std::string kind, to;       // have | give (to a person, "" = anyone) | seize | drop (the track is deleted); "" = nothing yet
  int64_t ask = 0;            // an Ask beside it: it stands while it is higher than what the holder said
};
struct Part {
  std::string piece, extra;   // the track as the .421 keeps it, and what the song keeps for it elsewhere; "" = not here (dropped, asked for)
  Seen rev;
  Say say;
  std::map<std::string, std::string> sounds;  // sound id -> piece
  std::string sound, soundOf;                 // its finished sound (before the fader), and the piece it was made of
  double secs = 0;
  std::string tempo;                          // of the song when the sound was made (tempoKey)
  Seen no;                                    // versions this person left: asked for once, not again
  std::string name, kind;
};
// people/<id>.json: all one person has now. Only that computer writes it
struct Person {
  std::string song, id, name, on, app;
  int64_t seq = 0;
  double time = 0;            // shown only, never a rule
  int64_t modeN = 0;
  std::string mode = "turns";
  std::vector<std::string> order;
  std::map<std::string, Part> parts;
  std::map<std::string, Part> offers;  // versions of this person that somebody else's went over (nothing is dropped)
  std::vector<std::string> wrote;  // SHA-256 of the sets for other programs it put into the folder: those are no news
  fm::Value have;             // plug-ins and devices of that computer
  std::set<std::string> pieces() const;  // every piece it names
};
std::string personText(const Person& p);
bool readPerson(const std::string& text, Person& p);  // false = half written, damaged, or from a newer Fortuan

// ---- a song cut into parts
struct Cut {
  std::string id;
  fm::Value node, piece, extra;       // node: the track in the song (what the cache knows it by)
  std::string pieceHash, extraHash, coreHash;  // coreHash: both without what plug-ins report by themselves
  std::string toneHash;                // what its finished sound is made of: without name, fader, pan and sends
  std::string name, kind;
  std::set<std::string> sounds;
  bool present() const { return !pieceHash.empty(); }
};
struct Cuts {
  std::map<std::string, Cut> parts;
  std::vector<std::string> order;
};
// what the song keeps beside its value
struct Beside {
  std::function<std::vector<std::string>(const fm::Value& track)> plugKeys;
  std::function<std::string(const std::string& key)> plugState;
  std::function<fm::Value(const std::string& id)> sound;  // {enc, sr, ch, len, cuts}; null = no sound of this song
};
// an untouched track costs one look into a map: its text and hash are made once per state
class Cutter {
 public:
  Cuts cut(const fm::Value& song, const Beside& b);

 private:
  struct Known {
    fm::Value node, piece;
    std::string hash, extraHash, coreHash, tone, toneHash;
    std::set<std::string> strings;
    std::set<int64_t> numbers;
    std::vector<fm::Value> made;  // what the extra was made of
    fm::Value extra;
    bool used = false;
  };
  Known& of(const fm::Value& node, const std::function<fm::Value()>& piece);
  std::unordered_map<const void*, Known> fKnown;
};
bool localKey(std::string_view k);      // of the song: never travels (loop, click, Stash, archive...)
bool lookKey(std::string_view k);       // of a track: how it is shown here (solo, fold, lanes...)
std::string tempoKey(const fm::Value& song);  // of a song, or of its part "song": its tempo, all of it, as a short name
// does the track sound the same in both songs, up to its fader? Compares nodes, so an untouched one costs next to nothing
bool sameTone(const fm::Value& a, const fm::Value& b, const std::string& track);
// what is otherwise in one version of a part than in another, in a few words: "notes, mix". now: the part here, null = not here
std::string changedWords(const Cut* now, const fm::Value& piece, const fm::Value& extra);

// ---- laying what came into a song
struct Coming {
  struct One { fm::Value piece, extra; std::string after; };  // after: the track it stands behind at its holder's
  std::map<std::string, One> parts;
  std::set<std::string> gone;          // tracks that are deleted
  std::set<std::string> dead;          // those that were before: what comes may still send to them
  std::vector<std::string> order;      // empty = as they stand
};
fm::Value layInto(const fm::Value& song, const Coming& c);
using Broken = std::map<std::string, std::set<std::string>>;  // track -> the deleted ones it sent to, or was in
Broken brokenBy(const fm::Value& song, const std::set<std::string>& gone);
std::set<std::string> namesOf(const fm::Value& track, const std::set<std::string>& gone);  // the same of one
fm::Value renamed(const fm::Value& v, const std::map<std::string, std::string>& names);  // strings in it, whole ones only

// The first part an edit changes that `mine` does not have; "" = the edit may go in. Compares nodes, so it costs next to
// nothing and can run for every step of a drag.
std::string touches(const fm::Value& now, const fm::Value& next, const std::function<bool(const std::string& part)>& mine);

// ---- who has what, and what to take in
struct Rec {               // a part as it was when this computer last sent it or took it in
  Part part;               // (without say)
  std::set<std::string> off;       // deleted tracks it still names in the folder: when one comes back, so does the send to it
  std::string piece, extra, core, tone;  // its hashes here: not the ones above when a sound got another name. "" = the song as it opens
};
struct Holder {
  std::string by;          // the person, "" = free
  std::string from;        // who said it
  bool gone = false;       // the track is deleted
  int64_t n = 0;
};
struct Plan;
struct State {
  std::string song, me, myName;
  int64_t seq = 0, top = 0;  // top: the highest n seen
  int64_t at = 0;            // how often something was taken in; the song carries the same number (key "tog"), so notes and song are known to belong together
  std::map<std::string, Rec> recs;
  std::map<std::string, Say> says;
  std::map<std::string, Seen> left;         // what went into a track when it was deleted: it may come back with an undo
  std::map<std::string, int64_t> used;      // the highest number of mine in a part's rev
  std::set<std::string> mine, edited;       // held at the last look; changed here although somebody else has it
  std::map<std::string, Part> offers;
  std::map<std::string, Person> people;     // the others, as they last came whole
  std::vector<std::string> order;
  int64_t modeN = 0;                        // what this computer said about the way of working; the highest (n, person) counts
  std::string modeV = "turns";
  std::map<std::string, Seen> no;           // versions I left (Leave it), or that I had before I took another one
  std::map<std::string, std::string> chosen;  // Take it: part -> the person it comes from. Goes in with the next plan; not kept

  bool free() const { return mode() == "offers"; }  // send and accept: nobody holds a track, everybody decides what to take
  void setMode(const std::string& v);
  std::string nameOf(const std::string& person) const;
  bool isMe(const std::string& person) const;     // this computer, or another one of the same person
  Holder holder(const std::string& part) const;
  bool holds(const std::string& part) const { const Holder h = holder(part); return !h.gone && isMe(h.by); }
  bool locked(const std::string& part) const;    // no edit here: somebody else has it, it is free, or nobody's file says yet whose it is
  std::vector<std::string> asking(const std::string& part) const;  // people who ask the holder for it
  std::set<std::string> dead(const Cuts& now, const Plan& p) const;  // every track that is deleted, here or for all, and does not come back with p
  std::set<std::string> known() const;            // every part anybody ever spoke of
  std::string mode() const;
  int64_t next();                                 // a number above all that were seen
  bool changed(const std::string& part, const Cuts& now) const;  // I changed it since it was sent or taken in
  std::vector<std::string> unsent(const Cuts& now) const;        // parts that Send would send
  bool moved(const Cuts& now) const;              // the tracks stand otherwise than I last wrote (the order goes with "song")
  void heard(std::vector<Person> came, const Cuts& now);         // newer files of the others
};
fm::Value stateValue(const State& s);  // for the settings of this computer
bool readState(const fm::Value& v, State& s);

struct Plan {
  struct Take { std::string part, by; Part what; bool keep = false, offer = false; };  // keep: my own version goes, so it becomes an offer; offer: a lost version I chose, it becomes my change
  std::vector<Take> takes;
  std::vector<std::string> gone, goneKept;       // deleted by somebody else; goneKept: of these the ones I had changed
  std::vector<std::pair<std::string, Part>> same;  // I have it already, only the note about it is missing
  std::map<std::string, Seen> goneRev;           // (send and accept) which versions the deletion is about
  std::set<std::string> dirty;                   // (send and accept) changed here and not sent
  bool order = false;                            // the tracks stand otherwise at whoever has "song"
  bool any() const { return !takes.empty() || !gone.empty() || order; }
};
// ---- offers: versions somebody may take, or leave
struct Offer {
  std::string part;
  std::vector<std::string> by;                   // the people who have it so
  Part what;
  bool gone = false, fresh = false;              // the track was deleted there; it is not here
  // of a set another program saved (outside.h): its file, which of its tracks, what is otherwise, a WAV beside it
  std::string set, name, say, wav, mark;         // mark: another one for each state of it
  std::vector<std::string> keys;
};
// Send and accept: whatever others have that this song has not seen. Turns: versions that lost, for whoever has the track now
std::vector<Offer> offersOf(const State& s, const Cuts& now);
void leaveOffer(State& s, const Offer& o);
bool kept(const State& s, const std::string& part, const std::string& person);  // this person saw my version and stays with another one
// heal: a song that was just opened: parts of others that do not look as they did when they were taken in are laid in again
Seen nextRev(const State& s, const std::string& part);  // of a version I made here: all that went into it, and one more of mine
Plan planOf(const State& s, const Cuts& now, bool heal = false);
// the versions of mine that go with this plan, into the offers; gives back the parts of which one was never sent: their
// pieces go into the folder with my file. A sound without a piece yet is ""
std::vector<std::string> keepMine(State& s, const Plan& p, const Cuts& now);
// the plan's parts lie in the song: the notes. now: the song after it; broken: tracks of which a send went off (brokenBy), and
// of the parts that came those that name deleted tracks
void tookIn(State& s, const Plan& p, const Cuts& now, const Broken& broken);
std::vector<std::string> orderFor(const State& s, std::map<std::string, std::string>* after = nullptr);  // the tracks' order at whoever has "song"
// what I would write now. all: with my changes (Send); else only what is said (Take, Give, Ask). next: the state once it is written
Person personOf(const State& s, const Cuts& now, bool all, State& next);

}  // namespace fn::together
