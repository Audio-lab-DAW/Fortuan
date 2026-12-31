// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A plug-in's window is moved by an empty spot of the plug-in's own picture (Ilja, 28 Dec 2026), and never by a button or a dial.
// The press always goes to the plug-in. Only when all of this holds does the window follow the pointer:
//  - the left button is held and the pointer has gone kFar points, kWait seconds or more after the press;
//  - the plug-in reported no edit since the press, and the pointer has the shape of a plain arrow (or one nobody knows);
//  - the picture for kAround points around the press is plain: no edge, no letter, no control;
//  - kRest seconds later that picture is still the same: no box is being drawn, no curve, no highlight.
// One "no" counts until the button comes up. An edit that comes later ends the move at once.
// The platform's window code asks it about 60 times a second, only while the button is held (plug_ui_mac.mm, _win.cpp, _x11.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace al {
struct PlugPatch { int w = 0, h = 0; std::vector<uint8_t> px; };   // three bytes a pixel, any order; w 0: no picture

class PlugDrag {
public:
    static constexpr double kFar = 6, kWait = 0.08, kRest = 0.06, kAround = 18;   // points, seconds
    enum class Do { Nothing, Shoot, Move, End };   // Shoot: picture the place of the press, then shot()

    void down(double t, double x, double y, int edits) { st_ = St::Held; t0_ = t; x0_ = x; y0_ = y; dx = dy = 0; edits_ = edits; first_ = {}; ++press; }
    // held: the button is still down; arrow: false when the pointer has another known shape
    Do tick(double t, double x, double y, bool held, bool arrow, int edits) {
        if (st_ == St::Idle) return Do::Nothing;
        const bool moving = st_ == St::Moving;
        if (!held || edits != edits_ || (!arrow && !moving)) { st_ = held && !moving ? St::No : St::Idle; return moving ? Do::End : Do::Nothing; }
        if (moving) {
            if (x - x0_ == dx && y - y0_ == dy) return Do::Nothing;
            dx = x - x0_; dy = y - y0_;
            return Do::Move;
        }
        if (st_ == St::Held && t - t0_ >= kWait && std::hypot(x - x0_, y - y0_) >= kFar) { st_ = St::Asked; return Do::Shoot; }
        if (st_ == St::Resting && t - tShot_ >= kRest) { st_ = St::AskedAgain; return Do::Shoot; }
        return Do::Nothing;
    }
    void shot(double t, PlugPatch p) {
        if (st_ == St::Asked) {
            if (!plain(p)) { st_ = St::No; return; }
            first_ = std::move(p); tShot_ = t; st_ = St::Resting;
        } else if (st_ == St::AskedAgain) {
            st_ = plain(p) && same(first_, p) ? St::Moving : St::No;
        }
    }
    bool busy() const { return st_ != St::Idle; }      // the platform's timer runs
    double x0() const { return x0_; }
    double y0() const { return y0_; }
    double dx = 0, dy = 0;                             // how far the window goes from where it was
    unsigned press = 0;                                // counts the presses: a picture that comes late belongs to an older one

    static bool plain(const PlugPatch& p) {
        if (p.w < 8 || p.h < 8 || p.px.size() < (size_t)p.w * p.h * 3) return false;
        int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x)
                for (int c = 0; c < 3; ++c) {
                    const int v = at(p, x, y, c);
                    lo[c] = std::min(lo[c], v); hi[c] = std::max(hi[c], v);
                    if ((x && std::abs(v - at(p, x - 1, y, c)) > kEdge) || (y && std::abs(v - at(p, x, y - 1, c)) > kEdge)) return false;
                }
        return hi[0] - lo[0] <= kShade && hi[1] - lo[1] <= kShade && hi[2] - lo[2] <= kShade;
    }
    static bool same(const PlugPatch& a, const PlugPatch& b) {
        if (a.w != b.w || a.h != b.h || a.px.size() != b.px.size()) return false;
        for (size_t i = 0; i < a.px.size(); ++i) if (std::abs((int)a.px[i] - (int)b.px[i]) > 3) return false;
        return true;
    }

private:
    static constexpr int kEdge = 7, kShade = 26;   // a brushed or shaded front plate is still plain
    static int at(const PlugPatch& p, int x, int y, int c) { return p.px[((size_t)y * p.w + x) * 3 + c]; }
    enum class St { Idle, Held, Asked, Resting, AskedAgain, Moving, No } st_ = St::Idle;
    double t0_ = 0, tShot_ = 0, x0_ = 0, y0_ = 0;
    int edits_ = 0;
    PlugPatch first_;
};
}  // namespace al
