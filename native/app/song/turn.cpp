// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a clip that turns around (Ilja's pick BN1, 27 Dec 2026). Bounce puts the audio in front and keeps what it was
// made from behind it, in the same clip: its notes, or the audio clip with its edits and effects. Turned back, the audio stays
// behind the notes. Docs: docs/native-ui/clip-editing.md, "Bounce".
//
// In the song:
//   c.join   1: this audio already holds its track's effects, 2: and the fader and pan (engine: AClip::join). Only on that track
//   c.turn   {back: [clips], gn, snd, tail, key, l, at, x}: what is behind the audio. back: the clips it was made from (a repeated
//            clip: all its repeats), their starts counted from the bounce's own. gn: the gain it needs to be as loud as it was
//            (dB). snd, tail: the bounce's settings. key: what it was made of (turnKey). l: its length then, at: its place then.
//            x: beats that were cut off its recording since (Crop). st: half steps the song's key moved it since (song_key.cpp)
//   c.fwd    {c: the audio clip, rel, o}: what is in front of these notes. rel: this clip's start in the bounce, o: its offset then
// Places are counted in the content of the bounce, so what is cut, moved or slipped on one side shows on the other.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "edits.h"
#include "json.h"
#include "scene.h"
#include "song/arrange_time.h"
#include "song/song.h"

