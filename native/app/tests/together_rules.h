// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The rules of working together without the app (together_test.cpp): several people, each with a song, notes and a folder of
// their own, and a sync program between the folders that brings files late, in any order, and halves of them.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../../model/json.h"
#include "../../model/pf421.h"
#include "../../model/store.h"
#include "ai/net.h"
#include "together/folder.h"
#include "together/parts.h"

namespace rules {
namespace fs = std::filesystem;
using namespace fn::together;
using fm::Value;

inline int gFails = 0;
inline void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
inline Value J(const std::string& t) {
  Value v;
  std::string err;
  if (!fm::json::read(t, v, err, fm::pf::fileJson())) { std::printf("bad json: %s\n%s\n", err.c_str(), t.c_str()); std::abort(); }
  return v;
}
inline Value with(const Value& o, const std::string& k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
inline fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
inline std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
inline void spit(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream f(p, std::ios::binary | std::ios::trunc); f << s; }

// a person: together.cpp's steps with a bare song
struct Mate {
  std::string dir;
  fm::Store song;
  State s;
  Cutter cutter;
  std::unique_ptr<Share> share;
  std::map<std::string, std::string> sounds;      // id -> bytes
  std::map<std::string, std::string> out, outSounds;  // not in the folder yet
  std::vector<Value> before;                       // Time Machine
  std::vector<std::pair<std::string, Seen>> byHand;  // tracks this person deleted (or undid), not sent yet, that came back in another version
  Plan plan;
  bool pending = false;
  int waiting = 0, halves = 0;
  double now = 1000;
  std::string said;                                // who refused the last edit

  Mate(std::string d, const std::string& name, const std::string& songId) : dir(std::move(d)) {
    s.song = songId;
    s.me = newPersonId();
    s.myName = name;
    fs::create_directories(u8(dir).parent_path());
    share = std::make_unique<Share>(dir);
    song.allow([this](const Value& a, const Value& b) {
      said = touches(a, b, [this](const std::string& id) { return mine(id); });
      return said.empty();
    });
  }
  bool mine(const std::string& id) const {
    if (s.locked(id)) return false;
    for (auto& t : plan.takes) if (t.part == id) return false;
    return true;
  }
  Cuts cuts() {
    if (!song.root().size()) return {};  // Join: no song yet
    Beside b;
    b.plugKeys = [](const Value&) { return std::vector<std::string>(); };
    b.sound = [this](const std::string& id) { return sounds.count(id) ? J("{\"enc\":\"flac\",\"sr\":48000,\"ch\":1,\"len\":" + std::to_string(sounds[id].size()) + "}") : Value(); };
    return cutter.cut(song.root(), b);
  }
  void write() {
    State next;
    Person p = personOf(s, cuts(), false, next);
    s = next;
    const Cuts c = cuts();
    std::map<std::string, Value> here;
    for (auto& [id, x] : c.parts) { here[x.pieceHash] = x.piece; here[x.extraHash] = x.extra; }
    std::string name;
    for (auto* L : {&p.parts, &p.offers})
      for (auto& [id, x] : *L) {
        for (const std::string& h : {x.piece, x.extra}) {
          if (h.empty() || share->has(h)) continue;
          if (out.count(h)) share->put(out[h], name); else if (here.count(h)) share->put(fm::json::toText(here[h]), name); else check(false, "a piece of " + s.myName + " is nowhere: " + id);
        }
        for (auto& [sid, h] : x.sounds) if (h.empty() || !share->has(h)) share->put(outSounds.count(sid) ? outSounds[sid] : sounds[sid], h);
      }
    share->write(p);
    for (auto& [id, r] : s.recs) r.part.sounds = p.parts[id].sounds;
    for (auto& [id, o] : s.offers) o.sounds = p.offers[id].sounds;
    out.clear();
    outSounds.clear();
    pending = false;
  }
  bool take() {
    const Cuts c = cuts();
    s.heard({}, c);
    plan = planOf(s, c);
    if (!plan.any()) return false;
    before.push_back(song.root());
    for (auto& t : plan.takes) if (auto r = s.recs.find(t.part); r != s.recs.end() && !c.parts.count(t.part)) byHand.push_back({t.part, r->second.part.rev});
    for (const std::string& id : keepMine(s, plan, c)) {
      const Cut& x = c.parts.at(id);
      out[x.pieceHash] = fm::json::toText(x.piece);
      out[x.extraHash] = fm::json::toText(x.extra);
      for (auto& [sid, h] : s.offers[id].sounds) if (h.empty()) outSounds[sid] = sounds[sid];
    }
    Coming in;
    std::map<std::string, std::string> after;
    in.order = orderFor(s, &after);
    in.gone.insert(plan.gone.begin(), plan.gone.end());
    in.dead = s.dead(c, plan);
    for (auto& t : plan.takes) {
      std::string a, b;
      if (!share->get(t.what.piece, a) || !share->get(t.what.extra, b)) { check(false, "a piece that was there is gone"); return false; }
      for (auto& [id, h] : t.what.sounds) if (!sounds.count(id)) share->get(h, sounds[id]);
      in.parts[t.part] = {J(a), J(b), after[t.part]};
    }
    Broken broken = brokenBy(song.root(), in.gone);
    for (auto& [id, o] : in.parts) if (auto n = namesOf(o.piece, in.dead); !n.empty()) broken[id] = std::move(n);
    song.lay([&](fm::Tx& t) {
      const Value was = t.root(), is = layInto(was, in);
      for (uint32_t i = 0; i < is.obj()->size(); ++i) t.set({fm::Seg::key(is.obj()->keyAt(i))}, is.obj()->valAt(i));
      for (uint32_t i = 0; i < was.obj()->size(); ++i) if (!is.find(was.obj()->keyAt(i))) t.erase({}, was.obj()->keyAt(i));
    });
    tookIn(s, plan, cuts(), broken);
    plan = {};
    pending = true;
    return true;
  }
  void look(bool taking = true) {
    std::map<std::string, int64_t> known;
    for (auto& [id, p] : s.people) known[id] = p.seq;
    Look l = share->look(s.song, s.me, known, now);
    waiting = l.waiting;
    halves = l.halves;
    if (!l.answer) return;
    if (l.mySeq > s.seq) { s.me = newPersonId(); s.says.clear(); s.used.clear(); s.seq = 0; pending = true; return look(taking); }
    if (!l.missing.empty() || (!l.mySeq && s.seq)) pending = true;
    s.heard(std::move(l.came), cuts());
    plan = planOf(s, cuts());
    if (taking && plan.any()) take();
    if (pending) write();
  }
  // ---- send and accept
  void mode(const std::string& v) { s.heard({}, cuts()); const Cuts c = cuts(); s.heard({}, c); setModeKeeping(v, c); plan = planOf(s, cuts()); write(); }
  void setModeKeeping(const std::string& v, const Cuts& c) { std::vector<std::string> d; for (auto& [id, x] : c.parts) if (s.changed(id, c)) d.push_back(id); s.setMode(v); s.heard({}, c); if (!s.free()) for (auto& id : d) if (!s.mine.count(id)) s.edited.insert(id); }
  std::vector<Offer> offers() { return offersOf(s, cuts()); }
  std::string offerText() {
    std::string t;
    auto seen = [](const Seen& r) { std::string x; for (auto& [k, n] : r) x += k.substr(0, 2) + std::to_string(n) + " "; return x; };
    for (auto& o : offers()) t += " [" + o.part + " by " + s.nameOf(o.by[0]) + (o.gone ? " gone" : o.fresh ? " new" : "") + " rev " + seen(o.what.rev) + "mine " + (s.recs.count(o.part) ? seen(s.recs.at(o.part).part.rev) : "-") + "]";
    return t;
  }
  const Offer* offer(const std::string& part, const std::string& by = "") {
    static std::vector<Offer> L;
    L = offers();
    for (auto& o : L) if (o.part == part && (by.empty() || std::count(o.by.begin(), o.by.end(), by))) return &o;
    return nullptr;
  }
  bool takeIt(const Offer o) { s.chosen[o.part] = o.by[0]; const bool r = take(); s.chosen.clear(); if (pending) write(); return r; }
  void leaveIt(const Offer o) { leaveOffer(s, o); write(); }
  void send() {
    look();
    s.heard({}, cuts());
    State next;
    const Cuts c = cuts();
    const auto u = s.unsent(c);
    if (u.empty()) return;
    personOf(s, c, true, next);
    s = next;
    write();
    s.heard({}, cuts());
  }
  void say(const std::string& part, const std::string& kind, const std::string& to = "") {
    s.heard({}, cuts());
    Say& x = s.says[part];
    const int64_t n = s.next();
    if (kind == "ask") x.ask = n; else { x.n = n; x.kind = kind; x.to = to; x.ask = 0; }
    s.heard({}, cuts());
    plan = planOf(s, cuts());
    write();
  }
  bool put(const Value& root, const std::string& label = "Edit") {  // the edit goes in, or is refused
    fm::Tx t = song.begin(label);
    const Value was = song.root();
    for (uint32_t i = 0; i < root.obj()->size(); ++i) if (const Value* o = was.find(root.obj()->keyAt(i)); !o || !o->sameNode(root.obj()->valAt(i))) t.set({fm::Seg::key(root.obj()->keyAt(i))}, root.obj()->valAt(i));
    for (uint32_t i = 0; i < was.obj()->size(); ++i) if (!root.find(was.obj()->keyAt(i))) t.erase({}, was.obj()->keyAt(i));
    return t.commit();
  }
  std::vector<Value> tracks() const { std::vector<Value> v; const Value T = song.root().get("tracks"); for (size_t i = 0; i < T.size(); ++i) v.push_back(T.at(i)); return v; }
  std::vector<std::string> ids() const { std::vector<std::string> v; for (auto& t : tracks()) v.push_back(std::string(t.get("id").str())); return v; }
  Value track(const std::string& id) const { for (auto& t : tracks()) if (t.get("id").str() == id) return t; return {}; }
  bool setKey(const std::string& id, const std::string& k, Value v) {
    std::vector<Value> T = tracks();
    for (auto& t : T) if (t.get("id").str() == id) t = with(t, k, v);
    return put(with(song.root(), "tracks", fm::makeArr(std::move(T))));
  }
  bool setTop(const std::string& k, Value v) { return put(with(song.root(), k, std::move(v))); }
  bool add(const Value& t, size_t at = 999) {
    std::vector<Value> T = tracks();
    T.insert(T.begin() + (long)std::min(at, T.size()), t);
    return put(with(song.root(), "tracks", fm::makeArr(std::move(T))));
  }
  bool drop(const std::string& id) {
    std::vector<Value> T = tracks();
    T.erase(std::remove_if(T.begin(), T.end(), [&](const Value& t) { return t.get("id").str() == id; }), T.end());
    for (Value& t : T) if (t.get("sends").get(id).isNum()) t = with(t, "sends", fm::objWithout(t.get("sends"), fm::key(id)));
    for (Value& t : T) if (t.get("grp").str() == id) t = fm::objWithout(t, fm::key("grp"));
    return put(with(song.root(), "tracks", fm::makeArr(std::move(T))));
  }
  std::string text() {  // the song without what is only here
    std::string r;
    const Cuts c = cuts();
    for (auto& id : c.order) r += id + ",";
    for (auto& [id, x] : c.parts) r += "\n" + id + " " + fm::json::toText(x.piece) + fm::json::toText(x.extra);
    return r;
  }
};

// what a sync program does: files that are new or other here go there
inline void sync(const std::string& from, const std::string& to) {
  std::error_code ec;
  if (!fs::exists(u8(from), ec)) return;
  for (auto& e : fs::recursive_directory_iterator(u8(from), ec)) {
    if (!e.is_regular_file()) continue;
    const fs::path t = u8(to) / fs::relative(e.path(), u8(from));
    const std::string a = slurp(e.path());
    if (fs::exists(t, ec)) {
      const std::string b = slurp(t);
      if (a == b) continue;
      Person p, q;  // the newer of two versions of a person's file is the one its computer wrote last
      if (e.path().extension() == ".json" && e.path().parent_path().filename() == "people" && readPerson(b, q) && (!readPerson(a, p) || p.seq <= q.seq)) continue;
      if (e.path().parent_path().filename() == "pieces" && fn::ai::sha256(b.data(), b.size()) == t.filename().string()) continue;
    }
    spit(t, a);
  }
}

const char* const kSong1 = R"({"name":"Tide","bpm":120,"sigN":4,"sigD":4,"loop":true,"click":false,"tracks":[
 {"id":"tdrums","name":"Drums","kind":"audio","vol":0.8,"solo":false,"clips":[{"id":"c1","buf":"akick","start":0,"len":4}],"sends":{"tverb":0.5}},
 {"id":"tbass","name":"Bass","kind":"inst","vol":0.7,"solo":false,"grp":"tgrp","inst":{"type":"venom","acn":70000001,"wt":"u70000002"},"clips":[]},
 {"id":"tgrp","name":"Low","kind":"group","vol":1,"clips":[]},
 {"id":"tverb","name":"Reverb","kind":"return","vol":1,"clips":[]}],
 "sections":[{"id":"s1","a":0,"b":16}],"pauto":{"t:tbass:vol":[[0,0.5],[4,1]],"m:vol":[[0,1]]},"casts":[{"k":70000001,"x":"cast"}],"wtu":[{"k":70000002,"x":"wave"},{"k":5,"x":"unused"}],
 "ses":{"v":1,"sc":[{"id":"sc1"}],"sl":{"tdrums":{"sc1":{"id":"c9","buf":"akick","len":4}}}}})";

