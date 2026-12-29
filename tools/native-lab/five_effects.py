#!/usr/bin/env python3
"""Move, Distort, Widen, Chop, the plate's sheets, one note and tape speed for Voice, Back in for the Rack (Ilja, 28 Dec 2026): their dials, choices and presets in
native/app/devices/catalog.json. Run again after a conflict in that file; run twice it changes nothing.

  five_effects.py            writes them
  five_effects.py --check    only says what would change

The engine: native/engine/core/dev_move.h, dev_heat.h, dev_widen.h, dev_chop.h, dev_hall.h, dev_voice.h, dev_rack.h."""
import json
import sys

from creative_time import PATH, choice, device, dial, upgrade


def tick(k, label, on, tip):
    return {'chk': True, 'k': k, 'l': label, 'o': [], 'def': '1' if on else False, 't': tip}


NOTES = [('1/16', '1/16'), ('1/8T', '1/8 triplet'), ('1/8', '1/8'), ('1/8d', '1/8 dotted'), ('1/4', '1/4'), ('1/2', '1/2'), ('1', '1 bar'), ('2', '2 bars')]

STEPS = (100, 20, 70, 20, 100, 40, 10, 60)


def steps(*s):
    return {'s%d' % (i + 1): v for i, v in enumerate(s)}


# -------------------------------------------------------------------------------------------- Move (dev_move.h)
MOVE = device(
    'move', 'Move', '#b79cf7', 'Modulation',
    'One mover drives a filter, a phaser, the sides and the level together: a wave, steps, how loud it is, every hit or chance',
    [dial('swing', 'Swing', 0, 100, 0, '%'), dial('edge', 'Edge', 0, 100, 70, '%'),
     dial('fil', 'Filter', 0, 100, 55, '%'), dial('pha', 'Phaser', 0, 100, 0, '%'), dial('pan', 'Sides', 0, 100, 35, '%'), dial('vol', 'Level', 0, 100, 0, '%'),
     dial('freq', 'Frequency', 80, 12500, 1300, 'Hz', 1), dial('res', 'Resonance', 0, 100, 30, '%'), dial('warm', 'Warmth', 0, 100, 20, '%')]
    + [dial('s%d' % (i + 1), 'Step %d' % (i + 1), 0, 100, v, '%') for i, v in enumerate(STEPS)],
    [choice('drv', 'Moved by', [('wave', 'Wave'), ('steps', 'Steps'), ('loud', 'Loudness'), ('hits', 'Hits'), ('chance', 'Chance')], 'wave'),
     choice('rate', 'Speed', NOTES, '1/4'),
     tick('opp', 'Opposite sides', False, 'The right side moves the other way')],
    [('river', 'Slow|Slow river', dict(rate='1', edge=90, pha=45, pan=30, freq=1300)),
     ('tidepool', 'Slow|Two bars open', dict(rate='2', edge=100, fil=60, pan=0, freq=1600, res=25)),
     ('drift', 'Slow|Past both ears', dict(rate='2', edge=100, fil=0, pha=0, pan=80, warm=0)),
     ('opposite', 'Slow|One ear opens, one closes', dict(rate='1', edge=90, fil=45, pan=0, freq=1800, opp='1')),
     ('gaps', 'Slow|Three gaps wander', dict(rate='1', edge=100, fil=0, pha=75, pan=0, warm=10)),
     ('hitside', 'Hits|Every hit changes side', dict(drv='hits', edge=12, fil=12, pan=85, freq=4600, res=20, warm=25)),
     ('hitopen', 'Hits|Hits open and close', dict(drv='hits', edge=25, fil=50, pan=0, freq=2200, res=40)),
     ('hitphase', 'Hits|Hits turn the phaser', dict(drv='hits', edge=45, fil=0, pha=80, pan=40, warm=10)),
     ('tiny', 'Steps|Tiny steps', dict(drv='steps', rate='1/16', edge=12, fil=50, vol=70, freq=1650, res=40, warm=30, opp='1', swing=30)),
     ('gate', 'Steps|Chopped in eighths', dict(drv='steps', rate='1/8', edge=5, fil=0, pan=0, vol=100, warm=10, **steps(100, 0, 100, 100, 0, 100, 0, 100))),
     ('stairs', 'Steps|Up the stairs', dict(drv='steps', rate='1/8', edge=20, fil=70, pan=0, freq=1200, res=45, **steps(0, 14, 28, 42, 57, 71, 85, 100))),
     ('bounce', 'Steps|Side to side in triplets', dict(drv='steps', rate='1/8T', edge=20, fil=20, pan=80, freq=4000, warm=10, **steps(0, 100, 0, 100, 30, 70, 0, 100))),
     ('loudopen', 'Follows you|Opens when it’s loud', dict(drv='loud', edge=35, fil=50, pan=0, freq=1850, res=50, warm=35)),
     ('loudphase', 'Follows you|Loud turns the phaser', dict(drv='loud', edge=50, fil=0, pha=90, pan=0, warm=20)),
     ('lamp', 'Chance|Loose lamp', dict(drv='chance', rate='1/8', edge=40, fil=45, pha=50, pan=60, vol=25, freq=1650, res=35, warm=15)),
     ('dice', 'Chance|A new place every beat', dict(drv='chance', rate='1/4', edge=15, fil=60, pan=50, freq=1700, res=45))],
    'river')

