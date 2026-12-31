#!/usr/bin/env python3
"""Gaia, the Earth device (gaia; Ilja's picks, 31 Dec 2026): an instrument and an effect. Their entries in
native/app/devices/catalog.json and the instrument's presets in native/app/devices/inst_presets.json. The way of creative_cicada.py.

  python3 tools/native-lab/creative_gaia.py            writes both (as often as you like)
  python3 tools/native-lab/creative_gaia.py --check    says whether the files hold what stands here, writes nothing
  python3 tools/native-lab/creative_gaia.py --levels PROGRAM       works out the instrument's Volumes
  python3 tools/native-lab/creative_gaia.py --fx-levels PROGRAM    works out the effect's

Both files conflict between branches: take the other side's file, then run this again."""
import json, os, re, sys
import creative_g5 as g5
from creative_g5 import dial, choice

g5.LEVELS = os.path.join(g5.HERE, 'creative_gaia_levels.json')
SRC = [('ring', 'Slow ringing'), ('whistlers', 'Whistlers'), ('schumann', 'Schumann'), ('bowls', 'Bowls'), ('radio', 'Hydrogen line')]
TONE = [('off', 'Off'), ('day', '194.18 Hz · Earth day'), ('star', '194.71 Hz · Day by the stars'), ('year', '136.10 Hz · Earth year'), ('plato', '172.06 Hz · Platonic year'),
        ('schum', '250.56 Hz · Schumann'), ('moon', '210.42 Hz · Moon'), ('sun', '227.82 Hz · Sun, one turn'), ('mercury', '141.27 Hz · Mercury'), ('venus', '221.23 Hz · Venus'), ('mars', '144.72 Hz · Mars'),
        ('jupiter', '183.58 Hz · Jupiter'), ('saturn', '147.85 Hz · Saturn'), ('uranus', '207.36 Hz · Uranus'), ('neptune', '211.44 Hz · Neptune'), ('pluto', '140.25 Hz · Pluto'),
        ('oumua', '134.38 Hz · ʻOumuamua'), ('bennu', '135.60 Hz · Bennu'), ('hydro', '338.65 Hz · Hydrogen'), ('a432', '432 Hz · A4'), ('c528', '528 Hz · C5')]
BODY = [('tone', 'As the tone'), ('earth', 'Earth'), ('moon', 'Moon'), ('sun', 'Sun'), ('mercury', 'Mercury'), ('venus', 'Venus'), ('mars', 'Mars'), ('jupiter', 'Jupiter'), ('saturn', 'Saturn'),
        ('uranus', 'Uranus'), ('neptune', 'Neptune'), ('pluto', 'Pluto'), ('oumua', 'ʻOumuamua'), ('bennu', 'Bennu')]
NSRC = [('off', 'As by day')] + SRC
# Ceremony: the sounds of rituals and the places they are held in (engine/core/ceremony.h). Off: nothing of it sounds, its groups are folded away
ROOTS = [('key', 'Song key')] + [(str(i), n) for i, n in enumerate(('C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B'))]
CERE = lambda: [choice('cere', 'Ceremony', [('off', 'Off'), ('on', 'On')], 'off'),
                choice('sacred', 'Place', [('off', 'None'), ('cathedral', 'Cathedral'), ('temple', 'Temple'), ('cave', 'Cave'), ('desert', 'Open desert')], 'cathedral'),
                choice('drone', 'Drone', [('off', 'Off'), ('tanpura', 'Tanpura'), ('ison', 'Ison voices'), ('organ', 'Organ')], 'off'), choice('dnote', 'Drone note', ROOTS, 'key'),
                choice('bell', 'Bell', [('off', 'Off'), ('church', 'Church bell'), ('bowl', 'Bowl'), ('gong', 'Gong'), ('hand', 'Hand bell')], 'off'),
                choice('count', 'Count', [('off', 'Off')] + [(n, n) for n in ('3', '7', '12', '40', '99', '108')], 'off'), choice('cunit', 'Counts', [('1', 'Beats'), ('4', 'Bars')], '1'),
                choice('drum', 'Frame drum', [('off', 'Off'), ('heart', 'Heartbeat'), ('walk', 'Walk'), ('six', 'Six-eight'), ('trance', 'Trance')], 'off')]
CEREP = lambda: [dial('samt', 'Place amount', 0, 100, 45, '%'), dial('ssize', 'Place size', 40, 200, 100, '%'), dial('dlev', 'Drone level', 0, 100, 50, '%'), dial('doct', 'Drone octave', -2, 2, 0, 'n'),
                 dial('blev', 'Bell level', 0, 100, 50, '%'), dial('bbars', 'Bell every', 1, 64, 4, 'bars'), dial('clev', 'Count level', 0, 100, 50, '%'), dial('bead', 'Beads', 0, 100, 20, '%'),
                 dial('flev', 'Drum level', 0, 100, 50, '%'), dial('voices', 'Voices', 0, 100, 0, '%')]
