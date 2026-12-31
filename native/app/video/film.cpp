// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see film.h.
#include "video/film.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImageInfo.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace fn::video {

namespace {
constexpr double kSlack = 0.001;                         // as in frames_in.h
constexpr size_t kAheadBytes = (size_t)96 << 20;         // frames ahead while playing
constexpr int kAheadMost = 16, kAheadStanding = 2;
constexpr size_t kStripBytes = (size_t)64 << 20;
constexpr size_t kAskedMost = 200;
constexpr double kWaveMost = 20 * 60;                    // seconds: its sound is read whole for the wave

struct Pic {
  double at = 0, len = 0;
  int mw = 0, mh = 0;  // the size it was asked for with
  size_t bytes = 0;
  sk_sp<SkImage> img;
  bool covers(double s) const { return at <= s + kSlack && s + kSlack < at + len; }
};

sk_sp<SkImage> imageOf(Frame&& f) {
  auto* v = new std::vector<uint8_t>(std::move(f.rgba));
  auto d = SkData::MakeWithProc(v->data(), v->size(), [](const void*, void* c) { delete (std::vector<uint8_t>*)c; }, v);
  return SkImages::RasterFromData(SkImageInfo::Make(f.w, f.h, kRGBA_8888_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB()), std::move(d), (size_t)f.w * 4);
}

void calm() {  // this thread, and the programs it starts, after everything else
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__APPLE__)
  pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
}

int stepUp(int v, int by) { return std::max(1, (std::min(v, 16384) + by - 1) / by * by); }
}  // namespace

struct Film::Impl {
  std::string path;
  std::function<void()> wake;
  std::atomic<bool> stop{false};
  std::atomic<int> state{0};  // 1 = read, 2 = failed; info and err are not written after that
  Info info;
  std::string err;

  mutable std::mutex m;
  std::condition_variable cvShow, cvWork;
  std::thread show, work;
  bool rest = false;

  // ---- the picture
  bool wanted = false, playing = false;
  double want = 0, none = -1, end = 1e18;  // none: there was nothing at that time, end: nor at any after it
  int mw = 0, mh = 0;
  std::vector<Pic> pics;
  Pic given;

  // ---- the strip
  struct Asked { uint64_t key; double sec; int h; uint64_t round, draw; };
  struct Small { sk_sp<SkImage> img; size_t bytes = 0; std::list<uint64_t>::iterator place; };
  std::vector<Asked> asked;
  std::unordered_map<uint64_t, Small> strip;
  std::list<uint64_t> order;  // the one used last in front
  size_t stripBytes = 0;
  uint64_t round = 3, draw = 0;  // round: how often onStrip came
  std::chrono::steady_clock::time_point lastAsk{};

  // ---- cuts and sound
  bool cutsAsked = false, cutsDone = false;
  std::atomic<float> cutsAt{-1};
  std::vector<Cut> cuts;
  bool waveAsked = false;
  std::shared_ptr<const std::vector<uint8_t>> wave;
  std::deque<std::function<void(Sound&&)>> soundAsks;
  std::vector<std::pair<std::function<void(Sound&&)>, Sound>> sounds;

  bool nReady = false, nFrame = false, nStrip = false, nCuts = false;  // for pump()

  void tell() { if (wake && !stop) wake(); }
  double step() const { return 1 / std::max(1., info.fps); }

  const Pic* pick(double s) const {
    const Pic *best = nullptr, *first = nullptr;
    for (const Pic& p : pics) {
      if (p.at <= s + kSlack && (!best || p.at > best->at)) best = &p;
      if (!first || p.at < first->at) first = &p;
    }
    return best ? best : first;
  }
  const Pic* ours(double s) const {
    for (const Pic& p : pics) if (p.mw == mw && p.mh == mh && p.covers(s)) return &p;
    return nullptr;
  }
  // what to decode next for the screen, under the lock
  bool job(double& t) const {
    if (rest || !wanted || want < -kSlack || want >= std::min(end, info.dur + step())) return false;
    const Pic* p = ours(want);
    t = std::max(0., want);
    if (!p) return std::fabs(t - none) > 1e-6;
    const int most = playing ? (int)std::clamp<size_t>(kAheadBytes / std::max<size_t>(1, p->bytes), 3, kAheadMost) : kAheadStanding;
    for (int i = 0; i < most; ++i) {
      t = p->at + p->len;
      if (t >= std::min(end, info.dur - kSlack) || std::fabs(t - none) <= 1e-6) return false;
      if (!(p = ours(t))) return true;
    }
    return false;
  }
#ifndef __EMSCRIPTEN__
  void showLoop();
  void workLoop();
  bool askedNext(Asked& a);
#endif
};

