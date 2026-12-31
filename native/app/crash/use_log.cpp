// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the use log (see use_log.h): the mapped files and the lines.
#include "crash/use_log.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "crash/crash.h"

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#define FN_USE_LOG 1
#endif

namespace fn::use {
namespace {
// The first 64 bytes; tools/use-log/use.py reads them too: change both.
struct Head {
  char magic[8];       // "FNUSE1\n"
  uint64_t pid;
  uint64_t start;      // ms since 1970: every line counts from here
  uint32_t busy;       // ms since start + 1 when the UI thread began what it does now, 0 = it waits
  uint32_t used;       // bytes in the file
  char rest[32];
};
static_assert(sizeof(Head) == 64);

char* gMap = nullptr;
std::string gDir, gStem, gAbout, gFile;
int gPart = 0, gFd = -1;
uint64_t gStart = 0;
uint32_t gSecond = 0;
int gInSecond = 0, gLost = 0;
struct Pending { std::string kind, id, text; uint32_t from = 0, times = 0; } gWait;

Head& head() { return *reinterpret_cast<Head*>(gMap); }
uint64_t wall() { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
uint32_t ms() { const uint64_t n = wall(); return n > gStart ? (uint32_t)(n - gStart) : 0; }
[[maybe_unused]] std::filesystem::path path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

#ifdef FN_USE_LOG
void shutFile() {
  if (!gMap) return;
  const uint32_t used = head().used;
  head().busy = 0;
  ::munmap(gMap, kFile);
  gMap = nullptr;
  if (::ftruncate(gFd, used)) {}
  ::close(gFd);
  gFd = -1;
}

bool openFile() {
  std::error_code ec;
  const auto dir = path(gDir);
  std::filesystem::create_directories(dir, ec);
  const auto room = std::filesystem::space(dir, ec);
  if (ec || room.available < (500ull << 20)) return false;  // writing into a mapped file on a full disk would end the program
  std::vector<std::filesystem::path> old;
  for (std::filesystem::directory_iterator it(dir, ec), e; !ec && it != e; it.increment(ec))
    if (it->path().extension() == ".use") old.push_back(it->path());
  std::sort(old.begin(), old.end());  // their names begin with the time
  for (size_t i = 0; i + kFiles <= old.size(); ++i) std::filesystem::remove(old[i], ec);
  char part[24];
  std::snprintf(part, sizeof part, "-%03d.use", ++gPart);
  gFile = gDir + "/" + gStem + part;
  gFd = ::open(gFile.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (gFd < 0) return false;
  void* v = ::ftruncate(gFd, kFile) == 0 ? ::mmap(nullptr, kFile, PROT_READ | PROT_WRITE, MAP_SHARED, gFd, 0) : MAP_FAILED;
  if (v == MAP_FAILED) { ::close(gFd); gFd = -1; return false; }
  gMap = static_cast<char*>(v);
  std::memcpy(head().magic, "FNUSE1\n", 8);
  head().pid = (uint64_t)getpid();
  head().start = gStart;
  head().used = sizeof(Head);
  return true;
}
#else
void shutFile() {}
bool openFile() { return false; }
#endif

void put(uint32_t at, std::string_view kind, std::string_view text) {
  char b[kLineMax + 48];
  size_t n = std::min<size_t>(text.size(), kLineMax);
  if (n < text.size()) while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;  // never half a sign
  const int k = std::snprintf(b, sizeof b, "%u %.*s %.*s\n", at, (int)std::min<size_t>(kind.size(), 16), kind.data(), (int)n, text.data());
  for (int i = 0; i + 1 < k; ++i) if ((unsigned char)b[i] < 32) b[i] = ' ';
  if (head().used + (uint32_t)k > (uint32_t)kFile) {
    const uint32_t busy = head().busy;
    shutFile();
    if (!openFile()) return;
    head().busy = busy;
    put(at, "start", gAbout);
  }
  std::memcpy(gMap + head().used, b, (size_t)k);
  head().used += (uint32_t)k;
}

void write(uint32_t at, std::string_view kind, std::string_view text) {
  if (at / 1000 != gSecond) {
    gSecond = at / 1000;
    gInSecond = 0;
    if (gLost) { put(at, "lost", std::to_string(gLost) + " lines"); gLost = 0; }
  }
  if (!gMap) return;
  if (++gInSecond > kPerSecond) { ++gLost; return; }
  put(at, kind, text);
}

void settle() {
  if (gWait.kind.empty()) return;
  const Pending w = std::exchange(gWait, Pending{});
  write(w.from, w.kind, w.times > 1 ? w.text + " x" + std::to_string(w.times) : w.text);
}
}  // namespace

bool on() { return gMap != nullptr; }

bool begin(const std::string& dir, const std::string& about) {
  if (gMap) return true;
  gStart = wall();
  gDir = dir;
  gAbout = about;
  gPart = 0;
  gWait = Pending{};
  gSecond = 0;
  gInSecond = gLost = 0;
  const std::time_t t = (std::time_t)(gStart / 1000);
  char stem[40] = "";
  if (const std::tm* l = std::localtime(&t)) std::strftime(stem, sizeof stem, "%Y%m%d-%H%M%S", l);
  gStem = stem;
  gStem += "-" + std::to_string(gStart % 1000);
  if (!openFile()) return false;
  line("start", about);
  return true;
}

void end() {
  if (!gMap) return;
  line("end", "closed");
  shutFile();
}

void line(std::string_view kind, std::string_view text) {
  if (!gMap) return;
  settle();
  if (gMap) write(ms(), kind, text);
}

void clean(std::string_view kind, const std::string& text) {
  if (gMap) line(kind, crash::without(text, crash::names ? crash::names() : std::vector<std::string>{}));
}

void merge(std::string_view kind, const std::string& id, const std::string& text) {
  if (!gMap) return;
  if (gWait.kind != kind || gWait.id != id) {
    settle();
    gWait.kind = kind;
    gWait.id = id;
    gWait.from = ms();
  }
  gWait.text = text;
  ++gWait.times;
}

std::string valuesOf(const std::vector<fm::Op>& ops) {
  std::vector<std::string> seen;
  std::string out;
  int more = 0;
  for (size_t i = ops.size(); i-- > 0;) {  // the newest first: a drag sets the same thing again and again
    if (ops.size() - i > 16) break;
    const fm::Op& o = ops[i];
    std::string p;
    for (const fm::Seg& s : o.p) p += (p.empty() ? "" : ".") + (s.isIndex ? std::to_string(s.i) : fm::keyText(s.k));
    if (std::find(seen.begin(), seen.end(), p) != seen.end()) continue;
    seen.push_back(p);
    if (seen.size() > 5) { ++more; break; }
    std::string v;
    char n[32];
    if (o.kind == fm::Op::Del || o.kind == fm::Op::Rm) v = "gone";
    else if (o.v.isNum()) { std::snprintf(n, sizeof n, "%.5g", o.v.num()); v = n; }
    else if (o.v.isBool()) v = o.v.boolean() ? "on" : "off";
    else if (o.v.isStr()) v = "(text)";
    else if (o.v.isArr()) v = "[" + std::to_string(o.v.size()) + "]";
    else if (o.v.isObj()) v = "{" + std::to_string(o.v.size()) + "}";
    else v = "none";
    out += (out.empty() ? "" : " ") + p + (o.kind == fm::Op::Ins ? "+" : "=") + v;
  }
  if (more) out += " ...";
  return out;
}

void edited(const std::string& label, double step, bool back, const std::vector<fm::Op>& ops) {
  if (!gMap) return;
  const std::string id = std::to_string(step) + (back ? "b" : "");
  static std::string gLabel, gClean;  // a drag comes here at every move with the same label
  if (gWait.kind != "edit" || gWait.id != id || gLabel != label) {
    gLabel = label;
    gClean = crash::without(label, crash::names ? crash::names() : std::vector<std::string>{});
  }
  merge("edit", id, back ? gClean + " | is the last step now" : gClean + " | " + valuesOf(ops));
}

Busy::Busy(const char* what) {
  if (!gMap || head().busy) return;  // off, or inside another one
  fWhat = what;
  fFrom = ms();
  head().busy = fFrom + 1;
}

Busy::~Busy() {
  if (!fWhat || !gMap) return;
  head().busy = 0;
  const uint32_t took = ms() - fFrom;
  if (took >= 100 && took < 0x7fffffff) line("stall", std::to_string(took) + " ms in " + fWhat);
}

}  // namespace fn::use
