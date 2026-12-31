// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see frames.h. Linux: the ffmpeg and ffprobe programs do the work, pictures and sound come through a pipe.
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "video/frames_in.h"

extern char** environ;

namespace fn::video {
namespace {

// a program whose output is read; gone when this goes
class Run {
 public:
  ~Run() { end(); }
  bool running() const { return fOut >= 0; }
  int start(const std::vector<std::string>& args) {  // 0, or errno
    end();
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return errno;
    fcntl(p[0], F_SETPIPE_SZ, 1 << 20);
    std::vector<char*> av;
    for (auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
    av.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
#if __GLIBC_PREREQ(2, 34)
    posix_spawn_file_actions_addclosefrom_np(&fa, 3);  // it must not hold the sound card open
#endif
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, dfl;
    sigemptyset(&none);
    sigemptyset(&dfl);
    sigaddset(&dfl, SIGPIPE);  // so that it ends when the app is gone
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &dfl);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    const int e = posix_spawnp(&pid, av[0], &fa, &at, av.data(), environ);
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    if (e) { close(p[0]); return e; }
    fPid = pid;
    fOut = p[0];
    return 0;
  }
  // up to n bytes; 0 = it ended, or stop
  size_t read(void* to, size_t n, const std::atomic<bool>* stop, const std::atomic<bool>* stop2 = nullptr) {
    while (fOut >= 0 && !halted(stop) && !halted(stop2)) {
      pollfd f{fOut, POLLIN, 0};
      // the time limit is for stop alone, and only while a picture is being waited for
      const int r = poll(&f, 1, stop || stop2 ? 40 : -1);
      if (r == 0 || (r < 0 && errno == EINTR)) continue;
      if (r < 0) return 0;
      const ssize_t k = ::read(fOut, to, n);
      if (k < 0 && errno == EINTR) continue;
      return k > 0 ? (size_t)k : 0;
    }
    return 0;
  }
  bool readAll(void* to, size_t n, const std::atomic<bool>* stop) {
    for (size_t got = 0; got < n;) {
      const size_t k = read((char*)to + got, n - got, stop);
      if (!k) return false;
      got += k;
    }
    return true;
  }
  void end() {
    if (fOut >= 0) close(fOut);
    fOut = -1;
    if (fPid <= 0) return;
    kill(fPid, SIGKILL);
    while (waitpid(fPid, nullptr, 0) < 0 && errno == EINTR) {}
    fPid = 0;
  }

 private:
  pid_t fPid = 0;
  int fOut = -1;
};

double rate(const std::string& s) {  // "24000/1001"
  const size_t c = s.find_first_of("/:");
  const double a = std::strtod(s.c_str(), nullptr), b = c == std::string::npos ? 1 : std::strtod(s.c_str() + c + 1, nullptr);
  return a > 0 && b > 0 ? a / b : 0;
}
std::string num(double v) {  // %f would write a comma in some countries
  const long long u = std::llround(std::fabs(v) * 1e6);
  char b[48];
  std::snprintf(b, sizeof b, "%s%lld.%06lld", v < 0 ? "-" : "", u / 1000000, u % 1000000);
  return b;
}

struct Part {  // a stream, or the file as a whole
  std::vector<std::pair<std::string, std::string>> kv;
  std::string s(const char* k) const { for (auto& e : kv) if (e.first == k) return e.second; return ""; }
  double d(const char* k, double none) const {  // strtod would want a comma in some countries
    const std::string v = s(k);
    if (v.empty() || !std::strchr("-0123456789", v[0])) return none;
    double r = 0, f = 0;
    size_t i = v[0] == '-';
    for (; i < v.size() && v[i] != '.'; ++i) { if (v[i] < '0' || v[i] > '9') return none; r = r * 10 + (v[i] - '0'); }
    for (f = 0.1, ++i; i < v.size() && v[i] >= '0' && v[i] <= '9'; ++i, f /= 10) r += (v[i] - '0') * f;
    return v[0] == '-' ? -r : r;
  }
};

const char* kMissing = "Video needs ffmpeg: install it, then try again";

class Ffmpeg : public Source {
 public:
  Ffmpeg(std::string path, const std::atomic<bool>* stop) : fPath("file:" + path), fStop(stop) {}

