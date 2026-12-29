// Fortuan Native: a song in parts, who has which, and what to take in (parts.h, docs/native-ui/together.md).
#include "together/parts.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "../../model/json.h"
#include "../../model/pf421.h"
#include "ai/net.h"

namespace fn::together {
using fm::Value;
const std::string kSong = "song";

namespace {
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
Value with(const Value& o, std::string_view k, Value v) { return fm::objWith(o.isObj() ? o : fm::emptyObj(), fm::key(k), std::move(v)); }
Value without(const Value& o, std::string_view k) { return o.find(fm::key(k)) ? fm::objWithout(o, fm::key(k)) : o; }
bool has(const Value& o, std::string_view k) { return o.isObj() && o.find(fm::key(k)); }
std::string shaOf(const std::string& s) { return ai::sha256(s.data(), s.size()); }
template <class F> void each(const Value& o, F f) {
  if (const fm::ObjRep* r = o.obj()) for (uint32_t i = 0; i < r->size(); ++i) f(fm::keyText(r->keyAt(i)), r->valAt(i));
}
bool same(const Value& a, const Value& b) { return a.sameNode(b) || fm::equal(a, b); }

// the automation maps of the song: "t:<track>:<control>" belongs to the track ("p:t:..." in the colours)
const char* const kSplit[] = {"pauto", "pautoL", "pautoOff", "pautoT", "pautoTrim", "acol"};
// what tracks play and the song holds in one list: a track takes along what it uses, by number or by id
const char* const kNumbered[] = {"casts", "wtu"};
const char* const kModels = "crxModels";
const char* const kLocal[] = {"tog", "loop", "loopRange", "click", "pins", "work", "shelf", "arch", "grooves"};
const char* const kLook[] = {"solo", "fold", "lanes", "lanesPrev", "hczd", "mxw", "mxv"};
template <size_t N> bool in(const char* const (&L)[N], std::string_view k) { for (const char* x : L) if (k == x) return true; return false; }
bool libKey(std::string_view k) { return k == kModels || in(kNumbered, k); }

std::string ownerOf(std::string_view map, std::string_view key) {  // the track an automation entry belongs to, "" = the song
  if (map == "acol" && key.substr(0, 2) == "p:") key.remove_prefix(2);
  if (key.substr(0, 2) != "t:") return "";
  const size_t e = key.find(':', 2);
  return e == std::string_view::npos ? "" : std::string(key.substr(2, e - 2));
}

void factsOf(const Value& v, std::set<std::string>& strings, std::set<int64_t>& numbers) {
  if (v.isStr()) { if (const auto s = v.str(); !s.empty() && s.size() <= 64) strings.emplace(s); return; }
  if (v.isNum()) { if (const double n = v.num(); n >= 1 && n < 1e15 && n == std::floor(n)) numbers.insert((int64_t)n); return; }
  if (v.isArr()) { for (size_t i = 0; i < v.size(); ++i) factsOf(v.at(i), strings, numbers); return; }
  each(v, [&](const std::string& k, const Value& x) { if (k != "notes" && k != "pts") factsOf(x, strings, numbers); });
}

// ---- JSON of a person's file
Value num(double d) { return Value::num(d); }
Value seenValue(const Seen& s) {
  fm::ObjBuilder o;
  for (auto& [k, n] : s) o.set(fm::key(k), num((double)n));
  return o.build();
}
int64_t whole(const Value& v) { const double d = v.isNum() ? v.num() : 0; return d >= 0 && d < 1e15 && d == std::floor(d) ? (int64_t)d : -1; }
bool readSeen(const Value& v, Seen& s) {
  if (!v.isObj()) return v.isNull();
  bool ok = v.obj()->size() <= 500;
  each(v, [&](const std::string& k, const Value& n) { const int64_t x = whole(n); if (!personId(k) || x < 1) ok = false; else s[k] = x; });
  return ok;
}
Value partValue(const Part& p) {
  fm::ObjBuilder o;
  auto put = [&](const char* k, const std::string& v) { if (!v.empty()) o.set(fm::key(k), Value::str(v)); };
  put("piece", p.piece);
  put("auto", p.extra);
  o.set(fm::key("rev"), seenValue(p.rev));
  if (!p.say.kind.empty() || p.say.ask) {
    // an Ask stands beside what was said before it: a Give must not be forgotten because the giver asks for the track again
    fm::ObjBuilder s;
    if (p.say.ask) {
      s.set(fm::key("n"), num((double)p.say.ask));
      s.set(fm::key("kind"), Value::str("ask"));
      s.set(fm::key("to"), Value::str(""));
      if (!p.say.kind.empty()) s.set(fm::key("was"), with(with(with(fm::emptyObj(), "n", num((double)p.say.n)), "kind", Value::str(p.say.kind)), "to", Value::str(p.say.to)));
    } else {
      s.set(fm::key("n"), num((double)p.say.n));
      s.set(fm::key("kind"), Value::str(p.say.kind));
      s.set(fm::key("to"), Value::str(p.say.to));
    }
    o.set(fm::key("say"), s.build());
  }
  if (!p.sounds.empty()) {
    fm::ObjBuilder s;
    for (auto& [id, h] : p.sounds) s.set(fm::key(id), Value::str(h));
    o.set(fm::key("sounds"), s.build());
  }
  put("sound", p.sound);
  put("soundOf", p.soundOf);
  if (p.secs > 0) o.set(fm::key("secs"), num(std::round(p.secs * 1000) / 1000));
  put("name", p.name);
  put("kind", p.kind);
  return o.build();
}
bool readSay(const Value& v, Say& s) {
  const std::string kind = text(v.get("kind")), to = text(v.get("to"));
  const int64_t n = whole(v.get("n"));
  if (n < 1 || (!to.empty() && !personId(to))) return false;
  if (kind == "ask") {
    if (const Value w = v.get("was"); w.isObj()) { if (text(w.get("kind")) == "ask" || !readSay(w, s)) return false; }
    s.ask = n;
    return true;
  }
  if (kind != "have" && kind != "give" && kind != "seize" && kind != "drop") return false;
  s.n = n; s.kind = kind; s.to = to;
  return true;
}
bool readPart(const Value& v, Part& p) {
  if (!v.isObj()) return false;
  p.piece = text(v.get("piece")); p.extra = text(v.get("auto"));
  p.sound = text(v.get("sound")); p.soundOf = text(v.get("soundOf"));
  p.name = text(v.get("name")).substr(0, 200); p.kind = text(v.get("kind")).substr(0, 20);
  if (v.get("secs").isNum()) p.secs = v.get("secs").num();
  for (const std::string* h : {&p.piece, &p.extra, &p.sound, &p.soundOf}) if (!h->empty() && !pieceName(*h)) return false;
  if (p.piece.empty() != p.extra.empty()) return false;
  if (!readSeen(v.get("rev"), p.rev)) return false;
  if (const Value s = v.get("say"); s.isObj() && !readSay(s, p.say)) return false;
  bool ok = true;
  each(v.get("sounds"), [&](const std::string& id, const Value& h) { if (id.empty() || !pieceName(text(h))) ok = false; else p.sounds[id] = text(h); });
  return ok;
}
}  // namespace

bool personId(const std::string& s) { return s.size() == 10 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") == std::string::npos; }
bool pieceName(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }
bool partId(const std::string& s) {
  return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-'; });
}
std::string newPersonId() {
  static const char* const kSigns = "abcdefghijklmnopqrstuvwxyz0123456789";
  std::random_device d;
  std::string s;
  for (int i = 0; i < 10; ++i) s += kSigns[d() % 36];
  return s;
}
bool localKey(std::string_view k) { return in(kLocal, k); }
bool lookKey(std::string_view k) { return in(kLook, k); }

// ---------------------------------------------------------------- a person's file
std::set<std::string> Person::pieces() const {
  std::set<std::string> r;
  for (auto* L : {&parts, &offers})
    for (auto& [id, p] : *L) {
      for (const std::string* h : {&p.piece, &p.extra, &p.sound}) if (!h->empty()) r.insert(*h);
      for (auto& s : p.sounds) r.insert(s.second);
    }
  return r;
}

std::string personText(const Person& p) {
  fm::ObjBuilder o;
  auto put = [&](const char* k, const std::string& v) { o.set(fm::key(k), Value::str(v)); };
  o.set(fm::key("together"), num(1));
  put("song", p.song); put("id", p.id); put("name", p.name); put("on", p.on); put("app", p.app);
  o.set(fm::key("seq"), num((double)p.seq));
  o.set(fm::key("time"), num(std::floor(p.time)));
  o.set(fm::key("mode"), with(with(fm::emptyObj(), "n", num((double)p.modeN)), "v", Value::str(p.mode)));
  std::vector<Value> order;
  for (auto& id : p.order) order.push_back(Value::str(id));
  o.set(fm::key("order"), fm::makeArr(std::move(order)));
  auto list = [&](const char* k, const std::map<std::string, Part>& L) {
    fm::ObjBuilder b;
    for (auto& [id, x] : L) b.set(fm::key(id), partValue(x));
    o.set(fm::key(k), b.build());
  };
  list("parts", p.parts);
  if (!p.offers.empty()) list("offers", p.offers);
  if (p.have.isObj()) o.set(fm::key("have"), p.have);
  o.set(fm::key("wrote"), fm::emptyArr());
  o.set(fm::key("ok"), num(1));
  return fm::json::toText(o.build());
}

bool readPerson(const std::string& t, Person& p) {
  static const std::string kEnd = "\"ok\":1}";
  if (t.size() < kEnd.size() || t.compare(t.size() - kEnd.size(), kEnd.size(), kEnd) != 0) return false;
  Value v;
  std::string err;
  if (!fm::json::read(t, v, err, fm::pf::fileJson()) || !v.isObj() || whole(v.get("together")) != 1) return false;
  p.song = text(v.get("song")); p.id = text(v.get("id"));
  p.name = text(v.get("name")).substr(0, 80); p.on = text(v.get("on")).substr(0, 80); p.app = text(v.get("app")).substr(0, 40);
  p.seq = whole(v.get("seq"));
  p.time = v.get("time").isNum() ? v.get("time").num() : 0;
  p.modeN = std::max<int64_t>(0, whole(v.get("mode").get("n")));
  p.mode = text(v.get("mode").get("v"));
  p.have = v.get("have");
  if (!personId(p.song) || !personId(p.id) || p.seq < 1 || p.name.empty()) return false;
  const Value order = v.get("order");
  for (size_t i = 0; i < order.size() && i < 5000; ++i) if (const std::string id = text(order.at(i)); partId(id)) p.order.push_back(id);
  bool ok = v.get("parts").isObj();
  auto list = [&](const char* k, std::map<std::string, Part>& L) {
    each(v.get(k), [&](const std::string& id, const Value& x) { Part q; if (!partId(id) || !readPart(x, q)) ok = false; else L[id] = std::move(q); });
  };
  list("parts", p.parts);
  list("offers", p.offers);
  return ok;
}

// ---------------------------------------------------------------- a song in parts
Cutter::Known& Cutter::of(const Value& node, const std::function<Value()>& piece) {
  Known& k = fKnown[node.node()];
  k.used = true;
  if (k.node.sameNode(node) && !k.hash.empty()) return k;
  k = Known();
  k.used = true;
  k.node = node;
  k.piece = piece();
  k.hash = shaOf(fm::json::toText(k.piece));
  factsOf(k.piece, k.strings, k.numbers);
  return k;
}

Cuts Cutter::cut(const Value& song, const Beside& b) {
  for (auto& [n, k] : fKnown) k.used = false;
  Cuts r;
  const Value T = song.get("tracks");
  // the automation maps and the launcher's clips, by track
  std::map<std::string, std::map<std::string, std::map<std::string, Value>>> autos;  // track -> map -> entry
  for (const char* m : kSplit) each(song.get(m), [&](const std::string& k, const Value& v) { if (const std::string id = ownerOf(m, k); !id.empty()) autos[id][m][k] = v; });
  const Value slots = song.get("ses").get("sl");

  auto finish = [&](const std::string& id, const Value& node, Known& k, const std::vector<std::string>& plugs, std::string name, std::string kind) {
    Cut c;
    c.id = id;
    c.node = node;
    c.piece = k.piece;
    c.pieceHash = k.hash;
    c.name = std::move(name);
    c.kind = std::move(kind);
    std::vector<Value> made;
    fm::ObjBuilder core;
    if (auto a = autos.find(id); a != autos.end()) {
      fm::ObjBuilder maps;
      for (auto& [m, list] : a->second) {
        fm::ObjBuilder o;
        made.push_back(Value::str(m));
        for (auto& [key, v] : list) { o.set(fm::key(key), v); made.push_back(Value::num((double)fm::key(key))); made.push_back(v); }
        maps.set(fm::key(m), o.build());
      }
      core.set(fm::key("a"), maps.build());
    }
    made.push_back(Value());
    std::set<std::string> more;  // with what its launcher clips name
    std::set<int64_t> moreN;
    if (const Value s = slots.get(id.c_str()); id != kSong && s.isObj() && s.obj()->size()) {
      core.set(fm::key("slots"), s);
      made.push_back(s);
      more = k.strings;
      moreN = k.numbers;
      factsOf(s, more, moreN);
    }
    const std::set<std::string>& strings = more.empty() ? k.strings : more;
    const std::set<int64_t>& numbers = more.empty() ? k.numbers : moreN;
    made.push_back(Value());
    fm::ObjBuilder lib;
    bool any = false;
    for (const char* key : kNumbered) {
      const Value L = song.get(key);
      std::vector<Value> use;
      for (size_t i = 0; i < L.size(); ++i) {
        const Value n = L.at(i).get("k");
        if (!n.isNum()) continue;
        const int64_t x = (int64_t)n.num();
        if (numbers.count(x) || numbers.count(x + 16) || strings.count("u" + std::to_string(x))) { use.push_back(L.at(i)); made.push_back(L.at(i)); }
      }
      if (!use.empty()) { lib.set(fm::key(key), fm::makeArr(std::move(use))); any = true; }
    }
    if (const Value M = song.get(kModels); M.isObj()) {
      fm::ObjBuilder o;
      bool some = false;
      for (const std::string& s : strings) if (const Value* m = M.find(fm::key(s))) { o.set(fm::key(s), *m); made.push_back(*m); some = true; }
      if (some) { lib.set(fm::key(kModels), o.build()); any = true; }
    }
    if (any) core.set(fm::key("lib"), lib.build());
    const Value own = core.build();
    Value extra = own;
    fm::ObjBuilder P, S;
    bool ps = false, ss = false;
    std::vector<std::string> keys = plugs;
    std::sort(keys.begin(), keys.end());
    for (const std::string& key : keys)
      if (const std::string st = b.plugState ? b.plugState(key) : ""; !st.empty()) { P.set(fm::key(key), Value::str(st)); made.push_back(Value::str(key + st)); ps = true; }
    for (const std::string& s : strings)
      if (const Value v = b.sound ? b.sound(s) : Value(); v.isObj()) { S.set(fm::key(s), v); c.sounds.insert(s); made.push_back(Value::str(s)); ss = true; }
    if (ps) extra = with(extra, "plugs", P.build());
    if (ss) extra = with(extra, "snd", S.build());
    bool known = !k.extraHash.empty() && made.size() == k.made.size();
    for (size_t i = 0; known && i < made.size(); ++i) known = made[i].sameNode(k.made[i]) || (made[i].isStr() && k.made[i].isStr() && made[i].str() == k.made[i].str());
    if (!known) {
      k.extra = extra;
      k.extraHash = shaOf(fm::json::toText(extra));
      k.coreHash = shaOf(k.hash + (ps || ss ? fm::json::toText(own) : fm::json::toText(extra)));
      k.made = std::move(made);
    }
    c.extra = k.extra;
    c.extraHash = k.extraHash;
    c.coreHash = k.coreHash;
    r.parts[id] = std::move(c);
  };

  for (size_t i = 0; i < T.size(); ++i) {
    const Value t = T.at(i);
    const std::string id = text(t.get("id"));
    if (!partId(id) || id == kSong || r.parts.count(id)) continue;
    r.order.push_back(id);
    Known& k = of(t, [&] { Value p = t; for (const char* x : kLook) p = without(p, x); return p; });
    finish(id, t, k, b.plugKeys ? b.plugKeys(t) : std::vector<std::string>(), text(t.get("name")), text(t.get("kind")));
  }
  // the rest of the song, its keys in alphabetical order
  Known& k = of(song, [&] {
    std::map<std::string, Value> keys;
    each(song, [&](const std::string& key, const Value& v) {
      if (key == "tracks" || localKey(key) || libKey(key)) return;
      Value x = v;
      if (in(kSplit, key)) {
        fm::ObjBuilder o;
        size_t n = 0;
        each(v, [&](const std::string& e, const Value& y) { if (ownerOf(key, e).empty()) { o.set(fm::key(e), y); ++n; } });
        if (!n) return;
        x = o.build();
      } else if (key == "ses") {
        x = with(v, "sl", fm::emptyObj());
        if (!x.get("sc").size() && !has(x, "q")) return;  // a launcher nobody opened
      }
      keys[key] = x;
    });
    fm::ObjBuilder o;
    for (auto& [key, v] : keys) o.set(fm::key(key), v);
    return o.build();
  });
  finish(kSong, song, k, b.plugKeys ? b.plugKeys(song.get("mfx")) : std::vector<std::string>(), "Song", "song");
  for (auto it = fKnown.begin(); it != fKnown.end();) it = it->second.used ? std::next(it) : fKnown.erase(it);
  return r;
}

// ---------------------------------------------------------------- laying in
namespace {
// the references of a track to tracks that are deleted
Value cleaned(Value t, const std::set<std::string>& gone) {
  if (gone.empty()) return t;
  if (const Value s = t.get("sends"); s.isObj()) {
    Value n = s;
    for (const std::string& id : gone) n = without(n, id);
    if (!n.sameNode(s)) t = with(t, "sends", n);
  }
  if (const Value s = t.get("sendPre"); s.isArr()) {
    std::vector<Value> keep;
    for (size_t i = 0; i < s.size(); ++i) if (!gone.count(text(s.at(i)))) keep.push_back(s.at(i));
    if (keep.size() != s.size()) t = with(t, "sendPre", fm::makeArr(std::move(keep)));
  }
  for (const char* k : {"grp", "out"}) if (gone.count(text(t.get(k)))) t = without(t, k);
  return t;
}
}  // namespace

std::set<std::string> namesOf(const Value& t, const std::set<std::string>& gone) {
  std::set<std::string> r;
  for (const std::string& g : gone) if (!cleaned(t, {g}).sameNode(t)) r.insert(g);
  return r;
}
Broken brokenBy(const Value& song, const std::set<std::string>& gone) {
  Broken r;
  const Value T = song.get("tracks");
  for (size_t i = 0; !gone.empty() && i < T.size(); ++i)
    if (const std::string id = text(T.at(i).get("id")); !gone.count(id))
      if (auto n = namesOf(T.at(i), gone); !n.empty()) r[id] = std::move(n);
  return r;
}

Value layInto(const Value& song, const Coming& c) {
  Value R = song.isObj() ? song : fm::emptyObj();
  // ---- the tracks
  std::set<std::string> off = c.gone;
  off.insert(c.dead.begin(), c.dead.end());
  const Value T = R.get("tracks");
  std::vector<std::pair<std::string, Value>> L;
  std::set<std::string> there;
  for (size_t i = 0; i < T.size(); ++i) {
    Value t = T.at(i);
    const std::string id = text(t.get("id"));
    if (c.gone.count(id)) continue;
    if (auto p = c.parts.find(id); p != c.parts.end() && id != kSong) {
      Value n = p->second.piece;
      each(t, [&](const std::string& k, const Value& v) { if (lookKey(k)) n = with(n, k, v); });
      t = cleaned(n, off);
    }
    there.insert(id);
    L.push_back({id, cleaned(t, c.gone)});
  }
  auto place = [&](const std::string& id) { return std::find_if(L.begin(), L.end(), [&](auto& x) { return x.first == id; }); };
  std::vector<std::string> fresh;  // in the order they get, so each finds the one before it
  for (const std::string& id : c.order) if (c.parts.count(id) && !there.count(id) && id != kSong) fresh.push_back(id);
  for (auto& [id, p] : c.parts) if (id != kSong && !there.count(id) && !c.gone.count(id) && !std::count(fresh.begin(), fresh.end(), id)) fresh.push_back(id);
  for (const std::string& id : fresh) {
    if (c.gone.count(id) || place(id) != L.end()) continue;
    const auto& p = c.parts.at(id);
    auto at = p.after.empty() ? L.end() : place(p.after);
    if (at != L.end()) ++at;
    L.insert(at, {id, cleaned(with(p.piece, "solo", Value::boolean(false)), off)});
  }
  if (!c.order.empty()) {  // a track the order does not name goes behind the one it stands behind now
    std::set<std::string> named;
    std::vector<std::pair<std::string, Value>> out;
    for (const std::string& id : c.order) if (auto at = place(id); at != L.end() && named.insert(id).second) out.push_back(*at);
    std::string before;
    for (auto& x : L) {
      if (!named.count(x.first)) {
        auto at = before.empty() ? out.begin() : std::find_if(out.begin(), out.end(), [&](auto& y) { return y.first == before; });
        out.insert(at == out.end() || before.empty() ? at : at + 1, x);
      }
      before = x.first;
    }
    L = std::move(out);
  }
  bool moved = L.size() != T.size();
  for (size_t i = 0; !moved && i < L.size(); ++i) moved = !L[i].second.sameNode(T.at(i));

  // ---- the song's own values
  if (auto p = c.parts.find(kSong); p != c.parts.end()) {
    Value N = fm::emptyObj();
    each(p->second.piece, [&](const std::string& k, const Value& v) { if (k != "tracks" && !localKey(k) && !libKey(k)) N = with(N, k, v); });
    each(R, [&](const std::string& k, const Value& v) {
      if (k == "tracks" || localKey(k) || libKey(k)) N = with(N, k, v);
      else if (in(kSplit, k)) {  // the tracks' lanes stay
        Value m = N.get(k.c_str());
        each(v, [&](const std::string& e, const Value& x) { if (!ownerOf(k, e).empty()) m = with(m, e, x); });
        if (m.isObj()) N = with(N, k, m);
      } else if (k == "ses" && v.get("sl").isObj() && v.get("sl").obj()->size()) {
        Value s = N.get("ses");
        if (!s.isObj()) s = with(with(fm::emptyObj(), "v", Value::num(1)), "sc", fm::emptyArr());
        N = with(N, k, with(s, "sl", v.get("sl")));
      }
    });
    R = N;
  }
  if (moved || !has(R, "tracks")) {
    std::vector<Value> out;
    for (auto& x : L) out.push_back(std::move(x.second));
    R = with(R, "tracks", fm::makeArr(std::move(out)));
  }

  // ---- what the song keeps for the tracks
  auto going = [&](const std::string& id) { return !id.empty() && id != kSong && (c.gone.count(id) || c.parts.count(id)); };
  for (const char* m : kSplit) {
    const Value was = R.get(m);
    std::map<std::string, Value> add;
    for (auto& [id, p] : c.parts)
      if (id != kSong && !c.gone.count(id)) each(p.extra.get("a").get(m), [&](const std::string& k, const Value& v) { if (ownerOf(m, k) == id) add[k] = v; });
    bool any = false;
    fm::ObjBuilder o;
    each(was, [&](const std::string& k, const Value& v) {
      if (!going(ownerOf(m, k))) { o.set(fm::key(k), v); return; }
      auto a = add.find(k);
      if (a == add.end()) { any = true; return; }
      any |= !same(a->second, v);
      o.set(fm::key(k), a->second);
      add.erase(a);
    });
    for (auto& [k, v] : add) { o.set(fm::key(k), v); any = true; }
    if (any) R = with(R, m, o.build());
  }
  Value sl = R.get("ses").get("sl");
  for (const std::string& id : c.gone) if (sl.isObj()) sl = without(sl, id);
  for (auto& [id, p] : c.parts) {
    if (id == kSong || c.gone.count(id)) continue;
    const Value s = p.extra.get("slots");
    if (s.isObj()) { if (!same(s, sl.get(id.c_str()))) sl = with(sl, id, s); }
    else if (sl.isObj()) sl = without(sl, id);
  }
  if (sl.isObj() && !sl.sameNode(R.get("ses").get("sl"))) {
    Value s = R.get("ses");
    if (!s.isObj()) s = with(with(fm::emptyObj(), "v", Value::num(1)), "sc", fm::emptyArr());
    R = with(R, "ses", with(s, "sl", sl));
  }
  for (auto& [id, p] : c.parts) {
    if (c.gone.count(id)) continue;
    const Value lib = p.extra.get("lib");
    for (const char* key : kNumbered) {  // numbers are never used twice, so the same number is the same thing
      const Value A = lib.get(key);
      for (size_t i = 0; i < A.size(); ++i) {
        const Value have = R.get(key), n = A.at(i).get("k");
        std::vector<Value> out;
        bool found = false;
        for (size_t j = 0; j < have.size(); ++j) { found |= same(have.at(j).get("k"), n); out.push_back(have.at(j)); }
        if (found) continue;
        out.push_back(A.at(i));
        R = with(R, key, fm::makeArr(std::move(out)));
      }
    }
    each(lib.get(kModels), [&](const std::string& k, const Value& v) { if (!same(R.get(kModels).get(k.c_str()), v)) R = with(R, kModels, with(R.get(kModels), k, v)); });
  }
  return R;
}

Value renamed(const Value& v, const std::map<std::string, std::string>& names) {
  if (v.isStr()) { auto i = names.find(std::string(v.str())); return i == names.end() ? v : Value::str(i->second); }
  if (v.isArr()) {
    std::vector<Value> out;
    bool any = false;
    for (size_t i = 0; i < v.size(); ++i) { out.push_back(renamed(v.at(i), names)); any |= !out.back().sameNode(v.at(i)); }
    return any ? fm::makeArr(std::move(out)) : v;
  }
  if (!v.isObj()) return v;
  Value o = v;
  each(v, [&](const std::string& k, const Value& x) { if (const Value n = renamed(x, names); !n.sameNode(x)) o = with(o, k, n); });
  return o;
}

// ---------------------------------------------------------------- the guard
static bool split(std::string_view k) { return in(kSplit, k); }
std::string touches(const Value& now, const Value& next, const std::function<bool(const std::string&)>& mine) {
  static const fm::KeyId kTracks = fm::key("tracks"), kId = fm::key("id"), kLive = fm::key("live"), kOn = fm::key("on"), kClips = fm::key("clips");
  auto in = [](const Value& o, fm::KeyId k) { const Value* v = o.find(k); return v ? *v : Value(); };
  if (now.sameNode(next) || !now.isObj() || !next.isObj()) return "";
  const Value A = in(now, kTracks), B = in(next, kTracks);
  std::string hit;
  if (!A.sameNode(B)) {
    std::unordered_map<std::string_view, size_t> at;
    bool removed = false, swapped = false;
    const bool lined = A.size() == B.size();
    std::vector<size_t> where(B.size(), SIZE_MAX);
    bool aligned = lined;
    for (size_t i = 0; aligned && i < B.size(); ++i) {
      if (B.at(i).sameNode(A.at(i)) || in(B.at(i), kId).str() == in(A.at(i), kId).str()) where[i] = i;
      else aligned = false;
    }
    if (!aligned) {
      for (size_t i = 0; i < A.size(); ++i) at.emplace(in(A.at(i), kId).str(), i);
      size_t last = 0, kept = 0;
      for (size_t i = 0; i < B.size(); ++i) {
        auto f = at.find(in(B.at(i), kId).str());
        where[i] = f == at.end() ? SIZE_MAX : f->second;
        if (where[i] == SIZE_MAX) continue;
        swapped |= kept && where[i] < last;
        last = where[i];
        ++kept;
        at.erase(f);
      }
      for (auto& [id, i] : at) { removed = true; if (!mine(std::string(id))) return std::string(id); }  // deleted
    }
    static const std::set<std::string> kLinks = {"sends", "sendPre", "grp", "out"};
    for (size_t i = 0; i < B.size(); ++i) {
      if (where[i] == SIZE_MAX) continue;  // a new track is its maker's
      const Value a = A.at(where[i]), b = B.at(i);
      if (a.sameNode(b)) continue;
      const std::string id(in(b, kId).str());
      if (mine(id)) {
        // the clips of a Live page that is shown lie on the tracks, and the pages belong to the song
        if (hit.empty() && in(in(next, kLive), kOn).num() != 0 && !in(a, kClips).sameNode(in(b, kClips)) && !mine(kSong)) return kSong;
        continue;
      }
      auto other = [&](const Value& x, const Value& y) {  // a key of x that y has not, or has otherwise
        bool d = false;
        each(x, [&](const std::string& k, const Value& v) { d = d || !(lookKey(k) || (removed && kLinks.count(k)) || same(v, y.get(k.c_str()))); });
        return d;
      };
      if (other(b, a) || other(a, b)) return id;
    }
    if (swapped && !mine(kSong)) return kSong;
  }
  auto key = [&](const std::string& k, const Value& a, const Value& b) {
    if (!hit.empty() || k == "tracks" || k == "acol" || localKey(k) || libKey(k) || a.sameNode(b)) return;
    if (split(k)) {
      auto lane = [&](const std::string& e) {
        const std::string id = ownerOf(k, e);
        if (hit.empty() && !mine(id.empty() ? kSong : id)) hit = id.empty() ? kSong : id;
      };
      each(b, [&](const std::string& e, const Value& v) { if (!same(v, a.get(e.c_str()))) lane(e); });
      each(a, [&](const std::string& e, const Value&) { if (!has(b, e)) lane(e); });
      return;
    }
    if (k == "ses" && a.isObj() && b.isObj()) {
      const Value x = a.get("sl"), y = b.get("sl");
      each(y, [&](const std::string& id, const Value& v) { if (hit.empty() && !same(v, x.get(id.c_str())) && !mine(id)) hit = id; });
      each(x, [&](const std::string& id, const Value&) { if (hit.empty() && !has(y, id) && !mine(id)) hit = id; });
      if (!hit.empty() || same(without(a, "sl"), without(b, "sl"))) return;
    }
    if (!mine(kSong) && !same(a, b)) hit = kSong;
  };
  each(next, [&](const std::string& k, const Value& v) { key(k, now.get(k.c_str()), v); });
  each(now, [&](const std::string& k, const Value& v) { if (!has(next, k)) key(k, v, Value()); });
  // a track that is new or gone takes its lanes along: no part of anybody else
  return hit;
}

// ---------------------------------------------------------------- who has what
std::string State::nameOf(const std::string& person) const {
  if (person == me) return myName;
  auto i = people.find(person);
  return i == people.end() ? "" : i->second.name;
}
bool State::isMe(const std::string& person) const {
  if (person.empty()) return false;
  if (person == me) return true;
  auto low = [](std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; };
  const std::string n = nameOf(person);
  return !n.empty() && low(n) == low(myName);
}
Holder State::holder(const std::string& part) const {
  Holder h;
  auto hear = [&](const std::string& who, const Say& s) {
    if (s.kind.empty() || s.n < h.n || (s.n == h.n && who < h.from)) return;
    h.n = s.n;
    h.from = who;
    h.gone = s.kind == "drop";
    h.by = s.kind == "give" ? s.to : h.gone ? "" : who;
  };
  for (auto& [id, p] : people) if (auto x = p.parts.find(part); x != p.parts.end()) hear(id, x->second.say);
  if (auto x = says.find(part); x != says.end()) hear(me, x->second);
  return h;
}
bool State::locked(const std::string& part) const {
  const Holder h = holder(part);
  if (h.n) return !isMe(h.by) && !(h.gone && isMe(h.from));
  if (recs.count(part)) return true;
  return std::any_of(people.begin(), people.end(), [&](auto& p) { return p.second.parts.count(part); });
}
std::vector<std::string> State::asking(const std::string& part) const {
  std::vector<std::string> r;
  const Holder h = holder(part);
  auto hear = [&](const std::string& who, const Say& s) { if (s.ask > h.n && who != h.by) r.push_back(who); };
  for (auto& [id, p] : people) if (auto x = p.parts.find(part); x != p.parts.end()) hear(id, x->second.say);
  if (auto x = says.find(part); x != says.end()) hear(me, x->second);
  return r;
}
std::set<std::string> State::known() const {
  std::set<std::string> r;
  for (auto& [id, p] : people) for (auto& x : p.parts) r.insert(x.first);
  for (auto& x : recs) r.insert(x.first);
  for (auto& x : says) r.insert(x.first);
  return r;
}
std::set<std::string> State::dead(const Cuts& now, const Plan& p) const {
  std::set<std::string> r;
  for (const std::string& id : known()) if (holder(id).gone || (id != kSong && recs.count(id) && !now.parts.count(id))) r.insert(id);
  for (auto& t : p.takes) r.erase(t.part);
  return r;
}
std::string State::mode() const {
  int64_t n = -1;
  std::string v = "turns";
  for (auto& [id, p] : people) if (p.modeN >= n) { n = p.modeN; v = p.mode; }  // (people is in the order of their ids)
  return v;
}
int64_t State::next() {
  for (auto& [id, p] : people) for (auto& [k, x] : p.parts) top = std::max({top, x.say.n, x.say.ask});
  for (auto& [k, x] : says) top = std::max({top, x.n, x.ask});
  return ++top;
}

namespace {
const Cut* cutOf(const Cuts& now, const std::string& part) { auto i = now.parts.find(part); return i == now.parts.end() || !i->second.present() ? nullptr : &i->second; }
bool differs(const Rec& r, const Cut& c) { return !r.piece.empty() && (r.piece != c.pieceHash || r.extra != c.extraHash); }
Seen mineNext(const State& s, const std::string& part, const Seen& from) {
  Seen r = from;
  int64_t n = 0;
  if (auto u = s.used.find(part); u != s.used.end()) n = u->second;
  if (auto i = r.find(s.me); i != r.end()) n = std::max(n, i->second);
  r[s.me] = n + 1;
  return r;
}
}  // namespace

bool State::changed(const std::string& part, const Cuts& now) const {
  const Cut* c = cutOf(now, part);
  if (!c) return false;
  auto r = recs.find(part);
  if (r == recs.end()) return true;
  if (!differs(r->second, *c)) return false;
  return mine.count(part) || edited.count(part) || (holder(part).gone && holder(part).from == me);
}

std::vector<std::string> State::unsent(const Cuts& now) const {
  std::vector<std::string> r;
  for (auto& [id, c] : now.parts) {
    const Holder h = holder(id);
    if (changed(id, now) || (h.gone && isMe(h.from))) r.push_back(id);
  }
  for (auto& [id, x] : recs) if (id != kSong && !cutOf(now, id) && holds(id)) r.push_back(id);  // deleted here
  if (r.empty() && holds(kSong) && moved(now)) r.push_back(kSong);
  return r;
}

bool State::moved(const Cuts& now) const {  // a track that came or went does not count
  if (order.empty() || order == now.order) return false;
  std::vector<std::string> a, b;
  for (auto& id : order) if (std::count(now.order.begin(), now.order.end(), id)) a.push_back(id);
  for (auto& id : now.order) if (std::count(order.begin(), order.end(), id)) b.push_back(id);
  return a != b;
}

void State::heard(std::vector<Person> came, const Cuts& now) {
  std::set<std::string> dirty;
  for (const std::string& id : mine) if (changed(id, now)) dirty.insert(id);
  for (Person& p : came) if (p.song == song && p.id != me) people[p.id] = std::move(p);
  mine.clear();
  for (const std::string& id : known()) if (holds(id)) mine.insert(id);
  for (const std::string& id : dirty) if (!mine.count(id)) edited.insert(id);  // it was mine when it was changed
}

static Seen leftOf(const State& s, const std::string& part) { auto i = s.left.find(part); return i == s.left.end() ? Seen() : i->second; }
Seen nextRev(const State& s, const std::string& part) {
  auto r = s.recs.find(part);
  return mineNext(s, part, r == s.recs.end() ? leftOf(s, part) : r->second.part.rev);
}

// ---- on this computer
Value stateValue(const State& s) {
  Person p;  // the notes are what a person's file is made of
  p.song = s.song; p.id = s.me; p.name = s.myName; p.seq = std::max<int64_t>(1, s.seq); p.order = s.order; p.offers = s.offers;
  for (auto& [id, r] : s.recs) p.parts[id] = r.part;
  for (auto& [id, x] : s.left) if (!s.recs.count(id)) p.parts[id].rev = x;
  for (auto& [id, x] : s.says) p.parts[id].say = x;
  auto numbers = [](const auto& m) { fm::ObjBuilder o; for (auto& [k, n] : m) o.set(fm::key(k), num((double)n)); return o.build(); };
  auto names = [](const std::set<std::string>& L) { std::vector<Value> v; for (auto& x : L) v.push_back(Value::str(x)); return fm::makeArr(std::move(v)); };
  fm::ObjBuilder o, here, people;
  o.set(fm::key("own"), Value::str(personText(p)));
  o.set(fm::key("seq"), num((double)s.seq));
  o.set(fm::key("top"), num((double)s.top));
  o.set(fm::key("at"), num((double)s.at));
  o.set(fm::key("used"), numbers(s.used));
  o.set(fm::key("mine"), names(s.mine));
  o.set(fm::key("edited"), names(s.edited));
  for (auto& [id, r] : s.recs) here.set(fm::key(id), fm::makeArr({Value::str(r.piece), Value::str(r.extra), Value::str(r.core), names(r.off)}));
  o.set(fm::key("here"), here.build());
  for (auto& [id, q] : s.people) people.set(fm::key(id), Value::str(personText(q)));
  o.set(fm::key("people"), people.build());
  return o.build();
}
bool readState(const Value& v, State& s) {
  Person p;
  if (!readPerson(text(v.get("own")), p)) return false;
  s = State();
  s.song = p.song; s.me = p.id; s.myName = p.name; s.order = p.order; s.offers = p.offers;
  s.seq = std::max<int64_t>(0, whole(v.get("seq")));
  s.top = std::max<int64_t>(0, whole(v.get("top")));
  s.at = std::max<int64_t>(0, whole(v.get("at")));
  each(v.get("used"), [&](const std::string& k, const Value& n) { s.used[k] = std::max<int64_t>(0, whole(n)); });
  for (size_t i = 0; i < v.get("mine").size(); ++i) s.mine.insert(text(v.get("mine").at(i)));
  for (size_t i = 0; i < v.get("edited").size(); ++i) s.edited.insert(text(v.get("edited").at(i)));
  const Value here = v.get("here");
  for (auto& [id, x] : p.parts) {
    if (!x.say.kind.empty() || x.say.ask) s.says[id] = x.say;
    if (const Value h = here.get(id.c_str()); h.size() == 4) {
      Rec r{x, {}, text(h.at(0)), text(h.at(1)), text(h.at(2))};
      for (size_t i = 0; i < h.at(3).size(); ++i) r.off.insert(text(h.at(3).at(i)));
      r.part.say = {};
      s.recs[id] = std::move(r);
    } else if (!x.rev.empty()) s.left[id] = x.rev;
  }
  each(v.get("people"), [&](const std::string& id, const Value& t) { Person q; if (readPerson(text(t), q) && q.id == id) s.people[id] = std::move(q); });
  return true;
}

Plan planOf(const State& s, const Cuts& now, bool heal) {
  Plan r;
  bool returned = false;  // a track I deleted comes back, because somebody else has it now: so do the sends to it
  std::set<std::string> ids = s.known();
  ids.insert(kSong);
  for (const std::string& id : ids) {
    const Cut* c = cutOf(now, id);
    auto rec = s.recs.find(id);
    const Holder h = s.holder(id);
    const bool dirty = c && s.changed(id, now);
    if (h.gone && id != kSong) {
      if (c && h.from != s.me) {
        r.gone.push_back(id);
        // a version of mine that whoever deleted it never saw stays as an offer
        bool unseen = dirty;
        if (rec != s.recs.end() && !dirty) {
          auto last = [&](const Seen& x) { auto i = x.find(s.me); return i == x.end() ? 0 : i->second; };
          Seen saw;
          if (auto p = s.people.find(h.from); p != s.people.end()) if (auto x = p->second.parts.find(id); x != p->second.parts.end()) saw = x->second.rev;
          unseen = last(rec->second.part.rev) > last(saw);
        }
        if (unseen) r.goneKept.push_back(id);
      }
      continue;
    }
    struct Version { std::string by; const Part* p; };
    std::vector<Version> all;
    for (auto& [who, p] : s.people) if (auto x = p.parts.find(id); x != p.parts.end() && !x->second.piece.empty()) all.push_back({who, &x->second});
    Part own;
    if (c && rec == s.recs.end()) {  // a song that came back without its notes: is it one of these?
      const Version* like = nullptr;
      for (auto& v : all) if (v.p->piece == c->pieceHash && v.p->extra == c->extraHash && (!like || orderOf(v.p->rev, like->p->rev) == Order::After)) like = &v;
      if (like) { r.same.push_back({id, *like->p}); own = *like->p; }
      else own.rev = nextRev(s, id);
      own.piece = c->pieceHash;
    } else if (c) {
      own = rec->second.part;
      own.piece = c->pieceHash;
      if (dirty) own.rev = mineNext(s, id, own.rev);
    } else if (rec != s.recs.end() && s.isMe(h.by)) {
      continue;  // I deleted it: that goes out with the next Send
    }
    if (!own.piece.empty()) all.push_back({s.me, &own});
    if (all.empty()) continue;
    // the ones no other has seen. One: it has seen all there is, whoever made it. More: what the holder has counts
    std::vector<Version> tops;
    for (auto& v : all) {
      bool under = false;
      for (auto& w : all) under |= orderOf(v.p->rev, w.p->rev) == Order::Before;
      if (!under) tops.push_back(v);
    }
    const Version* pick = nullptr;
    auto better = [&](const Version& a, const Version& b) {  // the same choice on every computer
      auto rank = [&](const Version& v) {
        if (v.by == s.me && rec == s.recs.end()) return -1;  // nobody knows where this one comes from
        // who spoke last about it: the holder, or the one who gave it to somebody that has not answered with a change yet
        if (v.by == h.from) return 3;
        for (auto& w : all) if (w.by == h.from && orderOf(v.p->rev, w.p->rev) == Order::After) return 2;
        return v.by == h.by ? 1 : 0;
      };
      const int x = rank(a), y = rank(b);
      if (x != y) return x > y;
      const Order o = orderOf(a.p->rev, b.p->rev);
      if (o == Order::Same && (a.by == s.me) != (b.by == s.me)) return a.by == s.me;  // nothing to do
      return a.by > b.by;
    };
    for (auto& v : tops) if (!pick || better(v, *pick)) pick = &v;
    if (!pick) continue;
    if (pick->by != s.me && !own.piece.empty() && orderOf(pick->p->rev, own.rev) == Order::Same) pick = nullptr;
    if (pick && pick->by != s.me) {
      Plan::Take t{id, pick->by, *pick->p, false};
      returned |= !c && (rec != s.recs.end() || s.left.count(id));
      t.keep = c && (dirty || orderOf(pick->p->rev, own.rev) == Order::Apart);
      r.takes.push_back(std::move(t));
    } else if (c && rec != s.recs.end() && !dirty && !s.isMe(h.by)) {
      // laid in again: into an older file of the song or one that was not saved, or because a deleted track it sent to is back
      const bool back = std::any_of(rec->second.off.begin(), rec->second.off.end(), [&](const std::string& g) { return !s.holder(g).gone; });
      if (back || (heal && !rec->second.core.empty() && rec->second.core != c->coreHash)) r.takes.push_back({id, h.by, rec->second.part, false});
    }
  }
  if (returned && !heal) return planOf(s, now, true);
  const Holder song = s.holder(kSong);
  if (!s.isMe(song.by) && !now.order.empty()) {  // the order of the tracks is with whoever has the song
    std::vector<std::string> a, b;
    const std::vector<std::string> o = orderFor(s);
    for (auto& id : o) if (cutOf(now, id)) a.push_back(id);
    for (auto& id : now.order) if (std::count(o.begin(), o.end(), id)) b.push_back(id);
    r.order = a != b;
  }
  return r;
}

std::vector<std::string> keepMine(State& s, const Plan& p, const Cuts& now) {
  std::vector<std::string> ids = p.goneKept, fresh;
  for (auto& t : p.takes) if (t.keep) ids.push_back(t.part);
  for (const std::string& id : ids) {
    const Cut* c = cutOf(now, id);
    if (!c) continue;
    auto r = s.recs.find(id);
    Part o = r == s.recs.end() ? Part() : r->second.part;
    if (r == s.recs.end() || s.changed(id, now)) {
      o.rev = nextRev(s, id);
      s.used[id] = o.rev[s.me];
      o.piece = c->pieceHash;
      o.extra = c->extraHash;
      std::map<std::string, std::string> sounds;
      for (const std::string& b : c->sounds) if (auto x = o.sounds.find(b); x != o.sounds.end()) sounds[b] = x->second; else sounds[b];
      o.sounds = std::move(sounds);
      o.name = c->name;
      o.kind = c->kind;
      fresh.push_back(id);
    }
    o.say = {};
    s.offers[id] = std::move(o);
  }
  return fresh;
}

void tookIn(State& s, const Plan& p, const Cuts& now, const Broken& broken) {
  const bool moved = s.holds(kSong) && s.moved(now);  // I have the order, and it is not sent yet
  for (auto& t : p.takes)
    if (const Cut* c = cutOf(now, t.part)) {
      Rec r{t.what, {}, c->pieceHash, c->extraHash, c->coreHash};
      r.part.say = {};
      s.recs[t.part] = std::move(r);
      s.edited.erase(t.part);
    }
  for (auto& id : p.gone) { if (auto r = s.recs.find(id); r != s.recs.end()) s.left[id] = r->second.part.rev; s.recs.erase(id); s.edited.erase(id); }
  for (auto& [id, off] : broken)
    if (auto r = s.recs.find(id); r != s.recs.end() && !s.holds(id))
      if (const Cut* c = cutOf(now, id)) { r->second.off.insert(off.begin(), off.end()); r->second.piece = c->pieceHash; r->second.extra = c->extraHash; r->second.core = c->coreHash; }
  if (!moved) s.order = now.order;
  s.heard({}, now);
}

std::vector<std::string> orderFor(const State& s, std::map<std::string, std::string>* after) {
  if (after)
    for (const std::string& id : s.known()) {
      const Holder h = s.holder(id);
      auto p = s.people.find(h.by.empty() ? h.from : h.by);
      if (p == s.people.end()) p = s.people.find(h.from);
      if (p == s.people.end()) continue;
      const auto& o = p->second.order;
      if (auto i = std::find(o.begin(), o.end(), id); i != o.end() && i != o.begin()) (*after)[id] = *(i - 1);
    }
  const Holder h = s.holder(kSong);
  if (s.isMe(h.by) && !s.people.count(h.by)) return {};
  for (const std::string& who : {h.by, h.from}) if (auto p = s.people.find(who); p != s.people.end()) return p->second.order;
  // its holder's file is not here (yet): the one that has seen the most of the song
  const Person* most = nullptr;
  if (!s.recs.count(kSong))
    for (auto& [id, p] : s.people)
      if (auto x = p.parts.find(kSong); x != p.parts.end() && (!most || orderOf(x->second.rev, most->parts.at(kSong).rev) == Order::After)) most = &p;
  return most ? most->order : std::vector<std::string>();
}

Person personOf(const State& s, const Cuts& now, bool all, State& next) {
  next = s;
  Person p;
  p.song = s.song; p.id = s.me; p.name = s.myName;
  p.seq = ++next.seq;
  auto say = [&](const std::string& id, const char* kind) { Say& x = next.says[id]; x.n = next.next(); x.kind = kind; x.to.clear(); x.ask = 0; };
  if (all) {
    for (auto& [id, c] : now.parts) {
      const Holder h = s.holder(id);
      const bool fresh = !h.n || (h.gone && s.isMe(h.from));
      if (fresh) say(id, "have");  // a new track is its maker's; one whose deletion was undone too
      if (!s.changed(id, now) && !(fresh && !s.recs.count(id))) continue;
      if (s.isMe(h.by) && h.from != s.me) say(id, "have");  // given to me, or my other computer had it: from now on this one counts
      auto r = s.recs.find(id);
      Rec n = r == s.recs.end() ? Rec() : r->second;
      n.part.rev = nextRev(s, id);
      next.used[id] = n.part.rev[s.me];
      n.part.piece = n.piece = c.pieceHash;
      n.part.extra = n.extra = c.extraHash;
      n.core = c.coreHash;
      n.off.clear();
      n.part.name = c.name;
      n.part.kind = c.kind;
      std::map<std::string, std::string> sounds;
      for (const std::string& b : c.sounds) sounds[b] = n.part.sounds.count(b) ? n.part.sounds[b] : std::string();  // "": its piece is made while it is written
      n.part.sounds = std::move(sounds);
      next.recs[id] = std::move(n);
      next.edited.erase(id);
    }
    for (auto& [id, r] : s.recs)
      if (id != kSong && !cutOf(now, id) && s.holds(id)) { say(id, "drop"); next.left[id] = r.part.rev; next.recs.erase(id); next.offers.erase(id); }
    next.order = now.order;
  }
  p.order = next.order;
  for (auto& [id, r] : next.recs) p.parts[id] = r.part;
  for (auto& [id, x] : next.left) if (!next.recs.count(id)) p.parts[id].rev = x;  // so others know which versions the deletion is about
  for (auto& [id, x] : next.says) p.parts[id].say = x;
  for (auto& [id, x] : next.offers) { p.offers[id] = x; p.offers[id].say = {}; }
  p.mode = s.mode();
  p.modeN = 0;
  for (auto& [id, q] : s.people) if (q.mode == p.mode) p.modeN = std::max(p.modeN, q.modeN);
  next.mine.clear();
  for (const std::string& id : next.known()) if (next.holds(id)) next.mine.insert(id);
  return p;
}

}  // namespace fn::together