inline std::string kindOf(const std::set<std::string>& s) { std::string r; for (auto& x : s) r += x + " "; return r; }

inline void ruleTests(const std::string& out) {
  std::printf("---- who has what\n");
  {
    State a;
    a.song = "song000001"; a.me = "aaaaaaaaaa"; a.myName = "Ana";
    Person b, c;
    b.song = c.song = a.song; b.id = "bbbbbbbbbb"; b.name = "Ben"; b.seq = 1; c.id = "cccccccccc"; c.name = "Cem"; c.seq = 1;
    auto me = [&](const char* k, int64_t n, const char* to = "") { a.says["t1"].kind = k; a.says["t1"].n = n; a.says["t1"].to = to; };
    auto him = [&](Person& p, const char* k, int64_t n, const char* to = "") { Say& s = p.parts["t1"].say; s.kind = k; s.n = n; s.to = to; a.people[p.id] = p; };
    check(a.holder("t1").n == 0 && a.holder("t1").by.empty(), "a track nobody spoke of has no holder");
    me("have", 1);
    check(a.holder("t1").by == a.me && a.holds("t1"), "its maker has it");
    me("give", 2, "bbbbbbbbbb");
    check(a.holder("t1").by == "bbbbbbbbbb" && !a.holds("t1"), "given to Ben");
    me("give", 2);
    check(a.holder("t1").by.empty() && a.holder("t1").n == 2, "given to anyone: free");
    him(b, "have", 3); him(c, "have", 3);
    check(a.holder("t1").by == "cccccccccc", "two take it at once: the same one wins everywhere");
    a.people.erase(c.id);
    b.parts["t1"].say.ask = 0;
    a.says["t1"].ask = 4;
    a.people[b.id] = b;
    check(a.holder("t1").by == b.id && a.asking("t1").size() == 1 && a.asking("t1")[0] == a.me, "an Ask changes no holder");
    him(b, "have", 5);
    check(a.asking("t1").empty(), "Not now: the Ask is over");
    a.says["t1"].ask = 6;
    me("seize", 7);
    check(a.holds("t1"), "Take anyway");
    him(b, "drop", 8);
    check(a.holder("t1").gone && !a.holds("t1") && a.holder("t1").from == b.id, "deleted");
    a.says.clear();
    him(b, "have", 9);
    b.name = " Ana"; a.people[b.id] = b;
    check(!a.holds("t1"), "another name is another person");
    b.name = "ana"; a.people[b.id] = b;
    check(a.holds("t1"), "the same name is the same person on another computer");
    check(a.next() == 10, "numbers go on above all that were seen");
    // (n, id) alone decides: any order of files gives the same answer
    std::mt19937 g(7);
    bool same = true;
    for (int i = 0; i < 200; ++i) {
      std::vector<Person> P(4);
      for (int k = 0; k < 4; ++k) { P[(size_t)k].song = a.song; P[(size_t)k].id = std::string(10, (char)('b' + k)); P[(size_t)k].name = "P" + std::to_string(k); P[(size_t)k].seq = 1; Say& s = P[(size_t)k].parts["t1"].say; s.n = 1 + g() % 4; const char* K[] = {"have", "give", "seize", "drop"}; s.kind = K[g() % 4]; if (s.kind == "give" && g() % 2) s.to = P[g() % 4].id; }
      std::string first;
      for (int v = 0; v < 4; ++v) {
        State x;
        x.song = a.song; x.me = P[(size_t)v].id; x.myName = P[(size_t)v].name; x.says["t1"] = P[(size_t)v].parts["t1"].say;
        for (int k = 0; k < 4; ++k) if (k != v) x.people[P[(size_t)k].id] = P[(size_t)k];
        const Holder h = x.holder("t1");
        const std::string t = h.by + "/" + h.from + "/" + std::to_string(h.gone);
        if (first.empty()) first = t;
        same &= t == first;
      }
    }
    check(same, "200 made-up cases: four computers with the same files agree");
  }

  std::printf("---- a person's file\n");
  {
    Person p;
    p.song = "song000001"; p.id = "p7c2m9q0aa"; p.name = "Ana “A”"; p.on = "MacBook"; p.app = "1.3"; p.seq = 41; p.time = 1798531200; p.modeN = 1;
    p.order = {"t1a", "t2b"};
    Part& x = p.parts["t1a"];
    x.piece = std::string(64, 'a'); x.extra = std::string(64, 'b'); x.rev = {{"p7c2m9q0aa", 7}}; x.say = {12, "give", "bbbbbbbbbb", 14}; x.sounds["b81k2m3x"] = std::string(64, 'c');
    x.sound = std::string(64, 'd'); x.soundOf = x.piece; x.secs = 183.2; x.name = "Bass"; x.kind = "inst";
    p.offers["t2b"] = x;
    const std::string t = personText(p);
    Person q;
    check(readPerson(t, q) && personText(q) == t && q.parts["t1a"].say.ask == 14 && q.parts["t1a"].say.kind == "give", "written and read again");
    check(t.rfind("{\"together\":1,", 0) == 0 && t.substr(t.size() - 7) == "\"ok\":1}", "its first and last key are the ones of the design");
    bool half = false;
    for (size_t i = 0; i < t.size(); ++i) { Person r; half |= readPerson(t.substr(0, i), r); }
    check(!half, "no half of it counts, wherever it was cut");
    std::mt19937 g(3);
    for (int i = 0; i < 20000; ++i) { std::string u = t; for (int k = 0; k < 3; ++k) u[g() % u.size()] = (char)g(); Person r; readPerson(u, r); }
    check(true, "20,000 damaged ones are read without harm");
    check(!personId("p7c2m9q0a") && !personId("P7c2m9q0aa") && !pieceName(std::string(63, 'a') + "G") && !partId("../x"), "names that could lead elsewhere are refused");
    State s, u;
    s.song = p.song; s.me = p.id; s.myName = "Ana"; s.seq = 9; s.top = 30; s.at = 4; s.recs["t1a"] = {x, {"t9"}, "p", "e", "c"}; s.recs["t1a"].part.say = {}; s.says["t1a"] = x.say; s.used["t1a"] = 8; s.mine = {"t1a"}; s.edited = {"t2b"}; s.order = p.order; s.offers = p.offers;
    q.id = "bbbbbbbbbb"; s.people[q.id] = q;
    check(readState(stateValue(s), u) && fm::json::toText(stateValue(u)) == fm::json::toText(stateValue(s)) && u.recs["t1a"].core == "c" && u.at == 4, "this computer's notes too");
  }

  std::printf("---- a song in parts\n");
  {
    Mate a(out + "/parts/a", "Ana", "song000001");
    a.sounds["akick"] = "kick";
    a.song.load(J(kSong1));
    const Cuts c = a.cuts();
    check(c.parts.size() == 5 && c.order.size() == 4, "four tracks and the song");
    const Value bass = c.parts.at("tbass").extra, song = c.parts.at(kSong).piece;
    check(bass.get("a").get("pauto").get("t:tbass:vol").size() == 2 && !song.get("pauto").get("t:tbass:vol").isArr() && song.get("pauto").get("m:vol").isArr(), "automation goes with its track, the master's with the song");
    check(bass.get("lib").get("casts").size() == 1 && bass.get("lib").get("wtu").size() == 1, "what its instrument was made of goes along, and nothing else");
    check(c.parts.at("tdrums").extra.get("slots").get("sc1").isObj() && c.parts.at("tdrums").sounds.count("akick"), "launcher clips and sounds too");
    check(!song.get("loop").isBool() && !song.get("click").isBool() && !song.get("tracks").isArr() && song.get("sections").isArr() && song.get("ses").get("sl").size() == 0, "the loop and the click stay here");
    check(!c.parts.at("tbass").piece.get("solo").isBool(), "solo stays here");
    check(a.cuts().parts.at("tbass").extraHash == c.parts.at("tbass").extraHash, "cut again: the same");
    a.setKey("tbass", "solo", Value::boolean(true));
    a.setTop("loop", Value::boolean(false));
    const Cuts d = a.cuts();
    check(d.parts.at("tbass").pieceHash == c.parts.at("tbass").pieceHash && d.parts.at(kSong).pieceHash == c.parts.at(kSong).pieceHash, "solo and loop change no part");
    Coming all;
    for (auto& [id, p] : c.parts) all.parts[id] = {p.piece, p.extra, ""};
    all.order = c.order;
    Mate b(out + "/parts/b", "Ben", "song000001");
    b.sounds = a.sounds;
    b.song.load(layInto(fm::emptyObj(), all));
    check(b.text() == a.text(), "a song made of its parts is the same song");
    std::map<std::string, std::string> names{{"akick", "anew"}};
    check(renamed(c.parts.at("tdrums").piece, names).get("clips").at(0).get("buf").str() == "anew", "a sound gets another name");
  }

  std::printf("---- the guard\n");
  {
    const Value r = J(kSong1);
    auto had = [&](std::set<std::string> locked) { return [locked](const std::string& id) { return !locked.count(id); }; };
    auto T = [&](const std::string& id, const std::string& k, Value v) { std::vector<Value> L; for (size_t i = 0; i < 4; ++i) { Value t = r.get("tracks").at(i); if (t.get("id").str() == id) t = with(t, k, v); L.push_back(t); } return with(r, "tracks", fm::makeArr(std::move(L))); };
    const std::set<std::string> ben = {"tbass"}, song = {kSong};
    check(touches(r, T("tbass", "vol", Value::num(1)), had(ben)) == "tbass", "a change to a track somebody else has is refused");
    check(touches(r, T("tdrums", "vol", Value::num(1)), had(ben)).empty(), "one to my own goes in");
    for (const char* k : {"solo", "fold", "lanes"}) check(touches(r, T("tbass", k, Value::num(1)), had(ben)).empty(), std::string("how it looks here goes in: ") + k);
    check(touches(r, with(r, "bpm", Value::num(99)), had(song)) == kSong && touches(r, with(r, "bpm", Value::num(99)), had(ben)).empty(), "tempo belongs to the song");
    check(touches(r, with(r, "loop", Value::boolean(false)), had(song)).empty(), "the loop to nobody");
    Value au = with(r.get("pauto"), "t:tbass:vol", J("[[0,1]]"));
    check(touches(r, with(r, "pauto", au), had(ben)) == "tbass" && touches(r, with(r, "pauto", au), had(song)).empty(), "a track's automation is the track's");
    check(touches(r, with(r, "pauto", with(r.get("pauto"), "m:vol", J("[]"))), had(song)) == kSong, "the master's is the song's");
    const Value ses = r.get("ses"), slots = with(ses, "sl", with(ses.get("sl"), "tbass", J("{\"sc1\":{\"id\":\"q\"}}")));
    check(touches(r, with(r, "ses", slots), had(ben)) == "tbass" && touches(r, with(r, "ses", slots), had(song)).empty(), "launcher clips are the track's");
    auto L = [&](std::vector<int> o) { std::vector<Value> v; for (int i : o) v.push_back(r.get("tracks").at((size_t)i)); return with(r, "tracks", fm::makeArr(std::move(v))); };
    check(touches(r, L({0, 2, 3}), had(ben)) == "tbass", "deleting it is refused");
    check(touches(r, L({1, 0, 2, 3}), had(song)) == kSong && touches(r, L({1, 0, 2, 3}), had(ben)).empty(), "the order belongs to the song");
    std::vector<Value> more = {J(R"({"id":"tnew","clips":[]})")};
    for (size_t i = 0; i < 4; ++i) more.push_back(r.get("tracks").at(i));
    check(touches(r, with(r, "tracks", fm::makeArr(std::move(more))), had({"tdrums", "tbass", "tgrp", "tverb", kSong})).empty(), "a new track always goes in");
    std::vector<Value> dropV;
    for (size_t i = 0; i < 3; ++i) { Value t = r.get("tracks").at(i); if (i == 0) t = with(t, "sends", fm::emptyObj()); dropV.push_back(t); }
    check(touches(r, with(r, "tracks", fm::makeArr(std::move(dropV))), had({"tdrums"})).empty(), "my return goes, and the sends of others to it");
    const Value live = with(r, "live", J(R"({"on":1})"));
    auto clips = [&](const Value& root) { std::vector<Value> v; for (size_t i = 0; i < 4; ++i) v.push_back(i ? root.get("tracks").at(i) : with(root.get("tracks").at(0), "clips", fm::emptyArr())); return with(root, "tracks", fm::makeArr(std::move(v))); };
    check(touches(live, clips(live), had(song)) == kSong && touches(r, clips(r), had(song)).empty(), "clips of a Live page belong to the song");
    // what it costs: a big song, one knob
    std::vector<Value> big;
    for (int i = 0; i < 300; ++i) big.push_back(J("{\"id\":\"t" + std::to_string(i) + "\",\"vol\":1,\"clips\":[{\"id\":\"c\",\"notes\":[[1,2,3,4],[1,2,3,4]]}]}"));
    const Value R = with(r, "tracks", fm::makeArr(std::vector<Value>(big)));
    big[150] = with(big[150], "vol", Value::num(0.5));
    const Value S = with(R, "tracks", fm::makeArr(std::move(big)));
    size_t n = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 2000; ++i) n += touches(R, S, had(ben)).size();
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 2000;
    std::printf("     one edit in a song of 300 tracks: %.1f microseconds\n", us);
    check(!n && us < 200, "the guard costs next to nothing");
  }

  std::printf("---- two people, one folder\n");
  {
    const std::string box = out + "/two/box";
    fs::remove_all(u8(out + "/two"));
    fs::create_directories(u8(out + "/two"));
    Mate a(box, "Ana", "song000001"), b(box, "Ben", "song000001");
    a.sounds["akick"] = "kick";
    a.song.load(J(kSong1));
    check((bool)a.share->start({"song000001", "Tide", a.s.me, false}) && fs::exists(u8(box) / "Read Me.txt"), "the folder is made");
    a.send();
    b.look();
    check(b.text() == a.text() && b.sounds["akick"] == "kick", "Ben joins: the same song");
    check(a.s.holds("tbass") && !b.s.holds("tbass") && !b.setKey("tbass", "vol", Value::num(0.1)) && b.said == "tbass", "Ana has every track, Ben can change none");
    check(b.setKey("tbass", "solo", Value::boolean(true)), "but solo it");
    a.setKey("tbass", "vol", Value::num(0.3));
    a.setTop("bpm", Value::num(133));
    a.setTop("pauto", with(a.song.root().get("pauto"), "t:tbass:vol", J("[[0,0.9]]")));
    a.send();
    b.look();
    check(b.text() == a.text() && b.track("tbass").get("solo").boolean() && b.song.root().get("bpm").num() == 133, "changes arrive: level, tempo, automation. Solo stays");
    check(b.before.size() == 2 || b.before.size() == 1, "with a version from before");
    // asking, giving
    a.say("tbass", "give", b.s.me);
    b.look();
    check(b.s.holds("tbass") && b.setKey("tbass", "vol", Value::num(0.4)) && !a.setKey("tbass", "vol", Value::num(0.5)), "given: Ben can, Ana can't");
    check(!a.song.undo(), "Undo of a change to a track that was given away is refused");
    b.say("tdrums", "ask");
    a.look();
    check(a.s.asking("tdrums").size() == 1 && a.s.holds("tdrums"), "Ben asks for Drums");
    a.say("tdrums", "have");
    b.look();
    check(b.s.asking("tdrums").empty() && !b.s.holds("tdrums"), "Not now");
    b.say("tdrums", "ask");
    b.say("tdrums", "seize");
    a.look();
    check(!a.s.holds("tdrums") && b.s.holds("tdrums"), "Take anyway");
    b.send();
    a.look();
    check(a.text() == b.text() && a.track("tbass").get("vol").num() == 0.4, "Ben's Bass arrives");
    // a new track, in its place; a deleted return; the order
    b.add(J(R"({"id":"tkeys","name":"Keys","kind":"inst","vol":1,"solo":true,"clips":[]})"), 1);
    b.send();
    a.look();
    check(a.ids() == std::vector<std::string>({"tdrums", "tkeys", "tbass", "tgrp", "tverb"}) && !a.track("tkeys").get("solo").boolean() && !a.s.holds("tkeys"), "a new track arrives where it stands, not on solo");
    a.drop("tverb");
    a.send();
    b.look();
    check(b.ids().size() == 4 && !b.track("tdrums").get("sends").get("tverb").isNum() && b.s.holds("tdrums"), "a deleted return goes, and Ben's send to it");
    b.send();
    a.look();
    check(a.text() == b.text(), "and both have the same song");
    { std::vector<Value> T = a.tracks(); std::swap(T[0], T[3]); a.put(with(a.song.root(), "tracks", fm::makeArr(std::move(T)))); }
    check(a.s.unsent(a.cuts()) == std::vector<std::string>({kSong}), "another order is something to send");
    a.send();
    b.look();
    check(b.ids() == a.ids() && a.text() == b.text() && a.s.unsent(a.cuts()).empty() && b.s.unsent(b.cuts()).empty(), "it arrives");
    // undo of one's own work after something came
    b.setKey("tbass", "vol", Value::num(0.6));
    a.setTop("bpm", Value::num(90));
    a.send();
    b.look();
    check(b.song.undo() && b.track("tbass").get("vol").num() == 0.4 && b.song.root().get("bpm").num() == 90, "Undo takes back one's own change, not what came");
    b.song.redo();
    b.send();
    a.look();
    // a deleted track comes back with Undo
    a.add(J(R"({"id":"tpad","name":"Pad","kind":"inst","vol":1,"clips":[]})"));
    a.send(); b.look();
    a.drop("tpad"); a.send(); b.look();
    check(!b.track("tpad").isObj(), "deleted there too");
    a.song.undo(); a.send(); b.look();
    check(b.track("tpad").isObj() && a.s.holds("tpad") && a.text() == b.text(), "Undo brings it back for both");
    // both change one track: a free one taken twice while nobody is connected
    a.say("tpad", "give");
    b.look();
    Mate* first = &a; (void)first;
    fs::copy(u8(box), u8(box + " far"), fs::copy_options::recursive);
    b.share = std::make_unique<Share>(box + " far");
    a.say("tpad", "have"); a.setKey("tpad", "vol", Value::num(0.11)); a.send();
    b.say("tpad", "have"); b.setKey("tpad", "vol", Value::num(0.22)); b.send();
    for (int i = 0; i < 3; ++i) { sync(box, box + " far"); sync(box + " far", box); a.look(); b.look(); }
    const bool anaWins = a.s.holds("tpad");
    Mate &win = anaWins ? a : b, &lose = anaWins ? b : a;
    check(a.text() == b.text() && !lose.s.holds("tpad") && win.track("tpad").get("vol").num() == (anaWins ? 0.11 : 0.22), "both took a free track while apart: one wins, the same one for both");
    check(lose.s.offers.count("tpad") && lose.before.back().get("tracks").size() && win.s.people[lose.s.me].offers.count("tpad"), "the other version is offered and in Time Machine");
    b.share = std::make_unique<Share>(box);
  }

  std::printf("---- a damaged folder\n");
  {
    const std::string box = out + "/bad/box", away = out + "/bad/far";
    fs::remove_all(u8(out + "/bad"));
    fs::create_directories(u8(out + "/bad"));
    Mate a(box, "Ana", "song000001"), b(away, "Ben", "song000001");
    a.sounds["akick"] = std::string(5000, 'k');
    a.song.load(J(kSong1));
    a.share->start({"song000001", "Tide", a.s.me, false});
    a.send();
    const fs::path P = u8(away) / "Fortuan";
    check(b.share->look("song000001", b.s.me, {}, 0).answer.kind == Answer::Offline, "no folder: said, nothing done");
    fs::create_directories(P / "people");
    check(b.share->look("song000001", b.s.me, {}, 0).answer.kind == Answer::Missing, "an empty folder is no song without tracks");
    b.look();
    check(b.song.root().size() == 0, "nothing was taken");
    fs::copy_file(u8(box) / "Fortuan" / "together.json", P / "together.json");
    const std::string mine = slurp(u8(box) / "Fortuan" / "people" / (a.s.me + ".json"));
    spit(P / "people" / (a.s.me + ".json"), mine.substr(0, mine.size() / 2));
    b.look();
    check(b.halves == 1 && b.song.root().size() == 0, "half a person's file waits");
    spit(P / "people" / (a.s.me + ".json"), mine);
    b.look();
    check(b.waiting > 0 && b.song.root().size() == 0, "a file without its pieces waits: " + std::to_string(b.waiting));
    std::vector<fs::path> pieces;
    for (auto& e : fs::directory_iterator(u8(box) / "Fortuan" / "pieces")) pieces.push_back(e.path());
    std::sort(pieces.begin(), pieces.end());
    for (size_t i = 0; i < pieces.size(); ++i) spit(P / "pieces" / pieces[i].filename(), i ? slurp(pieces[i]) : slurp(pieces[i]).substr(0, 10));
    b.look();
    check(b.waiting == 1 && b.song.root().size() == 0, "one wrong piece holds all of it up");
    spit(P / "pieces" / pieces[0].filename(), slurp(pieces[0]));
    b.look();
    check(b.waiting == 0 && b.text() == a.text(), "then it is whole and arrives");
    // names a sync program makes
    const std::string wrong = "{\"nonsense\"";
    for (const char* n : {" (Ben's conflicted copy).json", " 2.json", ".sync-conflict-20261229-101010-ABCDEFG.json", ".json.part"}) spit(P / "people" / (a.s.me + n), mine);
    spit(P / "people" / ("." + a.s.me + ".json.icloud"), wrong);
    spit(P / "pieces" / (pieces[0].filename().string() + " 2"), wrong);
    spit(P / "pieces" / ".~7.tmp", wrong);
    const std::string was = b.text();
    b.now = 1e9;
    b.look();
    b.now += 20 * 86400.0;
    b.look();
    check(b.text() == was && b.halves == 0 && b.s.people.size() == 1 && fs::exists(P / "people" / (a.s.me + " 2.json")) && fs::exists(P / "pieces" / ".~7.tmp"), "copies and leftovers of sync programs are not read and not deleted");
    // clocks
    for (auto& e : fs::recursive_directory_iterator(u8(box))) if (e.is_regular_file()) fs::last_write_time(e.path(), fs::file_time_type::clock::now() - std::chrono::hours(24 * 365 * 30));
    for (auto& e : fs::recursive_directory_iterator(P)) if (e.is_regular_file()) fs::last_write_time(e.path(), fs::file_time_type::clock::now() + std::chrono::hours(24 * 365));
    a.now = 5; b.now = 1;
    a.setTop("bpm", Value::num(77)); a.send();
    sync(box, away); b.look(); sync(away, box); a.look();
    check(b.song.root().get("bpm").num() == 77 && a.text() == b.text(), "clocks that are wrong by years change nothing");
    // gone and back
    fs::rename(u8(away), u8(away + " away"));
    b.look();
    check(b.text() == a.text() && !fs::exists(u8(away)), "the folder is gone: the song stays, and no new folder is made");
    fs::rename(u8(away + " away"), u8(away));
    b.look();
    check(b.text() == a.text(), "and back");
    // the same person on two computers: a copied settings folder
    Mate c(away, "Ana", "song000001");
    c.sounds = a.sounds;
    c.song.load(a.song.root());
    c.s = a.s;
    c.setTop("bpm", Value::num(50));
    a.setTop("bpm", Value::num(60)); a.send(); a.setTop("bpm", Value::num(61)); a.send();
    sync(box, away);
    const std::string id = c.s.me;
    c.look();
    check(c.s.me != id && c.s.people.count(id), "a person's file that is newer than this computer knows: it gets a name of its own");
    c.send();
    for (int i = 0; i < 3; ++i) { sync(box, away); sync(away, box); a.look(); b.look(); c.look(); }
    check(a.text() == b.text() && a.text() == c.text(), "and all three agree in the end");
    const double bpm = a.song.root().get("bpm").num();
    check((bpm == 61 && c.before.back().get("bpm").num() == 50) || (bpm == 50 && a.before.back().get("bpm").num() == 61), "neither change is lost");
    // old pieces
    size_t n = 0;
    auto count = [&] { size_t k = 0; for (auto& e : fs::directory_iterator(u8(box) / "Fortuan" / "pieces")) k += e.is_regular_file(); return k; };
    a.now = 2e9;
    a.setTop("bpm", Value::num(62.5)); a.send(); a.look();
    n = count();
    a.setTop("bpm", Value::num(62)); a.send();
    sync(box, away); b.look(); c.look(); sync(away, box); a.look();
    a.now += 13 * 86400.0;
    a.setTop("bpm", Value::num(63)); a.send();
    check(count() >= n, "pieces nobody names stay two weeks");
    sync(box, away); b.look(); c.look(); sync(away, box); a.look();
    a.now += 15 * 86400.0;
    a.setTop("bpm", Value::num(64)); a.send(); a.look();
    a.setTop("bpm", Value::num(65)); a.send(); a.look();
    check(count() < n + 6, "then they go: " + std::to_string(n) + " -> " + std::to_string(count()));
    std::set<std::string> named;
    for (auto& e : fs::directory_iterator(u8(box) / "Fortuan" / "people")) { Person p; if (e.path().filename().string().size() == 15 && readPerson(slurp(e.path()), p)) { auto x = p.pieces(); named.insert(x.begin(), x.end()); } }
    bool there = true;
    for (auto& h : named) there &= fs::exists(u8(box) / "Fortuan" / "pieces" / h);
    check(there, "every piece somebody names is there");
    // join from any single file
    bool any = true;
    for (Mate* m : {&a, &b, &c}) {
      m->look();
      const std::string one = out + "/bad/one-" + m->s.me;
      sync(m->dir, one);
      for (auto& e : fs::directory_iterator(u8(one) / "Fortuan" / "people")) if (e.path().filename().string() != m->s.me + ".json") fs::remove(e.path());
      Mate j(one, "Dan", "song000001");
      j.look();
      any &= j.text() == m->text();
      if (j.text() != m->text()) std::printf("---- %s\n%s\n---- joined\n%s\n", m->s.myName.c_str(), m->text().c_str(), j.text().c_str());
    }
    check(any, "one person's file is enough to join from");
  }
}