namespace fn::song {
namespace {
using fm::Seg;
using fm::Value;

double num(const Value& v, double d = 0) { return v.tag() == Value::Num ? v.num() : d; }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
Value N(double v) { return Value::num(v); }
double round6(double v) { return std::round(v * 1e6) / 1e6; }
Value with(const Value& o, const char* k, const Value& v) { return fm::objWith(o, fm::key(k), v); }
Value without(const Value& o, const char* k) { return o.find(k) ? fm::objWithout(o, fm::key(k)) : o; }
bool isMidi(const Value& c) { return c.get("notes").isArr(); }
double startOf(const Value& c) { return num(c.get("start")); }
double lenOf(const Value& c) { return num(c.get("len"), 4); }

// where the clip's content begins in the song
double originOf(const Value& c, const TempoMap& tempo) {
  const double s = startOf(c), off = num(c.get("off"));
  return tempo.on() && clipRunsFree(c) ? tempo.unline(tempo.line(s) - off) : s - off;
}
// a clip that begins d beats later, its content where it was
Value cutFront(Value c, double d, const TempoMap& tempo) {
  if (d <= 1e-9) return c;
  const double s = startOf(c);
  const double by = tempo.on() && clipRunsFree(c) ? tempo.line(s + d) - tempo.line(s) : d;
  c = clipEnvMoved(std::move(c), [d](double b) { return b - d; });
  c = with(with(with(c, "start", N(s + d)), "len", N(lenOf(c) - d)), "off", N(round6(num(c.get("off")) + by)));
  if (c.find("fi")) c = with(c, "fi", N(0));
  return c;
}

// the fields that are the clip's own on either side: they go along when it turns
const char* const kOwn[] = {"name", "note", "color", "mute", "lock", "tie"};
Value ownFrom(Value c, const Value& from) {
  for (const char* k : kOwn) c = from.find(k) ? with(c, k, from.get(k)) : without(c, k);
  return c;
}
}  // namespace

Value turnCropped(Value c, double beats) {
  if (const Value t = c.get("turn"); t.isObj()) c = with(c, "turn", with(t, "x", N(num(t.get("x")) + beats)));
  return c;
}
Value turnDropped(Value c) { return without(without(std::move(c), "turn"), "fwd"); }
Value turnStretched(Value c, double k, const std::function<Value(Value, double)>& stretched) {
  auto scaled = [k](Value o, std::initializer_list<const char*> keys) { for (const char* q : keys) if (o.find(q)) o = with(o, q, N(num(o.get(q)) * k)); return o; };
  if (Value t = c.get("turn"); t.isObj()) {
    std::vector<Value> back;
    for (size_t i = 0; i < t.get("back").size(); ++i) back.push_back(with(stretched(t.get("back").at(i), k), "start", N(startOf(t.get("back").at(i)) * k)));
    c = with(c, "turn", with(scaled(t, {"l", "x"}), "back", fm::makeArr(std::move(back))));
  }
  return without(c, "fwd");  // the notes are another length now: the audio is made again when it is asked for
}

// what a bounce of these clips is made of: their content, the instrument, and what is in the sound of the track. Two with the same
// key sound the same when they lie at the same distance from each other
std::string Song::turnKey(int ti, const std::vector<Value>& clips, int snd) const {
  const Value t = trackValue(ti), S = value();
  std::vector<Value> parts;
  bool timed = false;
  for (Value c : clips) {
    timed = timed || isMidi(c) || fm::scene::truthy(c.get("warp").get("on"));
    for (const char* k : kOwn) c = without(c, k);
    for (const char* k : {"id", "start", "len", "off", "link", "rg", "rgL", "rgO", "fwd", "turn", "vers", "ver", "wg"}) c = without(c, k);
    parts.push_back(c);
  }
  parts.push_back(N(snd));
  parts.push_back(t.get("inst"));
  for (size_t i = 0; i < t.get("fx").size(); ++i)
    if (snd > 0 || fm::scene::noteFxType(text(t.get("fx").at(i).get("type")))) parts.push_back(t.get("fx").at(i));
  parts.push_back(t.get("fxByp"));
  if (snd > 0) for (const char* k : {"trim", "trimIn"}) parts.push_back(t.get(k));
  if (snd > 1) for (const char* k : {"vol", "pan", "split", "vca", "width", "phase", "bmono"}) parts.push_back(t.get(k));
  parts.push_back(t.get("mods"));
  if (timed) { parts.push_back(N(bpm)); for (const auto& p : tempo.pts) { parts.push_back(N(p.b)); parts.push_back(N(p.bpm)); } }
  if (const fm::ObjRep* o = S.get("pauto").obj())
    for (uint32_t i = 0; i < o->size(); ++i) {
      const std::string& k = fm::keyText(o->keyAt(i));
      if (k.rfind("t:" + tracks[(size_t)ti].id + ":", 0) != 0 || !o->valAt(i).size()) continue;
      parts.push_back(Value::str(k));
      parts.push_back(o->valAt(i));
    }
  return standbySig(fm::json::toText(fm::makeArr(std::move(parts))), "", 0);
}

// it sounds the same wherever it stands: nothing on its track moves with the song
bool Song::turnAnywhere(int ti) const {
  if (tempo.on() || trackValue(ti).get("mods").size()) return false;
  if (const fm::ObjRep* o = value().get("pauto").obj())
    for (uint32_t i = 0; i < o->size(); ++i)
      if (fm::keyText(o->keyAt(i)).rfind("t:" + tracks[(size_t)ti].id + ":", 0) == 0 && o->valAt(i).size()) return false;
  return true;
}

Song::Sides Song::sidesOf(const std::string& id) const {
  Sides r;
  int ti, ci;
  if (!findClip(id, ti, ci)) return r;
  Value c = clipValue(id);
  std::vector<bool> notes;  // from this clip back
  for (Value b = c; b.isObj(); b = b.get("turn").get("back").at(0)) {
    notes.push_back(isMidi(b));
    if (!b.get("turn").get("back").size()) break;
  }
  r.at = (int)notes.size() - 1;
  std::reverse(notes.begin(), notes.end());
  for (Value f = c.get("fwd").get("c"); f.isObj(); f = f.get("fwd").get("c")) notes.push_back(isMidi(f));
  r.levels = (int)notes.size();
  r.notes = notes[0];
  return r;
}

// one step back: what is behind the audio clip `f`, cut to what is left of it
std::vector<Value> Song::turnedBack(const Value& f, bool copy) const {
  const Value T = f.get("turn"), B = T.get("back");
  const double org = originOf(f, tempo) - num(T.get("x")), s0 = startOf(f), e0 = s0 + lenOf(f);
  std::vector<Value> out;
  for (size_t i = 0; i < B.size(); ++i) {
    Value c = B.at(i);
    const double rel = startOf(c), s = org + rel, cutA = std::max(0.0, s0 - s), e = std::min(s + lenOf(c), e0);
    if (e - (s + cutA) < 1 / 64.0) continue;
    const double was = lenOf(c), o = num(c.get("off"));
    c = with(c, "start", N(s));
    c = cutFront(c, cutA, tempo);
    if (e < s + was - 1e-6) { c = with(c, "len", N(e - s - cutA)); if (c.find("fo")) c = with(c, "fo", N(0)); }
    c = with(with(c, "start", N(round6(startOf(c)))), "len", N(round6(lenOf(c))));
    if (copy) c = without(c, "link"); else c = linkedNow(c);
    if (B.size() == 1 && f.find("rg")) {  // the audio was repeated since: so are the notes
      c = with(with(with(c, "rg", f.get("rg")), "rgL", f.get("rgL")), "link", Value::str("lk" + text(f.get("rg"))));
      c = with(c, "rgO", N(round6(num(f.get("rgO")) + num(T.get("x")) + o)));
    }
    fm::ObjBuilder w;
    w.set(fm::key("c"), with(without(f, "turn"), "turn", without(T, "back")));
    w.set(fm::key("rel"), N(rel));
    w.set(fm::key("o"), N(o));
    out.push_back(with(ownFrom(c, f), "fwd", w.build()));
  }
  return out;
}

// one step forward: the audio in front of these clips; null = it was made of something else, it has to be bounced again
Value Song::turnedFront(int ti, const std::vector<Value>& G) const {
  if (G.empty()) return Value();
  const Value F = G[0].get("fwd").get("c"), T = F.get("turn");
  if (!F.isObj() || !T.isObj()) return Value();
  double org = 0, end = -1e300;
  for (size_t i = 0; i < G.size(); ++i) {
    const Value w = G[i].get("fwd");
    if (!w.isObj() || text(w.get("c").get("turn").get("key")) != text(T.get("key"))) return Value();
    Value was = with(G[i], "off", N(num(G[i].get("off")) - num(w.get("o"))));
    const double o = originOf(was, tempo) - num(w.get("rel"));
    if (i && (std::fabs(o - org) > 1e-3 || std::fabs(startOf(G[i]) - end) > 1e-3)) return Value();
    if (!i) org = o;
    end = startOf(G[i]) + lenOf(G[i]);
  }
  const double a = startOf(G[0]), x = num(T.get("x"));
  if (a < org - 1e-3 || end > org + num(T.get("l")) + 1e-3 || a - org < x - 1e-3) return Value();
  if (std::fabs(org - num(T.get("at"))) > 1e-6 && !turnAnywhere(ti)) return Value();
  if (turnKey(ti, G, (int)num(T.get("snd"))) != text(T.get("key"))) return Value();
  std::vector<Value> back;
  for (const Value& c : G) back.push_back(with(without(c, "fwd"), "start", N(round6(startOf(c) - org))));
  Value f = with(F, "turn", with(T, "back", fm::makeArr(std::move(back))));
  const double from = org + x, off = tempo.on() && clipRunsFree(f) ? tempo.line(a) - tempo.line(from) : a - from;
  if (const double d = off - num(f.get("off")); std::fabs(d) > 1e-6) f = clipEnvMoved(f, [d](double b) { return b - d; });
  f = with(with(with(f, "start", N(a)), "len", N(round6(end - a))), "off", N(round6(off)));
  return with(ownFrom(f, G[0]), "id", G[0].get("id"));
}

// the clips that turn together with `id`: a repeated clip is one
std::vector<Value> Song::turnGroup(const std::string& id) const {
  std::vector<Value> G;
  for (const std::string& q : chainOf(id)) G.push_back(clipValue(q));
  return G;
}

bool Song::turnClips(const std::vector<TurnTo>& L, const char* label, std::vector<std::string>* now, std::vector<TurnTo>* anew) {
  fm::Tx t = tx(label, false);
  bool any = false;
  std::set<std::string> did;
  for (const TurnTo& w : L) {
    int ti, ci;
    if (did.count(w.id) || !findClip(w.id, ti, ci)) continue;
    std::vector<Value> G = turnGroup(w.id), out = G;
    for (const Value& c : G) did.insert(text(c.get("id")));
    if (tracks[(size_t)ti].frozen || std::any_of(G.begin(), G.end(), [&](const Value& c) { return held(text(c.get("id"))); })) { if (onHeld) onHeld(); continue; }
    int at = sidesOf(w.id).at;
    bool stale = false;
    for (; at > w.level && out.size(); --at) {  // each repeat of a repeated audio clip has its own notes behind it
      std::vector<Value> next;
      for (const Value& f : out) {
        const Value first = f.get("turn").get("back").at(0);
        std::vector<Value> b = turnedBack(f, text(first.get("id")) != text(f.get("id")));
        next.insert(next.end(), b.begin(), b.end());
      }
      out = std::move(next);
    }
    for (; at < w.level; ++at) {
      const Value f = turnedFront(ti, out);
      if (!f.isObj()) { stale = true; break; }
      out = {f};
    }
    if (stale) { if (anew) anew->push_back(w); continue; }
    if (out.empty()) continue;
    // ids: the first clip keeps the turned one's. The others of a repeated clip get theirs back unless a copy of it has them already
    std::set<std::string> gone, used;
    for (const Value& c : G) gone.insert(text(c.get("id")));
    for (const Track& k : tracks) for (const Clip& c : k.clips) if (!gone.count(c.id)) used.insert(c.id);
    const bool copy = text(out[0].get("id")) != text(G[0].get("id"));
    std::map<std::string, std::string> chain;
    for (size_t i = 0; i < out.size(); ++i) {
      Value& c = out[i];
      std::string cid = i ? text(c.get("id")) : text(G[0].get("id"));
      if (cid.empty() || used.count(cid)) cid = fm::edits::newId();
      used.insert(cid);
      c = with(c, "id", Value::str(cid));
      if (copy) c = without(c, "link");
      if (!c.find("rg")) continue;
      if (out.size() < 2) { for (const char* k : {"rg", "rgL", "rgO"}) c = without(c, k); continue; }
      if (!copy) continue;
      std::string& g = chain[text(c.get("rg"))];
      if (g.empty()) g = "rg" + fm::edits::newId();
      c = with(with(c, "rg", Value::str(g)), "link", Value::str("lk" + g));
    }
    const Value C = t.root().get("tracks").at((size_t)ti).get("clips");
    std::vector<Value> cl;
    size_t at0 = std::string::npos;  // in the place of the first one: which clip lies over which stays
    for (size_t i = 0; i < C.size(); ++i) if (!gone.count(text(C.at(i).get("id")))) cl.push_back(C.at(i)); else at0 = std::min(at0, cl.size());
    cl.insert(cl.begin() + (long)std::min(at0, cl.size()), out.begin(), out.end());
    if (now) for (const Value& c : out) now->push_back(text(c.get("id")));
    t.set({Seg::key(fm::key("tracks")), Seg::idx((uint32_t)ti), Seg::key(fm::key("clips"))}, fm::makeArr(std::move(cl)));
    any = true;
  }
  return any && done(t, false);
}

bool Song::placeTurned(const std::vector<Turned>& L, const char* label, std::vector<std::string>* now) {
  fm::Tx t = tx(label, false);
  bool any = false;
  for (const Turned& b : L) {
    int ti, ci;
    const auto au = audio.find(b.buf);
    if (b.from.empty() || au == audio.end() || au->second.sr <= 0 || !findClip(text(b.from[0].get("id")), ti, ci)) continue;
    const double a = startOf(b.from[0]), e = startOf(b.from.back()) + lenOf(b.from.back()), secs = (double)au->second.len / au->second.sr;
    std::vector<Value> back;
    std::set<std::string> gone;
    int join = b.snd;
    Value old;  // the audio that was in front of it before: what was done to it stays
    for (const Value& c : b.from) {
      gone.insert(text(c.get("id")));
      if (!isMidi(c)) join = std::max(join, (int)num(c.get("join")));
      if (!old.isObj()) old = c.get("fwd").get("c");
      back.push_back(with(without(c, "fwd"), "start", N(round6(startOf(c) - a))));
    }
    fm::ObjBuilder T, c;
    T.set(fm::key("back"), fm::makeArr(std::move(back)));
    T.set(fm::key("gn"), N(b.gain));
    T.set(fm::key("snd"), N(b.snd));
    T.set(fm::key("tail"), Value::boolean(b.tail));
    T.set(fm::key("key"), Value::str(turnKey(ti, b.from, b.snd)));
    T.set(fm::key("l"), N(e - a));
    T.set(fm::key("at"), N(a));
    c.set(fm::key("id"), b.from[0].get("id"));
    c.set(fm::key("start"), N(a));
    c.set(fm::key("len"), N(e - a));
    c.set(fm::key("off"), N(0));
    c.set(fm::key("buf"), Value::str(b.buf));
    c.set(fm::key("dur"), N(secs));
    c.set(fm::key("gain"), N(b.gain + (old.isObj() ? num(old.get("gain")) - num(old.get("turn").get("gn")) : 0)));
    if (join) c.set(fm::key("join"), N(join));
    if (old.isObj()) for (const char* k : {"fi", "fo", "fic", "foc", "fis", "fos", "cd"}) if (old.find(k)) c.set(fm::key(k), old.get(k));
    if (const double st = num(old.get("turn").get("st")); st != 0) {  // the song's key moved: the new audio has it in its notes
      Value cd = old.get("cd");
      const double own = num(cd.get("st")) - st;
      cd = std::fabs(own) < 1e-9 ? without(cd, "st") : with(cd, "st", N(own));
      c.set(fm::key("cd"), cd);
    }
    c.set(fm::key("turn"), T.build());
    const Value f = ownFrom(c.build(), b.from[0]), C = t.root().get("tracks").at((size_t)ti).get("clips");
    std::vector<Value> cl;
    size_t at0 = std::string::npos;
    for (size_t i = 0; i < C.size(); ++i) if (!gone.count(text(C.at(i).get("id")))) cl.push_back(C.at(i)); else at0 = std::min(at0, cl.size());
    cl.insert(cl.begin() + (long)std::min(at0, cl.size()), f);
    if (now) now->push_back(text(f.get("id")));
    t.set({Seg::key(fm::key("tracks")), Seg::idx((uint32_t)ti), Seg::key(fm::key("clips"))}, fm::makeArr(std::move(cl)));
    any = true;
  }
  return any && done(t, false);
}
}  // namespace fn::song
