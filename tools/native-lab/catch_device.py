#!/usr/bin/env python3
"""Catch (30 Dec 2026): its entry in native/app/devices/catalog.json.

  python3 tools/native-lab/catch_device.py            puts it in, or brings it up to what stands here
  python3 tools/native-lab/catch_device.py --check    says whether it would change anything, writes nothing

catalog.json is one line, so two branches that change it always conflict: take the other side's file and run this again."""
import json, os, sys
from creative_time import PATH, choice, device, dial

SOUNDS = [('own', 'Its own'), ('warm', 'Warm'), ('pure', 'Pure'), ('organ', 'Organ'), ('glass', 'Glass'), ('strings', 'Strings'),
          ('choir', 'Choir'), ('brass', 'Brass'), ('reed', 'Reed'), ('pulse', 'Pulse')]
SCALES = ['major', 'minor', 'dorian', 'phrygian', 'lydian', 'mixolydian', 'harmonic minor', 'melodic minor', 'major pentatonic', 'minor pentatonic',
          'blues', 'whole tone', 'root and fifth', 'major chord', 'minor chord']
ROOTS = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B']


def tick(k, label):
    return {'chk': True, 'k': k, 'l': label, 'o': [], 'def': False}


def tip(p, text):
    return {**p, 't': text}


