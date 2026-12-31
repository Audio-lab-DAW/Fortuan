// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a phone as microphone (see phone_mic.h).
#include "core/phone_mic.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "ai/net.h"
#include "frame/json.h"

namespace fn {
using frame::Json;
std::string PhoneMic::server = "https://fortuan-mic.fortuan421.workers.dev";

struct PhoneMic::Line {
  std::string base = server, room;
  std::function<void()> wake;
  std::unique_ptr<ai::Http> in = ai::makePlatformHttp(), out = ai::makePlatformHttp();
  std::mutex m;
  std::condition_variable cv;
  std::deque<phone::Bytes> post;          // to the phone
  std::vector<phone::Bytes> got;          // from it
  bool over = false, phone = false, lost = false, news = false;

  static uint32_t num(const std::string& s, size_t at) { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= (uint32_t)(uint8_t)s[at + (size_t)i] << 8 * i; return v; }
  void pull() {
    uint32_t next = 0;
    bool knew = false;
    for (int bad = 0;;) {
      ai::HttpRequest r;
      r.url = base + "/api/pull/" + room + "?after=" + std::to_string(next) + (knew ? "&phone=1" : "");
      r.timeoutS = 30;
      const ai::HttpResponse a = in->send(r);
      std::unique_lock<std::mutex> l(m);
      if (over) return;
      const bool ok = a.status == 200 && a.body.size() >= 8;
      if (ok) {
        bad = 0;
        next = num(a.body, 0);
        knew = num(a.body, 4) != 0;
        for (size_t at = 8; at + 4 <= a.body.size();) {
          const size_t n = num(a.body, at);
          if (n > a.body.size() - at - 4) break;
          got.emplace_back(a.body.begin() + (long)at + 4, a.body.begin() + (long)(at + 4 + n));
          at += 4 + n;
        }
      } else ++bad;
      const bool gone = bad > 2;
      if (!got.empty() || (ok && knew != phone) || gone != lost) {
        if (ok) phone = knew;
        lost = gone;
        news = true;
        wake();                           // under the lock: whoever ends this waits for it
      }
      if (!ok) cv.wait_for(l, std::chrono::milliseconds(std::min(5000, 300 * bad)), [&] { return over; });
      if (over) return;
    }
  }
  void push() {
    std::unique_lock<std::mutex> l(m);
    for (;;) {
      cv.wait(l, [&] { return over || !post.empty(); });
      if (post.empty()) return;           // the goodbye still goes out
      ai::HttpRequest r;
      r.method = "POST";
      r.url = base + "/api/push/" + room;
      r.headers = {{"content-type", "application/octet-stream"}};
      r.body.assign(post.front().begin(), post.front().end());
      r.timeoutS = 10;
      post.pop_front();
      l.unlock();
      out->send(r);                       // a phone that is not there hears everything again when it says hello
      l.lock();
    }
  }
};

bool PhoneMic::possible() { return ai::makePlatformHttp() != nullptr; }

PhoneMic::PhoneMic(std::function<void()> wake) : fLine(std::make_shared<Line>()), fLock(std::make_unique<phone::Lock>(phone::Lock::fresh())) {
  fLine->room = fLock->room();
  fLine->wake = std::move(wake);
  if (!fLine->in || !fLine->out) { fLost = true; return; }
  std::thread([l = fLine] { l->pull(); }).detach();
  std::thread([l = fLine] { l->push(); }).detach();
}
PhoneMic::~PhoneMic() {
  if (fHere) tell("{\"bye\":1}");
  std::lock_guard<std::mutex> g(fLine->m);
  fLine->over = true;
  fLine->wake = [] {};
  if (fLine->in) fLine->in->stop = true;
  fLine->cv.notify_all();
}
std::string PhoneMic::address() const { return server + "/#" + fLock->code(); }

void PhoneMic::tell(const std::string& json) {
  phone::Bytes b = fLock->close(phone::Lock::Words, json.data(), json.size());
  std::lock_guard<std::mutex> g(fLine->m);
  if (!fLine->out) return;
  fLine->post.push_back(std::move(b));
  fLine->cv.notify_all();
}
void PhoneMic::show(const Json& state) {
  Json j = Json::object();
  j.set("state", state);
  const std::string s = j.dump();
  if (s == fShown) return;
  fShown = s;
  if (fHere) tell(s);
}
void PhoneMic::progress(double at) {
  const int k = (int)(at * 10);
  if (!fHere || k == fTold) return;
  fTold = k;
  tell("{\"at\":" + std::to_string(at) + "}");
}
void PhoneMic::record() {
  fTake = (int)(fTakes++ & 0xffff);
  fNext = 0;
  fTold = 0;
  tell("{\"rec\":" + std::to_string(fTake) + "}");
}
void PhoneMic::quit() {
  if (fTake < 0) return;
  fTake = -1;
  tell("{\"quit\":1}");
}

void PhoneMic::pump() {
  std::vector<phone::Bytes> got;
  bool phone, lost;
  {
    std::lock_guard<std::mutex> g(fLine->m);
    if (!fLine->news) return;
    fLine->news = false;
    got.swap(fLine->got);
    phone = fLine->phone, lost = fLine->lost;
  }
  const bool was = fHere, wasLost = fLost;
  phone::Lock::Parcel p;
  for (const phone::Bytes& b : got) {
    if (!fLock->open(b.data(), b.size(), &p)) continue;
    if (p.kind == phone::Lock::Words) {
      const Json j = Json::parse(std::string(p.body.begin(), p.body.end()));
      if (j.find("hello")) {
        const Json* q = j.find("processed");
        fRate = j.getNum("rate", 48000);
        fProcessed = q && q->boolean();
        const bool again = fHere;         // it lost the line and is back: what ran is broken
        fHere = true;
        if (!fShown.empty()) tell(fShown);
        if (again && fTake >= 0 && onBroken) onBroken();
      } else if (fHere && onDo && !j.get("do").empty()) onDo(j.get("do"));
    } else if (p.kind == phone::Lock::Sound && p.body.size() >= 8) {
      const auto u32 = [&](size_t at) { return p.body[at] | p.body[at + 1] << 8 | p.body[at + 2] << 16 | (uint32_t)p.body[at + 3] << 24; };
      if (fTake < 0 || u32(0) != (uint32_t)fTake) continue;
      if (u32(4) != fNext) { if (onBroken) onBroken(); continue; }
      fNext += (uint32_t)(p.body.size() - 8) / 2;
      if (onHeard) onHeard({p.body.begin() + 8, p.body.end()});
    }
  }
  fLost = lost;
  if (!phone) fHere = false;
  if ((fHere != was || fLost != wasLost) && onState) onState();
}
}  // namespace fn