inline void offerTests(const std::string& out) {
  std::printf("---- send and accept\n");
  const std::string box = out + "/offers/box";
  fs::remove_all(u8(out + "/offers"));
  fs::create_directories(u8(out + "/offers"));
  Mate a(box, "Ana", "song000001"), b(box, "Ben", "song000001"), c(box, "Cem", "song000001");
  a.sounds["akick"] = "kick";
  a.song.load(J(kSong1));
  a.share->start({"song000001", "Tide", a.s.me, false});
  a.send(); b.look(); c.look();
  a.mode("offers");
  b.look();
  check(b.s.free() && !b.s.locked("tbass") && b.offers().empty(), "Ana switches: Ben hears it, everybody may change everything" + b.offerText());
  check(b.setKey("tbass", "vol", Value::num(0.31)) && b.s.unsent(b.cuts()) == std::vector<std::string>({"tbass"}), "Ben changes Ana's Bass");
  b.send();
  std::string was = a.text();
  a.look();
  check(a.text() == was && a.offer("tbass", b.s.me) && !a.offer("tbass")->fresh, "it comes as an offer, Ana's song stays as it is");
  { std::string p, e; const Offer o = *a.offer("tbass"); a.share->get(o.what.piece, p); a.share->get(o.what.extra, e); const Cuts k = a.cuts(); check(changedWords(&k.parts.at("tbass"), J(p), J(e)) == "mix", "what changed: mix"); }
  const size_t before = a.before.size();
  a.takeIt(*a.offer("tbass"));
  check(a.track("tbass").get("vol").num() == 0.31 && a.before.size() == before + 1 && a.offers().empty() && a.s.unsent(a.cuts()).empty(), "Take it: it is in, the song from before is kept");
  b.look();
  check(b.offers().empty(), "and Ben hears no news from that");
  // both change it
  a.setKey("tbass", "vol", Value::num(0.41)); a.send();
  b.setKey("tbass", "pan", Value::num(0.2)); b.look();
  check(b.offer("tbass") && b.track("tbass").get("pan").num() == 0.2, "Ben's own change, not sent yet, is not written over");
  b.leaveIt(*b.offer("tbass"));
  check(b.offers().empty(), "Leave it: gone");
  b.look();
  check(b.offers().empty() && b.track("tbass").get("vol").num() == 0.31, "and stays gone, Ben's stays");
  b.send(); a.look();
  check(a.offer("tbass") && kept(a.s, "tbass", b.s.me), "Ana gets Ben's, and hears that he kept his");
  a.leaveIt(*a.offer("tbass"));
  c.look();
  check(c.offers().size() == 2, "Cem may choose between both: " + std::to_string(c.offers().size()));
  c.takeIt(*c.offer("tbass", b.s.me));
  check(c.track("tbass").get("pan").num() == 0.2 && c.offer("tbass", a.s.me), "he takes Ben's, Ana's still waits");
  c.takeIt(*c.offer("tbass", a.s.me));
  check(c.track("tbass").get("vol").num() == 0.41 && c.offers().empty(), "then Ana's: Ben's doesn't come again");
  a.setKey("tbass", "vol", Value::num(0.42)); a.send(); b.look();
  check(b.offer("tbass"), "a newer one of Ana's is offered again");
  b.leaveIt(*b.offer("tbass"));
  // a leave that nobody made: a version of his before a refusal is no news
  a.look();
  check(a.offers().empty(), "Ben's refusal is no offer");
  // new, deleted
  a.add(J(R"({"id":"thall","name":"Hall","kind":"return","vol":1,"clips":[]})"));
  a.setKey("tdrums", "sends", J(R"({"tverb":0.5,"thall":0.7})"));
  a.send(); b.look();
  check(b.offer("thall") && b.offer("thall")->fresh && !b.track("thall").isObj(), "a new track is an offer");
  b.takeIt(*b.offer("tdrums"));
  check(!b.track("tdrums").get("sends").get("thall").isNum() && b.s.unsent(b.cuts()).empty(), "a send to a track that wasn't taken is off, and no change of Ben's");
  b.takeIt(*b.offer("thall"));
  check(b.track("tdrums").get("sends").get("thall").num() == 0.7 && b.offers().empty(), "it comes back with the track");
  a.drop("thall"); a.send(); b.look();
  check(b.track("thall").isObj() && b.offer("thall") && b.offer("thall")->gone, "a deleted track stays, and the deletion is an offer");
  b.leaveIt(*b.offer("thall"));
  a.look();
  check(!a.offer("thall"), "Ben keeps it, and Ana is not asked again");
  c.look();
  check(!c.track("thall").isObj() && c.offer("thall") && c.offer("thall")->fresh, "Cem can have it");
  b.setKey("thall", "vol", Value::num(0.5)); b.send(); a.look();
  check(a.offer("thall") && a.offer("thall")->fresh, "changed since: offered to Ana as new");
  // order, song
  { std::vector<Value> T = b.tracks(); std::swap(T[0], T[1]); b.put(with(b.song.root(), "tracks", fm::makeArr(std::move(T)))); }
  b.setTop("bpm", Value::num(101)); b.send(); was = a.text(); a.look();
  check(a.text() == was && a.offer(kSong), "tempo and order are one offer: Song");
  a.takeIt(*a.offer(kSong));
  check(a.song.root().get("bpm").num() == 101 && a.ids()[0] == b.ids()[0], "taken: both");
  { std::vector<Value> T = a.tracks(); std::swap(T[0], T[1]); a.put(with(a.song.root(), "tracks", fm::makeArr(std::move(T)))); }
  a.send(); b.look();
  check(b.offer(kSong), "the order alone is one, too");
  { State u; check(readState(stateValue(b.s), u) && u.free() && fm::json::toText(stateValue(u)) == fm::json::toText(stateValue(b.s)), "this computer's notes keep the mode and what was left"); }
  // joining
  Mate d(box, "Dan", "song000001");
  d.look();
  check(d.track("tbass").isObj() && d.s.free(), "Dan joins and gets every track");
  // back to turns: Ben left Ana's Bass and Ana has the turn
  b.setKey("tbass", "pan", Value::num(0.3)); b.send();
  const double ana = a.track("tbass").get("vol").num();
  a.mode("turns");
  for (int i = 0; i < 3; ++i) for (Mate* m : {&a, &b, &c, &d}) { m->send(); m->look(); }
  check(a.track("tbass").get("vol").num() == ana && b.track("tbass").get("vol").num() == ana && c.text() == a.text() && b.text() == a.text() && d.text() == a.text(), "back to turns: whoever has a track, has it for all");
  check(b.s.offers.count("tbass") && a.offer("tbass"), "Ben's waits as an offer to Ana");
  check(!c.offer("tbass") && !b.offer("tbass"), "and to nobody else");
  if (!a.offer("tbass")) return;
  a.takeIt(*a.offer("tbass"));
  check(a.track("tbass").get("pan").num() == 0.3 && a.s.unsent(a.cuts()).size() == 1, "she takes it: her change, not sent yet");
  a.send(); b.look(); c.look();
  check(b.text() == a.text() && b.s.offers.empty() && a.offers().empty() && c.text() == a.text(), "sent, everybody has it and the offer is over");
}

