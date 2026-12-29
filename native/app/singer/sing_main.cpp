// fortuan-singer: the program beside Fortuan that runs a singing network (28 Dec 2026). A program of its own, so that its memory (up to
// 2.5 GB) is free again when nothing is to sing, and whatever happens to it never touches the song that plays. Its commands come on stdin
// and its answers go to stdout, one line each:
//
//   fortuan-singer <network file> <1: on the graphics chip, 0: on the processor> <threads>
//   <- ready <chip>                                       or   no <why>
//   -> sing <job> <voice> <steps> <seed> <notes> {<seconds> <sounds, "-" a rest> <pitch> <type>}... <file to write, to the end of the line>
//   <- done <job> <seconds it took>     stopped <job>     failed <job> <why>
//   -> stop                                               ends the job that runs, between two looks of the network
//
// It ends with its stdin. The voices are short recordings (voices/, VocalSet, CC BY 4.0) that are part of the program.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include "core/ui/resources.h"
#include "singer/soulx.h"
#include "singer/soulx_score.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
using fn::singer::Syl;

void say(const std::string& l) { std::fputs((l + "\n").c_str(), stdout); std::fflush(stdout); }

std::vector<Syl> readNotes(std::istream& in, int n) {
  std::vector<Syl> r;
  for (Syl s; n-- > 0 && in >> s.sec >> s.word >> s.pitch >> s.type;) { if (s.word == "-") s.word.clear(); r.push_back(s); }
  return r;
}

// voices/<id>.voice: a line of text (how many notes, the notes as above), then the recording: 24 kHz, 16 bit
bool readVoice(const std::string& id, std::vector<float>& wav, std::vector<Syl>& notes) {
  for (const fn::res::Blob* b = fn::res::kBlobs; b->name; ++b) {
    if (id != b->name) continue;
    const char* p = (const char*)b->data;
    const char* e = (const char*)std::memchr(p, '\n', b->size);
    if (!e) return false;
    std::istringstream in(std::string(p, e));
    in.imbue(std::locale::classic());
    int n = 0;
    in >> n;
    notes = readNotes(in, n);
    ++e;
    wav.resize((b->size - (size_t)(e - p)) / 2);
    for (size_t i = 0; i < wav.size(); ++i) { int16_t v; std::memcpy(&v, e + i * 2, 2); wav[i] = v / 32768.f; }
    return (int)notes.size() == n && !wav.empty();
  }
  return false;
}

bool writeWav(const std::string& path, const std::vector<float>& x) {
  float top = 0;
  for (float v : x) top = std::max(top, std::fabs(v));
  const float g = top > .97f ? .97f / top : 1;
  std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
  auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
  auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
  const uint32_t bytes = (uint32_t)x.size() * 2;
  f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(1); u32(soulx::kRate); u32(soulx::kRate * 2); u16(2); u16(16); f.write("data", 4); u32(bytes);
  const size_t edge = 240;  // silent at both ends
  for (size_t i = 0; i < x.size(); ++i) u16((uint16_t)(int16_t)std::lround(x[i] * g * 32767 * std::min(1.f, (float)std::min(i, x.size() - 1 - i) / edge)));
  return (bool)f;
}

struct Inbox {
  std::mutex m;
  std::condition_variable cv;
  std::deque<std::string> jobs;
  std::atomic<bool> stop{false}, end{false};
  void listen() {
    for (std::string l; std::getline(std::cin, l);) {
      while (!l.empty() && l.back() == '\r') l.pop_back();
      std::lock_guard<std::mutex> k(m);
      if (l == "stop") { stop = true; continue; }
      if (jobs.empty()) stop = false;
      jobs.push_back(l);
      cv.notify_one();
    }
    std::lock_guard<std::mutex> k(m);
    stop = end = true;
    cv.notify_one();
  }
};

int run(const std::string& net, bool gpu, int threads) {
#if (defined(__x86_64__) || defined(_M_X64)) && defined(__AVX2__)
#if defined(_WIN32)
  const bool can = IsProcessorFeaturePresent(40);  // PF_AVX2_INSTRUCTIONS_AVAILABLE
#else
  const bool can = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#endif
  if (!can) { say("no this processor is too old for it"); return 1; }
#endif
  std::string err;
  auto s = soulx::Singer::open(net, gpu, threads, err);
  if (!s) { say("no " + err); return 1; }
  say("ready " + s->device());
  static Inbox box;
  std::thread([] { box.listen(); }).detach();
  std::string voice;
  for (;;) {
    std::string l;
    {
      std::unique_lock<std::mutex> k(box.m);
      box.cv.wait(k, [] { return box.end || !box.jobs.empty(); });
      if (box.end) break;
      l = box.jobs.front();
      box.stop = false;
    }
    std::istringstream in(l);
    in.imbue(std::locale::classic());
    std::string cmd, job, who, out;
    soulx::Options o;
    int n = 0;
    in >> cmd >> job >> who >> o.steps >> o.seed >> n;
    const std::vector<Syl> notes = readNotes(in, n);
    std::getline(in >> std::ws, out);
    auto done = [&](const std::string& a) { { std::lock_guard<std::mutex> k(box.m); box.jobs.pop_front(); } say(a); };
    if (cmd != "sing" || (int)notes.size() != n || n < 1 || out.empty() || o.steps < 1) { done("failed " + job + " not a line to sing"); continue; }
    if (who != voice) {
      std::vector<float> w;
      std::vector<Syl> v;
      if (!readVoice(who, w, v) || !s->setVoice(w, fn::singer::scoreOf(v), err)) { voice.clear(); done("failed " + job + " there is no voice " + who); continue; }
      voice = who;
    }
    std::vector<float> wav;
    err.clear();
    const auto t0 = std::chrono::steady_clock::now();
    if (!s->sing(fn::singer::scoreOf(notes), o, wav, err, [] { return !box.stop; })) { done(box.stop ? "stopped " + job : "failed " + job + " " + err); continue; }
    if (!writeWav(out, wav)) { done("failed " + job + " the file could not be written"); continue; }
    char sec[32];
    std::snprintf(sec, sizeof sec, "%.2f", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    done("done " + job + " " + sec);
  }
  std::fflush(stdout);
  std::_Exit(0);  // the reading thread stands in getline
}
}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> a(argv, argv + argc);
#if defined(_WIN32)
  if (int n = 0; wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {  // paths as UTF-8
    a.clear();
    for (int i = 0; i < n; ++i) {
      std::string s((size_t)WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr), 0);
      WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), (int)s.size(), nullptr, nullptr);
      s.pop_back();
      a.push_back(s);
    }
    LocalFree(w);
  }
#endif
  if (a.size() < 4) { std::fputs("fortuan-singer <network file> <graphics chip 0/1> <threads>\n", stderr); return 2; }
  return run(a[1], a[2] == "1", std::clamp(std::atoi(a[3].c_str()), 1, 64));
}