  bool open(std::string& err) {
    Run p;
    if (p.start({"ffprobe", "-v", "error", "-protocol_whitelist", "file", "-show_streams", "-show_format", "-of", "default", fPath})) { err = kMissing; return false; }
    std::string t;
    char b[8192];
    while (const size_t n = p.read(b, sizeof b, fStop)) t.append(b, n);
    std::vector<Part> streams;
    Part file, *cur = nullptr;
    for (size_t a = 0; a < t.size();) {
      size_t e = t.find('\n', a);
      if (e == std::string::npos) e = t.size();
      const std::string l = t.substr(a, e - a);
      a = e + 1;
      if (l == "[STREAM]") { streams.emplace_back(); cur = &streams.back(); }
      else if (l == "[FORMAT]") cur = &file;
      else if (l == "[/STREAM]" || l == "[/FORMAT]") cur = nullptr;
      else if (const size_t q = l.find('='); cur && q != std::string::npos) cur->kv.emplace_back(l.substr(0, q), l.substr(q + 1));
    }
    if (streams.empty()) { err = "This file cannot be read as video"; return false; }
    const Part* v = nullptr;
    for (auto& s : streams) {
      if (s.s("codec_type") == "video" && s.s("DISPOSITION:attached_pic") != "1" && !v) v = &s;
      if (s.s("codec_type") == "audio" && s.d("sample_rate", 0) > 0) fSounds.push_back({s.s("index"), s.d("sample_rate", 0), (int)s.d("channels", 0)});
      if (const std::string c = s.s("TAG:timecode"); !c.empty() && fI.tc < 0) fI.tc = label(c);
    }
    if (!v) { err = "This file has no picture"; return false; }
    if (fI.tc < 0) fI.tc = label(file.s("TAG:timecode"));
    fIndex = v->s("index");
    int w = (int)v->d("width", 0), h = (int)v->d("height", 0);
    if (w <= 0 || h <= 0) { err = "This video cannot be read"; return false; }
    if (v->s("color_space").empty() || v->s("color_space") == "unknown") fPlainHd = h >= 720;
    if (const double sar = rate(v->s("sample_aspect_ratio")); sar > 0) w = std::max(1, (int)std::lround(w * sar));
    const double turn = v->d("rotation", v->d("TAG:rotate", 0));
    if (std::lround(turn / 90) & 1) std::swap(w, h);
    fI.w = w;
    fI.h = h;
    const double avg = rate(v->s("avg_frame_rate")), r = rate(v->s("r_frame_rate"));
    fI.fps = exactRate(avg > 0 && !(r > 0 && std::fabs(r / avg - 1) < 0.01) ? avg : r);
    if (!(fI.fps > 0)) fI.fps = 25;
    // frames are taken from a grid. Where the rate changes, a finer one than the average (twice as fine means half pictures)
    fGrid = fI.fps;
    if (r > avg * 1.01 && r <= 121 && std::fabs(r / fI.fps - 2) > 0.01) fGrid = exactRate(r);
    fFileStart = file.d("start_time", 0);
    fStart = v->d("start_time", fFileStart);
    fI.dur = v->d("duration", 0);
    if (fI.dur <= 0) fI.dur = file.d("duration", 0) - std::max(0., fStart - fFileStart);  // mkv
    if (fI.dur <= 0) fI.dur = 1 / fI.fps;
    fFrames = std::max<int64_t>(1, std::llround(fI.dur * fGrid));
    if (fI.tc >= 0) fI.tc += fLabelFrames / std::max(1., std::round(fI.fps));
    fI.sound = !fSounds.empty();
    fI.codec = codecName(v->s("codec_tag_string"));
    if (fI.codec.empty()) fI.codec = codecName(v->s("codec_name"));
    if (fI.codec.empty()) fI.codec = v->s("codec_name");
    const std::string kind = file.s("format_name");
    fBlindSeek = kind.find("mov") == std::string::npos && kind.find("matroska") == std::string::npos;
    return true;
  }

  const Info& info() const override { return fI; }

  bool frame(double sec, int maxW, int maxH, Frame& out) override {
    const int64_t n = (int64_t)std::floor((sec + kSlack) * fGrid);
    if (n < 0 || n >= fFrames || halted(fStop)) return false;
    int w, h;
    fitInto(fI.w, fI.h, maxW, maxH, w, h);
    const bool on = fRun.running() && w == fW && h == fH && n >= fNext && n - fNext <= (int64_t)(fGrid * kReadOn);
    if (!on && !seek(n, w, h)) return false;
    out.w = w;
    out.h = h;
    out.rgba.resize((size_t)w * h * 4);
    do {
      if (!fRun.readAll(out.rgba.data(), out.rgba.size(), fStop)) { fRun.end(); return false; }
    } while (fNext++ < n);
    out.at = (double)n / fGrid;
    out.len = 1 / fGrid;
    return true;
  }

  bool sound(std::vector<float>& L, std::vector<float>& R, double& hz, const std::atomic<bool>* stop, std::string& err) override {
    L.clear();
    R.clear();
    if (fSounds.empty()) { err = "This video has no sound"; return false; }
    Laid a;
    if (!soundOf(fSounds[0], a, stop, err)) return false;
    // cameras and mxf files keep left and right as two tracks
    if (fSounds[0].ch == 1 && fSounds.size() > 1 && fSounds[1].ch == 1 && fSounds[1].hz == fSounds[0].hz) {
      Laid b;
      std::string no;
      if (soundOf(fSounds[1], b, stop, no)) { a.R = std::move(b.L); a.R.resize(a.L.size(), 0.f); }
      else if (halted(stop) || halted(fStop)) { err = "Stopped"; return false; }
    }
    L = std::move(a.L);
    R = std::move(a.R);
    hz = a.rate;
    return true;
  }

