#!/usr/bin/env python3
"""The instrument Keys (keybd; Ilja's idea 9, 30 Dec 2026): its entry in native/app/devices/catalog.json and its presets in
native/app/devices/inst_presets.json. The way of tools/native-lab/creative_carousel.py.

  python3 tools/native-lab/creative_keys.py            writes both (as often as you like)
  python3 tools/native-lab/creative_keys.py --check    says whether the files hold what stands here, writes nothing
  python3 tools/native-lab/creative_keys.py --levels PROGRAM   works out every preset's Volume into creative_keys_levels.json

Both files conflict between branches: take the other side's file, then run this again."""
import json, os, re, sys
import creative_g5 as g5
from creative_g5 import dial, choice

g5.LEVELS = os.path.join(g5.HERE, 'creative_keys_levels.json')
FEET = ['16', '5\u2153', '8', '4', '2\u2154', '2', '1\u2157', '1\u2153', '1']


def bars(s):
    return {'d%d' % (i + 1): int(c) for i, c in enumerate(s)}


ORGAN = dict(kind='organ', tone=88, vsens=0, rel=.08)
TINE = dict(kind='epiano', ep='tine', vsens=80, rel=.12)
REED = dict(kind='epiano', ep='reed', vsens=80, rel=.1)
CLAV = dict(kind='clav', vsens=75, rel=.05, width=30)
TAPE = dict(kind='tape', vsens=30, rel=.25, tone=90)
DEVICES = {'keybd': dict(
    name='Keys', group='Physical', color='#d9822b',
    desc='Four old stage keyboards in one light instrument: a drawbar organ, an electric piano, a clav and tape strings, with a turning speaker.',
    p=[dial('d%d' % (i + 1), f, 0, 8, v, 'n') for i, (f, v) in enumerate(zip(FEET, (8, 6, 8, 4, 0, 0, 0, 0, 0)))]
      + [dial('perc', 'Percussion', 0, 100, 0, '%'), dial('click', 'Click', 0, 100, 35, '%'), dial('vdep', 'Vibrato', 0, 100, 0, '%'),
         dial('bell', 'Bell', 0, 100, 40, '%'), dial('bark', 'Bark', 0, 100, 40, '%'), dial('ring', 'Ring', 0, 100, 60, '%'),
         dial('mute', 'Mute', 0, 100, 0, '%'), dial('bite', 'Bite', 0, 100, 55, '%'), dial('age', 'Age', 0, 100, 30, '%'),
         dial('att', 'Attack', .002, 1, .05, 's', 1), dial('rel', 'Release', .01, 3, .08, 's', 1),
         dial('tone', 'Tone', 0, 100, 80, '%'), dial('drive', 'Drive', 0, 100, 10, '%'), dial('sway', 'Sway', 0, 100, 0, '%'), dial('srate', 'Sway speed', .1, 12, 5, 'Hz', 1),
         dial('turn', 'Depth', 0, 100, 70, '%'), dial('vsens', 'Velocity', 0, 100, 70, '%'), dial('width', 'Width', 0, 100, 70, '%'),
         dial('tune', 'Tune', -24, 24, 0, 'st'), dial('fine', 'Fine', -100, 100, 0, 'ct'), dial('gain', 'Volume', -24, 12, 0, 'dB')],
    sel=[choice('kind', 'Keyboard', [('organ', 'Organ'), ('epiano', 'E-Piano'), ('clav', 'Clav'), ('tape', 'Tape')], 'organ'),
         choice('pt', 'Percussion at', [('2', '4 foot'), ('3', '2\u2154 foot')], '2'), choice('vc', 'Scanner', [('vib', 'Vibrato'), ('chorus', 'Chorus')], 'chorus'),
         choice('ep', 'Struck', [('tine', 'Tines'), ('reed', 'Reeds')], 'tine'),
         choice('pick', 'Pickups', [('neck', 'Neck'), ('bridge', 'Bridge'), ('both', 'Both'), ('against', 'Against')], 'both'),
         choice('reel', 'On tape', [('strings', 'Strings'), ('choir', 'Choir'), ('flute', 'Flute')], 'strings'),
         choice('ends', 'Tape ends', [('false', 'Never'), ('true', 'After 8 s')], 'false'),
         choice('spin', 'Speaker', [('off', 'Off'), ('slow', 'Slow'), ('fast', 'Fast')], 'off')],
    presets=[
        # the first one is what a new Keys plays
        ('jazzorgan', 'Jazz Organ', 'Organ', dict(ORGAN, **bars('888000000'), perc=70, pt='3', click=45, spin='slow', drive=22, vdep=35)),
        ('gospel', 'Full Organ', 'Organ', dict(ORGAN, **bars('888888888'), click=40, spin='fast', drive=38, tone=82)),
        ('ballad', 'Ballad Organ', 'Organ', dict(ORGAN, **bars('838000000'), click=12, vdep=55, spin='slow', drive=8, tone=70)),
        ('shine', 'Hollow and High', 'Organ', dict(ORGAN, **bars('800000888'), click=35, spin='slow', drive=15, vdep=30)),
        ('rockorgan', 'Rock Organ', 'Organ', dict(ORGAN, **bars('888600004'), click=60, spin='slow', drive=78, tone=74)),
        ('houseorgan', 'House Organ', 'Organ', dict(ORGAN, **bars('808800000'), perc=90, pt='3', click=70, drive=25, tone=78, width=0)),
        ('comboorgan', 'Combo Organ', 'Organ', dict(ORGAN, **bars('008808080'), click=20, vdep=80, vc='vib', drive=18, tone=92)),
        ('deeporgan', 'Low and Round', 'Organ', dict(ORGAN, **bars('884000000'), click=8, drive=12, tone=48, spin='slow', turn=45)),
        ('stagetines', 'Stage Tines', 'E-Piano', dict(TINE, bell=42, bark=42, ring=62, sway=38, srate=4.6, tone=84, drive=8)),
        ('softtines', 'Soft Tines', 'E-Piano', dict(TINE, bell=18, bark=20, ring=70, sway=25, srate=2.2, tone=58, drive=0)),
        ('belltines', 'Glass Tines', 'E-Piano', dict(TINE, bell=95, bark=14, ring=72, sway=30, srate=3.1, tone=96, drive=0)),
        ('barktines', 'Barking Tines', 'E-Piano', dict(TINE, bell=30, bark=92, ring=52, tone=80, drive=42, width=25)),
        ('stagereeds', 'Stage Reeds', 'E-Piano', dict(REED, bell=45, bark=55, ring=42, sway=48, srate=5.6, width=0, tone=78, drive=18)),
        ('dirtyreeds', 'Dirty Reeds', 'E-Piano', dict(REED, bell=60, bark=90, ring=40, tone=70, drive=72, width=15)),
        ('funk', 'Funk Clav', 'Clav', dict(CLAV, pick='both', mute=25, bite=68, ring=55, tone=92, drive=22)),
        ('thinclav', 'Thin Clav', 'Clav', dict(CLAV, pick='against', mute=12, bite=80, ring=55, tone=96, drive=12)),
        ('mutedclav', 'Muted Clav', 'Clav', dict(CLAV, pick='neck', mute=72, bite=60, ring=50, tone=80, drive=15)),
        ('dirtyclav', 'Clav through an Amp', 'Clav', dict(CLAV, pick='bridge', mute=8, bite=62, ring=70, tone=70, drive=80, rel=.09)),
        ('tapestrings', 'Tape Strings', 'Tape', dict(TAPE, reel='strings', age=35, att=.06, drive=10)),
        ('oldstrings', 'Worn Out Strings', 'Tape', dict(TAPE, reel='strings', age=88, att=.09, rel=.5, drive=35, tone=66, ends='true')),
        ('tapechoir', 'Tape Choir', 'Tape', dict(TAPE, reel='choir', age=30, att=.12, rel=.4, drive=6)),
        ('ghostchoir', 'Choir in a Speaker', 'Tape', dict(TAPE, reel='choir', age=62, att=.3, rel=.9, spin='slow', turn=60, drive=28, tone=60)),
        ('tapeflute', 'Tape Flute', 'Tape', dict(TAPE, reel='flute', age=38, att=.04, rel=.18, drive=8)),
    ])}
