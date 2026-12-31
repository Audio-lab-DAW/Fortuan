// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The pretend ASIO driver of asio_check: what the check sets and reads.
#pragma once
#include <atomic>
#include <mutex>
#include <vector>
struct FakeAsio {
    std::atomic<int> type{18}, pref{128}, mn{32}, mx{1024}, step{-1}, ins{4}, outs{6};   // 18 = ASIOSTInt32LSB
    std::atomic<double> rate{48000};
    std::atomic<bool> there{true}, externalClock{false}, silent{false}, noInit{false}, resetAtStart{false};
    std::atomic<int> hangMs{0};
    std::atomic<int> loads{0}, live{0}, creates{0}, starts{0}, panels{0}, wrongThread{0}, late{0};
    std::mutex m; std::vector<unsigned char> heard[2];   // the bytes that outputs 1 and 2 got, block after block
    std::atomic<void (*)(int what)> tell{nullptr};       // to the host: 0 reset, 1 the rate changed, 2 the delays changed
};
#define FAKE_CLSID_A L"{5A0F4210-0001-4A51-8000-0000000000A1}"
#define FAKE_CLSID_B L"{5A0F4210-0001-4A51-8000-0000000000B1}"
#define FAKE_CLSID_C L"{5A0F4210-0001-4A51-8000-0000000000C1}"   // entered without a file
