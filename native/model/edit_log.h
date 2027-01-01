// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan song model: a file that grows by one short entry per edit, so that nothing is lost when the app is killed.
//
//   "FEL1", then entries: u32 length, u32 CRC-32 (of the entry's number and its text), the text (JSON).
//   the first entry is the whole state {"all": ...}, each later one what changed since: {"ops": [...]}, as ops.h writes them,
//   without the old values (the state they apply to is known).
// A power cut can leave half an entry at the end: reading stops at the first one that is cut off or does not match its
// checksum, and gives the state before it. Nothing after such a place is used, because it builds on what is missing.
#pragma once
#include "ops.h"
#include "zip.h"
#include <algorithm>
#include <string>
#include <vector>

namespace fm {
namespace elog {

namespace detail {
// b's keys = a's in their order without the ones that went, then the new ones: only then do single steps give b's own order
inline bool sameOrder(const ObjRep* a, const Value& av, const ObjRep* b, const Value& bv) {
    uint32_t i = 0; bool added = false;
    for (uint32_t k = 0; k < b->size(); k++) {
        const KeyId id = b->keyAt(k);
        if (!av.find(id)) { if (Keys::get().index(id) != kNotIndex) return false; added = true; continue; }
        if (added) return false;
        while (i < a->size() && a->keyAt(i) != id) { if (bv.find(a->keyAt(i))) return false; i++; }
        if (i++ >= a->size()) return false;
    }
    return true;
}
inline void put(const Path& p, const Value& v, std::vector<Op>& out) { Op o; o.kind = Op::Set; o.p = p; o.hasV = true; o.v = v; out.push_back(std::move(o)); }

inline void diffAt(const Value& a, const Value& b, Path& p, std::vector<Op>& out) {
    if (a.sameNode(b) || (!a.isObj() && !a.isArr() && equal(a, b))) return;   // (the same text made anew is no change)
    const size_t before = out.size();
    if (a.isObj() && b.isObj() && sameOrder(a.obj(), a, b.obj(), b)) {
        const ObjRep *x = a.obj(), *y = b.obj();
        for (uint32_t i = 0; i < x->size(); i++)
            if (!b.find(x->keyAt(i))) { Op o; o.kind = Op::Del; o.p = p; o.p.push_back(Seg::key(x->keyAt(i))); out.push_back(std::move(o)); }
        for (uint32_t i = 0; i < y->size(); i++) {
            p.push_back(Seg::key(y->keyAt(i)));
            if (const Value* was = a.find(y->keyAt(i))) diffAt(*was, y->valAt(i), p, out);
            else put(p, y->valAt(i), out);
            p.pop_back();
        }
        return;
    }
    if (a.isArr() && b.isArr()) {
        const uint32_t n = a.arr()->n, m = b.arr()->n;
        const Value *x = a.arr()->vals(), *y = b.arr()->vals();
        uint32_t lo = 0, end = 0;
        const uint32_t least = std::min(n, m);
        if (n != m) {
            while (lo < least && equal(x[lo], y[lo])) lo++;
            while (end < least - lo && equal(x[n - 1 - end], y[m - 1 - end])) end++;
        }
        const uint32_t xs = n - end, ys = m - end, both = std::min(xs, ys);
        for (uint32_t i = lo; i < both; i++) { p.push_back(Seg::idx(i)); diffAt(x[i], y[i], p, out); p.pop_back(); if (out.size() - before > 64 + m / 8) break; }
        for (uint32_t i = xs; i > both && out.size() - before <= 64 + m / 8; i--) { Op o; o.kind = Op::Rm; o.p = p; o.p.push_back(Seg::idx(i - 1)); out.push_back(std::move(o)); }
        for (uint32_t i = both; i < ys && out.size() - before <= 64 + m / 8; i++) { Op o; o.kind = Op::Ins; o.p = p; o.p.push_back(Seg::idx(i)); o.hasV = true; o.v = y[i]; out.push_back(std::move(o)); }
        if (out.size() - before > 64 + m / 8) { out.resize(before); put(p, b, out); }   // most of it is new: the list as a whole is shorter
        return;
    }
    put(p, b, out);
}
}  // namespace detail

// what makes b out of a, short; parts they share cost nothing. (The operations carry no old values.)
inline std::vector<Op> diff(const Value& a, const Value& b) {
    std::vector<Op> out; Path p;
    detail::diffAt(a, b, p, out);
    return out;
}

inline bool applyNew(Value& root, Op& op, std::string& err) {   // the old value is what stands there
    op.hasW = false; op.w = Value();
    if (op.kind != Op::Ins) if (const Value* was = lookup(root, op.p)) { op.hasW = true; op.w = *was; }
    return apply(root, op, err);
}

constexpr const char* kMagic = "FEL1";
constexpr size_t kHead = 4;

inline std::string entry(uint32_t number, const std::string& text) {
    std::string o;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; i++) o += (char)(v >> (8 * i) & 255); };
    u32((uint32_t)text.size());
    u32(zip::crc32(text.data(), text.size(), zip::crc32(&number, sizeof number)));
    return o + text;
}
inline std::string wholeText(const Value& all) { return "{\"all\":" + json::toText(all) + "}"; }
inline std::string opsText(const std::vector<Op>& ops) {
    std::string o = "{\"ops\":[";
    for (size_t i = 0; i < ops.size(); i++) { if (i) o += ','; json::write(o, opToValue(ops[i])); }
    return o + "]}";
}

struct Read {
    Value state;
    uint32_t entries = 0;
    bool cut = false;     // something at the end could not be used
};
// false: not even the first entry is whole
inline bool read(std::string_view b, Read& r, std::string& err) {
    r = Read();
    if (b.size() < kHead || b.substr(0, kHead) != kMagic) { err = "not a list of edits"; return false; }
    size_t at = kHead;
    json::ReadOptions opt = json::ReadOptions::file();
    opt.maxDepth = 128;
    while (at < b.size()) {
        r.cut = true;
        if (b.size() - at < 8) break;
        const uint32_t len = zip::rd32(b.data() + at), crc = zip::rd32(b.data() + at + 4);
        if (len > b.size() - at - 8) break;
        const std::string_view text = b.substr(at + 8, len);
        if (zip::crc32(text.data(), text.size(), zip::crc32(&r.entries, sizeof r.entries)) != crc) break;
        Value v;
        if (!json::read(text, v, err, opt) || !v.isObj()) break;
        if (!r.entries) {
            if (!v.get("all").isObj()) break;
            r.state = v.get("all");
        } else {
            const Value L = v.get("ops");
            if (!L.isArr()) break;
            Value next = r.state;
            bool ok = true;
            for (size_t i = 0; ok && i < L.size(); i++) {
                Op op;
                Value j = L.at(i);
                const std::string_view kind = j.get("o").str();
                if (kind == "del" || kind == "rm") j = objWith(j, key("w"), Value());   // readOp wants one
                ok = readOp(j, op, err) && applyNew(next, op, err);
            }
            if (!ok) break;
            r.state = next;
        }
        r.entries++;
        r.cut = false;
        at += 8 + len;
    }
    if (!r.entries) { if (err.empty()) err = "its first entry is damaged"; return false; }
    return true;
}

}  // namespace elog
}  // namespace fm