#ifndef __EMSCRIPTEN__
void Film::Impl::showLoop() {
  std::string e;
  auto src = openVideo(path, e, &stop);
  if (stop) return;
  if (src) info = src->info();
  else err = e.empty() ? "This video cannot be read" : e;
  state = src ? 1 : 2;
  {
    std::lock_guard<std::mutex> g(m);
    nReady = true;
  }
  cvWork.notify_all();
  tell();
  if (!src) return;

  std::unique_lock<std::mutex> g(m);
  for (;;) {
    double t = 0;
    cvShow.wait(g, [&] { return stop || (rest && src) || job(t); });
    if (stop) return;
    if (rest) {
      g.unlock();
      src.reset();
      g.lock();
      continue;
    }
    const int w = mw, h = mh;
    g.unlock();
    Frame f;
    if (!src) src = openVideo(path, e, &stop);
    const bool ok = src && src->frame(t, w, h, f) && f.w > 0;
    Pic p;
    if (ok) {
      p.at = f.at;
      p.len = f.len > 0 ? f.len : step();
      p.mw = w;
      p.mh = h;
      p.bytes = f.rgba.size();
      p.img = imageOf(std::move(f));
    }
    g.lock();
    if (stop) return;
    // the frame before again: the row goes no further
    const bool again = ok && t > p.at + p.len + kSlack;
    if (!ok || !p.img || again) {
      none = t;
      if (t > info.dur - 1) end = std::min(end, t);
      if (!again) continue;
    }
    if (rest) continue;
    const double at = p.at;
    std::erase_if(pics, [&](const Pic& q) { return std::fabs(q.at - at) < kSlack; });
    pics.push_back(std::move(p));
    if (ours(want)) std::erase_if(pics, [&](const Pic& q) { return q.mw != mw || q.mh != mh; });
    // kept: the one on screen and what follows it. A frame that came for a place left since then shows until a better one comes
    const Pic* now = pick(want);
    const double from = now->at, to = std::max(from, want + (kAheadMost + 2) * now->len);
    const bool shows = std::fabs(from - at) < kSlack;
    std::erase_if(pics, [&](const Pic& q) { return q.at < from - kSlack || q.at > to + kSlack; });
    if (shows) {
      nFrame = true;
      g.unlock();
      tell();
      g.lock();
    }
  }
}

bool Film::Impl::askedNext(Asked& a) {
  if (rest) return false;
  // what a view did not ask for again, though pictures came and it was drawn anew, has gone out of sight
  std::erase_if(asked, [&](const Asked& q) { return q.round + 3 <= round; });
  const Asked* best = nullptr;
  for (const Asked& q : asked)
    if (!best || q.draw > best->draw || (q.draw == best->draw && q.sec < best->sec)) best = &q;
  if (!best) return false;
  a = *best;
  return true;
}