TIPS = dict(
    **{'d%d' % (i + 1): 'Drawbar %s foot, 0 to 8. In the picture: pull it out' % f for i, f in enumerate(FEET)},
    perc='A short ping on the first key only: play the others while it is held and they stay plain',
    click='The nine contacts of a key close one after another. That is the click',
    vdep='How far the organ\'s scanner moves the pitch', bell='The high ring of a hard strike', bark='How close the pickup stands: near, a hard note growls',
    ring='How long a held note rings', mute='Wool against the strings: short and dry', bite='A hard hammer sounds sharp, a soft one round',
    age='Old tape: it wavers, starts a little low and loses its highs', att='How slowly the tape comes in', rel='How long a note fades after you let go',
    tone='Dark to bright', drive='An amplifier turned up, warm to dirty', sway='Loud and soft in turn, from side to side with Width up', srate='How fast it sways',
    turn='How much the turning speaker is heard', vsens='How much your touch changes loudness and tone', width='Low keys left, high keys right; tape sections apart',
    tune='Semitones up or down', fine='Cents up or down', gain='How loud Keys is',
    kind='Which keyboard you play', pt='Which overtone the percussion plays', vc='Vibrato moves the pitch. Chorus mixes it with the plain sound',
    ep='Tines ring like bells, reeds are rounder and growl sooner', pick='Which pickups hear the string. Against: thin and hollow',
    reel='What was recorded on the tapes', ends='A real tape is 8 seconds long, then it is silent until you strike again',
    spin='The turning speaker. While it turns, the mod wheel up makes it fast')


