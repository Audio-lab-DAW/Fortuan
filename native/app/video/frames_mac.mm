// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see frames.h. The Mac: AVFoundation reads the file, frames in a row through an AVAssetReader that is made
// anew for each seek. Compiled with ARC.
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>

#include "video/frames_in.h"

namespace fn::video {
namespace {

struct Shot {
  double at = 0, len = 0;
  std::shared_ptr<void> px;  // a CVPixelBufferRef
};

std::string fourcc(FourCharCode c) {
  std::string s;
  for (int i = 3; i >= 0; --i) { const char k = (char)(c >> (8 * i)); if (k < 32 || k > 126) return ""; s += k; }
  return s;
}

double secs(CMTime t) { return CMTIME_IS_NUMERIC(t) ? CMTimeGetSeconds(t) : -1; }

class Reader : public Source {
 public:
  Reader(const std::string& path, const std::atomic<bool>* stop) : fPath(path), fStop(stop) {}
  ~Reader() override { @autoreleasepool { close(); } }

  bool open(std::string& err) {
    NSString* p = [NSString stringWithUTF8String:fPath.c_str()];
    if (!p || ![[NSFileManager defaultManager] fileExistsAtPath:p]) { err = "This file is not there"; return false; }
    fAsset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:p] options:@{AVURLAssetPreferPreciseDurationAndTimingKey : @YES}];
    NSArray<AVAssetTrack*>* all = [fAsset tracksWithMediaType:AVMediaTypeVideo];
    if (all.count == 0) { err = fAsset.tracks.count ? "This file has no picture" : "macOS cannot read this kind of video"; return false; }
    fTrack = all.firstObject;
    for (AVAssetTrack* t in all) if (t.enabled) { fTrack = t; break; }
    if (fAsset.hasProtectedContent) { err = "This video is copy protected"; return false; }

    CGSize size = fTrack.naturalSize;
    fCw = (int)std::lround(size.width);
    fCh = (int)std::lround(size.height);
    if (fTrack.formatDescriptions.count > 0) {
      CMFormatDescriptionRef d = (__bridge CMFormatDescriptionRef)fTrack.formatDescriptions.firstObject;
      const CMVideoDimensions px = CMVideoFormatDescriptionGetDimensions(d);
      if (px.width > 0 && px.height > 0) {
        fCw = px.width;
        fCh = px.height;
        size = CMVideoFormatDescriptionGetPresentationDimensions(d, true, false);
      }
      const std::string f = fourcc(CMFormatDescriptionGetMediaSubType(d));
      fI.codec = codecName(f);
      if (fI.codec.empty()) fI.codec = f;
    }
    if (fCw <= 0 || fCh <= 0) { err = "This video cannot be read"; return false; }
    const CGAffineTransform m = fTrack.preferredTransform;
    fTurns = (int)std::lround(std::atan2(m.b, m.a) / 1.5707963267948966) & 3;
    fI.w = std::max(1, (int)std::lround(size.width));
    fI.h = std::max(1, (int)std::lround(size.height));
    if (fTurns & 1) std::swap(fI.w, fI.h);

    const double about = fTrack.nominalFrameRate;
    const CMTime least = fTrack.minFrameDuration;
    if (const double one = secs(least); one > 0 && about > 0 && std::fabs(1 / one / about - 1) < 0.01) fI.fps = exactRate((double)least.timescale / (double)least.value);
    else fI.fps = exactRate(about);
    if (!(fI.fps > 0)) fI.fps = 25;
    fI.dur = secs(fTrack.timeRange.duration);
    if (!(fI.dur > 0)) fI.dur = secs(fAsset.duration);
    if (!(fI.dur > 0)) fI.dur = 1 / fI.fps;
    fI.tc = movFacts(fPath).tc;
    fSounds = [fAsset tracksWithMediaType:AVMediaTypeAudio];
    fI.sound = fSounds.count > 0;

    // the first picture: that it can be decoded at all, and what time it lies at
    Shot first;
    fStart = 0;
    if (!start(-1, std::min(fCw, 64), std::min(fCh, 64)) || !read(first)) {
      err = fTrack.decodable ? "This video cannot be read" : "macOS has no decoder for " + (fI.codec.empty() ? std::string("this video") : fI.codec);
      return false;
    }
    fStart = first.at;
    close();
    return true;
  }

  const Info& info() const override { return fI; }