void Film::Impl::workLoop() {
  calm();
  std::unique_ptr<Source> small, row;  // for single pictures and sound; for the cuts, every frame
  CutFinder finder;
  double rowAt = 0, told = 0;
  std::string e;
  std::unique_lock<std::mutex> g(m);
  for (;;) {
    Asked a;
    bool strips = false;
    cvWork.wait(g, [&] {
      if (stop) return true;
      if (state == 0) return false;
      if (state == 2) return !soundAsks.empty();
      strips = askedNext(a);
      return strips || !soundAsks.empty() || (waveAsked && !wave) || (cutsAsked && !cutsDone) || (rest && small);
    });
    if (stop) return;
    if (strips) {
      g.unlock();
      if (!small) small = openVideo(path, e, &stop);
      Frame f;
      sk_sp<SkImage> img;
      if (small && small->frame(a.sec, 16384, a.h, f) && f.w > 0) img = imageOf(std::move(f));
      g.lock();
      if (stop) return;
      std::erase_if(asked, [&](const Asked& q) { return q.key == a.key; });
      Small& s = strip[a.key];  // also when there is none, so that it is not tried for ever
      s.img = img;
      s.bytes = img ? (size_t)img->width() * img->height() * 4 : 64;
      order.push_front(a.key);
      s.place = order.begin();
      stripBytes += s.bytes;
      while (stripBytes > kStripBytes && order.size() > 1) {
        auto it = strip.find(order.back());
        stripBytes -= it->second.bytes;
        strip.erase(it);
        order.pop_back();
      }
      if (!img) continue;
      nStrip = true;
      g.unlock();
      tell();
      g.lock();
    } else if (!soundAsks.empty()) {
      auto done = std::move(soundAsks.front());
      soundAsks.pop_front();
      g.unlock();
      Sound s;
      if (state == 2) s.err = err;
      else {
        if (!small) small = openVideo(path, e, &stop);
        if (!small) s.err = e;
        else if (!small->sound(s.L, s.R, s.rate, &stop, s.err) && s.err.empty()) s.err = "The sound of this video cannot be read";
      }
      g.lock();
      if (stop) return;
      sounds.emplace_back(std::move(done), std::move(s));
      g.unlock();
      tell();
      g.lock();
    } else if (waveAsked && !wave) {
      g.unlock();
      auto w = std::make_shared<std::vector<uint8_t>>();
      Sound s;
      if (!small) small = openVideo(path, e, &stop);
      if (small && small->sound(s.L, s.R, s.rate, &stop, s.err) && s.rate > 0) {
        w->resize((size_t)std::ceil((double)s.L.size() / s.rate * kWave));
        for (size_t i = 0; i < w->size(); ++i) {
          float top = 0;
          for (size_t k = (size_t)((double)i * s.rate / kWave), z = std::min(s.L.size(), (size_t)((double)(i + 1) * s.rate / kWave)); k < z; ++k)
            top = std::max({top, std::fabs(s.L[k]), k < s.R.size() ? std::fabs(s.R[k]) : 0.f});
          (*w)[i] = (uint8_t)std::lround(255 * std::min(1.f, top));
        }
      }
      g.lock();
      if (stop) return;
      wave = std::move(w);
      nStrip = true;
      g.unlock();
      tell();
      g.lock();
    } else if (cutsAsked && !cutsDone) {
      g.unlock();
      if (!row) row = openVideo(path, e, &stop);
      bool more = row != nullptr;
      for (int i = 0; more && i < 8 && !stop; ++i) {  // then a look at whether the strip wants something
        Frame f;
        more = rowAt < info.dur - kSlack && row->frame(rowAt, 64, 36, f) && f.at + f.len > rowAt;
        if (!more) break;
        finder.add(f);
        rowAt = f.at + (f.len > 0 ? f.len : step());
      }
      const double p = std::clamp(rowAt / std::max(info.dur, 1e-3), 0., 0.999);
      std::vector<Cut> found;
      if (!more) { row.reset(); found = finder.done(); }
      const bool say = !more || p - told >= 0.02;
      if (say) told = p;
      g.lock();
      if (stop) return;
      cutsAt = more ? (float)p : 1.f;
      if (!more) { cuts = std::move(found); cutsDone = true; }
      if (!say) continue;
      nCuts = true;
      g.unlock();
      tell();
      g.lock();
    } else {  // rest
      g.unlock();
      small.reset();
      g.lock();
    }
  }
}
#endif

Film::Film(std::string path, std::function<void()> wake) : fI(std::make_shared<Impl>()) {
  fI->path = std::move(path);
  fI->wake = std::move(wake);
#ifdef __EMSCRIPTEN__
  openVideo(fI->path, fI->err);
  fI->state = 2;
  fI->nReady = true;
  fI->tell();
#else
  fI->show = std::thread([i = fI.get()] { i->showLoop(); });
#endif
}

Film::~Film() {
  {
    std::lock_guard<std::mutex> g(fI->m);
    fI->stop = true;
  }
  fI->cvShow.notify_all();
  fI->cvWork.notify_all();
  if (fI->show.joinable()) fI->show.join();
  if (fI->work.joinable()) fI->work.join();
}

bool Film::ready() const { return fI->state == 1; }
const std::string& Film::error() const {
  static const std::string none;
  return fI->state == 2 ? fI->err : none;
}
const Info& Film::info() const {
  static const Info none;
  return fI->state == 1 ? fI->info : none;
}
const std::string& Film::path() const { return fI->path; }

void Film::want(double sec, bool playing, int maxW, int maxH) {
  Impl& i = *fI;
  if (!(maxW > 0) || !(maxH > 0) || !std::isfinite(sec)) return;
  bool go = false;
  {
    std::lock_guard<std::mutex> g(i.m);
    i.wanted = true;
    i.want = sec;
    i.playing = playing;
    i.mw = stepUp(maxW, 64);
    i.mh = stepUp(maxH, 36);
    double t;
    go = i.state == 1 && i.job(t);
  }
  if (go) i.cvShow.notify_one();
}

sk_sp<SkImage> Film::now(double sec) {
  std::lock_guard<std::mutex> g(fI->m);
  if (const Pic* p = fI->pick(sec)) fI->given = *p;
  return fI->given.img;
}