DIALS = [
    tip(dial('blend', 'A to B', 0, 100, 0, '%'), 'From sound A to sound B, one wave all the way'),
    tip(dial('bright', 'Brightness', 0, 100, 50, '%'), 'More or fewer overtones'),
    tip(dial('attack', 'Attack', 1, 2000, 5, 'ms', 1), 'How long a note takes to come in'),
    tip(dial('release', 'Release', 20, 10000, 300, 'ms', 1), 'How long a note rings after it ends'),
    tip(dial('follow', 'Follow', 0, 100, 100, '%'), 'How closely loudness follows the played note. 0: as loud as it was struck'),
    tip(dial('glide', 'Glide', 0, 1000, 0, 'ms'), 'Time to slide from one note to the next'),
    tip(dial('bend', 'Bends', 0, 100, 100, '%'), 'How much of the bends and vibrato it plays'),
    tip(dial('oct', 'Octave', -3, 3, 0, 'n'), 'Octaves up or down'),
    tip(dial('hlev', 'Harmony level', 0, 100, 70, '%'), 'How loud the harmony notes are'),
    tip(dial('sub', 'Sub', 0, 100, 0, '%'), 'A deep tone under the lowest note'),
    tip(dial('sens', 'Sensitivity', 0, 100, 50, '%'), 'Higher hears softer notes, lower ignores more'),
    tip(dial('floor', 'Faintest', 0, 100, 0, '%'), 'Notes fainter than the line are not played. Drag the line against false notes'),
    tip(dial('touch', 'Original hit', 0, 100, 30, '%'), 'Lets the pluck or hammer of the original through'),
    tip(dial('width', 'Width', 0, 100, 40, '%'), 'How wide each note stands'),
    tip(dial('mix', 'Mix', 0, 100, 100, '%'), 'Original against played sound'),
]
CHOICES = [
    tip(choice('snd', 'Sound A', SOUNDS, 'warm'), 'What plays the notes. Its own: the sound that plays them now'),
    tip(choice('snd2', 'Sound B', SOUNDS, 'strings'), 'What A to B goes to'),
    tip(choice('up2', 'B plays', [('0', 'Same octave'), ('1', 'Octave up'), ('2', '2 octaves up')], '0'), 'How high sound B plays'),
    tip(choice('harm', 'Harmony', [('off', 'Off'), ('3', 'Third up'), ('5', 'Fifth up'), ('35', 'Third and fifth'), ('3dn', 'Third down'), ('8', 'Octave up'), ('8dn', 'Octave down')], 'off'),
        'Adds notes to every note, in key when In key is on'),
    tip(choice('time', 'Timing', [('live', 'Live'), ('clip', 'Exact, for clips')], 'live'), 'Live: a note comes about 20 ms after it is played. Exact: hears 40 ms ahead, for recorded clips'),
    tip(tick('hold', 'Hold'), 'Notes ring until the next ones'),
    tip(tick('snap', 'In key'), 'Plays only notes of the key'),
    tip(choice('src', 'Notes from', [('song', 'Song key'), ('scale', 'Own scale'), ('chords', 'Chord lane'), ('track', 'MIDI track')], 'song'), 'Which notes count as in key'),
    tip(choice('root', 'Root', [(str(i), n) for i, n in enumerate(ROOTS)], '0'), 'The root of its own scale'),
    tip(choice('scale', 'Scale', [(s, s.capitalize()) for s in SCALES], 'major'), 'Its own scale'),
    tip(choice('srcT', 'MIDI track', [('', 'Pick a track')], ''), 'The track whose notes count'),
    tip(choice('playT', 'Plays', [('', 'Own sound')], ''), 'Plays the instrument of a track. Record and Capture there keep the notes'),
    tip(choice('mo', 'MIDI out', [('', 'Off')], ''), 'Sends the notes to a MIDI output, on channel 1'),
]
PRESETS = [
    ('strings', 'Instruments|String section', dict(snd='strings', attack=60, release=600, width=75, touch=10)),
    ('organ', 'Instruments|Church organ', dict(snd='organ', attack=15, release=450, follow=15, width=60, touch=15)),
    ('bells', 'Instruments|Glass bells', dict(snd='glass', oct=1, attack=1, release=2500, follow=55, width=60, touch=15)),
    ('brass', 'Instruments|Brass section', dict(snd='brass', attack=25, release=180, width=55, bright=55, touch=10)),
    ('choir', 'Instruments|Choir', dict(snd='choir', attack=120, release=900, width=85, bright=40, touch=0)),
    ('reed', 'Instruments|Clarinet', dict(snd='reed', attack=25, release=140, width=10, touch=5)),
    ('double', 'Layers|Warm layer under it', dict(snd='warm', blend=25, snd2='strings', attack=20, release=500, mix=45, touch=0)),
    ('twelve', 'Layers|Twelve strings', dict(snd='own', oct=1, attack=1, release=250, width=100, mix=42, touch=0)),
    ('bassunder', 'Layers|Bass under it', dict(snd='warm', oct=-1, sub=70, bright=30, release=200, width=0, mix=50, touch=0)),
    ('duet', 'Harmonies|Duet in thirds', dict(snd='own', harm='3', snap=True, hlev=90, width=60, attack=3, release=220)),
    ('quartet', 'Harmonies|Chords from one line', dict(snd='strings', harm='35', snap=True, hlev=75, attack=40, release=700, width=80)),
    ('power', 'Harmonies|Power chords', dict(snd='pulse', harm='5', hlev=85, oct=-1, bright=60, release=200, sub=25)),
    ('lead', 'Leads|Gliding lead', dict(snd='pulse', snd2='brass', blend=35, glide=70, bright=60, follow=45, release=250, width=30, touch=10)),
    ('whistle', 'Leads|Whistle', dict(snd='pure', oct=2, glide=45, attack=20, release=200, width=20, touch=0)),
    ('pad', 'Long|Held pad', dict(snd='choir', snd2='warm', blend=45, hold=True, attack=450, release=3500, follow=0, width=100, touch=20, mix=70)),
    ('swell', 'Long|Slow swell', dict(snd='strings', snd2='glass', blend=30, up2='1', attack=900, release=4000, follow=20, width=100, touch=0, mix=65)),
]
CATCH = device('catch', 'Catch', '#5fc9b0', 'Pitch & voice',
               'Hears the notes in any sound, chords too, and plays them with another sound that follows every bend and touch',
               DIALS, CHOICES, PRESETS, 'strings')


def main():
    raw = open(PATH, encoding='utf-8').read()
    cat = json.loads(raw)
    fx = cat['fx']
    at = next((i for i, f in enumerate(fx) if f['type'] == 'catch'), None)
    if at is None:
        fx.insert(1 + max(i for i, f in enumerate(fx) if f['group'] == 'Pitch & voice'), CATCH)
    else:
        fx[at] = CATCH
    new = json.dumps(cat, ensure_ascii=False, separators=(',', ':')) + ('\n' if raw.endswith('\n') else '')
    print('catch:', 'as it is' if new == raw else 'changed')
    if '--check' not in sys.argv and new != raw:
        open(PATH, 'w', encoding='utf-8').write(new)


if __name__ == '__main__':
    main()