# -------------------------------------------------------------------------------------------- Distort (dev_heat.h)
HEAT = device(
    'heat', 'Distort', '#ff9a3c', 'Colour & distortion',
    'Squash, then heat, then tone: five metals bend the sound, the loudness stays put and the lows can stay clean',
    [dial('squash', 'Squash', 0, 100, 20, '%'), dial('heat', 'Heat', 0, 100, 40, '%'),
     dial('low', 'Low', -12, 12, 0, 'dB'), dial('mid', 'Middle', -12, 12, 0, 'dB'), dial('high', 'High', -12, 12, 0, 'dB'),
     dial('mix', 'Mix', 0, 100, 100, '%'), dial('out', 'Output', -24, 24, 0, 'dB')],
    [choice('rel', 'Lets go', [('fast', 'Fast'), ('slow', 'Slow')], 'fast'),
     choice('metal', 'Metal', [('clay', 'Clay'), ('iron', 'Iron'), ('copper', 'Copper'), ('glass', 'Glass'), ('coal', 'Coal')], 'clay'),
     tick('lows', 'Keep lows clean', False, 'Nothing below 130 Hz is bent or squashed')],
    [('warm', 'Warm|Warm hands', dict(squash=35, heat=55, low=1.5, high=2, out=-1.5)),
     ('desk', 'Warm|Old copper desk', dict(squash=30, rel='slow', heat=55, metal='copper', low=1.5, mid=-.7, high=1)),
     ('blanket', 'Warm|Under a wool blanket', dict(squash=25, rel='slow', heat=45, low=2, high=-5)),
     ('voice', 'Voice|Voice in front', dict(squash=55, rel='slow', heat=35, metal='iron', low=-1.5, mid=1.5, high=2.4, mix=80)),
     ('whisper', 'Voice|A whisper up close', dict(squash=85, heat=20, metal='glass', low=-3, high=4, mix=60)),
     ('radio', 'Voice|Through a small radio', dict(squash=60, heat=65, metal='iron', low=-12, mid=7, high=-6, out=-2)),
     ('room', 'Drums|Room falls down', dict(squash=90, heat=55, metal='coal', lows='1', mid=1.2, high=-1, mix=60, out=-1)),
     ('snap', 'Drums|Louder sticks', dict(squash=45, heat=30, metal='glass', lows='1', mid=2, high=3, mix=70)),
     ('brick', 'Drums|Pressed into a brick', dict(squash=80, heat=45, metal='iron', lows='1', mix=75, out=-.5)),
     ('edge', 'Whole song|Bright edge', dict(squash=25, heat=50, metal='glass', lows='1', high=2, mix=45)),
     ('dust', 'Whole song|A little dust', dict(squash=15, heat=55, metal='copper', high=1.5, mix=80)),
     ('growl', 'Bass|Growl above the bass', dict(squash=35, heat=70, metal='coal', lows='1', mid=3, high=-4, out=-1.5)),
     ('fuzz', 'Bass|Everything burns', dict(squash=40, heat=100, metal='coal', low=2, high=-6)),
     ('clean', 'Clean|Only the squash', dict(squash=65, rel='slow', heat=0, out=-1))],
    'warm')