double Film::shownAt() const {
  std::lock_guard<std::mutex> g(fI->m);
  return fI->given.img ? fI->given.at : -1;
}

bool Film::shown(double sec) const {
  std::lock_guard<std::mutex> g(fI->m);
  const Pic* p = fI->pick(sec);
  return !p || p->img == fI->given.img;
}

#ifndef __EMSCRIPTEN__
// under the lock: the second thread is there from the first thing it has to do
#define FN_FILM_WORK(i) do { if (!(i).work.joinable()) (i).work = std::thread([q = &(i)] { q->workLoop(); }); } while (0)
#else
#define FN_FILM_WORK(i) do {} while (0)
#endif

sk_sp<SkImage> Film::thumb(double sec, int h) {
  Impl& i = *fI;
  if (i.state != 1 || h <= 0 || !(sec > -kSlack) || sec >= i.info.dur) return nullptr;
  h = std::min(stepUp(h, 16), 1024);
  const auto frame = (uint64_t)std::max(0., std::floor((sec + kSlack) * i.info.fps));
  const uint64_t key = frame << 16 | (uint64_t)h;
  {
    std::lock_guard<std::mutex> g(i.m);
    if (auto it = i.strip.find(key); it != i.strip.end()) {
      i.order.splice(i.order.begin(), i.order, it->second.place);
      return it->second.img;
    }
    // what is asked for in one go is made in the order of the film, the newest go first
    const auto t = std::chrono::steady_clock::now();
    if (t - i.lastAsk > std::chrono::milliseconds(4)) ++i.draw;
    i.lastAsk = t;
    auto it = std::find_if(i.asked.begin(), i.asked.end(), [&](const Impl::Asked& a) { return a.key == key; });
    if (it != i.asked.end()) { it->round = i.round; it->draw = i.draw; return nullptr; }
    if (i.asked.size() >= kAskedMost)
      i.asked.erase(std::min_element(i.asked.begin(), i.asked.end(), [](const Impl::Asked& a, const Impl::Asked& b) { return a.draw < b.draw; }));
    i.asked.push_back({key, std::max(0., (double)frame / i.info.fps), h, i.round, i.draw});
    if (i.rest) return nullptr;
    FN_FILM_WORK(i);
  }
  i.cvWork.notify_one();
  return nullptr;
}

std::shared_ptr<const std::vector<uint8_t>> Film::wave() {
  static const auto none = std::make_shared<const std::vector<uint8_t>>();
  if (fI->state != 1) return nullptr;
  if (!fI->info.sound || fI->info.dur > kWaveMost) return none;
  {
    std::lock_guard<std::mutex> g(fI->m);
    if (fI->wave) return fI->wave;
    if (fI->waveAsked) return nullptr;
    fI->waveAsked = true;
    FN_FILM_WORK(*fI);
  }
  fI->cvWork.notify_one();
  return nullptr;
}

void Film::findCuts() {
  {
    std::lock_guard<std::mutex> g(fI->m);
    if (fI->cutsAsked || fI->state == 2) return;
    fI->cutsAsked = true;
    fI->cutsAt = 0;
    FN_FILM_WORK(*fI);
  }
  fI->cvWork.notify_one();
}

double Film::cutsProgress() const { return fI->cutsAt; }

std::vector<Cut> Film::cuts() const {
  std::lock_guard<std::mutex> g(fI->m);
  return fI->cuts;
}

void Film::readSound(std::function<void(Sound&&)> done) {
  if (!done) return;
#ifdef __EMSCRIPTEN__
  Sound s;
  s.err = fI->err;
  fI->sounds.emplace_back(std::move(done), std::move(s));
  fI->tell();
#else
  {
    std::lock_guard<std::mutex> g(fI->m);
    fI->soundAsks.push_back(std::move(done));
    FN_FILM_WORK(*fI);
  }
  fI->cvWork.notify_one();
#endif
}

void Film::rest(bool on) {
  {
    std::lock_guard<std::mutex> g(fI->m);
    if (fI->rest == on) return;
    fI->rest = on;
    if (on) {
      fI->pics.clear();
      if (fI->given.img) fI->pics.push_back(fI->given);
      fI->asked.clear();
    } else fI->none = -1;
  }
  fI->cvShow.notify_one();
  fI->cvWork.notify_one();
}

