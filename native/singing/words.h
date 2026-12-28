// SPDX-License-Identifier: GPL-3.0-or-later
// Words to sounds and syllables, for the singing voice (28 Dec 2026, wave 1 of the vocals). std only: the app, the checks and a voice
// network use the same. The sounds are those of the CMU word list (native/singing/words.bin, made by tools/singing/make_words.py):
// "S IH1 NG", a vowel ends in its stress 0, 1 or 2.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace al {
namespace vox {

using Sounds = std::vector<std::string>;
using Said = std::map<std::string, std::string>;   // the song's own way to say a word: word -> "S IH1 NG"

// the word list; the memory must stay. False: not such a file (then every word goes by the rules)
bool setWordList(const unsigned char* data, size_t size);
bool haveWordList();

std::string plainWord(std::string_view word);               // small letters and ' only; accents are taken off, a curly ' made straight
bool knownWord(std::string_view word);
Sounds soundsOf(std::string_view word, const Said* own = nullptr);   // from `own`, the list, a word with an ending, else by English spelling rules
Sounds splitSounds(std::string_view text);                  // "S IH1 NG" -> its sounds; what is no sound is left out
std::string joinSounds(const Sounds& s);
bool isVowel(std::string_view sound);

struct Syllable {
    std::string text, word;       // its letters, and the whole word it belongs to
    Sounds on, co; std::string v; // the sounds before the vowel, after it, and the vowel
    int line = 0, wi = 0;         // which line and which word of it
    bool first = true, last = true; int stress = 1;
    std::string sounds() const;   // "S IH1 NG"
};
std::vector<Syllable> syllables(std::string_view word, const Said* own = nullptr);
using Line = std::vector<Syllable>;
// a text as lines of syllables: empty lines are left out, numbers are said, small words (the, of, my ...) carry no stress
std::vector<Line> linesOf(std::string_view text, const Said* own = nullptr);

// words that rhyme, common ones first
std::vector<std::string> rhymesOf(std::string_view word, size_t most = 14, const Said* own = nullptr);
std::string rhymeTail(std::string_view word, const Said* own = nullptr);   // the sounds from the last stressed vowel on, without stress
// which words of a text rhyme with each other: for every line and word the number of its group, -1 for none
std::vector<std::vector<int>> rhymeGroups(const std::vector<Line>& lines, const Said* own = nullptr);

}  // namespace vox
}  // namespace al