SPIN = [('hand', 'By hand'), ('slow', 'Slow spin'), ('sync', 'In time')]
RATE = [('1', '1 bar'), ('2', '2 bars'), ('4', '4 bars'), ('8', '8 bars'), ('16', '16 bars')]
CLOCK = [('song', 'Song position'), ('set', 'Set time'), ('saved', 'When saved')]
# what belongs to the song and not to a sound: a preset leaves it
SONG = ('tone', 'pull', 'utc', 'date', 'lat', 'lon', 'clock', 'daybars', 'spin', 'spinrate', 'turn', 'body', 'dnote')
SKY = lambda: [dial('sun', 'Night darker', 0, 100, 0, '%'), dial('nspace', 'Night space', 0, 100, 60, '%'), dial('daybars', 'Day lasts', 4, 512, 64, 'bars'),
               dial('turn', 'Globe turn', -180, 180, 0, '°'), dial('tbright', 'Turn to brightness', -100, 100, 60, '%'), dial('tspace', 'Turn to space', -100, 100, 0, '%'), dial('pulse', '7.83 Hz pulse', 0, 100, 0, '%'), dial('utc', 'Time (UTC)', 0, 24, 12, 'h'), dial('date', 'Day of year', 1, 365, 80, 'n'),
               dial('lat', 'Latitude', -90, 90, 50, ''), dial('lon', 'Longitude', -180, 180, 0, '')]
INST = dict(
    name='Gaia', group='Synths', color='#4a9eff',
    desc='The Earth as an instrument: its slow ringing, whistlers, the Schumann resonances, bowls and the hydrogen line, all worked out, none recorded. It can move the song from 440 Hz to a tone of the Earth.',
    p=[dial('att', 'Attack', .001, 20, .4, 's', 1), dial('rel', 'Release', .02, 30, 2.5, 's', 1), dial('ring', 'Ring time', .1, 30, 4, 's', 1),
       dial('move', 'Movement', 0, 100, 40, '%'), dial('bright', 'Partials', 0, 100, 60, '%')] + SKY() +
      [dial('tmove', 'Turn to movement', -100, 100, 40, '%'), dial('cut', 'Cutoff', 100, 20000, 9000, 'Hz', 1), dial('width', 'Stereo width', 0, 100, 70, '%'), dial('space', 'Space', 0, 100, 30, '%'),
       dial('tune', 'Pitch', -24, 24, 0, 'st'), dial('fine', 'Fine pitch', -100, 100, 0, 'ct'), dial('vsens', 'Velocity', 0, 100, 50, '%'),
       dial('pull', 'Song tuning', 0, 100, 0, '%'), dial('gain', 'Volume', -24, 12, 0, 'dB')] + CEREP(),
    sel=[choice('source', 'Source', SRC, 'ring'), choice('tone', 'Tone', TONE, 'off'), choice('clock', 'Sun follows', CLOCK, 'song'),
         choice('spin', 'Globe', SPIN, 'hand'), choice('spinrate', 'One turn', RATE, '4'), choice('tempo', '117.45 BPM', [('@bpm', '117.45 BPM')]), choice('nsource', 'Night source', NSRC, 'off'), choice('body', 'Shows', BODY, 'tone')] + CERE(),
    presets=[
        ('ringing', 'The Earth Rings', 'Pad', {}),
        ('deep', 'Deep Mantle', 'Drone', dict(att=4, rel=10, ring=20, move=70, bright=45, cut=2400, space=55)),
        ('bowls', 'Rubbed Bowls', 'Keys', dict(source='bowls', att=.01, rel=4, ring=7, move=30, bright=70, cut=14000, space=40)),
        ('struck', 'Struck Bowls', 'Bell', dict(source='bowls', att=.001, rel=8, ring=12, move=20, bright=90, cut=20000, space=45)),
        ('whistle', 'Whistler Fall', 'Lead', dict(source='whistlers', att=.02, rel=1.2, ring=2, move=55, bright=50, cut=11000, space=50)),
        ('chorus', 'Dawn Chorus', 'Texture', dict(source='whistlers', att=.6, rel=5, ring=3, move=100, bright=80, space=70, width=100)),
        ('breath', 'Under the Ionosphere', 'Drone', dict(source='schumann', att=2, rel=6, move=60, bright=55, cut=6000, space=45)),
        ('pulse', 'Seven Point Eight Three', 'Pad', dict(source='schumann', att=.05, rel=1, ring=1.5, move=100, bright=75, space=25)),
        ('hydrogen', 'Hydrogen Line', 'Radio', dict(source='radio', att=.3, rel=2, move=35, cut=16000, space=45)),
        ('far', 'Far Station', 'Radio', dict(source='radio', att=1.5, rel=5, move=90, cut=7000, space=75, width=100)),
        ('daynight', 'Bowls by Day, Whistlers by Night', 'Texture', dict(source='bowls', nsource='whistlers', att=.05, rel=6, ring=9, move=55, space=50)),
        ('vigil', 'Vigil', 'Ceremony', dict(att=2, rel=8, ring=14, move=40, bright=45, cut=5000, space=10, cere='on', sacred='cathedral', samt=60, drone='ison', dlev=45, bell='church', bbars=8, voices=25)),
        ('retreat', 'Morning Retreat', 'Ceremony', dict(source='bowls', att=.01, rel=8, ring=12, space=10, cere='on', sacred='temple', samt=55, drone='tanpura', dlev=55, bell='bowl', bbars=4, count='108', bead=25, clev=40)),
        ('fire', 'Fire Circle', 'Ceremony', dict(source='schumann', att=1, rel=5, move=70, cut=5000, space=5, cere='on', sacred='cave', samt=40, drum='trance', flev=60, voices=20)),
    ])
