// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see frames.h. Windows: Media Foundation's Source Reader. Its DLLs are opened when the first video is, because
// Windows N comes without them and the app must start there too.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#include <propidl.h>

#include "video/frames_in.h"

namespace fn::video {
namespace {

template <class T>
class Ref {  // an interface that is held
 public:
  Ref() = default;
  Ref(Ref&& o) noexcept : fP(std::exchange(o.fP, nullptr)) {}
  Ref& operator=(Ref&& o) noexcept { if (this != &o) { reset(); fP = std::exchange(o.fP, nullptr); } return *this; }
  ~Ref() { reset(); }
  void reset() { if (fP) fP->Release(); fP = nullptr; }
  T* get() const { return fP; }
  T* operator->() const { return fP; }
  T** put() { reset(); return &fP; }
  void** any() { return (void**)put(); }
  explicit operator bool() const { return fP; }
 private:
  T* fP = nullptr;
};

std::wstring wide(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

struct Mf {
  HRESULT(WINAPI* attributes)(IMFAttributes**, UINT32) = nullptr;
  HRESULT(WINAPI* type)(IMFMediaType**) = nullptr;
  HRESULT(WINAPI* reader)(LPCWSTR, IMFAttributes*, IMFSourceReader**) = nullptr;
  bool ok = false;
  Mf() {
    const HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HMODULE rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plat || !rw) return;
    HRESULT(WINAPI* startup)(ULONG, DWORD) = nullptr;
    get(plat, "MFStartup", startup);
    get(plat, "MFCreateAttributes", attributes);
    get(plat, "MFCreateMediaType", type);
    get(rw, "MFCreateSourceReaderFromURL", reader);
    ok = startup && attributes && type && reader && SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE));
  }
  template <class F> static void get(HMODULE m, const char* name, F& f) { f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name))); }
};
const Mf& mf() { static const Mf m; return m; }

struct Com {  // one for each thread that decodes
  bool on = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  ~Com() { if (on) CoUninitialize(); }
};
void com() { static thread_local Com c; (void)c; }

constexpr DWORD kPicture = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, kAll = (DWORD)MF_SOURCE_READER_ALL_STREAMS;

struct Shot { double at = 0, len = 0; Ref<IMFSample> s; };

bool pair(IMFMediaType* t, REFGUID k, UINT32& a, UINT32& b) {
  UINT64 v = 0;
  if (FAILED(t->GetUINT64(k, &v))) return false;
  a = (UINT32)(v >> 32);
  b = (UINT32)v;
  return a && b;
}
UINT64 pack(int a, int b) { return (UINT64)(UINT32)a << 32 | (UINT32)b; }

std::string fourcc(const GUID& g) {
  std::string s;
  for (int i = 0; i < 4; ++i) { const char c = (char)(g.Data1 >> (8 * i)); if (c < 32 || c > 126) return ""; s += c; }
  return s;
}

class Reader : public Source {
 public:
  Reader(const std::string& path, const std::atomic<bool>* stop) : fPath(path), fStop(stop) {}

  bool open(std::string& err) {
    HRESULT hr = make(true);
    if (FAILED(hr)) { err = hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) ? "This file is not there" : "Windows cannot read this kind of video"; return false; }
    Ref<IMFMediaType> t;
    if (FAILED(fR->GetNativeMediaType(kPicture, 0, t.put()))) { err = "This file has no picture"; return false; }
    UINT32 w = 0, h = 0, a = 1, b = 1;
    if (!pair(t.get(), MF_MT_FRAME_SIZE, w, h)) { err = "This video cannot be read"; return false; }
    fCw = (int)w;
    fCh = (int)h;
    if (!pair(t.get(), MF_MT_PIXEL_ASPECT_RATIO, a, b)) a = b = 1;
    UINT32 turned = 0;
    if (SUCCEEDED(t->GetUINT32(MF_MT_VIDEO_ROTATION, &turned))) fTurns = (int)(turned / 90) & 3;
    fI.w = std::max(1, (int)std::llround((double)w * a / b));
    fI.h = (int)h;
    if (fTurns & 1) std::swap(fI.w, fI.h);
    if (pair(t.get(), MF_MT_FRAME_RATE, a, b)) fI.fps = exactRate((double)a / b);
    GUID sub = {};
    if (SUCCEEDED(t->GetGUID(MF_MT_SUBTYPE, &sub))) {
      const std::string f = fourcc(sub);
      fI.codec = codecName(f);
      if (fI.codec.empty()) fI.codec = f;
    }
    if (fTurns && FAILED(make(false))) { err = "This video cannot be read"; return false; }  // the plain way never turns by itself

