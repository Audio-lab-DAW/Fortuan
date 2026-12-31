// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a song's mix put into the film it was made for (docs/native-ui/video.md). The picture is copied as it is, never
// made anew: no quality is lost and it is quick. The film's old sound does not come along, the mix is written uncompressed.
// Reads .mov and .mp4, writes .mov (QuickTime, every editing program and every video site takes it).
#pragma once
#include <atomic>
#include <string>

namespace fn::video {

bool canTakeMix(const std::string& film, std::string* why = nullptr);  // by its inside, not by its name
// wav: 16 or 24 bit, one or two channels; its first sample lies on the film's first frame. What is longer than the film is
// left out, what is shorter ends in silence. progress 0..1; stop: gives up and leaves nothing behind
bool mixIntoFilm(const std::string& film, const std::string& wav, const std::string& out, std::string& err,
                 std::atomic<float>* progress = nullptr, const std::atomic<bool>* stop = nullptr);

}  // namespace fn::video