# -------------------------------------------------------------------------------------------- Widen (dev_widen.h)
WIDEN = device(
    'widen', 'Widen', '#4cc9f0', 'Stereo & utility',
    'Two copies beside your sound, one a little higher on the left, one a little lower on the right; in mono only your sound is left',
    [dial('width', 'Width', 0, 100, 60, '%'), dial('cents', 'Tuning', 0, 40, 9, 'ct'), dial('gap', 'Distance', 3, 45, 15, 'ms'), dial('above', 'Only above', 30, 3000, 280, 'Hz', 1)],
    [choice('how', 'They move', [('steady', 'Steady'), ('drift', 'Drift'), ('hits', 'Each hit')], 'steady'),
     tick('safe', 'Safe in mono', True, 'In mono the two copies cancel each other out: only your own sound is left')],
    [('voice', 'Voice|Wide voice', dict(width=55)),
     ('lead', 'Voice|A thin halo', dict(width=65, cents=6, gap=10, above=600)),
     ('choir', 'Voice|Two more singers', dict(width=80, cents=16, gap=28, above=200, how='drift')),
     ('guitars', 'Chords|Three guitars', dict(width=55, cents=13, gap=26, above=160, how='drift')),
     ('keys', 'Chords|Keys with wide arms', dict(width=70, cents=8, gap=12, above=220)),
     ('sea', 'Chords|Slow and seasick', dict(width=90, cents=30, gap=35, above=250, how='drift')),
     ('hits', 'Drums|No two hits alike', dict(width=85, cents=18, gap=17, above=230, how='hits')),
     ('sticks', 'Drums|Only the sticks', dict(width=90, cents=5, gap=8, above=2500, how='hits')),
     ('air', 'Whole song|Air on both sides', dict(width=75, cents=7, gap=11, above=620)),
     ('sheen', 'Whole song|Only the very top', dict(width=100, cents=4, gap=7, above=3000)),
     ('double', 'Clear|A clear double', dict(width=70, cents=2, gap=42, above=150)),
     ('huge', 'Clear|As wide as it goes', dict(width=85, cents=14, gap=22, above=120))],
    'voice')