    const MovFacts facts = movFacts(fPath);
    fEdits = facts.sounds;
    fI.tc = facts.tc;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(fR->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)) && v.vt == VT_UI8) fI.dur = (double)v.uhVal.QuadPart / 1e7;
    PropVariantClear(&v);
    if (facts.dur > 0) fI.dur = facts.dur;  // the picture's own: the other one counts the sound too

    // the sound tracks that can be read
    for (DWORD i = 0; i < 64; ++i) {
      Ref<IMFMediaType> q;
      const HRESULT r = fR->GetNativeMediaType(i, 0, q.put());
      if (r == MF_E_INVALIDSTREAMNUMBER) break;
      GUID major = {};
      if (FAILED(r) || FAILED(q->GetGUID(MF_MT_MAJOR_TYPE, &major)) || major != MFMediaType_Audio) continue;
      UINT32 ch = 0, hz = 0;
      q->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
      q->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz);
      fSounds.push_back({i, (int)ch, (int)hz, fSounds.size()});
    }
    fI.sound = !fSounds.empty();

    // the first picture: that it can be decoded at all, and what time it lies at
    if (!size(fCw, fCh) && !(fScales && SUCCEEDED(make(false)) && size(fCw, fCh))) { err = "Windows has no decoder for " + (fI.codec.empty() ? std::string("this video") : fI.codec); return false; }
    Shot first;
    if (!read(first)) { err = "This video cannot be read"; return false; }
    fStart = first.at;
    // some readers give the times in the tracks without the edits that line them up; the sound has to be moved then
    const MovFacts::Edit& e = facts.picture;
    fRaw = (e.skip > 0.002 && std::fabs(fStart - e.skip) < 0.002) || (e.wait > 0.002 && fStart < 0.002);
    fTrue = e.wait;
    if (!(fI.fps > 0)) fI.fps = first.len > 0 ? exactRate(1 / first.len) : 0;
    if (!(fI.fps > 0)) fI.fps = 25;
    if (!(fI.dur > 0)) fI.dur = 1 / fI.fps;
    fW = 0;  // the next one seeks
    return true;
  }

  const Info& info() const override { return fI; }

  bool frame(double sec, int maxW, int maxH, Frame& out) override {
    com();
    if (sec < -kSlack || !fR) return false;
    int w, h;
    fitInto(fI.w, fI.h, maxW, maxH, w, h);
    const Shot* s = nullptr;
    if (w == fW && h == fH && fWalk.reaches(sec)) s = go(sec);
    else {
      if (w != fW || h != fH) {
        // decoded at this size where Windows can do that, else made smaller here
        const bool side = fTurns & 1;
        fW = 0;
        if (!(fScales && size(side ? h : w, side ? w : h)) && !size(fCw, fCh)) return false;
        fW = w;
        fH = h;
      }
      // a few files seek to a key frame after the place; then once more from earlier on
      for (const double back : {0., 2., 10., 1e9}) {
        const double from = std::max(0., sec - back);
        if (!seek(from)) { fW = 0; return false; }
        s = go(sec);
        if (halted(fStop)) return false;
        if (from <= 0 || (s && s->at <= sec + kSlack)) break;
      }
      if (s && s->at > sec + kSlack) {  // the very first pictures got lost in the seek: a new reader has them
        if (FAILED(make(fScales))) return false;
        const bool side = fTurns & 1;
        if (!(fScales && size(side ? h : w, side ? w : h)) && !size(fCw, fCh)) return false;
        fW = w;
        fH = h;
        s = go(sec);
      }
    }
    if (!s || !pixels(s->s.get(), w, h, out)) return false;
    out.at = s->at;
    out.len = s->len > 0 ? s->len : 1 / fI.fps;
    return true;
  }

  bool sound(std::vector<float>& L, std::vector<float>& R, double& hz, const std::atomic<bool>* stop, std::string& err) override {
    com();
    L.clear();
    R.clear();
    if (fSounds.empty()) { err = "This video has no sound"; return false; }
    Laid a;
    if (!soundOf(fSounds[0], a, stop, err)) return false;
    // cameras keep left and right as two tracks
    if (fSounds[0].ch == 1 && fSounds.size() > 1 && fSounds[1].ch == 1 && fSounds[1].hz == fSounds[0].hz) {
      Laid b;
      std::string no;
      if (soundOf(fSounds[1], b, stop, no) && b.rate == a.rate) { a.R = std::move(b.L); a.R.resize(a.L.size(), 0.f); }
      else if (halted(stop) || halted(fStop)) { err = "Stopped"; return false; }
    }
    L = std::move(a.L);
    R = std::move(a.R);
    hz = a.rate;
    return true;
  }

 private:
  struct Sound { DWORD stream; int ch, hz; size_t n; };

  // scales: with the converter that also scales (Windows 8 on), else the plain one
  HRESULT make(bool scales) {
    fWalk.clear();
    fR.reset();
    fScales = scales;
    fW = 0;
    Ref<IMFAttributes> a;
    HRESULT hr = mf().attributes(a.put(), 2);
    if (FAILED(hr)) return hr;
    a->SetUINT32(scales ? MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING : MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    hr = mf().reader(wide(fPath).c_str(), a.get(), fR.put());
    if (FAILED(hr)) return hr;
    fR->SetStreamSelection(kAll, FALSE);
    fR->SetStreamSelection(kPicture, TRUE);
    return S_OK;
  }

  // the size pictures are decoded at, before they are turned upright
  bool size(int w, int h) {
    fWalk.clear();
    Ref<IMFMediaType> t;
    if (FAILED(mf().type(t.put()))) return false;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (w != fCw || h != fCh) {
      t->SetUINT64(MF_MT_FRAME_SIZE, pack(w, h));
      t->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, pack(1, 1));
    }
    return SUCCEEDED(fR->SetCurrentMediaType(kPicture, nullptr, t.get())) && shape();
  }

  bool shape() {  // what the reader really gives
    Ref<IMFMediaType> t;
    if (FAILED(fR->GetCurrentMediaType(kPicture, t.put()))) return false;
    UINT32 w = 0, h = 0, stride = 0;
    if (!pair(t.get(), MF_MT_FRAME_SIZE, w, h) || w > 32768 || h > 32768) return false;
    fGw = fVw = (int)w;
    fGh = fVh = (int)h;
    fVx = fVy = 0;
    fStride = SUCCEEDED(t->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) && stride ? (LONG)(INT32)stride : (LONG)w * 4;
    MFVideoArea v = {};  // 1080 lines are often stored as 1088
    UINT32 n = 0;
    if (SUCCEEDED(t->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&v, sizeof v, &n)) && n == sizeof v && v.Area.cx > 0 && v.Area.cy > 0 &&
        v.OffsetX.value >= 0 && v.OffsetY.value >= 0 && v.OffsetX.value + v.Area.cx <= fGw && v.OffsetY.value + v.Area.cy <= fGh) {
      fVx = v.OffsetX.value;
      fVy = v.OffsetY.value;
      fVw = v.Area.cx;
      fVh = v.Area.cy;
    }
    return true;
  }

  bool seek(double sec) {
    fWalk.clear();
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_I8;
    v.hVal.QuadPart = std::max<LONGLONG>(0, std::llround((sec + fStart) * 1e7));
    return SUCCEEDED(fR->SetCurrentPosition(GUID_NULL, v));
  }

  const Shot* go(double sec) {
    return fWalk.to(sec, [this](Shot& s) { if (!read(s)) return false; s.at -= fStart; return true; }, fStop);
  }

  bool read(Shot& out) {
    while (!halted(fStop)) {
      DWORD flags = 0;
      LONGLONG at = 0, len = 0;
      Ref<IMFSample> s;
      if (FAILED(fR->ReadSample(kPicture, 0, nullptr, &flags, &at, s.put()))) { fW = 0; return false; }
      if (flags & MF_SOURCE_READERF_ERROR) { fW = 0; return false; }
      if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !shape()) return false;
      if (s) {
        if (FAILED(s->GetSampleDuration(&len))) len = 0;
        out.at = (double)at / 1e7;
        out.len = (double)len / 1e7;
        out.s = std::move(s);
        return true;
      }
      if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return false;
    }
    return false;
  }

  bool pixels(IMFSample* s, int w, int h, Frame& out) {
    Ref<IMFMediaBuffer> b;
    if (FAILED(s->ConvertToContiguousBuffer(b.put()))) return false;
    Ref<IMF2DBuffer> two;
    BYTE* p = nullptr;
    LONG stride = 0;
    if (SUCCEEDED(b->QueryInterface(__uuidof(IMF2DBuffer), two.any())) && SUCCEEDED(two->Lock2D(&p, &stride))) {
      take(p, stride, w, h, out);
      two->Unlock2D();
      return true;
    }
    DWORD n = 0;
    if (FAILED(b->Lock(&p, nullptr, &n))) return false;
    const size_t row = (size_t)std::labs(fStride);
    const bool ok = row >= (size_t)fGw * 4 && (size_t)n >= row * (size_t)fGh;
    if (ok) take(fStride < 0 ? p + row * (size_t)(fGh - 1) : p, fStride, w, h, out);  // rows from the bottom up
    b->Unlock();
    return ok;
  }
  void take(const BYTE* top, LONG stride, int w, int h, Frame& out) {
    takeBgra(top + (ptrdiff_t)stride * fVy + fVx * 4, stride, fVw, fVh, fTurns, w, h, out);
  }

  bool soundOf(const Sound& q, Laid& a, const std::atomic<bool>* stop, std::string& err) {
    err = "The sound of this video cannot be read";
    Ref<IMFSourceReader> r;
    if (FAILED(mf().reader(wide(fPath).c_str(), nullptr, r.put()))) return false;
    r->SetStreamSelection(kAll, FALSE);
    if (FAILED(r->SetStreamSelection(q.stream, TRUE))) return false;
    Ref<IMFMediaType> t;
    if (FAILED(mf().type(t.put()))) return false;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    if (FAILED(r->SetCurrentMediaType(q.stream, nullptr, t.get()))) return false;
    UINT32 ch = 0, hz = 0;
    const auto look = [&] {
      Ref<IMFMediaType> now;
      ch = hz = 0;
      if (FAILED(r->GetCurrentMediaType(q.stream, now.put()))) return false;
      now->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
      now->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz);
      return ch > 0 && hz > 0;
    };
    if (!look()) return false;
    a.rate = hz;
    a.expect(fI.dur);
    double less = fStart;  // from the reader's time to the picture's
    bool any = false;
    while (!halted(stop) && !halted(fStop)) {
      DWORD flags = 0;
      LONGLONG at = 0;
      Ref<IMFSample> s;
      if (FAILED(r->ReadSample(q.stream, 0, nullptr, &flags, &at, s.put())) || (flags & MF_SOURCE_READERF_ERROR)) break;
      if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && (!look() || hz != (UINT32)a.rate)) break;
      if (s) {
        Ref<IMFMediaBuffer> b;
        BYTE* p = nullptr;
        DWORD n = 0;
        if (FAILED(s->ConvertToContiguousBuffer(b.put())) || FAILED(b->Lock(&p, nullptr, &n))) break;
        if (!any && q.n < fEdits.size()) {
          const MovFacts::Edit& e = fEdits[q.n];
          if (fRaw || (e.wait > 0.01 && at < 20000)) less = e.skip - e.wait + (fRaw ? fTrue : fStart);
        }
        any = true;
        a.add((const float*)p, n / (sizeof(float) * ch), (int)ch, (double)at / 1e7 - less);
        b->Unlock();
      }
      if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (halted(stop) || halted(fStop)) { err = "Stopped"; return false; }
    if (a.L.empty()) return false;
    err.clear();
    return true;
  }

  std::string fPath;
  const std::atomic<bool>* fStop;
  Info fI;
  std::vector<Sound> fSounds;
  Ref<IMFSourceReader> fR;
  Walk<Shot> fWalk;
  bool fScales = true;
  int fTurns = 0, fCw = 0, fCh = 0;                              // quarters to the right; the size in the file
  int fGw = 0, fGh = 0, fVx = 0, fVy = 0, fVw = 0, fVh = 0;      // what is given, and the part of it that is picture
  LONG fStride = 0;
  int fW = 0, fH = 0;                                            // the size of the last answer; 0 = seek first
  double fStart = 0, fTrue = 0;  // the first picture's time as the reader has it, and as the file means it
  bool fRaw = false;
  std::vector<MovFacts::Edit> fEdits;
};

}  // namespace

std::unique_ptr<Source> openVideo(const std::string& path, std::string& err, const std::atomic<bool>* stop) {
  err.clear();
  com();
  if (!mf().ok) {
    err = "Video needs Media Foundation: add Media Feature Pack in Windows Settings";
    return nullptr;
  }
  auto s = std::make_unique<Reader>(path, stop);
  if (!s->open(err)) return nullptr;
  return s;
}

}  // namespace fn::video
