// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: words that are sung or rapped (28 Dec 2026, wave 1 of the vocals). What the window of wave 2 calls: a text over a
// clip's notes, a word on one note, a melody or a rap flow for the words, takes, singers and where they stand. The song keeps it as
// native/model/vocals.h says; every function here is one undo step (live: a drag, one step in the end). Nothing here draws.
#pragma once
#include <string>
#include <vector>

#include "../singing/tune.h"
#include "../singing/words.h"
#include "song/song.h"

namespace fn::song::vocals {

namespace vox = al::vox;

void useWordList();  // the built-in one; asked for once, every function here does it

// ---- the words of a clip
struct Words {
  std::string text;
  bool rap = false;
  std::vector<int> takes;  // the take of each line, 0 = as written
};
Words wordsOf(const fm::Value& clip);
vox::Said saidIn(const fm::Value& song);  // the song's own way to say its words

// A new text: its syllables go over the notes, a line on each phrase of them. More syllables than notes: the longest notes are
// split; fewer: the last vowel of a line is held. An empty clip gets a melody (or a flow, when it raps). "" takes the words off
bool setText(Song& s, const std::string& clip, const std::string& text, bool live = false);
bool setRap(Song& s, const std::string& clip, bool on);
// the notes written anew for the words. seed: another one of the same kind
bool writeMelody(Song& s, const std::string& clip, vox::Idea idea, int seed = 0, const std::string& like = "");  // like: the track whose chords it follows, "" = the song's
bool writeFlow(Song& s, const std::string& clip, vox::FlowIdea idea, int seed = 0);
bool setTake(Song& s, const std::string& clip, int line, int take);

// ---- one note, by its place in the clip's list
struct NoteWord {
  std::string text, sounds;  // no sounds: the vowel before goes on, or the note has no word
  int line = 0, word = 0;
  bool stress = false, accent = false, bends = false;
  bool slideSet = false, vibratoSet = false;  // not set: the singer decides
  double slide = 1, vibrato = 1, bend = 0;    // 1 = as much as the singer would, 0 = none
};
NoteWord wordAt(const fm::Value& clip, int note);
bool setWord(Song& s, const std::string& clip, int note, const std::string& word);  // the whole word this note belongs to; the text follows
// a rapped accent on or off, as a flow writes one: a few steps up and louder, so it is heard. false: it is so already
bool setAccent(Song& s, const std::string& clip, int note, bool on);
bool holdVowel(Song& s, const std::string& clip, int note);                         // no word of its own: the vowel before goes on
bool shapeNote(Song& s, const std::string& clip, int note, const NoteWord& to, bool live = false);  // slide, vibrato, accent, bend
// a pitch drawn over a part of a note. sung: what is sung there now, points of 0..1 of the note and semitones from it; the part of it under
// the stroke is exchanged, and slide and vibrato are in it from then on (nex.ps, the note editor's slide)
using Path = std::vector<std::pair<double, double>>;
bool drawPitch(Song& s, const std::string& clip, int note, const Path& sung, const Path& stroke, bool live = false);
bool changed(const fm::Value& clip, int note);           // does this note have a slide, a vibrato or a pitch of its own; -1 = any note
bool asSung(Song& s, const std::string& clip, int note);  // take them away: the singer decides again; -1 = all notes
// how the song says a word from now on, "S IH1 NG"; "" = as in the word list. Every note with this word follows
bool setSay(Song& s, const std::string& word, const std::string& sounds);

// ---- the notes themselves, as the window edits them. Places are clip beats (0 = the clip's start). After adding or taking away a
// note the syllables go over the notes again in order, none split: those left over wait for a note
bool addNote(Song& s, const std::string& clip, double at, double len, int pitch);
bool removeNote(Song& s, const std::string& clip, int note);
bool moveNote(Song& s, const std::string& clip, int note, double at, double len, int pitch, bool live = false);
bool splitNote(Song& s, const std::string& clip, int note);  // two halves; the second holds the vowel
bool clearNotes(Song& s, const std::string& clip);
int waiting(const fm::Value& clip, const vox::Said& own);  // syllables of the text that have no note

// ---- who sings (the track's Throat)
struct Singer {
  int id = 0;
  std::string kind = "lead", who;  // lead dbl up dn oct spot adl; who: a person of tune.h, "" = the lead's own voice
  double x = 0, y = 0;             // -1 left .. 1 right, 0 in front .. 1 at the back
  bool off = false;
  double vol = 100;                // percent
};
std::string person(const fm::Value& track);
bool setPerson(Song& s, int track, const std::string& who);  // the lead: size, press, breath, rasp and vibrato go with it
std::vector<Singer> crew(const fm::Value& track);
bool setCrew(Song& s, int track, const std::vector<Singer>& to, const char* label = "Singers", bool live = false);
// a singer in the hand: what the engine alone is told (ui engine().params), until setCrew writes the place once
std::string liveSinger(const std::string& track, int singer, double x, double y);
// that hand let go and nothing was written: where the song has this singer. false: the track or the singer is gone
bool storedSinger(const Song& s, const std::string& track, int singer, double& x, double& y);
std::vector<std::string> crewNames(bool rap);                       // Solo, Double, Pop chorus, Choir; for rap Solo, Rhymes doubled, Double, Hook
std::vector<Singer> crewNamed(bool rap, const std::string& name);

// which voice the finished sound comes from (Ilja, 28 Dec 2026): two networks together, one of them, or the voice of the instrument alone.
// It is only kept here: without its network a real singer is silent, nothing stands in
struct Algorithm { const char *id, *name; };
const std::vector<Algorithm>& algorithms();  // soulx: a real singer, the first choice. sketch: the voice made by the engine, a robot effect and nothing else (Ilja, 29 Dec 2026)
std::string algorithm(const fm::Value& track);
bool setAlgorithm(Song& s, int track, const std::string& id);
// the Robot effect sings it, no real singer. If not, every singer is a finished line, and Human, Power, Breath, Tune and S sounds do nothing
bool robot(const fm::Value& track);

// the singer of a track: the chosen person, else the one nearest its mouth's size
const vox::Person& singerOf(const fm::Value& track);
// what writeMelody / writeFlow would write for this text, in clip beats, without writing it (the window's ideas)
std::vector<vox::Sung> draft(const Song& s, const std::string& clip, bool rap, int idea, int seed = 0, const std::string& like = "");

// ---- the kick and snare under a clip, in its own beats: of the first kit track that plays there. real = false: no kit plays,
// a plain backbeat stands in
struct DrumMark {
  double b = 0;
  bool snare = false;
};
struct Drums {
  std::vector<DrumMark> at;  // in time, a kick before a snare of the same beat
  bool real = false;
};
Drums drumMarks(const Song& s, const std::string& clip);

// ---- what fits: the chords and the key at a clip, in clip beats
vox::Fits fitsAt(const Song& s, const std::string& clip, const std::string& like = "");
// each note of a list as the ideas need it, highest of a chord only, in clip beats
std::vector<vox::Sung> sungNotes(const fm::Value& clip);

}  // namespace fn::song::vocals
