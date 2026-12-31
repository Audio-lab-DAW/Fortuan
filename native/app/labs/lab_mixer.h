// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the sound of a Lab page (labs/lab_page.js). The page thinks it has a browser's AudioContext; what it asks
// for arrives here as short orders and is mixed on the output's own clock, at the rate the page asked for: nothing is
// converted, only volumes change, and versions that start together stay together to the sample.
//
// order(), chunk(), poll() belong to the UI thread, render() to the sound thread. render() never waits, locks or allocates.
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fn::frame { struct Json; }

namespace fn::labs {

class LabMixer {
 public:
  explicit LabMixer(double rate);
  ~LabMixer();
  double rate() const { return fRate; }

  // UI thread. A list of orders, done together at one moment:
  //   ["b",buf,channels,frames,rate]              a sound; its samples follow or came before as chunk()
  //   ["g",gain,to]                               a volume, into another (0 = the output, -1 = nowhere yet)
  //   ["r",gain,to]                               it goes there now
  //   ["v",gain,kind,value,time,constant]         0 set, 1 straight line until then, 2 towards, 3 at once
  //   ["x",gain,time]                             take away what is planned from then on
  //   ["s",src,buf,to,when,offset,loop,a,b]       start (when 0 = now)
  //   ["e",src,when]                              stop
  //   ["fb",buf] ["fg",gain]                      the page has let go of it
  void order(const frame::Json& list);
  bool chunk(int buf, int channel, size_t at, const float* v, size_t n);
  struct Tick { double time = 0; std::vector<int> ended; };
  Tick poll();  // the page's clock, and the sounds that came to their end since

  // sound thread: writes `n` frames
  void render(float* L, float* R, int n);

 private:
  static constexpr int kGains = 1024, kSrcs = 256, kEvents = 24, kBlock = 256, kRing = 512, kChain = 6;
  struct Buf { int ch = 0; size_t frames = 0; double rate = 0; std::vector<float> v[2]; };
  struct Ev { int64_t t; float v; float tc; uint8_t kind; };
  struct Gain { bool used = false; int to = -1; float cur = 1; Ev ev[kEvents]; int n = 0; int64_t pt = 0; float pv = 1; bool toward = false; float aim = 0, k = 0; bool fresh = false; };
  struct Src { bool used = false; int id = 0; const Buf* buf = nullptr; int to = -1; int64_t start = 0, stop = INT64_MAX; double pos = 0, step = 1; bool loop = false; double a = 0, b = 0; };
  struct Op { uint8_t kind; int slot, to, id; const Buf* buf; double t, v, w, a, b; int k; };
  struct Batch { std::vector<Op> ops; double first = -1; uint64_t seq = 0; };
  void take(Batch& b);
  void put(Gain& g, Ev e);
  void gainBlock(int slot, int64_t from, int n);
  void push();

  const double fRate;
  // UI side
  std::unordered_map<int, std::shared_ptr<Buf>> fBufs;
  std::unordered_map<int, int> fGainSlot, fSrcSlot;
  std::vector<int> fFreeGains, fFreeSrcs;
  std::deque<std::unique_ptr<Batch>> fWait;
  std::deque<std::pair<uint64_t, std::shared_ptr<Buf>>> fOld;  // let go; deleted once the sound thread has seen it
  std::deque<std::pair<uint64_t, std::unique_ptr<Batch>>> fSent;
  uint64_t fSeq = 0;
  // between them
  Batch* fRing[kRing] = {};
  std::atomic<uint32_t> fW{0}, fR{0};
  std::pair<int, int> fEnd[kRing] = {};
  std::atomic<uint32_t> fEndW{0}, fEndR{0};
  std::atomic<uint64_t> fDone{0};
  std::atomic<int64_t> fPage{0};
  // sound side
  std::vector<Gain> fG;
  std::vector<Src> fS;
  std::vector<float> fVal;  // kGains blocks of kBlock
  int64_t fNow = 0, fLag = 0;  // page time = fNow - fLag
};

// base64 of 32-bit floats, as the page sends its samples
bool floatsFrom64(const std::string& s, std::vector<float>& out);

}  // namespace fn::labs
