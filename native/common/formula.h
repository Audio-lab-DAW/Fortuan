// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Grid's Formula module: "tanh(x * a)" as a small program of numbers. It can only be maths: no loops, no names besides
// the ones below, no way to a file or the network, and it always ends. Compiled off the audio thread, run on it without
// allocating.
//   x the sound (or the control) that comes in, m the second socket, a and b the two dials, y what it gave last, pi
//   + - * / ^ ( )   < > give 1 or 0
//   sin cos tanh abs floor round sign sqrt exp log min max
// a^b keeps the sign of a, a division by 0 gives 0, the result stays within -4 and 4: a wrong formula is never loud.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace al {

class Formula {
public:
    static constexpr size_t kText = 200;
    static constexpr const char* kStart = "tanh(x*a)";   // what a new Formula module says
    // what a patch has in it: nothing written = the start, not readable = the sound as it is
    void load(bool written, const std::string& text) { if (!compile(written ? text : kStart)) compile("x"); }
    // false: it cannot be read; why says it in a few plain words. The formula before stays
    bool compile(const std::string& text, std::string* why = nullptr) {
        Reader r{text};
        if (text.size() > kText) r.fail("Too long");
        r.compare();
        r.space();
        if (r.err.empty() && r.at < text.size()) r.fail("Can't read \"" + r.word() + "\"");
        if (r.err.empty() && (int)r.high > kStack) r.fail("Too many brackets");
        if (!r.err.empty()) { if (why) *why = r.err; return false; }
        code_ = std::move(r.code);
        return true;
    }
    bool empty() const { return code_.empty(); }
    double run(double x, double m, double a, double b, double y) const {
        double s[kStack]; int n = 0;
        for (const Op& o : code_) switch (o.k) {
            case Num: s[n++] = o.v; break;
            case X: s[n++] = x; break; case M: s[n++] = m; break; case A: s[n++] = a; break; case B: s[n++] = b; break; case Y: s[n++] = y; break;
            case Neg: s[n - 1] = -s[n - 1]; break;
            case Add: n--; s[n - 1] += s[n]; break; case Sub: n--; s[n - 1] -= s[n]; break; case Mul: n--; s[n - 1] *= s[n]; break;
            case Div: n--; s[n - 1] = s[n] == 0 ? 0 : s[n - 1] / s[n]; break;
            case Pow: n--; s[n - 1] = std::copysign(std::pow(std::fabs(s[n - 1]), s[n]), s[n - 1]); break;
            case Lt: n--; s[n - 1] = s[n - 1] < s[n]; break; case Gt: n--; s[n - 1] = s[n - 1] > s[n]; break;
            case Min: n--; s[n - 1] = std::min(s[n - 1], s[n]); break; case Max: n--; s[n - 1] = std::max(s[n - 1], s[n]); break;
            case Sin: s[n - 1] = std::sin(s[n - 1]); break; case Cos: s[n - 1] = std::cos(s[n - 1]); break; case Tanh: s[n - 1] = std::tanh(s[n - 1]); break;
            case Abs: s[n - 1] = std::fabs(s[n - 1]); break; case Floor: s[n - 1] = std::floor(s[n - 1]); break; case Round: s[n - 1] = std::floor(s[n - 1] + .5); break;
            case Sign: s[n - 1] = s[n - 1] > 0 ? 1 : s[n - 1] < 0 ? -1 : 0; break; case Sqrt: s[n - 1] = std::sqrt(std::fabs(s[n - 1])); break;
            case Exp: s[n - 1] = std::exp(std::min(50.0, s[n - 1])); break; case Log: s[n - 1] = std::log(std::max(1e-9, std::fabs(s[n - 1]))); break;
        }
        const double v = n == 1 ? s[0] : x;
        return std::isfinite(v) ? std::max(-4.0, std::min(4.0, v)) : 0;
    }

private:
    static constexpr int kStack = 24, kDeep = 40;
    enum K : unsigned char { Num, X, M, A, B, Y, Neg, Add, Sub, Mul, Div, Pow, Lt, Gt, Min, Max, Sin, Cos, Tanh, Abs, Floor, Round, Sign, Sqrt, Exp, Log };
    struct Op { K k; double v; };
    std::vector<Op> code_;

