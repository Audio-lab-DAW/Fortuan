// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the shared folder of a song (folder.h).
#include "together/folder.h"

#include <algorithm>
#include <filesystem>

#include "../../model/json.h"
#include "../../model/pf421.h"
#include "ai/net.h"
#include "cloud/keeper.h"

namespace fn::together {
namespace fs = std::filesystem;
using fm::Value;
namespace {
constexpr double kKeep = 14 * 86400.0;  // a piece nobody names stays this long
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
std::string shaOf(const std::string& s) { return ai::sha256(s.data(), s.size()); }
const char* const kReadMe =
    "Several people make this song together with Fortuan 421 (fortuan.net).\r\n"
    "Open it: File > Work Together > Join, and pick this folder.\r\n"
    "Leave the folder \"Fortuan\" as it is: the song is in there.\r\n"
    "Ableton Live: open the .als. Save yours in here under a name of its own, and the others get your changes.\r\n"
    "Bitwig, Studio One, Cubase: open the .dawproject. Everything else: \"Sounds and Notes\".\r\n";
}  // namespace

Share::Share(std::string folder) : fFolder(std::move(folder)), fP(cloud::plainPlace(str(u8(fFolder) / "Fortuan"))) {}

std::string Share::find(const std::string& picked) {
  std::error_code ec;
  const fs::path p = u8(picked);
  auto is = [&](const fs::path& d) { return fs::exists(d / "Fortuan" / "together.json", ec); };
  if (is(p)) return str(p);
  if (p.filename() == "Fortuan" && is(p.parent_path())) return str(p.parent_path());
  std::vector<fs::path> in;
  for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) if (std::error_code e2; it->is_directory(e2) && is(it->path())) in.push_back(it->path());
  return in.size() == 1 ? str(in[0]) : "";
}

std::string Share::freshName(const std::string& shared, const std::string& song) {
  const std::string n = cloud::safeFileName(song.empty() ? "Song" : song) + " Together";
  std::error_code ec;
  std::string s = n;
  for (int i = 2; fs::exists(u8(shared) / u8(s), ec); ++i) s = n + " " + std::to_string(i);
  return str(u8(shared) / u8(s));
}

Answer Share::info(SongInfo& out) {
  std::string t;
  if (std::error_code ec; !fs::is_directory(u8(fFolder), ec)) return {Answer::Offline, "Folder not found"};
  if (Answer a = fP->get("together.json", t); !a) return a;
  Value v;
  std::string err;
  if (!fm::json::read(t, v, err, fm::pf::fileJson()) || !v.isObj()) return {Answer::Failed, "Song in this folder can't be read"};
  out.song = text(v.get("song"));
  out.name = text(v.get("name"));
  out.by = text(v.get("by"));
  out.newer = v.get("together").num() > 1;
  if (!personId(out.song)) return {Answer::Failed, "Song in this folder can't be read"};
  return {};
}

Answer Share::start(const SongInfo& s) {
  std::error_code ec;
  const fs::path p = u8(fFolder);
  if (!fs::is_directory(p.parent_path(), ec)) return {Answer::Offline, "Folder not found"};
  fs::create_directory(p, ec);
  if (!fs::is_directory(p, ec)) return {Answer::Failed, "Folder can't be written"};
  if (SongInfo there; info(there)) return there.song == s.song ? Answer{} : Answer{Answer::Failed, "Another song is in this folder"};
  if (Answer a = cloud::plainPlace(fFolder)->put("Read Me.txt", kReadMe); !a) return a;
  fm::ObjBuilder o;
  o.set(fm::key("together"), Value::num(1));
  o.set(fm::key("song"), Value::str(s.song));
  o.set(fm::key("name"), Value::str(s.name));
  o.set(fm::key("by"), Value::str(s.by));
  return fP->put("together.json", fm::json::toText(o.build()));
}

bool Share::right(const std::string& piece) {
  auto t = fThere.find(piece);
  if (t == fThere.end()) return false;
  if (auto g = fGood.find(piece); g != fGood.end() && g->second == t->second) return true;
  std::string data;
  if (!fP->get("pieces/" + piece, data) || shaOf(data) != piece) return false;
  fGood[piece] = t->second;
  return true;
}