 private:
  struct Sound { std::string index; double hz = 0; int ch = 0; };

  double label(const std::string& s) {
    int h, m, sec, f;
    char c;
    if (std::sscanf(s.c_str(), "%d:%d:%d%c%d", &h, &m, &sec, &c, &f) != 5) return -1;
    fLabelFrames = f;
    return h * 3600. + m * 60. + sec;
  }

  bool seek(int64_t n, int w, int h) {
    const double t = (double)n / fGrid;
    std::vector<std::string> a = {"ffmpeg", "-nostdin", "-v", "error", "-noaccurate_seek", "-copyts"};
    // ffmpeg goes to a key frame at or before it; the fps filter then leaves out what comes before. Some kinds of file have
    // no list of key frames, there it starts earlier
    if (const double from = fStart - fFileStart + t - (fBlindSeek ? 3 : 0); n > 0 && from > 0) { a.push_back("-ss"); a.push_back(num(from)); }
    char r[64];
    const bool ntsc = std::fabs(fGrid * 1001 - std::round(fGrid * 1.001) * 1000) < 1e-6 && std::fabs(fGrid - std::round(fGrid)) > 1e-6;
    if (ntsc) std::snprintf(r, sizeof r, "%lld/1001", std::llround(fGrid * 1001));
    else std::snprintf(r, sizeof r, "%lld/100000", std::llround(fGrid * 100000));
    std::string f;
    if (fStart != 0) f = "setpts=PTS-(" + num(fStart) + ")/TB,";
    f += "fps=fps=" + std::string(r) + ":start_time=" + num(t) + ",setpts=N,scale=" + std::to_string(w) + ":" + std::to_string(h) + ":flags=area";
    if (fPlainHd) f += ":in_color_matrix=bt709";
    for (const char* x : {"-protocol_whitelist", "file", "-i"}) a.push_back(x);
    a.push_back(fPath);
    a.push_back("-map");
    a.push_back("0:" + fIndex);
    a.push_back("-vf");
    a.push_back(f);
    for (const char* x : {"-c:v", "rawvideo", "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"}) a.push_back(x);
    if (fRun.start(a)) return false;
    fNext = n;
    fW = w;
    fH = h;
    return true;
  }

  bool soundOf(const Sound& s, Laid& a, const std::atomic<bool>* stop, std::string& err) {
    Run p;
    char hz[32];
    std::snprintf(hz, sizeof hz, "%d", (int)s.hz);
    // gaps are filled and the start is moved to the picture's
    const std::string f = "asetpts=PTS-(" + num(fStart) + ")/TB,aresample=async=1:first_pts=0";
    if (p.start({"ffmpeg", "-nostdin", "-v", "error", "-copyts", "-protocol_whitelist", "file", "-i", fPath, "-map", "0:" + s.index, "-af", f, "-ar", hz, "-c:a",
                 "pcm_f32le", "-f", "f32le", "pipe:1"})) { err = kMissing; return false; }
    a.rate = s.hz;
    a.expect(fI.dur);
    const size_t one = sizeof(float) * (size_t)std::max(1, s.ch);
    std::vector<char> b((size_t)1 << 18);
    size_t have = 0;
    int64_t done = 0;
    while (const size_t n = p.read(b.data() + have, b.size() - have, stop, fStop)) {
      have += n;
      const size_t k = have / one;
      a.add((const float*)b.data(), k, std::max(1, s.ch), (double)done / s.hz);
      done += (int64_t)k;
      have -= k * one;
      std::memmove(b.data(), b.data() + k * one, have);
    }
    if (halted(stop) || halted(fStop)) { err = "Stopped"; return false; }
    if (a.L.empty()) { err = "The sound of this video cannot be read"; return false; }
    return true;
  }

  std::string fPath, fIndex;
  const std::atomic<bool>* fStop;
  Info fI;
  std::vector<Sound> fSounds;
  int fLabelFrames = 0;
  double fStart = 0, fFileStart = 0, fGrid = 25;
  int64_t fFrames = 0;
  bool fBlindSeek = false, fPlainHd = false;
  Run fRun;
  int64_t fNext = 0;  // the frame the pipe gives next
  int fW = 0, fH = 0;
};

}  // namespace

std::unique_ptr<Source> openVideo(const std::string& path, std::string& err, const std::atomic<bool>* stop) {
  err.clear();
  auto s = std::make_unique<Ffmpeg>(path, stop);
  if (!s->open(err)) return nullptr;
  return s;
}

}  // namespace fn::video