void Film::pump() {
  const std::shared_ptr<Impl> i = fI;  // a callback may delete the Film
  bool r, f, s, c;
  std::vector<std::pair<std::function<void(Sound&&)>, Sound>> snd;
  {
    std::lock_guard<std::mutex> g(i->m);
    r = std::exchange(i->nReady, false);
    f = std::exchange(i->nFrame, false);
    s = std::exchange(i->nStrip, false);
    c = std::exchange(i->nCuts, false);
    snd.swap(i->sounds);
    if (s) ++i->round;
  }
  const auto call = [&](bool on, const std::function<void()> Film::* cb) {
    if (!on || i->stop) return;
    if (const std::function<void()> go = this->*cb) go();
  };
  call(r, &Film::onReady);
  call(f, &Film::onFrame);
  call(s, &Film::onStrip);
  call(c, &Film::onCuts);
  for (auto& [done, a] : snd) if (!i->stop) done(std::move(a));
}

// ------------------------------------------------------------------------------------------------- the cuts
float CutFinder::between(const Look& a, const Look& b) {
  float place = 0, share = 0;
  for (int i = 0; i < 16 * 9 * 3; ++i) place += std::fabs(a.place[i] - b.place[i]);
  // how far the colours as a whole moved, wherever they are: little for movement, and even for a fade
  for (int c = 0; c < 3; ++c) for (int i = 0; i < 32; ++i) share += std::fabs(a.share[c][i] - b.share[c][i]);
  return 0.6f * place / (16 * 9 * 3) + 0.4f * share / (3 * 32);
}

void CutFinder::add(const Frame& f) {
  if (f.w < 1 || f.h < 1 || f.rgba.size() < (size_t)f.w * f.h * 4) return;
  Look k{};
  k.at = f.at;
  int n[16 * 9] = {};
  for (int y = 0; y < f.h; ++y)
    for (int x = 0; x < f.w; ++x) {
      const uint8_t* p = &f.rgba[((size_t)y * f.w + x) * 4];
      const int b = y * 9 / f.h * 16 + x * 16 / f.w;
      ++n[b];
      for (int c = 0; c < 3; ++c) {
        k.place[b * 3 + c] += p[c] / 255.f;
        const float v = p[c] / 255.f * 31;  // shared between two steps, or a slow fade would jump from one to the next
        const int i = std::min((int)v, 30);
        k.share[c][i] += 1 - (v - i);
        k.share[c][i + 1] += v - i;
      }
    }
  for (int b = 0; b < 16 * 9; ++b) for (int c = 0; c < 3; ++c) k.place[b * 3 + c] /= std::max(1, n[b]);
  for (auto& s : k.share) {
    float sum = 0;
    for (float& v : s) { sum += v / (f.w * f.h); v = sum; }
  }
  const float d = fLast.empty() ? 0 : between(k, fLast.back());
  const size_t me = fDiff.size();
  fDiff.push_back(d);
  fAt.push_back(f.at);
  fFlash.push_back(false);
  // a flash: a jump, and shortly after it all looks as before
  for (size_t back = 1; back + 1 <= fLast.size() && back <= me; ++back) {
    const size_t j = me - back;  // a jump at j, from the frame before it
    const size_t at = fLast.size() - back;
    if (at < 1 || k.at - fLast[at - 1].at > 0.3) break;
    if (fDiff[j] >= 0.05f && between(k, fLast[at - 1]) < 0.3f * fDiff[j]) for (size_t q = j; q <= me; ++q) fFlash[q] = true;
  }
  fLast.push_back(k);
  while (fLast.size() > 2 && k.at - fLast.front().at > 0.35) fLast.erase(fLast.begin());
}

std::vector<Cut> CutFinder::done() {
  std::vector<Cut> r;
  const int n = (int)fDiff.size();
  for (int i = 1; i < n; ++i) {
    const float d = fDiff[i];
    if (d < 0.045f || fFlash[i]) continue;
    // it must stand out from the changes around it; one more jump close by is allowed (a short shot). Frames that are the
    // same as the one before do not count: 12 pictures a second in a film of 60 are no 12 cuts
    float a = 0, b = 0;
    for (int way : {-1, 1})
      for (int j = i + way, seen = 0; j >= 1 && j < n && seen < 6 && std::fabs(fAt[j] - fAt[i]) < 0.5; j += way) {
        if (fFlash[j] || fDiff[j] < 0.002f) continue;
        ++seen;
        if (fDiff[j] > a) { b = a; a = fDiff[j]; }
        else b = std::max(b, fDiff[j]);
      }
    const float out = d / std::max(b, 0.004f);
    if (out < 2.6f || d * out < 0.25f) continue;  // a small one has to stand out more
    r.push_back({fAt[i], std::clamp(0.5f * std::min(1.f, d / 0.2f) + 0.5f * std::min(1.f, (out - 2.f) / 6), 0.05f, 1.f)});
  }
  return r;
}

}  // namespace fn::video
