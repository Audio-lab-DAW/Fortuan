// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Device settings with JavaScript semantics (task NB-N3a).
// A ported device reads its settings the way the worklet does: `p.x||def` (falsy: missing, null, 0, NaN,
// false, ""), `p.x??def` (missing or null), plain `p.x` (missing is NaN in arithmetic), `p.x!==false`,
// `p.x==='name'`. The settings are the object the page posts to the worklet (the device's `sp` mapping in
// index.html), so the native side receives exactly what the web side receives.
#pragma once
#include <cmath>
#include <string>
#include <utility>
#include "json_value.h"

namespace al {

struct Params {
    JValue v;  // an object

    static double toNumber(const JValue& x) {
        switch (x.t) {
            case JValue::Undefined: return NAN;
            case JValue::Null: return 0;
            case JValue::Bool: return x.b ? 1 : 0;
            case JValue::Number: return x.n;
            case JValue::String: {
                if (x.s.empty()) return 0;
                char* e = nullptr; double d = strtod(x.s.c_str(), &e);
                return (e && *e == 0) ? d : NAN;
            }
            default: return NAN;
        }
    }
    static bool truthy(const JValue& x) {
        switch (x.t) {
            case JValue::Bool: return x.b;
            case JValue::Number: return !(x.n == 0 || std::isnan(x.n));
            case JValue::String: return !x.s.empty();
            case JValue::Array: case JValue::Object: return true;
            default: return false;
        }
    }
    const JValue& at(const char* k) const { return v[k]; }
    double num(const char* k) const { return toNumber(at(k)); }                       // p.k
    double orNum(const char* k, double d) const { const JValue& x = at(k); return truthy(x) ? toNumber(x) : d; }  // p.k||d
    double nnNum(const char* k, double d) const {                                    // p.k??d
        const JValue& x = at(k); return (x.t == JValue::Undefined || x.t == JValue::Null) ? d : toNumber(x);
    }
    bool truthy(const char* k) const { const JValue& x = at(k); return x.t == JValue::String && (x.s == "0" || x.s == "false") ? false : truthy(x); }   // !!p.k; songs of app 1.7xx keep a switched-off box as the text "0"
    bool notFalse(const char* k) const { const JValue& x = at(k); return !(x.t == JValue::Bool && !x.b); }  // p.k!==false
    bool is(const char* k, const char* s) const { const JValue& x = at(k); return x.t == JValue::String && x.s == s; }  // p.k==='s'
    std::string orStr(const char* k, const char* d) const { const JValue& x = at(k); return truthy(x) ? (x.t == JValue::String ? x.s : std::string("?")) : d; }
    // Object.assign(this.p, d.p): later settings override, missing ones stay.
    // giving (Give g; for its life, on this thread): the sender is done with o, so a list changes places with the old one, which goes
    // back in the message: the sound thread takes no memory and lets none go. Numbers, switches and texts can still be read in o
    // afterwards (a device that passes o on to one inside it), a list cannot.
    static bool& giving() { static thread_local bool on = false; return on; }
    struct Give { bool was; explicit Give(bool on = true) : was(giving()) { giving() = on; } ~Give() { giving() = was; } };
    static void swapIn(JValue& mine, JValue& in) {
        mine.t = in.t; mine.b = in.b; mine.n = in.n;
        if (in.s.size() <= mine.s.capacity()) mine.s.assign(in.s); else mine.s.swap(in.s);   // (a text too long for its place: the first time only)
        mine.a.swap(in.a); mine.o.swap(in.o);
    }
    // places for settings that come later: a dial's first turn takes no memory
    void room() { v.o.reserve(v.o.size() + 96); }
    void assign(const JValue& o) {
        if (v.t != JValue::Object) v.t = JValue::Object;
        const bool give = giving();
        for (auto& kv : o.o) {
            if (kv.first.empty()) continue;   // a place that is free (WorkletShell::held_)
            bool found = false;
            for (auto& mine : v.o) if (mine.first == kv.first) { if (give) swapIn(mine.second, const_cast<JValue&>(kv.second)); else mine.second = kv.second; found = true; break; }
            if (found) continue;
            if (give) { v.o.emplace_back(kv.first, JValue()); swapIn(v.o.back().second, const_cast<JValue&>(kv.second)); } else v.o.push_back(kv);
        }
    }
};

}  // namespace al
