// SPDX-License-Identifier: GPL-3.0-or-later
// See words.h. The word list is read where it lies: no word is unpacked before it is asked for.
#include "words.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace al {
namespace vox {
namespace {

const char* const kVowels[] = {"AA", "AE", "AH", "AO", "AW", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW"};
const char* const kRest[] = {"B", "CH", "D", "DH", "F", "G", "HH", "JH", "K", "L", "M", "N", "NG", "P", "R", "S", "SH", "T", "TH", "V", "W", "Y", "Z", "ZH"};
constexpr int kNV = 15, kNC = 24, kBlock = 32;
std::string soundAt(int c) { return c < kNV * 3 ? std::string(kVowels[c / 3]) + (char)('0' + c % 3) : c < kNV * 3 + kNC ? std::string(kRest[c - kNV * 3]) : std::string(); }

struct List {
    const unsigned char *at = nullptr, *data = nullptr, *end = nullptr; uint32_t blocks = 0;
    uint32_t off(uint32_t i) const { const unsigned char* p = at + (size_t)i * 4; return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
    // one word from p on: `w` holds the one before and becomes this one. False at the end
    bool next(const unsigned char*& p, std::string& w, const unsigned char*& ph, int& n, bool& common) const {
        if (p + 3 > end) return false;
        const int same = p[0], more = p[1]; if ((!same && !more) || (size_t)same > w.size() || p + 3 + more > end) return false;
        w.resize((size_t)same); w.append((const char*)p + 2, (size_t)more); p += 2 + more;
        n = *p & 127; common = *p & 128; ph = p + 1; p += 1 + n;
        return p <= end;
    }
    bool find(const std::string& w, Sounds& out) const {
        if (!blocks || w.empty()) return false;
        uint32_t lo = 0, hi = blocks;                       // the last block whose first word is not behind w
        std::string x; const unsigned char* ph; int n; bool c;
        while (hi - lo > 1) { const uint32_t m = (lo + hi) / 2; const unsigned char* p = data + off(m); x.clear(); if (p < end && next(p, x, ph, n, c) && x <= w) lo = m; else hi = m; }
        const unsigned char* p = data + off(lo); if (p >= end) return false;
        x.clear();
        for (int i = 0; i < kBlock && next(p, x, ph, n, c); i++) {
            if (x == w) { out.clear(); for (int k = 0; k < n; k++) out.push_back(soundAt(ph[k])); return true; }
            if (x > w) return false;
        }
        return false;
    }
} gList;

struct Rule { const char* let; const char* snd; char how; };   // how: 0 anywhere, '$' only at the end, 'e' before one consonant and a last e, 's' before e, i, y
const Rule kRules[] = {{"tion", "SH AH0 N", 0}, {"sion", "ZH AH0 N", 0}, {"ought", "AO1 T", 0}, {"ight", "AY1 T", 0}, {"ough", "OW1", 0}, {"eigh", "EY1", 0}, {"tch", "CH", 0}, {"dge", "JH", 0}, {"ing", "IH0 NG", '$'},
    {"ee", "IY1", 0}, {"ea", "IY1", 0}, {"oo", "UW1", 0}, {"ou", "AW1", 0}, {"ow", "OW1", 0}, {"ai", "EY1", 0}, {"ay", "EY1", 0}, {"oa", "OW1", 0}, {"oy", "OY1", 0}, {"oi", "OY1", 0}, {"au", "AO1", 0}, {"aw", "AO1", 0},
    {"ar", "AA1 R", 0}, {"or", "AO1 R", 0}, {"er", "ER0", 0}, {"ir", "ER1", 0}, {"ur", "ER1", 0}, {"ch", "CH", 0}, {"sh", "SH", 0}, {"th", "TH", 0}, {"ph", "F", 0}, {"ng", "NG", 0}, {"ck", "K", 0}, {"qu", "K W", 0}, {"wh", "W", 0}, {"kn", "N", 0},
    {"ie", "IY0", '$'}, {"y", "IY0", '$'}, {"e", "", '$'}, {"x", "K S", 0}, {"c", "S", 's'}, {"a", "EY1", 'e'}, {"i", "AY1", 'e'}, {"o", "OW1", 'e'}, {"u", "UW1", 'e'}, {"a", "AE1", 0}, {"e", "EH1", 0}, {"i", "IH1", 0}, {"o", "AA1", 0}, {"u", "AH1", 0},
    {"b", "B", 0}, {"c", "K", 0}, {"d", "D", 0}, {"f", "F", 0}, {"g", "G", 0}, {"h", "HH", 0}, {"j", "JH", 0}, {"k", "K", 0}, {"l", "L", 0}, {"m", "M", 0}, {"n", "N", 0}, {"p", "P", 0}, {"r", "R", 0}, {"s", "S", 0}, {"t", "T", 0}, {"v", "V", 0}, {"w", "W", 0}, {"y", "Y", 0}, {"z", "Z", 0}};
bool vowelLetter(char c) { return c && std::strchr("aeiouy", c); }
Sounds bySpelling(const std::string& word) {
    std::string r; for (char c : word) if (c != '\'') r += c;
    Sounds o; size_t i = 0;
    while (i < r.size()) {
        size_t took = 0;
        for (const Rule& q : kRules) {
            const size_t n = std::strlen(q.let); if (r.compare(i, n, q.let)) continue;
            const size_t left = r.size() - i - n;
            if (q.how == '$' && (left || (!q.snd[0] && std::none_of(o.begin(), o.end(), [](const std::string& s) { return isVowel(s); })))) continue;
            if (q.how == 'e' && !(left == 2 && r[i + n + 1] == 'e' && !vowelLetter(r[i + n]))) continue;
            if (q.how == 's' && !(left && std::strchr("eiy", r[i + n]))) continue;
            const Sounds s = splitSounds(q.snd); o.insert(o.end(), s.begin(), s.end()); took = n; break;
        }
        if (!took) took = 1;
        const bool one = took == 1 && !vowelLetter(r[i]);
        const char c = r[i]; i += took; if (one) while (i < r.size() && r[i] == c) i++;   // a double consonant is one sound
    }
    bool strong = false;                                            // one syllable of a word is the strong one
    for (std::string& s : o) if (isVowel(s)) { if (strong && s.back() == '1') s.back() = '0'; strong |= s.back() == '1'; }
    if (!strong) for (std::string& s : o) if (isVowel(s)) { s.back() = '1'; strong = true; break; }
    if (!strong) o.push_back("AH0");
    return o;
}
// what is sung a lot and stands in no word list, or wrongly there
bool calls(const std::string& w, Sounds& out) {
    static const struct { const char *w, *s; } K[] = {{"ooh", "UW1"}, {"oohs", "UW1"}, {"oo", "UW1"}, {"ah", "AA1"}, {"aah", "AA1"}, {"ahh", "AA1"}, {"oh", "OW1"}, {"ohh", "OW1"}, {"la", "L AA1"}, {"na", "N AA1"}, {"da", "D AA1"}, {"doo", "D UW1"}, {"ba", "B AA1"}, {"mm", "M AH1 M"}, {"mmm", "M AH1 M"},
        {"hmm", "HH AH1 M"}, {"hey", "HH EY1"}, {"yeah", "Y AE1"}, {"uh", "AH1"}, {"ay", "EY1"}, {"ayy", "EY1"}, {"yo", "Y OW1"}, {"woah", "W OW1"}, {"whoa", "W OW1"}, {"ee", "IY1"}, {"eh", "EH1"}, {"brr", "B ER1"}, {"skrrt", "S K ER1 T"}, {"a", "AH0"}, {"the", "DH AH0"}};
    for (auto& k : K) if (w == k.w) { out = splitSounds(k.s); return true; }
    // "oooooh", "aaaah", "yeeeeah": held letters. Three of one letter are in no English word
    std::string s; bool held = false; for (size_t i = 0; i < w.size(); i++) { size_t j = i; while (j < w.size() && w[j] == w[i]) j++; if (j - i > 2) { held = true; s += w[i]; if (vowelLetter(w[i]) && s.size() == 1 && w[i] == 'o' && w.compare(0, 2, "oo") == 0) s += 'o'; } else s.append(w, i, j - i); i = j - 1; }
    if (!held) return false;
    s = s == "o" ? "ooh" : s == "a" ? "ah" : s == "m" ? "mm" : s;
    out = soundsOf(s); return true;
}
// the consonants that may begin a syllable
bool onset(const std::string* c, size_t n) {
    if (n == 0) return true;
    if (n == 1) return c[0] != "NG";
    auto in = [](const std::string& s, const char* l) { const std::string x = std::string(" ") + l + " "; return x.find(" " + s + " ") != std::string::npos; };
    if (n == 2) return (c[0] == "S" && in(c[1], "P T K M N L W F")) || (in(c[0], "P B K G F") && c[1] == "L") || (in(c[0], "P B T D K G F TH SH") && c[1] == "R") || (in(c[0], "T D K S TH HH") && c[1] == "W") || (in(c[0], "P B K M F V HH") && c[1] == "Y");
    return n == 3 && c[0] == "S" && in(c[1], "P T K") && in(c[2], "R L W Y");
}
const std::set<std::string>& weak() {
    static const std::set<std::string> w = {"the", "a", "an", "to", "of", "in", "it", "is", "and", "but", "so", "i", "i'm", "till", "for", "at", "on", "my", "me", "you", "can", "with", "your", "we", "he", "she", "be", "are", "was", "as", "or", "if", "that", "this", "when", "it's", "until", "from", "by", "i'll", "you're", "we're"};
    return w;
}
// a number as words, 0 to 999; longer ones digit by digit
std::string numberWords(const std::string& d) {
    static const char* one[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    static const char* ten[] = {"", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    std::string o; auto add = [&](const char* w) { if (!o.empty()) o += ' '; o += w; };
    if (d.size() > 3 || (d.size() > 1 && d[0] == '0')) { for (char c : d) add(one[c - '0']); return o; }
    int n = 0; for (char c : d) n = n * 10 + (c - '0');
    if (n >= 100) { add(one[n / 100]); add("hundred"); n %= 100; if (!n) return o; }
    if (n >= 20) { add(ten[n / 10]); n %= 10; if (!n) return o; }
    add(one[n]); return o;
}
// letters of a word without accents; the bytes of one letter from i on, 0 when it is none
size_t letter(std::string_view s, size_t i, std::string& out) {
    const unsigned char c = (unsigned char)s[i];
    if ((c >= 'a' && c <= 'z') || c == '\'') { out += (char)c; return 1; }
    if (c >= 'A' && c <= 'Z') { out += (char)(c + 32); return 1; }
    if (c == 0xE2 && i + 2 < s.size() && (unsigned char)s[i + 1] == 0x80 && ((unsigned char)s[i + 2] == 0x99 || (unsigned char)s[i + 2] == 0x98)) { out += '\''; return 3; }
    if (c == 0xC3 && i + 1 < s.size()) {
        const unsigned char d = (unsigned char)s[i + 1] | 0x20;     // capitals lie 32 below
        static const char* k = "aaaaaa*ceeeeiiiidnooooo*ouuuuy*y"; if (d == 0xBF && (unsigned char)s[i + 1] == 0x9F) { out += "ss"; return 2; }
        const int q = d - 0xA0; if (q == 6) { out += "ae"; return 2; } if (q >= 0 && q < 32 && k[q] != '*') { out += k[q]; return 2; }
    }
    return 0;
}

}  // namespace

bool setWordList(const unsigned char* d, size_t size) {
    gList = List();
    if (!d || size < 12 || std::memcmp(d, "FWB1", 4)) return false;
    const uint32_t n = d[8] | d[9] << 8 | d[10] << 16 | (uint32_t)d[11] << 24; if (!n || size < 12 + (size_t)n * 4) return false;
    gList.at = d + 12; gList.data = gList.at + (size_t)n * 4; gList.end = d + size;
    for (uint32_t i = 0; i < n; i++) if (gList.off(i) >= (size_t)(gList.end - gList.data)) { gList = List(); return false; }
    gList.blocks = n;
    return true;
}
bool haveWordList() { return gList.blocks > 0; }

bool isVowel(std::string_view s) { return !s.empty() && s.back() >= '0' && s.back() <= '9'; }
std::string plainWord(std::string_view w) {
    std::string o; for (size_t i = 0; i < w.size();) { const size_t n = letter(w, i, o); i += n ? n : 1; }
    while (!o.empty() && o[0] == '\'' && o != "'cause" && o != "'til" && o != "'em") o.erase(0, 1);   // quotation marks
    return o;
}
Sounds splitSounds(std::string_view t) {
    Sounds o; size_t i = 0;
    while (i < t.size()) {
        while (i < t.size() && t[i] == ' ') i++;
        size_t j = i; while (j < t.size() && t[j] != ' ') j++;
        std::string s(t.substr(i, j - i)); i = j;
        for (const char* c : kRest) if (s == c) { o.push_back(s); s.clear(); break; }
        for (const char* v : kVowels) if (s == v) { o.push_back(s + "1"); break; } else if (s.size() == 3 && !s.compare(0, 2, v) && s[2] >= '0' && s[2] <= '2') { o.push_back(s); break; }
    }
    return o;
}
std::string joinSounds(const Sounds& s) { std::string o; for (auto& x : s) { if (!o.empty()) o += ' '; o += x; } return o; }

bool knownWord(std::string_view word) { Sounds s; const std::string w = plainWord(word); return calls(w, s) || gList.find(w, s); }
Sounds soundsOf(std::string_view word, const Said* own) {
    const std::string w = plainWord(word); Sounds o; if (w.empty()) return o;
    if (own) if (auto it = own->find(w); it != own->end()) { o = splitSounds(it->second); if (!o.empty()) return o; }
    if (calls(w, o) || gList.find(w, o)) return o;
    if (w.back() == '\'' && gList.find(w.substr(0, w.size() - 1), o)) return o;
    static const struct { const char *e, *s; } K[] = {{"'s", "Z"}, {"s'", "Z"}, {"s", "Z"}, {"in'", "IH0 N"}, {"ing", "IH0 NG"}, {"ed", "D"}, {"er", "ER0"}, {"est", "AH0 S T"}, {"ly", "L IY0"}, {"less", "L AH0 S"}, {"ness", "N AH0 S"}, {"ful", "F AH0 L"}};
    for (auto& k : K) {
        const size_t n = std::strlen(k.e); if (w.size() <= n + 1 || w.compare(w.size() - n, n, k.e)) continue;
        const std::string b = w.substr(0, w.size() - n); if (b.size() < 2) continue;
        bool hit = gList.find(b, o) || gList.find(b + "e", o) || (b.size() > 2 && b[b.size() - 1] == b[b.size() - 2] && gList.find(b.substr(0, b.size() - 1), o));
        if (!hit) continue;
        const std::string l = o.back(); auto is = [&](const char* x) { return l == x; };
        std::string s = k.s;
        if (s == "Z") { if (is("S") || is("Z") || is("SH") || is("ZH") || is("CH") || is("JH")) s = "AH0 Z"; else if (is("P") || is("T") || is("K") || is("F") || is("TH")) s = "S"; }
        if (s == "D") { if (is("T") || is("D")) s = "AH0 D"; else if (is("P") || is("K") || is("F") || is("TH") || is("S") || is("SH") || is("CH")) s = "T"; }
        for (auto& x : splitSounds(s)) o.push_back(x);
        return o;
    }
    // two words in one: "moonlit", "heartbeats"
    if (w.size() > 6) for (size_t i = w.size() - 3; i >= 3; i--) { Sounds a, b; if (gList.find(w.substr(0, i), a) && gList.find(w.substr(i), b)) { for (auto& x : b) if (isVowel(x) && x.back() == '1') x.back() = '2'; a.insert(a.end(), b.begin(), b.end()); return a; } }
    return bySpelling(w);
}

std::string Syllable::sounds() const { Sounds s = on; s.push_back(v); s.insert(s.end(), co.begin(), co.end()); return joinSounds(s); }

std::vector<Syllable> syllables(std::string_view word, const Said* own) {
    const Sounds p = soundsOf(word, own); std::vector<size_t> vi; for (size_t i = 0; i < p.size(); i++) if (isVowel(p[i])) vi.push_back(i);
    std::vector<Syllable> S; if (vi.empty()) return S;
    size_t from = 0;
    for (size_t n = 0; n < vi.size(); n++) {
        const size_t v = vi[n]; size_t end = p.size();
        if (n + 1 < vi.size()) {
            const std::string* mid = &p[v] + 1; const size_t m = vi[n + 1] - v - 1; size_t c = 0;
            while (c < m && !onset(mid + c, m - c)) c++;
            const std::string b = p[v].substr(0, 2);                 // a short strong vowel keeps a consonant: "lov-er" is sung "lo-ver", "win-ter" not "wi-nter"
            if (c == 0 && m > 1 && p[v].back() == '1' && (b == "IH" || b == "EH" || b == "AE" || b == "AH" || b == "UH")) c = 1;
            end = v + 1 + c;
        }
        Syllable s; s.on.assign(p.begin() + (long)from, p.begin() + (long)v); s.v = p[v]; s.co.assign(p.begin() + (long)v + 1, p.begin() + (long)end); S.push_back(s); from = end;
    }
    // the letters shared out by groups of vowel letters, for showing. Whole characters: an accent stays with its letter
    std::vector<std::string> L; std::string low;
    for (size_t i = 0; i < word.size();) { std::string x; const size_t n = letter(word, i, x); if (n) { L.push_back(std::string(word.substr(i, n))); low += x[0]; } i += n ? n : 1; }
    const size_t k = S.size(), N = L.size(); std::vector<size_t> cut(k + 1, 0); cut[k] = N;
    struct G { size_t a, b; }; std::vector<G> g;
    for (size_t i = 0; i < N;) { if (!vowelLetter(low[i])) { i++; continue; } size_t j = i; while (j < N && vowelLetter(low[j])) j++; g.push_back({i, j}); i = j; }
    if (g.size() > k && g.back().b == N && g.back().b - g.back().a == 1 && low[N - 1] == 'e') g.pop_back();
    for (size_t i = 1; g.size() > k && i + 1 < g.size();) if (g[i].b - g[i].a == 1 && low[g[i].a] == 'e') g.erase(g.begin() + (long)i); else i++;   // "some-thing"
    if (g.size() < k) for (size_t i = 1; i < k; i++) cut[i] = (i * N + k / 2) / k;
    else for (size_t i = 0; i + 1 < k; i++) {
        const size_t e = g[i].b, x = g[i + 1].a; std::vector<size_t> len;    // the letters between: th, sh ... are one
        for (size_t q = e; q < x;) { size_t n = 1; if (q + 1 < x) for (const char* d : {"th", "sh", "ch", "ph", "ck", "wh"}) if (low.compare(q, 2, d) == 0) n = 2; if (low.compare(q, 2, "ng") == 0 && q + 2 == x && S[i + 1].on.empty()) n = 2; len.push_back(n); q += n; }
        size_t take = 0; for (size_t q = 0; q < S[i + 1].on.size() && q < len.size(); q++) take += len[len.size() - 1 - q];
        cut[i + 1] = x - take;
    }
    for (size_t i = 0; i < k; i++) {
        for (size_t q = cut[i]; q < cut[i + 1] && q < N; q++) S[i].text += L[q];
        S[i].word = std::string(word); S[i].first = i == 0; S[i].last = i + 1 == k; S[i].stress = S[i].v.back() > '0';
    }
    return S;
}

std::vector<Line> linesOf(std::string_view text, const Said* own) {
    std::vector<Line> out; Line cur; std::string w; int wi = 0;
    auto say = [&](const std::string& x) {
        std::vector<Syllable> S = syllables(x, own); if (S.empty()) return;
        for (auto& s : S) { s.line = (int)out.size(); s.wi = wi; if (S.size() == 1 && weak().count(plainWord(x))) s.stress = 0; cur.push_back(s); }
        wi++;
    };
    auto word = [&] {
        if (w.empty()) return;
        std::string num, x; bool d = false;
        for (size_t i = 0; i <= w.size();) {                         // "2nite" and "24": digits are said, the rest is a word
            const bool dig = i < w.size() && w[i] >= '0' && w[i] <= '9';
            if (i == w.size() || (dig != d && !(num + x).empty())) {
                if (d) { std::string s = numberWords(num), one; for (char c : s + " ") if (c == ' ') { say(one); one.clear(); } else one += c; } else if (!x.empty()) say(x);
                num.clear(); x.clear();
            }
            if (i == w.size()) break;
            d = dig;
            if (dig) { num += w[i++]; continue; }
            std::string l; const size_t n = letter(w, i, l); if (n) x += w.substr(i, n); i += n ? n : 1;
        }
        w.clear();
    };
    auto line = [&] { word(); if (!cur.empty()) { out.push_back(cur); cur.clear(); } wi = 0; };
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '\n' || c == '\r') line();
        else if (c == ' ' || c == '\t' || c == '-' || c == '/' || c == '_') word();
        else if ((unsigned char)c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0x80 && ((unsigned char)text[i + 2] == 0x93 || (unsigned char)text[i + 2] == 0x94 || (unsigned char)text[i + 2] == 0xA6)) { word(); i += 2; }   // long dashes, three dots
        else w += c;
    }
    line();
    return out;
}

namespace {
std::string tailOf(const Sounds& p) {
    size_t i = p.size(), last = p.size();
    while (i-- > 0) if (isVowel(p[i])) { if (last == p.size()) last = i; if (p[i].back() == '1' || p[i].back() == '2') { last = i; break; } }
    std::string o; for (size_t k = last; k < p.size(); k++) { if (!o.empty()) o += ' '; o += isVowel(p[k]) ? p[k].substr(0, p[k].size() - 1) : p[k]; }
    return o;
}
}  // namespace
std::string rhymeTail(std::string_view word, const Said* own) { return tailOf(soundsOf(word, own)); }
std::vector<std::string> rhymesOf(std::string_view word, size_t most, const Said* own) {
    std::vector<std::string> out; const std::string me = plainWord(word), t = rhymeTail(word, own); if (t.empty() || !gList.blocks) return out;
    const Sounds mine = soundsOf(word, own); struct C { bool common; int d; std::string w; }; std::vector<C> all;
    std::string w; const unsigned char *p = gList.data, *ph; int n; bool common; Sounds s;
    std::vector<int> tail; for (auto& x : splitSounds(t)) for (int c = 0; c < kNV * 3 + kNC; c++) if (soundAt(c) == x) tail.push_back(c < kNV * 3 ? c / 3 : c);
    while (gList.next(p, w, ph, n, common)) {
        const int m = (int)tail.size(); if (n < m || w == me || w.size() < 2) continue;
        bool ok = true; for (int k = 0; k < m && ok; k++) { const int c = ph[n - m + k]; ok = (c < kNV * 3 ? c / 3 : c) == tail[(size_t)k]; }
        if (!ok || ph[n - m] >= kNV * 3 || ph[n - m] % 3 == 0) continue;
        if (n == (int)mine.size()) { bool same = true; for (int k = 0; k < n && same; k++) same = soundAt(ph[k]) == mine[(size_t)k]; if (same) continue; }   // the same sound is no rhyme
        all.push_back({common, std::abs((int)w.size() - (int)me.size()), w});
    }
    std::stable_sort(all.begin(), all.end(), [](const C& a, const C& b) { return a.common != b.common ? a.common : a.d < b.d; });
    for (auto& c : all) if (out.size() < most) out.push_back(c.w);
    return out;
}
std::vector<std::vector<int>> rhymeGroups(const std::vector<Line>& lines, const Said* own) {
    std::map<std::string, std::set<std::string>> who; std::vector<std::vector<std::string>> tail(lines.size());
    for (size_t l = 0; l < lines.size(); l++) for (auto& s : lines[l]) {
        if ((int)tail[l].size() > s.wi) continue;
        tail[l].resize((size_t)s.wi + 1); const std::string w = plainWord(s.word); if (weak().count(w)) continue;
        tail[l].back() = rhymeTail(w, own); who[tail[l].back()].insert(w);
    }
    std::map<std::string, int> no; std::vector<std::vector<int>> out(lines.size());
    for (size_t l = 0; l < lines.size(); l++) for (auto& t : tail[l]) {
        if (t.empty() || who[t].size() < 2) { out[l].push_back(-1); continue; }
        out[l].push_back(no.try_emplace(t, (int)no.size()).first->second);
    }
    return out;
}

}  // namespace vox
}  // namespace al