# -------------------------------------------------------------------------------------------- Chop (dev_chop.h)
CHOP = device(
    'chop', 'Chop', '#f06292', 'Delay & space',
    'Cuts what you just played into small pieces and lays them after it, higher or lower; each repeat is cut and moved again, so it climbs or sinks',
    [dial('soft', 'Edges', 0, 100, 50, '%'), dial('pitch', 'Pitch', -12, 12, 12, 'st'), dial('scat', 'Scatter', 0, 100, 0, '%'), dial('rep', 'Repeats', 0, 100, 45, '%'),
     dial('room', 'Make room', 0, 100, 40, '%'), dial('mix', 'Mix', 0, 100, 35, '%')],
    [choice('cut', 'Piece', [('1/32', '1/32'), ('1/16T', '1/16 triplet'), ('1/16', '1/16'), ('1/16d', '1/16 dotted'), ('1/8', '1/8'), ('1/4', '1/4')], '1/16'),
     choice('after', 'After', NOTES, '1/8d'),
     choice('dir', 'Runs', [('forward', 'Forward'), ('back', 'Back'), ('both', 'Both')], 'forward'),
     tick('sides', 'Left and right', True, 'The pieces land left and right in turn')],
    [('sparks', 'Up|Sparks above', dict(soft=20, scat=35, rep=30, room=30, mix=30)),
     ('glitter', 'Up|Glitter on a voice', dict(cut='1/16d', soft=60, scat=15, rep=50, room=55, mix=28)),
     ('fifths', 'Up|Climbing fifths', dict(cut='1/8', soft=80, pitch=7, after='1/4', rep=60, mix=36)),
     ('ladder', 'Up|Three steps up', dict(cut='1/16', soft=40, pitch=3, after='1/8', rep=70, room=45, mix=32)),
     ('dustup', 'Up|Dust in the light', dict(cut='1/32', soft=70, scat=60, rep=55, after='1/4', room=60, mix=28)),
     ('halo', 'Up|Far above, two beats later', dict(cut='1/4', soft=90, after='1/2', rep=55, room=60, mix=30)),
     ('floor', 'Down|Sinking floor', dict(cut='1/4', soft=70, pitch=-12, after='1/4', rep=35, room=50, sides=False, mix=26)),
     ('slide', 'Down|Two steps down each time', dict(cut='1/8', soft=60, pitch=-2, after='1/8d', rep=65, room=50, mix=30)),
     ('onlycut', 'Same pitch|Only the cut', dict(soft=15, pitch=0, after='1/8T', scat=60, rep=20, room=20, mix=36)),
     ('echo', 'Same pitch|An echo in crumbs', dict(cut='1/32', soft=25, pitch=0, after='1/8d', rep=55, mix=34)),
     ('answer', 'Same pitch|Answers a bar later', dict(cut='1/8', soft=30, pitch=0, scat=20, after='1', rep=25, room=70, mix=45)),
     ('third', 'Chords|Adds a third and keeps going', dict(cut='1/8', soft=70, pitch=4, after='1/8d', rep=30, room=35, mix=30)),
     ('fourth', 'Chords|Fourths in triplets', dict(cut='1/16T', soft=50, pitch=5, after='1/8T', rep=50, room=45, mix=30)),
     ('gone', 'Alone|Only the pieces', dict(cut='1/16', soft=35, scat=25, pitch=12, after='1/8', rep=50, room=0, mix=100))],
    'sparks')

# -------------------------------------------------------------------------------------------- the plate's sheets (dev_hall.h), in Hall
PLATE = {'an': 'post', 'mode': 'plate', 'damp': 9000, 'decay': 2, 'diff': 80, 'duck': 0, 'freeze': 0, 'lowcut': 180, 'mix': 32, 'mod': 25, 'out': 0, 'pdl': 10, 'rate': .6,
         'shim': 0, 'size': 1, 'width': 100, 'sheet': 'steel', 'swell': 0, 'aside': 0}


def plate(**v):
    p = {**PLATE, **v}
    del p['an']
    return p


# -------------------------------------------------------------------------------------------- Voice (dev_voice.h) and the Rack (dev_rack.h)
VOICE = {'an': 'post', 'auto': False, 'ch': 'none', 'corr': 0, 'dbl': 0, 'det': 0, 'fm': 0, 'fsp': 0, 'gs': 100, 'harm': 'uni', 'keep': True, 'key': 0, 'lin': False, 'mix': 100,
         'nv': 1, 'pitch': 0, 'rg': 'n', 'scaleN': 'chrom', 'spd': 40, 'spr': 0, 'tune': 0, 'wd': 80, 'one': False, 'note': 48}


def voice(**v):
    return {**VOICE, **v}