  bool frame(double sec, int maxW, int maxH, Frame& out) override {
    @autoreleasepool {
      if (sec < -kSlack) return false;
      int w, h;
      fitInto(fI.w, fI.h, maxW, maxH, w, h);
      const Shot* s = nullptr;
      if (fReader && w == fW && h == fH && fWalk.reaches(sec)) s = go(sec);
      else {
        // some frames early: the first of a range may be cut short
        for (const double back : {2.5 / fI.fps, 2., 1e9}) {
          const double from = sec - back;
          const bool side = fTurns & 1;
          if (!start(from <= 0 ? -1 : from, side ? h : w, side ? w : h)) return false;
          fW = w;
          fH = h;
          s = go(sec);
          if (halted(fStop)) return false;
          if (from <= 0 || (s && s->at <= sec + kSlack)) break;
        }
      }
      if (!s || !s->px) return false;
      CVPixelBufferRef b = (CVPixelBufferRef)s->px.get();
      if (CVPixelBufferLockBaseAddress(b, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return false;
      const auto* p = (const uint8_t*)CVPixelBufferGetBaseAddress(b);
      if (p) takeBgra(p, (ptrdiff_t)CVPixelBufferGetBytesPerRow(b), (int)CVPixelBufferGetWidth(b), (int)CVPixelBufferGetHeight(b), fTurns, w, h, out);
      CVPixelBufferUnlockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
      out.at = s->at;
      out.len = s->len > 0 ? s->len : 1 / fI.fps;
      return p != nullptr;
    }
  }

  bool sound(std::vector<float>& L, std::vector<float>& R, double& hz, const std::atomic<bool>* stop, std::string& err) override {
    @autoreleasepool {
      L.clear();
      R.clear();
      if (fSounds.count == 0) { err = "This video has no sound"; return false; }
      AVAssetTrack* one = fSounds.firstObject;
      for (AVAssetTrack* t in fSounds) if (t.enabled) { one = t; break; }  // one language of several
      Laid a;
      if (!soundOf(one, a, stop, err)) return false;
      // cameras keep left and right as two tracks
      if (channels(one) == 1 && fSounds.count > 1 && one == fSounds[0] && channels(fSounds[1]) == 1) {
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
  }

 private:
  void close() {
    fWalk.clear();
    if (fReader && fReader.status == AVAssetReaderStatusReading) [fReader cancelReading];
    fOut = nil;
    fReader = nil;
  }

  // reads on from a time (-1 = the start), decoded at w x h, which is before it is turned upright
  bool start(double from, int w, int h) {
    for (const bool scaled : {true, false}) {  // a decoder that cannot scale gives the full size, takeBgra() does the rest
      close();
      @try {
        NSError* e = nil;
        fReader = [[AVAssetReader alloc] initWithAsset:fAsset error:&e];
        if (!fReader) return false;
        NSMutableDictionary* q = [NSMutableDictionary dictionary];
        q[(__bridge NSString*)kCVPixelBufferPixelFormatTypeKey] = @(kCVPixelFormatType_32BGRA);
        if (scaled) {
          q[(__bridge NSString*)kCVPixelBufferWidthKey] = @(w);
          q[(__bridge NSString*)kCVPixelBufferHeightKey] = @(h);
        }
        fOut = [[AVAssetReaderTrackOutput alloc] initWithTrack:fTrack outputSettings:q];
        fOut.alwaysCopiesSampleData = NO;
        if ([fReader canAddOutput:fOut]) {
          [fReader addOutput:fOut];
          if (from >= 0) fReader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(from + fStart, 90000), kCMTimePositiveInfinity);
          if ([fReader startReading]) return true;
        }
      } @catch (NSException*) {
      }
    }
    close();
    return false;
  }

  const Shot* go(double sec) {
    return fWalk.to(sec, [this](Shot& s) { if (!read(s)) return false; s.at -= fStart; return true; }, fStop);
  }

  bool read(Shot& out) {
    while (!halted(fStop) && fReader && fReader.status == AVAssetReaderStatusReading) {
      @autoreleasepool {
        CMSampleBufferRef s = [fOut copyNextSampleBuffer];
        if (!s) break;
        CVImageBufferRef b = CMSampleBufferGetImageBuffer(s);  // none in a marker
        const CMTime at = CMSampleBufferGetPresentationTimeStamp(s);
        const bool ok = b && CMTIME_IS_NUMERIC(at);
        if (ok) {
          out.at = secs(at);
          out.len = std::max(0., secs(CMSampleBufferGetDuration(s)));
          out.px = std::shared_ptr<void>((void*)CVPixelBufferRetain((CVPixelBufferRef)b), [](void* v) { CVPixelBufferRelease((CVPixelBufferRef)v); });
        }
        CFRelease(s);
        if (ok) return true;
      }
    }
    if (fReader && fReader.status == AVAssetReaderStatusFailed) fW = 0;  // the Mac slept, say: the next one starts anew
    return false;
  }

  static int channels(AVAssetTrack* t) {
    if (t.formatDescriptions.count == 0) return 0;
    const AudioStreamBasicDescription* d = CMAudioFormatDescriptionGetStreamBasicDescription((__bridge CMAudioFormatDescriptionRef)t.formatDescriptions.firstObject);
    return d ? (int)d->mChannelsPerFrame : 0;
  }

  bool soundOf(AVAssetTrack* t, Laid& a, const std::atomic<bool>* stop, std::string& err) {
    err = "The sound of this video cannot be read";
    AVAssetReader* r = nil;
    AVAssetReaderTrackOutput* o = nil;
    @try {
      NSError* e = nil;
      r = [[AVAssetReader alloc] initWithAsset:fAsset error:&e];
      if (!r) return false;
      NSMutableDictionary* q = [@{
        AVFormatIDKey : @(kAudioFormatLinearPCM),
        AVLinearPCMBitDepthKey : @32,
        AVLinearPCMIsFloatKey : @YES,
        AVLinearPCMIsBigEndianKey : @NO,
        AVLinearPCMIsNonInterleaved : @NO
      } mutableCopy];
      if (channels(t) > 2) q[AVNumberOfChannelsKey] = @2;  // folded, so that speech in the centre stays
      o = [[AVAssetReaderTrackOutput alloc] initWithTrack:t outputSettings:q];
      o.alwaysCopiesSampleData = NO;
      if (![r canAddOutput:o]) return false;
      [r addOutput:o];
      if (![r startReading]) return false;
    } @catch (NSException*) {
      return false;
    }
    std::vector<float> v;
    bool good = true;
    while (good && !halted(stop) && !halted(fStop)) {
      @autoreleasepool {
        CMSampleBufferRef s = [o copyNextSampleBuffer];
        if (!s) break;
        CMBlockBufferRef b = CMSampleBufferGetDataBuffer(s);
        CMFormatDescriptionRef f = CMSampleBufferGetFormatDescription(s);
        const AudioStreamBasicDescription* d = f ? CMAudioFormatDescriptionGetStreamBasicDescription(f) : nullptr;
        if (b && d && d->mChannelsPerFrame > 0 && d->mSampleRate > 0) {
          if (a.rate <= 0) {
            a.rate = d->mSampleRate;
            a.expect(fI.dur);
          }
          const size_t n = CMBlockBufferGetDataLength(b);
          v.resize(n / sizeof(float));
          good = a.rate == d->mSampleRate && CMBlockBufferCopyDataBytes(b, 0, v.size() * sizeof(float), v.data()) == kCMBlockBufferNoErr;
          // sound before the first picture, an encoder's run-in too, has times before 0 and goes
          if (good) a.add(v.data(), v.size() / d->mChannelsPerFrame, (int)d->mChannelsPerFrame, secs(CMSampleBufferGetPresentationTimeStamp(s)) - fStart);
        }
        CFRelease(s);
      }
    }
    if (r.status == AVAssetReaderStatusReading) [r cancelReading];
    if (halted(stop) || halted(fStop)) { err = "Stopped"; return false; }
    if (a.L.empty()) return false;
    err.clear();
    return true;
  }

  std::string fPath;
  const std::atomic<bool>* fStop;
  Info fI;
  AVURLAsset* fAsset = nil;
  AVAssetTrack* fTrack = nil;
  NSArray<AVAssetTrack*>* fSounds = nil;
  AVAssetReader* fReader = nil;
  AVAssetReaderTrackOutput* fOut = nil;
  Walk<Shot> fWalk;
  int fTurns = 0, fCw = 0, fCh = 0;  // quarters to the right; the size in the file
  int fW = 0, fH = 0;                // the size of the last answer; 0 = seek first
  double fStart = 0;
};

}  // namespace

std::unique_ptr<Source> openVideo(const std::string& path, std::string& err, const std::atomic<bool>* stop) {
  @autoreleasepool {
    err.clear();
    auto s = std::make_unique<Reader>(path, stop);
    if (!s->open(err)) return nullptr;
    return s;
  }
}

}  // namespace fn::video
