// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// ASIO (Windows): the sound card maker's own driver, straight past Windows. Used by wasapi.cpp, which hands every call about
// an ASIO device here, so the engine sees one list of devices behind coreaudio.h.
#pragma once
#include "coreaudio.h"

namespace al {
namespace asio {

constexpr uint32_t kFirstId = 0xA5100000u;   // an ASIO driver's number: this and the next 4095
inline bool owns(uint32_t dev) { return dev >= kFirstId && dev < kFirstId + 4096; }
inline bool ownsUid(const std::string& uid) { return uid.rfind("asio:", 0) == 0; }

typedef void (*PostFn)(const char* what, uint32_t dev);   // the watcher's queue
void onChange(PostFn f);

void list(std::vector<DeviceInfo>& out);          // the drivers that are installed, without those whose card is known to be away
uint32_t byUid(const std::string& uid);           // 0: not installed, or its card is not there (the driver is asked the first time)
DeviceInfo info(uint32_t dev);
bool present(uint32_t dev);
bool setRate(uint32_t dev, double rate, double& now, std::string& err);
bool setBuffer(uint32_t dev, uint32_t frames, uint32_t& now, std::string& err);
std::vector<PhysFormat> formats(uint32_t dev);
int bits(uint32_t dev);                           // of its integer format, 0: float
bool panel(uint32_t dev, std::string& err);       // the driver's own window
bool startOut(OutputStream* s, std::string& err);
bool startIn(InputStream* s, std::string& err);
void stopOut(OutputStream* s);                    // when these return, the stream's function is not called any more
void stopIn(InputStream* s);
std::atomic<int>& patience();                     // how long a driver may take to start, in ms (the check makes it shorter)
void shutdown();                                  // the program ends: the driver is given back

}  // namespace asio
}  // namespace al