UPGRADES = [
    ('voice', [dial('note', 'Note', 24, 84, 48, 'note')],
     [{'chk': True, 'k': 'keep', 'l': 'Size', 'o': [['1', 'Natural'], ['0', 'Tape speed']], 'def': '1',
       't': 'When the pitch moves: the voice keeps its own size, or it grows and shrinks with it, like a tape that runs slower or faster'},
      tick('one', 'One note', False, 'Everything is sung on the one note of the dial beside it')], [
        ('o-robot', 'One note|Every word on one note', voice(one=True)),
        ('o-low', 'One note|Low and large', voice(one=True, note=36, fm=-4)),
        ('o-high', 'One note|High little machine', voice(one=True, note=60, fm=3, dbl=25)),
        ('o-chord', 'One note|One word, a whole chord', voice(one=True, note=48, nv=6, harm='triad', scaleN='minor', spr=12, det=6, wd=90)),
        ('t-slow', 'Tape speed|Slower tape', voice(keep=False, pitch=-5)),
        ('t-night', 'Tape speed|Slow double behind you', voice(keep=False, pitch=-12, dbl=30, mix=45)),
        ('t-fast', 'Tape speed|A little too fast', voice(keep=False, pitch=3))]),
    ('ftrack', [dial('back', 'Back in', 0, 100, 0, '%'), dial('after', 'After', 5, 500, 30, 'ms', 1)], [], []),
    ('hall', [dial('swell', 'Swell', 0, 100, 0, '%'), dial('aside', 'Step aside', 0, 100, 0, '%')],
     [choice('sheet', 'Sheet', [('steel', 'Steel'), ('gold', 'Gold foil'), ('tin', 'Tin'), ('bronze', 'Bronze'), ('glass', 'Glass')], 'steel')], [
        ('p-gold', 'Sheets|Gold on a voice', plate(sheet='gold', pdl=40, lowcut=205, aside=40, out=2)),
        ('p-goldlong', 'Sheets|Gold for slow songs', plate(sheet='gold', pdl=60, decay=4.5, lowcut=220, aside=60, mix=28, out=1.5)),
        ('p-tin', 'Sheets|Short tin room', plate(sheet='tin', pdl=1, lowcut=205, decay=.65, mix=42, out=2)),
        ('p-tinslap', 'Sheets|Tin behind the snare', plate(sheet='tin', pdl=25, lowcut=300, decay=1.1, mix=35, out=1.5)),
        ('p-bronze', 'Sheets|Long bronze, out of the way', plate(sheet='bronze', pdl=22, lowcut=205, decay=8.8, swell=20, aside=75, mix=36)),
        ('p-bronzedark', 'Sheets|Dark bronze', plate(sheet='bronze', damp=3500, lowcut=140, decay=3.5, mix=30)),
        ('p-glass', 'Sheets|Thin glass', plate(sheet='glass', damp=14000, lowcut=350, decay=1.6, mix=30, out=2)),
        ('p-glasswide', 'Sheets|Wide glass above it all', plate(sheet='glass', damp=16000, lowcut=600, decay=3.2, width=160, aside=30, mix=28, out=1.5)),
        ('p-tide', 'Swell|Tide coming in', plate(sheet='glass', pdl=0, lowcut=140, decay=6.3, swell=100, aside=30, mix=33)),
        ('p-breathe', 'Swell|Drums breathe in', plate(pdl=0, lowcut=300, decay=1.6, swell=85, aside=20, mix=50, out=2.5)),
        ('p-cloud', 'Swell|A cloud behind chords', plate(sheet='gold', pdl=0, lowcut=200, decay=5, swell=60, aside=50, mix=34, out=1.5)),
        ('p-polite', 'Out of the way|Short while you play, long after', plate(decay=6, lowcut=180, aside=100, mix=34, out=1.5)),
        ('p-words', 'Out of the way|Between the words', plate(sheet='gold', pdl=30, decay=3, lowcut=250, aside=85, duck=25, mix=36, out=2.5))]),
]
DEVICES = [MOVE, HEAT, WIDEN, CHOP]


def main():
    check = '--check' in sys.argv
    text = open(PATH, encoding='utf-8').read()
    cat = json.loads(text)
    changed = []
    def put(i, d):
        if i is None:
            cat['fx'].append(d)
        elif cat['fx'][i] == d:
            return
        else:
            cat['fx'][i] = d
        changed.append(d['name'])
    at = lambda t: next((i for i, q in enumerate(cat['fx']) if q['type'] == t), None)
    for d in DEVICES:
        put(at(d['type']), d)
    for t, *more in UPGRADES:
        put(at(t), upgrade(cat['fx'][at(t)], *more))
    print(('would change: ' if check else 'changed: ') + (', '.join(changed) or 'nothing'))
    if changed and not check:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