FX = dict(
    name='Gaia', group='Delay & space', color='#4a9eff', start='ringing',
    desc='Your sound sets the Earth ringing: resonators at its slow ringing, whistlers, the Schumann resonances, a singing bowl or the hydrogen line. It can move the song from 440 Hz to a tone of the Earth.',
    p=[dial('res', 'Ring time', .1, 30, 2.5, 's', 1), dial('bright', 'Partials', 0, 100, 60, '%')] + SKY() +
      [dial('cut', 'Cutoff', 100, 20000, 20000, 'Hz', 1), dial('width', 'Stereo width', 0, 100, 50, '%'), dial('pull', 'Song tuning', 0, 100, 0, '%'),
       dial('mix', 'Effect amount', 0, 100, 35, '%'), dial('gain', 'Volume', -24, 12, 0, 'dB')] + CEREP(),
    sel=[choice('source', 'Source', SRC, 'ring'), choice('tone', 'Tone', TONE, 'off'), choice('clock', 'Sun follows', CLOCK, 'song'),
         choice('spin', 'Globe', SPIN, 'hand'), choice('spinrate', 'One turn', RATE, '4'), choice('tempo', '117.45 BPM', [('@bpm', '117.45 BPM')]), choice('nsource', 'Night source', NSRC, 'off'), choice('body', 'Shows', BODY, 'tone')] + CERE(),
    presets=[
        ('ringing', 'Earth Behind It', {}),
        ('long', 'Planet Hall', dict(res=12, mix=45, width=80)),
        ('whistle', 'Whistlers on Hits', dict(source='whistlers', res=1.2, mix=40)),
        ('breath', 'Schumann Breathing', dict(source='schumann', res=1.5, mix=55)),
        ('bowls', 'Bowls Answer', dict(source='bowls', res=6, mix=40, bright=80)),
        ('hydrogen', 'Hydrogen Tail', dict(source='radio', res=5, mix=30)),
        ('daynight', 'Bowls by Day, Whistlers by Night', dict(source='bowls', nsource='whistlers', res=4, mix=40)),
        ('nave', 'In the Nave', dict(mix=15, cere='on', sacred='cathedral', samt=70)),
        ('temple', 'Temple with Tanpura', dict(source='bowls', mix=20, cere='on', sacred='temple', samt=55, drone='tanpura', dlev=45, bell='bowl', bbars=8)),
        ('caravan', 'Open Desert', dict(source='schumann', mix=15, cere='on', sacred='desert', samt=60, drum='walk', flev=50)),
    ])


def block(levels):
    """the instrument's presets, without what belongs to the song"""
    text = g5.block('gaia', INST, levels)
    o = json.loads('{' + text + '}')['gaia']
    for p in [o['new']] + [q['p'] for q in o['list']]:
        for k in SONG:
            p.pop(k, None)
    j = lambda x: json.dumps(x, separators=(',', ':'), ensure_ascii=False)
    return '"gaia":{"def":"%s","new":%s,"list":[\n%s\n]}' % (o['def'], j(o['new']), ',\n'.join(j(p) for p in o['list']))


