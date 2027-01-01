// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "frame/lab_record.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fn::frame {
namespace fs = std::filesystem;
namespace {
fs::path at(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

bool picked(const std::string& id) {  // the settings a Lab writes
  return id.rfind("scalelab.", 0) == 0 || id.rfind("names.", 0) == 0 || id.rfind("picker.", 0) == 0 || id == "look.zoom" || id == "look.gridBright" || id == "screen.own" || id == "screen.kind";
}

// a long value (the Sound Lab keeps every rating in one) is logged by what is new in it: the lines that were not there before
std::string news(const std::string& before, const std::string& after) {
  std::set<std::string> had;
  std::istringstream a(before), b(after);
  std::string line, out;
  while (std::getline(a, line)) had.insert(line);
  while (std::getline(b, line))
    if (!had.count(line)) out += (out.empty() ? "" : "; ") + line;
  return out;
}

std::string now() {
  const auto t = std::chrono::system_clock::now();
  const std::time_t s = std::chrono::system_clock::to_time_t(t);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &s);
#else
  localtime_r(&s, &tm);
#endif
  char d[32], out[64];
  std::strftime(d, sizeof d, "%Y-%m-%dT%H:%M:%S", &tm);
  std::snprintf(out, sizeof out, "%s.%03d", d, (int)(std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count() % 1000));
  return out;
}
}  // namespace

std::string LabRecord::usualDir() {
  const char* home = std::getenv("HOME");
#if defined(_WIN32)
  if (const char* up = std::getenv("USERPROFILE")) home = up;
#endif
  return home ? std::string(home) + "/Downloads/Fortuan performance reports/Lab picks" : std::string();
}

LabRecord::LabRecord(Prefs& p, std::string settingsDir, std::string outDir) : fPrefs(p), fSettings(std::move(settingsDir)), fOut(std::move(outDir)) {
  std::error_code e;
  fOn = !fOut.empty() && fs::exists(at(fSettings + "/lab-record"), e);
  if (!fOn) return;
  fs::create_directories(at(fOut), e);
  fPrefs.observe([this](const std::string& id) { changed(id); });
  for (const std::string& id : fPrefs.changedIds())
    if (picked(id) && fPrefs.get(id).type == Json::Str) fLast[id] = fPrefs.get(id).s;
  snapshot();  // what was picked before this start is there at once
}

void LabRecord::changed(const std::string& id) {
  if (!picked(id)) return;
  const Json v = fPrefs.get(id);
  if (v.type == Json::Str && v.s.find('\n') != std::string::npos) {
    note("pick", id + " + " + news(fLast[id], v.s));
    fLast[id] = v.s;
  } else {
    note("pick", id + " = " + v.dump());
  }
  snapshot();
}

void LabRecord::note(const std::string& lab, const std::string& what) {
  if (!fOn) return;
  std::ofstream f(at(fOut + "/clicks.jsonl"), std::ios::binary | std::ios::app);
  f << Json::object().set("t", now()).set("lab", lab).set("what", what).dump() << '\n';
}

void LabRecord::snapshot() {
  if (!fOn) return;
  Json prefs = Json::object();
  for (const std::string& id : fPrefs.definedIds())
    if (picked(id) && !fPrefs.isDefault(id)) prefs.set(id, fPrefs.get(id));
  for (const std::string& id : fPrefs.changedIds())
    if (picked(id)) prefs.set(id, fPrefs.get(id));  // and the ones nobody defined (a screen's own ruler)
  Json web = Json::object();  // the Labs that are pages: what came from the web, and what still waits to go there
  std::error_code e;
  for (fs::directory_iterator i(at(fSettings + "/labs"), e), end; !e && i != end; i.increment(e)) {
    const auto u = i->path().filename().u8string();
    const std::string id(u.begin(), u.end()), dir = fSettings + "/labs/" + id;
    std::string in;
    readFile(dir + "/in.json", &in);
    Json out = Json::array();
    std::error_code e2;
    for (fs::directory_iterator o(at(dir + "/out"), e2), last; !e2 && o != last; o.increment(e2)) {
      if (o->path().extension() != ".json") continue;
      const auto n = o->path().filename().u8string();
      std::string text;
      if (readFile(dir + "/out/" + std::string(n.begin(), n.end()), &text)) out.push(Json(text));
    }
    web.set(id, Json::object().set("in", in).set("out", std::move(out)));
  }
  writeFileAtomic(fOut + "/picks.json", Json::object().set("written", now()).set("prefs", std::move(prefs)).set("web", std::move(web)).dump());
}

}  // namespace fn::frame