// ---- three people, a folder each, and a sync program that brings some files late and some cut off. how: 0 turns, 1 send and
// accept, 2 somebody changes the way of working now and then
inline void fuzz(const std::string& out, int rounds, unsigned seed, int how = 0) {
  static const char* const kHow[] = {"turns", "send and accept", "both ways"};
  std::printf("---- %d rounds with three people, %s, seed %u\n", rounds, kHow[how], seed);
  std::mt19937 g(seed);
  auto R = [&](unsigned n) { return g() % n; };
  const std::string base = out + "/fuzz" + std::to_string(how) + "-" + std::to_string(seed);
  fs::remove_all(u8(base));
  std::vector<std::unique_ptr<Mate>> M;
  for (const char* n : {"Ana", "Ben", "Cem"}) M.push_back(std::make_unique<Mate>(base + "/" + n, n, "song000001"));
  for (auto& m : M) for (char& c : m->s.me) c = (char)('a' + R(26));  // the same run again for the same seed
  M[0]->sounds["akick"] = "kick";
  M[0]->song.load(J(kSong1));
  M[0]->share->start({"song000001", "Tide", M[0]->s.me, false});
  M[0]->send();
  for (int i = 1; i < 3; ++i) { sync(M[0]->dir, M[(size_t)i]->dir); M[(size_t)i]->look(); }
  if (how == 1) M[0]->mode("offers");
  int taken = 0, left = 0, over = 0;
  int made = 0, edits = 0, refused = 0, sends = 0, takes = 0, halves = 0;
  auto worth = [](const std::string& id, const Value& piece) { return id + "=" + std::to_string(piece.get(id == kSong ? "bpm" : "vol").num()); };
  struct Sent { std::string part, piece; Seen rev; };
  std::map<std::string, Sent> sent;  // by piece
  std::vector<Sent> offers;          // ever
  std::map<std::string, std::vector<Seen>> saw;  // person + part -> versions they had
  auto note = [&](Mate& m) {
    for (auto& [id, r] : m.s.recs) if (auto& L = saw[m.s.me + id]; L.empty() || L.back() != r.part.rev) L.push_back(r.part.rev);
    for (auto& [id, r] : m.s.recs) if (std::string t; r.part.rev.count(m.s.me) && m.share->get(r.part.piece, t)) sent[id + r.part.piece + r.part.extra] = {id, worth(id, J(t)), r.part.rev};
    for (auto& [id, o] : m.s.offers) offers.push_back({id, o.piece, o.rev});
    for (auto& [id, x] : m.s.no) if (!x.empty()) offers.push_back({id, "", x});  // left by hand, or it lies in Time Machine: what went before Take it
    for (auto& [id, x] : m.s.left) if (auto y = m.s.says.find(id); m.s.free() || (y != m.s.says.end() && y->second.kind == "drop")) offers.push_back({id, "", x}); };  // deleted by hand by somebody who had it
  std::map<int, double> values;      // every value anybody ever set, and where it must be found
  for (int round = 0; round < rounds; ++round) {
    Mate& m = *M[R(3)];
    switch (R(12)) {
      case 0: case 1: case 2: {
        const auto ids = m.ids();
        if (ids.empty()) break;
        const std::string id = ids[R((unsigned)ids.size())];
        const double v = ++made;
        const bool in = R(5) ? m.setKey(id, "vol", Value::num(v)) : m.setTop("bpm", Value::num(v));
        in ? ++edits : ++refused;
        break;
      }
      case 3:
        if (R(3) == 0) { const std::string id = "tn" + std::to_string(++made); m.add(J("{\"id\":\"" + id + "\",\"name\":\"N\",\"vol\":1,\"clips\":[{\"id\":\"c\",\"buf\":\"a" + id + "\"}],\"sends\":{" + (m.track("tverb").isObj() ? "\"tverb\":1" : "") + "}}"), R(6)); m.sounds["a" + id] = "sound of " + id; }
        else if (R(4) == 0 && m.ids().size() > 3) m.drop(m.ids()[R((unsigned)m.ids().size())]);
        else if (m.ids().size() > 1) { auto T = m.tracks(); std::swap(T[0], T[R((unsigned)T.size())]); m.put(with(m.song.root(), "tracks", fm::makeArr(std::move(T)))); }
        break;
      case 4: m.send(); note(m); ++sends; break;
      case 5: { const size_t n = m.before.size(); const std::string was = m.text(); m.look(); over += m.s.free() && m.text() != was; note(m); takes += (int)(m.before.size() - n); break; }
      case 6: {
        if (how == 2 && R(12) == 0) { m.mode(m.s.free() ? "turns" : "offers"); note(m); break; }
        if (const auto L = m.offers(); !L.empty() && (m.s.free() || R(2))) {
          const Offer o = L[R((unsigned)L.size())];
          if (R(3)) { m.takeIt(o); ++taken; } else { m.leaveIt(o); offers.push_back({o.part, "", o.what.rev}); ++left; }
          note(m);
          break;
        }
        if (m.s.free()) break;
        const auto k = m.s.known();
        if (k.empty()) break;
        auto it = k.begin();
        std::advance(it, R((unsigned)k.size()));
        const std::string id = *it;
        const Holder h = m.s.holder(id);
        if (h.gone) break;
        if (m.s.holds(id)) {
          if (m.s.changed(id, m.cuts())) { m.send(); note(m); }  // Give asks for it
          if (m.s.holds(id)) m.say(id, R(4) ? "give" : "have", "");
          if (R(2) && m.s.holder(id).by.empty()) m.say(id, "give", M[R(3)]->s.me);
        } else if (h.by.empty()) m.say(id, "have");
        else { m.say(id, "ask"); if (R(3) == 0) m.say(id, "seize"); }
        break;
      }
      case 7: if (R(2)) m.song.undo(); else m.song.redo(); break;
      default: {  // the sync program: some files, one of them cut off
        Mate& to = *M[R(3)];
        if (&to == &m) break;
        std::vector<fs::path> files;
        for (auto& e : fs::recursive_directory_iterator(u8(m.dir))) if (e.is_regular_file()) files.push_back(e.path());
        std::shuffle(files.begin(), files.end(), g);
        if (R(3)) files.resize(files.size() * R(100) / 100);
        for (auto& f : files) {
          const fs::path t = u8(to.dir) / fs::relative(f, u8(m.dir));
          std::string a = slurp(f);
          Person p, q;
          std::error_code ec;
          if (f.filename().string().size() == 15 && fs::exists(t, ec) && readPerson(slurp(t), q) && (!readPerson(a, p) || p.seq <= q.seq)) continue;
          if (f.filename().string() == to.s.me + ".json") continue;  // nobody but its computer writes it
          if (fs::exists(t, ec) && (slurp(t) == a || (pieceName(f.filename().string()) && fn::ai::sha256(slurp(t).data(), slurp(t).size()) == f.filename().string()))) continue;
          if (R(40) == 0) { a = a.substr(0, a.size() / 2); ++halves; if (pieceName(f.filename().string()) && fs::exists(t, ec)) continue; }
          spit(t, a);
        }
        break;
      }
    }
  }
  // all files everywhere, everything sent and taken
  std::string last;
  int turns = 0;
  const bool free = how == 1;
  if (how == 2) { for (int i = 0; i < 3; ++i) { for (auto& x : M) for (auto& y : M) if (x != y) sync(x->dir, y->dir); for (auto& x : M) x->look(false); } M[0]->mode("turns"); note(*M[0]); }
  if (free) {
    for (int k = 0; k < 3; ++k) { for (auto& x : M) for (auto& y : M) if (x != y) sync(x->dir, y->dir); for (auto& x : M) { x->send(); note(*x); } }
    for (auto& x : M) { x->s.no.clear(); }  // everybody thinks again about what was left
    for (size_t i = 0; i < 3; ++i) {
      Mate& x = *M[i];
      x.look();
      int n = 0;
      for (; n < 400; ++n) {
        const auto L = x.offers();
        auto o = std::find_if(L.begin(), L.end(), [&](const Offer& f) { return !i || std::count(f.by.begin(), f.by.end(), M[0]->s.me); });
        if (o == L.end()) break;
        x.takeIt(*o);
      }
      check(n < 400, x.s.myName + " takes " + std::to_string(n) + " offers, and then there are none");
      x.send(); note(x);
      for (auto& y : M) if (y.get() != &x) sync(x.dir, y->dir);
    }
    for (auto& x : M) x->look();
  }
  for (; turns < 30; ++turns) {
    for (auto& x : M) for (auto& y : M) if (x != y) sync(x->dir, y->dir);
    for (auto& x : M) { x->send(); x->look(); note(*x); }
    std::string now;
    for (auto& x : M) for (auto& [id, p] : x->s.recs) now += id + p.part.piece + p.part.extra;
    for (auto& x : M) now += x->text();
    if (now == last) break;
    last = now;
  }
  std::printf("     %d edits, %d refused, %d sends, %d times taken in, %d files cut off, quiet after %d turns, %zu tracks\n", edits, refused, sends, takes, halves, turns, M[0]->ids().size());
  if (how) std::printf("     %d offers taken, %d left\n", taken, left);
  check(!over, "in send and accept, looking changes nobody's song");
  auto content = [&](Mate& m) { const std::string t = m.text(); return free ? t.substr(t.find('\n')) : t; };  // (the order comes with Song only)
  const bool same = content(*M[0]) == content(*M[1]) && content(*M[1]) == content(*M[2]);
  check(same, "all three have the same song");
  if (!same) {
    std::set<std::string> parts;
    std::vector<Cuts> C;
    for (auto& x : M) { C.push_back(x->cuts()); for (auto& [id, c] : C.back().parts) parts.insert(id); }
    for (auto& id : parts) {
      std::set<std::string> v;
      for (auto& c : C) v.insert(c.parts.count(id) ? fm::json::toText(c.parts.at(id).piece) + fm::json::toText(c.parts.at(id).extra) : "none");
      if (v.size() < 2) continue;
      std::printf("  %s\n", id.c_str());
      for (size_t i = 0; i < 3; ++i) {
        const Holder h = M[i]->s.holder(id);
        std::string rev, piece;
        if (auto r = M[i]->s.recs.find(id); r != M[i]->s.recs.end()) for (auto& [k, n] : r->second.part.rev) rev += k.substr(0, 2) + std::to_string(n) + " ";
        std::printf("    %s %s: by %s from %s n %d%s, rev %s %s, changed %d\n", M[i]->s.myName.c_str(), M[i]->s.me.c_str(), h.by.c_str(), h.from.c_str(), (int)h.n, h.gone ? " gone" : "", rev.c_str(), C[i].parts.count(id) ? C[i].parts.at(id).pieceHash.substr(0, 6).c_str() : "none", (int)M[i]->s.changed(id, C[i]));
        for (auto& [who, p] : M[i]->s.people) if (auto x = p.parts.find(id); x != p.parts.end()) { std::string t; for (auto& [k, n] : x->second.rev) t += k.substr(0, 2) + std::to_string(n) + " "; std::printf("      %s has rev %s %s say %s %d\n", p.name.c_str(), t.c_str(), x->second.piece.substr(0, 6).c_str(), x->second.say.kind.c_str(), (int)x->second.say.n); }
      }
    }
    for (auto& x : M) { std::string o; for (auto& i : x->ids()) o += i + ","; std::printf("  %s %s (waiting %d, halves %d, seq %d)\n", x->s.myName.c_str(), o.c_str(), x->waiting, x->halves, (int)x->s.seq); }
  }
  bool quiet = true;
  for (auto& x : M) quiet &= x->s.unsent(x->cuts()).empty() && !planOf(x->s, x->cuts()).any();
  if (!free) check(quiet, "and nothing is left to send or to take");
  // every version that was ever sent is the current one, went into it, is offered, or lies in Time Machine
  for (auto& x : M) for (auto& [id, r] : x->byHand) offers.push_back({id, "", r});
  size_t lost = 0;
  std::set<std::string> kept;
  for (auto& x : M) {
    for (const Value& r : x->before) {
      Cutter c;
      Beside b;
      const Cuts k = c.cut(r, b);
      for (auto& [id, p] : k.parts) kept.insert(worth(id, p.piece));
    }
  }
  for (auto& [key, v] : sent) {
    bool ok = kept.count(v.piece);
    for (auto& x : M) if (auto r = x->s.recs.find(v.part); r != x->s.recs.end()) { const Order o = orderOf(r->second.part.rev, v.rev); ok |= o == Order::After || o == Order::Same; }
    for (auto& o : offers) if (o.part == v.part) { const Order k = orderOf(o.rev, v.rev); ok |= k == Order::After || k == Order::Same; }
    for (auto& x : M) { const Holder h = x->s.holder(v.part); if (h.gone) for (auto& r : saw[h.from + v.part]) { const Order k = orderOf(r, v.rev); ok |= k == Order::After || k == Order::Same; } }  // deleted by somebody who had it
    if (!ok) {
      ++lost;
      auto seen = [](const Seen& r) { std::string t; for (auto& [k, n] : r) t += k.substr(0, 2) + std::to_string(n) + " "; return t; };
      std::printf("     lost: %s, rev %s\n", v.piece.c_str(), seen(v.rev).c_str());
      for (auto& x : M) {
        const Holder h = x->s.holder(v.part);
        std::printf("       %s %s: by %s from %s%s\n", x->s.myName.c_str(), x->s.me.c_str(), h.by.c_str(), h.from.c_str(), h.gone ? " gone" : "");
        for (auto& r : saw[x->s.me + v.part]) std::printf("         had %s\n", seen(r).c_str());
      }
    }
  }
  check(!lost, "none of " + std::to_string(sent.size()) + " versions is lost");
}
}  // namespace rules