def main():
    if '--levels' in sys.argv:
        g5.DEVICES.clear(); g5.DEVICES.update(DEVICES)
        g5.work_out(sys.argv[sys.argv.index('--levels') + 1], [])
    levels = json.load(open(g5.LEVELS, encoding='utf-8')) if os.path.exists(g5.LEVELS) else {}
    cat = json.load(open(g5.CATALOG, encoding='utf-8')); was = json.dumps(cat, separators=(',', ':'), ensure_ascii=False)
    text = new = open(g5.PRESETS, encoding='utf-8').read()
    for t, d in DEVICES.items():
        e = g5.entry(t, d); assert {q['k'] for q in e['p'] + e['sel']} == set(TIPS), {q['k'] for q in e['p'] + e['sel']} ^ set(TIPS)
        for q in e['p'] + e['sel']: q['t'] = TIPS[q['k']]
        at = [i for i, q in enumerate(cat['inst']) if q['type'] == t]
        if at: cat['inst'][at[0]] = e
        else: cat['inst'].append(e)
        new = re.sub(r',\n"%s":\{"def".*?\n\]\}' % t, '', new, flags=re.S)
    end = new.rstrip(); assert end.endswith('}')
    new = end[:-1].rstrip() + ''.join(',\n' + g5.block(t, d, levels) for t, d in DEVICES.items()) + '\n}' + new[len(end):]
    json.loads(new); now = json.dumps(cat, separators=(',', ':'), ensure_ascii=False)
    if '--check' in sys.argv:
        ok = was == now and text == new
        print('catalog.json and inst_presets.json', 'hold Keys' if ok else 'lack something of Keys: run this without --check'); sys.exit(0 if ok else 1)
    open(g5.CATALOG, 'w', encoding='utf-8').write(now); open(g5.PRESETS, 'w', encoding='utf-8').write(new)
    print('written:', ', '.join('%s (%d dials, %d choices, %d presets)' % (d['name'], len(d['p']), len(d['sel']), len(d['presets'])) for d in DEVICES.values()))


if __name__ == '__main__':
    main()