def main():
    for flag in ('--levels', '--fx-levels'):
        if flag in sys.argv:
            program = sys.argv[sys.argv.index(flag) + 1]
            g5.DEVICES.clear(); g5.DEVICES['gaia'] = INST; g5.FX.clear(); g5.FX['gaia'] = FX
            g5.work_out(program, []) if flag == '--levels' else g5.work_out_fx(program, [])
    levels = json.load(open(g5.LEVELS, encoding='utf-8')) if os.path.exists(g5.LEVELS) else {}
    cat = json.load(open(g5.CATALOG, encoding='utf-8')); was = json.dumps(cat, separators=(',', ':'), ensure_ascii=False)
    text = new = open(g5.PRESETS, encoding='utf-8').read()
    for part, e in (('inst', g5.entry('gaia', INST)), ('fx', g5.fx_entry('gaia', FX, levels))):
        if part == 'fx':   # its presets leave the song's own too
            for p in e['presets']:
                for k in SONG:
                    p['v'].pop(k, None)
        for q in e['p'] + e['sel']:
            q['t'] = TIPS[q['k']]
        at = [i for i, q in enumerate(cat[part]) if q['type'] == 'gaia']
        if at: cat[part][at[0]] = e
        else: cat[part].append(e)
    new = re.sub(r',\n"gaia":\{"def".*?\n\]\}', '', new, flags=re.S)
    end = new.rstrip(); assert end.endswith('}')
    new = end[:-1].rstrip() + ',\n' + block(levels) + '\n}' + new[len(end):]
    json.loads(new); now = json.dumps(cat, separators=(',', ':'), ensure_ascii=False)
    if '--check' in sys.argv:
        ok = was == now and text == new
        print('catalog.json and inst_presets.json', 'hold Gaia' if ok else 'lack something of Gaia: run this without --check'); sys.exit(0 if ok else 1)
    open(g5.CATALOG, 'w', encoding='utf-8').write(now); open(g5.PRESETS, 'w', encoding='utf-8').write(new)
    print('written: Gaia (instrument %d presets, effect %d)' % (len(INST['presets']), len(FX['presets'])))


TIPS = dict(
    source='What rings: the Earth’s own slow swinging, radio whistlers, the Schumann resonances, a singing bowl or the hydrogen line',
    tone='The tone Song tuning leads to. Off: the song stays as it is',
    pull='Moves the whole song from A = 440 Hz towards the tone. One Undo takes it back',
    att='How slowly a note comes in', rel='How long a note takes to die once let go', ring='How long the strike rings',
    res='How long the Earth rings after your sound', move='How much the partials beat and breathe', bright='How loud the upper partials are',
    sun='How much darker the sound gets by night', nspace='How much more room by night', daybars='Bars from sunrise at the first bar to midnight',
    turn='The globe turned by hand. Drag the globe', tbright='What turning the globe does to brightness', tmove='What turning the globe does to movement',
    tspace='What turning the globe does to space', pulse='A pulse at 7.83 Hz, the lowest Schumann resonance. 0: off',
    clock='Song position: sunrise at the first bar. Set time: the time, day and place below. When saved: the moment you last saved the song', spin='How the globe in the picture turns', spinrate='How long one turn takes, In time',
    tempo='Sets the song to the tempo at which sixteenths come 7.83 times a second. Again: the tempo before',
    nsource='What rings by night. It fades in as the sun goes down', body='What the picture shows. ʻOumuamua was only ever seen as a dot: its shape is a best guess',
    cere='A place, a drone, bells, a count, a drum and voices, each on its own. They sound while the song plays',
    sacred='The room around everything on this track', samt='How much of the place is heard', ssize='Smaller or larger than it is',
    drone='One held note under the song', dnote='The note it holds. Song key follows the key of the song', dlev='How loud the drone is', doct='Octaves up or down',
    bell='Struck on the first beat, every so many bars', blev='How loud the bell is', bbars='Bars from one strike to the next',
    count='Counts rounds along with the song: a bell at the first of each round', cunit='What is counted', clev='How loud the bell of each round is', bead='A quiet click at each count',
    drum='A large hand drum', flev='How loud the drum is', voices='A choir without words on the drone note',
    utc='The time that lights the globe, in UTC, with Set time',
    date='The day of the year that lights the globe', lat='North or south of the place', lon='East or west of the place',
    cut='Dark to bright, by day', width='How far left and right it spreads', space='The room around it',
    tune='Semitones up or down', fine='Cents up or down', vsens='How much your touch changes loudness',
    mix='Between your sound and what the Earth makes of it', gain='How loud Gaia is')


if __name__ == '__main__':
    main()