Look Share::look(const std::string& song, const std::string& me, const std::map<std::string, int64_t>& known, double now) {
  Look r;
  if (std::error_code ec; !fs::is_directory(u8(fFolder), ec)) { r.answer = {Answer::Offline, "Folder not found"}; return r; }
  // the folder is there, and what makes it this song's too: else a sync program has not brought it yet, or it was moved
  SongInfo s;
  if (r.answer = info(s); !r.answer) { if (r.answer.kind == Answer::Missing) r.answer.err = "Song isn't in this folder"; return r; }
  if (s.song != song) { r.answer = {Answer::Failed, "Another song is in this folder"}; return r; }
  std::vector<cloud::Item> files, pieces;
  if (r.answer = fP->list("people", files); !r.answer) return r;
  std::set<std::string> here;
  bool any = false;
  for (const auto& f : files) {
    if (f.name.size() != 15 || f.name.compare(10, 5, ".json") != 0 || !personId(f.name.substr(0, 10))) continue;  // a conflict copy, a placeholder: not ours to read
    const std::string id = f.name.substr(0, 10);
    here.insert(id);
    if (auto t = fTags.find(id); t != fTags.end() && t->second == f.tag && !fHalf.count(id)) continue;
    std::string data;
    Person p;
    if (!fP->get("people/" + f.name, data)) { fHalf.insert(id); continue; }
    if (!readPerson(data, p) || p.id != id || p.song != song) {
      fHalf.insert(id);
      continue;
    }
    // some disks count a file's time in whole seconds: a tag is only trusted when it is not of this moment, so the file is read once more
    auto was = fPeople.find(id);
    const bool same = was != fPeople.end() && was->second.seq == p.seq;
    if (same) fTags[id] = f.tag;
    if (was != fPeople.end() && p.seq < was->second.seq) continue;  // an older one that came back
    fHalf.erase(id);
    fPeople[id] = std::move(p);
    any = true;
  }
  for (auto it = fPeople.begin(); it != fPeople.end();) it = here.count(it->first) ? std::next(it) : fPeople.erase(it);
  for (auto it = fHalf.begin(); it != fHalf.end();) it = here.count(*it) ? std::next(it) : fHalf.erase(it);
  r.halves = (int)fHalf.size() - (int)fHalf.count(me);
  fNewer = s.newer;
  bool open = any || fThere.empty();
  for (auto& [id, p] : fPeople) {
    fNewer |= (p.mode != "turns" && p.mode != "offers");
    if (id == me) { r.mySeq = p.seq; continue; }
    auto k = known.find(id);
    open |= (k == known.end() || p.seq > k->second);
  }
  r.newer = fNewer;
  if (!open) return r;  // nothing new: one list was all this look cost

  if (r.answer = fP->list("pieces", pieces); !r.answer) return r;
  fThere.clear();
  for (const auto& f : pieces) if (pieceName(f.name)) fThere[f.name] = f.tag;
  std::set<std::string> named, wait;
  for (auto& [id, p] : fPeople) {
    const std::set<std::string> need = p.pieces();
    named.insert(need.begin(), need.end());
    if (id == me) { for (const std::string& h : need) if (!fThere.count(h)) r.missing.insert(h); continue; }
    if (auto k = known.find(id); k != known.end() && p.seq <= k->second) continue;
    bool whole = true;
    for (const std::string& h : need) if (!right(h)) { wait.insert(h); whole = false; }
    if (whole) r.came.push_back(p);
  }
  r.waiting = (int)wait.size();
  // pieces nobody names: gone after two weeks in which this computer saw them so, and only while every file can be read
  if (!r.newer && fHalf.empty() && wait.empty() && here.count(me)) {
    for (auto it = fIdle.begin(); it != fIdle.end();) it = named.count(it->first) || !fThere.count(it->first) ? fIdle.erase(it) : std::next(it);
    for (auto& [h, tag] : std::map<std::string, std::string>(fThere)) {
      if (named.count(h)) continue;
      double& since = fIdle[h];
      if (since <= 0 || since > now) since = now;
      if (now - since > kKeep && fP->remove("pieces/" + h)) { fThere.erase(h); fGood.erase(h); fIdle.erase(h); }
    }
  }
  return r;
}

Answer Share::put(const std::string& data, std::string& piece) {
  piece = shaOf(data);
  if (right(piece)) { fIdle.erase(piece); return {}; }
  if (Answer a = fP->put("pieces/" + piece, data); !a) return a;
  fThere[piece] = fGood[piece] = "new";  // the next list gives it its tag, and it is read once more then
  fIdle.erase(piece);
  return {};
}

Answer Share::get(const std::string& piece, std::string& data) {
  if (Answer a = fP->get("pieces/" + piece, data); !a) return a;
  if (shaOf(data) == piece) return {};
  data.clear();
  return {Answer::Missing, "Still arriving"};
}

Answer Share::write(const Person& p) {
  Answer a = fP->put("people/" + p.id + ".json", personText(p));
  if (a) fPeople[p.id] = p;
  return a;
}

Value Share::notes() const {
  fm::ObjBuilder good, idle, o;
  for (auto& [h, t] : fGood) if (t != "new") good.set(fm::key(h), Value::str(t));
  for (auto& [h, t] : fIdle) idle.set(fm::key(h), Value::num(t));
  o.set(fm::key("good"), good.build());
  o.set(fm::key("idle"), idle.build());
  return o.build();
}
void Share::takeNotes(const Value& v) {
  auto each = [](const Value& x, auto f) { if (const fm::ObjRep* r = x.obj()) for (uint32_t i = 0; i < r->size(); ++i) f(fm::keyText(r->keyAt(i)), r->valAt(i)); };
  each(v.get("good"), [&](const std::string& k, const Value& t) { if (pieceName(k)) fGood[k] = text(t); });
  each(v.get("idle"), [&](const std::string& k, const Value& t) { if (pieceName(k) && t.isNum()) fIdle[k] = t.num(); });
}

}  // namespace fn::together