    struct Reader {
        const std::string& t; size_t at = 0; std::vector<Op> code; std::string err; int now = 0, high = 0, deep = 0;
        void fail(const std::string& e) { if (err.empty()) err = e; }
        void op(K k, int moves, double v = 0) { code.push_back({k, v}); now += moves; high = std::max(high, now); }
        void space() { while (at < t.size() && (t[at] == ' ' || t[at] == '\t' || t[at] == '\n' || t[at] == '\r')) at++; }
        bool eat(char c) { space(); if (at < t.size() && t[at] == c) { at++; return true; } return false; }
        static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
        std::string word() {   // what stands here, for a message: a name, or one whole character
            space(); size_t e = at;
            while (e < t.size() && letter(t[e])) e++;
            if (e == at && e < t.size()) { e++; while (e < t.size() && ((unsigned char)t[e] & 0xC0) == 0x80) e++; }
            return t.substr(at, e - at);
        }
        void compare() {
            sum();
            while (err.empty()) { if (eat('<')) { sum(); op(Lt, -1); } else if (eat('>')) { sum(); op(Gt, -1); } else break; }
        }
        void sum() { product(); while (err.empty()) { if (eat('+')) { product(); op(Add, -1); } else if (eat('-')) { product(); op(Sub, -1); } else break; } }
        void product() { sign(); while (err.empty()) { if (eat('*')) { sign(); op(Mul, -1); } else if (eat('/')) { sign(); op(Div, -1); } else break; } }
        void sign() {   // -x^2 is -(x^2)
            if (++deep > kDeep) { fail("Too many brackets"); return; }
            if (eat('-')) { sign(); op(Neg, 0); } else if (eat('+')) sign(); else power();
            deep--;
        }
        void power() { atom(); if (err.empty() && eat('^')) { sign(); op(Pow, -1); } }
        void number() {   // by hand: the computer's language must not turn a point into a comma
            double v = 0, part = 1; bool any = false, dot = false;
            for (; at < t.size(); at++) {
                const char c = t[at];
                if (c == '.' && !dot) { dot = true; continue; }
                if (c < '0' || c > '9') break;
                any = true;
                if (dot) v += (c - '0') * (part /= 10); else v = v * 10 + (c - '0');
            }
            if (!any) fail("A number is missing"); else op(Num, 1, v);
        }
        void atom() {
            if (!err.empty()) return;
            space();
            if (at >= t.size()) { fail("End is missing"); return; }
            const char c = t[at];
            if ((c >= '0' && c <= '9') || c == '.') { number(); return; }
            if (eat('(')) { inside(); return; }
            const std::string w = word();
            static const struct { const char* n; K k; } V[] = {{"x", X}, {"m", M}, {"a", A}, {"b", B}, {"y", Y}};
            static const struct { const char* n; K k; int args; } F[] = {{"sin", Sin, 1}, {"cos", Cos, 1}, {"tanh", Tanh, 1}, {"abs", Abs, 1}, {"floor", Floor, 1}, {"round", Round, 1},
                {"sign", Sign, 1}, {"sqrt", Sqrt, 1}, {"exp", Exp, 1}, {"log", Log, 1}, {"min", Min, 2}, {"max", Max, 2}};
            for (auto& v : V) if (w == v.n) { at += w.size(); op(v.k, 1); return; }
            if (w == "pi") { at += 2; op(Num, 1, 3.14159265358979323846); return; }
            for (auto& f : F) if (w == f.n) {
                at += w.size();
                if (!eat('(')) { fail("Write " + w + "( )"); return; }
                if (f.args == 2) { compare(); if (!eat(',')) { fail(w + " needs two numbers"); return; } }
                inside(); op(f.k, 1 - f.args);
                return;
            }
            fail(letter(c) ? "Unknown word \"" + w + "\"" : "Can't read \"" + w + "\"");
        }
        void inside() { compare(); if (err.empty() && !eat(')')) fail("A ) is missing"); }
    };
};

}  // namespace al
