// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a video file as pictures and sound, for making music and sound to picture (docs/native-ui/video.md).
// Decoding is the computer's own: AVFoundation on the Mac (frames_mac.mm), Media Foundation on Windows (frames_win.cpp),
// the ffmpeg program on Linux (frames_linux.cpp). The web build has none: openVideo() says so.
// A Source belongs to one thread at a time. Film (film.h) owns the threads; views only ever talk to Film.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fn::video {

struct Info {
  double dur = 0;        // seconds of picture
  double fps = 0;        // the average rate, exact where the file says it (24000/1001)
  int w = 0, h = 0;      // as it is shown: turned upright, pixel shape applied
  bool sound = false;    // it has a sound track
  double tc = -1;        // the timecode it starts with, in seconds as its label reads (01:00:00:12 at 23.976 = 3600.5); -1 = none
  std::string codec;     // "H.264", "ProRes 422"
};

struct Frame {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;  // w * h * 4, not premultiplied (video has no alpha), no padding between rows
  double at = 0, len = 0;     // shown from `at` for `len` seconds
};

class Source {
 public:
  virtual ~Source() = default;
  virtual const Info& info() const = 0;
  // the frame shown at `sec`, at most maxW x maxH pixels (never larger than the video). Asking for the frame that follows the
  // last one is cheap; anything else seeks, exactly to that frame. false = there is none there
  virtual bool frame(double sec, int maxW, int maxH, Frame& out) = 0;
  // all of the sound (R empty = mono), at the file's own rate; sample 0 lies at picture time 0. Surround is folded to two
  // channels, or speech in the centre would be missing; two mono tracks are left and right
  virtual bool sound(std::vector<float>& L, std::vector<float>& R, double& rate, const std::atomic<bool>* stop, std::string& err) = 0;
};

// null = err says why, in one short sentence for the user. stop must outlive the Source: once it is true, any call that runs in
// another thread gives up within a moment
std::unique_ptr<Source> openVideo(const std::string& path, std::string& err, const std::atomic<bool>* stop = nullptr);
bool isVideoFile(const std::string& path);         // by its ending: mp4 mov m4v mkv webm avi mxf ...
const std::vector<std::string>& videoEndings();    // for the open dialog, without the dot

}  // namespace fn::video
