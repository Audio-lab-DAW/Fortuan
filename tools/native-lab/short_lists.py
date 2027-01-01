#!/usr/bin/env python3
"""At least 24 sounds for the instruments that had the fewest (31 Dec 2026): Mouth Kit, Cortex, Sing Synth and Piano. Carousel's stand
in creative_carousel.py. Adds to native/app/devices/inst_presets.json what stands here; what was there before is not touched.

  python3 tools/native-lab/short_lists.py            writes them (as often as you like)
  python3 tools/native-lab/short_lists.py --check    says whether the file holds what stands here, writes nothing
  python3 tools/native-lab/short_lists.py --levels PROGRAM    works the levels out with preset_loudness.cpp's program (15 seconds)

inst_presets.json conflicts between branches: take the other side's file, then run this again.
A preset names only what differs from its instrument's start values ("new"). A Mouth Kit names, for each pad, a sound of the drum
designers (or Percussion): its settings are copied into the kit, so the kit plays that designer. LEVELS was worked out by measuring
(BS.1770, native/instruments at 48 kHz); nothing here was chosen by measuring alone, but nobody has listened yet either."""
import json, os, re, statistics, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

import preset_loudness as pl

HERE = os.path.dirname(os.path.abspath(__file__))
PRESETS = os.path.join(HERE, '..', '..', 'native', 'app', 'devices', 'inst_presets.json')
LEVELS = os.path.join(HERE, 'short_lists_levels.json')

# ---- Mouth Kit: kick, snare, closed hat, open hat, clap, rim, tom. A pad: 'instrument/preset', or (that, the name under the pad, dials)
PADS = [('kick', 'Kick'), ('snare', 'Snare'), ('chat', 'Closed hat'), ('ohat', 'Open hat'), ('clap', 'Clap'), ('rim', 'Rim'), ('tom', 'Tom')]
KITS = [
    ('warehouse', 'Warehouse', 'Techno', ['kick/n_punch', 'zsnare/n_techno', 'zhat/techc', 'zhat/m_ridetk', 'zclap/m_warehouse', ('zsnare/rim', 'Rim', dict(tune=-3)), 'ztom/tecr']),
    ('hardtechno', 'Hard Techno', 'Techno', ['kick/n_punchhardest', 'zsnare/m_hardtk', 'zhat/techc', 'zhat/m_hardtk', 'zclap/techno', ('zsnare/m_indus', 'Clank', dict(dec=.6)), 'ztom/m_hardtk']),
    ('minimalclick', 'Minimal Clicks', 'Techno', ['kick/minimal', ('zsnare/m_amap', 'Snare', dict(tune=2, dec=.7)), 'zhat/tick', ('zhat/ped', 'Open hat', dict(dec=1.6)), ('zclap/snap', 'Snap', {}), ('perc/block', 'Block', dict(dec=.6)), 'ztom/n_thud']),
    ('ninehundred', '909 Machine', 'Techno', ['kick/n_909', 'zsnare/n_909', 'zhat/c909', 'zhat/o909', 'zclap/c909', ('zsnare/rim', 'Rim', {}), 'ztom/909l']),
    ('housesizzle', 'Disco House', 'House', ['kick/n_909hi', 'zsnare/n_house', 'zhat/c909', 'zhat/m_disco', 'zclap/wide', ('perc/m_agogo', 'Agogo', dict(dec=.5)), ('ztom/bongo', 'Bongo', {})]),
    ('deephouse', 'Deep House', 'House', ['kick/n_punchsoft', 'zsnare/m_housesn', ('zhat/m_shaker', 'Shaker', {}), 'zhat/houseo', 'zclap/dry', ('perc/clave', 'Clave', dict(dec=.7)), ('ztom/conga', 'Conga', {})]),
    ('garage', 'Two-Step Garage', 'House', ['kick/m_garage', 'zsnare/m_garage', 'zhat/tick', 'zhat/houseo', 'zclap/m_garage', ('perc/m_rim', 'Rim', {}), 'ztom/n_808hi']),
    ('amapiano', 'Log Drum', 'House', ['kick/n_808deep', 'zsnare/m_amap', ('zhat/m_shaker', 'Shaker', {}), ('zhat/m_cabasa', 'Cabasa', dict(dec=1.8)), 'zclap/dry', ('perc/m_conga', 'Conga', dict(tune=4, dec=.6)), ('ztom/m_log', 'Log drum', {})]),
    ('fullonpsy', 'Full-On Night', 'Psytrance', ['kick/psyfo', 'zsnare/n_psy', 'zhat/psyc', 'zhat/psyo', 'zclap/psy', ('perc/psyping', 'Ping', dict(dec=.5)), 'ztom/psy']),
    ('forestpsy', 'Dark Forest', 'Psytrance', ['kick/n_psypunch', 'zsnare/n_psymid', ('zhat/tick', 'Closed hat', dict(tune=-3)), ('zhat/ped', 'Open hat', dict(dec=2)), ('zclap/psy', 'Clap', dict(tune=-4, dec=.8)), ('perc/psyperc', 'Rubber', dict(dec=.7)), ('ztom/m_laser', 'Laser', {})]),
    ('trapkit', 'Long 808 Trap', 'Hip hop and trap', ['kick/n_808long', 'zsnare/n_trap', 'zhat/m_roll', 'zhat/m_trapopen', 'zclap/trap', ('perc/m_cowbell', 'Cowbell', dict(dec=.6)), 'ztom/n_808low']),
    ('boombapkit', 'Boom Bap', 'Hip hop and trap', ['kick/boombap', 'zsnare/n_boom', ('zhat/lofi', 'Closed hat', {}), ('zhat/lofi', 'Open hat', dict(dec=3)), 'zclap/lofi', ('zsnare/crack', 'Rim', dict(dec=.6)), ('perc/m_djembe', 'Djembe', dict(dec=.7))]),
    ('drillkit', 'Drill', 'Hip hop and trap', ['kick/n_808mid', 'zsnare/m_drill', 'zhat/m_roll', 'zhat/m_trapopen', 'zclap/m_drill', ('perc/m_bottle', 'Bottle', dict(dec=.6)), 'ztom/m_808sub']),
    ('dustykit', 'Dusty Tape', 'Hip hop and trap', ['kick/lofi', 'zsnare/lofi', ('zhat/lofi', 'Closed hat', dict(tune=-3, dec=.8)), ('zhat/m_cabasa', 'Cabasa', dict(dec=2.2)), ('zclap/snap', 'Snap', {}), ('perc/block', 'Block', dict(tune=-5)), ('perc/tabla', 'Tabla', dict(dec=.7))]),
    ('rollers', 'Rollers', 'Drum and bass', ['kick/dnbp', 'zsnare/n_dnb', 'zhat/dnbh', 'zhat/m_dnbride', 'zclap/room', ('zsnare/piccolo', 'Rim', dict(dec=.5)), ('ztom/timb', 'Timbale', {})]),
    ('neurokit', 'Neuro', 'Drum and bass', ['kick/dnbneu', 'zsnare/m_neuro', 'zhat/m_dnbtick', 'zhat/bopen', 'zclap/edm', ('zsnare/m_indus', 'Clank', dict(tune=4, dec=.5)), 'ztom/m_rumble']),
    ('stadium', 'Stadium', 'EDM', ['kick/bigroom', 'zsnare/edm', 'zhat/psyc', 'zhat/tropen', 'zclap/m_stadium', ('zclap/snap', 'Snap', dict(dec=1.5)), ('ztom/m_taiko', 'Taiko', {})]),
    ('eighties', 'Eighties Gate', 'EDM', ['kick/m_synthwave', 'zsnare/m_gated', 'zhat/h808c', 'zhat/h808o', 'zclap/c808', ('perc/m_cowbell', 'Cowbell', {}), ('ztom/syn', 'Syndrum', {})]),
    ('rockkit', 'Rock Room', 'Live drums', ['kick/m_breaks', 'zsnare/n_rock', ('zhat/lofi', 'Closed hat', dict(tune=2, dec=1.2)), ('zhat/m_disco', 'Open hat', dict(tune=-2, dec=1.4)), ('zclap/crowd', 'Clap', {}), ('zsnare/rim', 'Rim', dict(tune=-2, dec=1.3)), ('ztom/floor', 'Floor tom', {})]),
    ('handdrums', 'Hand Drums', 'Live drums', [('perc/m_djembe', 'Djembe', {}), ('perc/tabla', 'Tabla', dict(tune=4)), ('zhat/m_shaker', 'Shaker', {}), ('zhat/m_cabasa', 'Cabasa', dict(dec=2)), ('perc/m_frame', 'Frame', dict(dec=.6)), ('perc/clave', 'Clave', {}), ('perc/m_conga', 'Conga', {})]),
    ('metalshop', 'Metal Shop', 'Live drums', ['kick/industrial', ('zsnare/m_indus', 'Clank', {}), ('perc/m_triangle', 'Triangle', dict(dec=.15)), ('zhat/m_china', 'China', dict(dec=.6)), ('zclap/gate', 'Clap', {}), ('perc/m_cowbell', 'Cowbell', dict(tune=-5)), ('perc/steel', 'Steel', dict(dec=.7))]),
]
PAN = [0, 0, .16, .16, 0, .24, -.2]
HUMAN = dict(zsnare=(30, 35), zclap=(25, 45), zhat=(35, 35), ztom=(30, 0))     # softer hits are darker, no two hits alike: a mouth never hits twice the same

# ---- Sing Synth
SING = [
    ('velvet', 'Velvet Lead', 'Lead', dict(w1='saw', w2='tri', mix=40, o2=-12, det=8, uni=3, sub=22, cut=1500, res=12, fenv=32, fdec=.35, drv=18, aa=.012, ad=.4, **{'as': 72}, ar=.22, glide=70, dly=18, rev=22, l2f=45)),
    ('whistler', 'Whistler', 'Lead', dict(w1='sine', w2='tri', mix=35, o2=12, det=4, sub=0, noise=2, cut=5200, res=8, fenv=10, drv=6, aa=.03, ad=.3, **{'as': 88}, ar=.2, glide=90, dly=24, rev=36, vib=30, hum=45, br2n=35)),
    ('hollowreed', 'Hollow Reed', 'Lead', dict(w1='square', w2='square', mix=30, o2=-12, det=5, sub=10, noise=3, cut=1300, res=20, fenv=26, fdec=.2, drv=22, aa=.02, ad=.25, **{'as': 78}, ar=.12, glide=45, rev=24, b2f=45, br2n=30)),
    ('goalead', 'Goa Lead', 'Lead', dict(w1='saw', w2='saw', mix=48, o2=7, det=14, uni=3, sub=18, cut=1900, res=52, fenv=52, fdec=.16, drv=38, aa=.004, ad=.22, **{'as': 45}, ar=.1, glide=35, dly=32, rev=14, l2f=50)),
    ('stadiumsaw', 'Stadium Saws', 'Lead', dict(w1='saw', w2='saw', mix=45, o2=12, det=24, uni=7, sub=30, cut=4600, res=8, fenv=22, fdec=.4, drv=14, aa=.006, ad=.5, **{'as': 82}, ar=.24, glide=25, dly=20, rev=34)),
    ('subhum', 'Hummed Sub', 'Bass', dict(w1='sine', w2='tri', mix=30, det=0, sub=55, cut=420, res=4, fenv=22, fdec=.08, drv=34, oct=-2, lo=24, hi=60, aa=.004, ad=.3, **{'as': 70}, ar=.06, glide=40, l2v=45, l2f=20, b2f=0, rt=5)),
    ('rubberbass', 'Rubber Bass', 'Bass', dict(w1='tri', w2='square', mix=40, det=4, sub=35, cut=360, res=34, fenv=58, fdec=.09, drv=30, oct=-1, lo=28, hi=62, aa=.002, ad=.16, **{'as': 18}, ar=.05, glide=25, leg=False, l2v=50, l2f=35, b2f=10, rt=0)),
    ('gritbass', 'Grit Bass', 'Bass', dict(w1='saw', w2='square', mix=50, o2=-12, det=16, uni=3, sub=30, subw=1, cut=520, res=28, fenv=46, fdec=.12, drv=72, oct=-1, lo=28, hi=62, aa=.002, ad=.2, **{'as': 35}, ar=.05, glide=20, l2v=40, l2f=60, b2f=40, rt=0)),
    ('gallop', 'Offbeat Gallop', 'Bass', dict(w1='saw', w2='square', mix=25, o2=-12, det=3, sub=45, cut=420, res=30, fenv=60, fdec=.05, drv=28, oct=-2, lo=28, hi=60, g16='16', gl=45, aa=.001, ad=.1, **{'as': 12}, ar=.02, glide=0, l2v=30, l2f=25, b2f=0, rt=0)),
    ('choirpad', 'Choir Bed', 'Pad', dict(w1='tri', w2='saw', mix=38, det=22, uni=7, sub=16, noise=3, cut=1100, res=14, fenv=8, drv=8, aa=.35, ad=1.2, **{'as': 86}, ar=1.6, glide=140, dly=10, rev=55, hum=55, rt=70, l2v=45, br2n=35)),
    ('dawnpad', 'Slow Dawn', 'Pad', dict(w1='saw', w2='saw', mix=50, o2=7, det=18, uni=5, sub=34, cut=700, res=18, fenv=30, fdec=1.8, drv=12, aa=.8, ad=2, **{'as': 80}, ar=2.4, glide=180, dly=22, rev=60, hum=40, rt=90, l2v=40)),
    ('kalimbahum', 'Hummed Kalimba', 'Pluck', dict(w1='sine', w2='sine', mix=28, o2=12, det=2, cut=2600, res=6, fenv=55, fdec=.07, drv=16, aa=.001, ad=.2, **{'as': 0}, ar=.16, leg=False, glide=0, dly=22, rev=24, rt=0)),
    ('gluepluck', 'Tight Pluck', 'Pluck', dict(w1='saw', w2='square', mix=35, o2=-12, det=9, uni=3, sub=20, cut=520, res=22, fenv=66, fdec=.08, drv=20, aa=.001, ad=.13, **{'as': 0}, ar=.07, leg=False, glide=0, dly=16, rt=0)),
    ('stabchoir', 'Rave Stab', 'Stab', dict(w1='saw', w2='saw', mix=50, o2=7, det=20, uni=5, sub=18, cut=1300, res=30, fenv=48, fdec=.14, drv=36, aa=.001, ad=.24, **{'as': 10}, ar=.09, leg=False, glide=0, rev=18, rt=0)),
    ('mouthorgan', 'Mouth Organ', 'Keys', dict(w1='square', w2='sine', mix=45, o2=12, det=3, sub=26, cut=1700, res=5, fenv=18, fdec=.06, drv=20, aa=.004, ad=.1, **{'as': 86}, ar=.05, glide=0, leg=False, rev=16, vib=20, rt=10)),
    ('brasssection', 'Sung Brass', 'Brass', dict(w1='saw', w2='saw', mix=45, o2=-12, det=11, uni=3, sub=12, cut=800, res=10, fenv=44, fdec=.28, drv=26, aa=.035, ad=.35, **{'as': 74}, ar=.12, glide=30, rev=26, l2f=70, b2f=45)),
    ('windtalk', 'Wind Talker', 'FX', dict(w1='tri', w2='sine', mix=50, o2=12, det=30, uni=3, noise=60, fty='bp', cut=1300, res=40, fenv=24, fdec=.6, drv=10, aa=.06, ad=.6, **{'as': 75}, ar=.7, glide=200, dly=38, rev=50, br2n=80, l2f=70)),
    ('robotchoir', 'Robot Fifths', 'FX', dict(w1='square', w2='square', mix=50, o2=7, det=0, sub=30, subw=1, cut=1500, res=45, fenv=20, fdec=.12, drv=48, aa=.002, ad=.2, **{'as': 80}, ar=.05, glide=0, hum=0, vib=-100, trn=0, rt=0, dly=20, leg=False)),
]

# ---- Piano
PIANO = [
    ('electricgrand', 'Electric Grand', 'Bright and short', dict(hard=84, dyn=26, hmat='Hard felt', htone=15, strike=16, size=8, board=0, reso=4, room=6, bright=88, width=70, unison=2.2, inharm=230, sus=70, hidec=50, damper=60, hnoise=52, knoise=10, dnoise=8, pnoise=4)),
    ('hallgrand', 'Grand in a Hall', 'Grands', dict(hard=70, dyn=56, size=100, board=50, reso=74, room=100, bright=88, width=100, hidec=30, sus=135, hnoise=20, knoise=4, dnoise=6, pnoise=8, view='Audience')),
    ('balladgrand', 'Ballad Grand', 'Grands', dict(hard=46, dyn=60, felt=16, htone=-70, strike=10, size=90, board=60, reso=72, room=40, bright=52, width=70, hidec=10, sus=220, prompt=15, hnoise=28, knoise=18)),
    ('cinemagrand', 'Dark Cinema Grand', 'Grands', dict(hard=16, dyn=46, hmat='Soft felt', htone=-60, strike=18, size=100, board=56, reso=78, room=60, bright=14, width=100, hidec=62, sus=190, hnoise=34, knoise=22, pnoise=44)),
    ('housegrand', 'House Piano', 'Bright and short', dict(hard=88, dyn=16, hmat='Hard felt', size=72, board=12, reso=14, room=8, bright=92, width=88, sus=62, damper=42, hnoise=40, knoise=8, dnoise=6, pnoise=4)),
    ('ravepiano', 'Rave Piano', 'Bright and short', dict(hard=100, dyn=8, hmat='Hard felt', htone=30, strike=9, size=48, board=8, reso=8, room=20, bright=100, width=100, unison=3.2, sus=48, damper=26, hidec=78, hnoise=48, knoise=4, dnoise=4, pnoise=4)),
    ('stagepiano', 'Stage Upright', 'Uprights', dict(hard=92, dyn=22, strike=8, size=44, board=6, reso=10, room=4, bright=96, width=60, damper=40, sus=66, hidec=70, unison=2.4, hnoise=50, knoise=12, dnoise=10, pnoise=8)),
    ('saloon', 'Barrelhouse', 'Uprights', dict(hard=80, dyn=30, hmat='Hard felt', size=20, board=26, reso=40, room=24, bright=74, width=58, unison=6, age=52, sus=78, inharm=135, hnoise=60, knoise=52, dnoise=40, pnoise=46)),
    ('nightfelt', 'Midnight Felt', 'Felt', dict(hard=22, dyn=40, hmat='Soft felt', felt=88, size=36, board=34, reso=76, room=58, bright=36, width=90, hnoise=50, knoise=62, dnoise=56, pnoise=52, htone=-55, sus=140)),
    ('feltgrand', 'Felt Grand', 'Felt', dict(hard=58, dyn=42, felt=60, size=100, board=22, reso=48, room=22, bright=74, width=96, hnoise=54, knoise=44, dnoise=42, pnoise=44, sus=130, hidec=26)),
    ('feltmono', 'Felt in Mono', 'Felt', dict(hard=62, dyn=24, felt=92, htone=-50, size=22, board=54, reso=18, room=5, bright=22, width=0, view='Mono', age=28, unison=1.6, sus=52, hnoise=68, knoise=60, dnoise=52, pnoise=50)),
    ('mutedstrings', 'Muted Strings', 'Prepared', dict(hard=58, dyn=36, felt=100, hmat='Wood', hlen=60, size=80, board=36, reso=22, room=14, bright=56, width=88, sus=24, prompt=88, damper=30, hnoise=62, knoise=20, dnoise=14)),
    ('prepared', 'Bolts on the Strings', 'Prepared', dict(hard=72, dyn=30, hmat='Tacks', htone=-20, hpitch=-5, strike=17, inharm=280, stretch=160, unison=7, size=62, board=30, reso=50, room=26, bright=62, width=100, sus=46, prompt=70, hnoise=70)),
    ('parlour', 'Old Parlour', 'Uprights', dict(hard=40, dyn=42, felt=14, size=2, board=56, reso=44, room=46, bright=30, width=44, unison=4.2, age=92, sus=56, hidec=60, inharm=140, hnoise=58, knoise=58, dnoise=50, pnoise=62, fine=-14)),
]

# ---- Cortex, with the three trained models that are built in (Proxima beam, Psy bass, Base; second version). They learned short sounds: by
# itself a held note is gone after a tenth to a third of a second. So the plucks, stabs and basses are the models alone, and whatever must last
# rings on in a Body.
B2, P2, S2 = 'base-v2', 'proxima-beam-v2', 'psy-bass-v2'
CORTEX = [
    ('hollowpluck', 'Hollow Pluck', 'Pluck', dict(ma=B2, oddeven=-78, hcount=30, breath=6, tone=-10, room=36, scoop=60, voices=8)),
    ('brightwire', 'Bright Wire', 'Pluck', dict(ma=B2, mb=P2, morph=30, tone=34, sdrive=9, oddeven=28, room=18, scoop=40, human=25, voices=8)),
    ('squarepluck', 'Square Pluck', 'Pluck', dict(ma=B2, oddeven=-100, hcount=20, vib=0, scoop=0, human=10, dyn=60, tone=10, room=20, voices=8, ln=-30)),
    ('fallingbeam', 'Falling Beam', 'Pluck', dict(ma=P2, mb=B2, morph=38, scoop=190, tone=12, room=44, rsize=160, sdrive=5, voices=8)),
    ('breathstab', 'Breath Stab', 'Stab', dict(ma=B2, mb=P2, morph=50, voices=8, human=100, ln=6, breath=10, lh=-7, tone=-16, room=64, rsize=280)),
    ('subbass', 'Round Sub', 'Bass', dict(ma=B2, tone=-85, hcount=9, sdrive=4, ln=-60, room=0, vib=0, scoop=0, human=10, voices=1)),
    ('drivenbass', 'Driven Bass', 'Bass', dict(ma=S2, mb=B2, morph=45, sdrive=16, tone=6, room=0, vib=0, scoop=0, human=10, voices=1)),
    ('stringbass', 'Bass on a String', 'Bass', dict(ma=B2, body=74, btype='String', bdec=.9, bbright=38, tone=-20, room=6, vib=0, scoop=20, human=20, voices=1)),
    ('glassvoice', 'Glass Voice', 'Lead', dict(ma=B2, body=46, btype='Glass', bdec=1.6, bbright=58, room=34, vib=110, tone=8, human=40)),
    ('bowedbeam', 'Beam on a Wire', 'Lead', dict(ma=P2, dyn=45, lh=5, body=90, btype='String', bdec=5, bbright=60, room=30, scoop=140, vib=140, vrate=5.2, glide=70)),
    ('choirpad', 'Beam Choir', 'Pad', dict(ma=P2, mb=B2, morph=55, dyn=45, lh=5, voices=8, human=100, vib=90, vrate=4.6, tone=-10, breath=4, body=92, btype='String', bdec=9, bbright=34, room=70, rsize=240, scoop=60)),
    ('warmbed', 'Warm Bed', 'Pad', dict(ma=B2, voices=8, human=90, tone=-44, hcount=36, body=80, btype='Plate', bdec=9, bbright=20, room=60, rsize=250, vib=50, vrate=4)),
    ('barkeys', 'Struck Bars', 'Keys', dict(ma=B2, body=84, btype='Bar', bdec=.8, bbright=56, room=24, vib=0, scoop=0, human=30, voices=8)),
    ('bellkeys', 'Neural Bells', 'Bell', dict(ma=P2, body=88, btype='Bell', bdec=2.6, bbright=62, room=40, vib=0, scoop=0, human=30, voices=8)),
    ('platehit', 'Sheet Metal', 'Bell', dict(ma=S2, body=92, btype='Plate', bdec=1.8, bbright=72, room=34, vib=0, scoop=0, voices=6)),
    ('glassbowls', 'Glass Bowls', 'Bell', dict(ma=B2, oct=1, body=94, btype='Glass', bdec=4.2, bbright=44, room=52, rsize=180, vib=0, scoop=0, voices=8, tone=-20)),
    ('threemodels', 'Three Models at Once', 'Map', dict(ma=P2, mb=S2, mc=B2, mapx=58, mapy=60, voices=6, body=38, btype='Glass', bdec=2.2, bbright=50, room=34, rsize=150, human=60, tone=8)),
    ('metalthroat', 'Metal Throat', 'FX', dict(ma=S2, mb=P2, morph=52, wpos=70, sdrive=16, body=58, btype='Plate', bdec=1.1, bbright=66, room=30, rsize=60, scoop=200, vib=170, vrate=7.2)),
]


def number(v):
    return int(v) if isinstance(v, float) and v == int(v) else v


def kits(data, levels):
    out = []
    for kid, name, group, pads in KITS:
        vp = []
        for i, (pad, (kind, called)) in enumerate(zip(pads, PADS)):
            src, title, dials = pad if isinstance(pad, tuple) else (pad, called, {})
            t, pid = src.split('/')
            op = dict(next(p['p'] for p in data[t]['list'] if p['id'] == pid))
            if t in HUMAN:
                op['vt'], op['rr'] = max(op.get('vt', 0), HUMAN[t][0]), max(op.get('rr', 0), HUMAN[t][1])
            assert set(dials) <= {'tune', 'dec', 'tone'} and len(title) <= 10, (kid, pad)
            vp.append({'type': kind, 'name': title, 'tune': 0, 'dec': 1, 'tone': .5, 'lvl': .8, 'pan': PAN[i], 'mute': False, 'own': t, 'op': op, **dials})
            loud = levels.get('vxkit', {}).get(kid, [.4] * 7 + [.9])
            op['gain'], vp[-1]['lvl'] = round(min(1, loud[i] / .8), 3), round(min(1, max(.8, loud[i])), 3)     # Level stays at its usual place
            if kind == 'kick':
                vp[-1]['kp'] = 'psyzap'
        out.append({'id': kid, 'name': name, 'g': group, 'p': {'vp': vp, 'gain': loud[7]}})
    return out


def lists(data, levels):
    cat = {d['type']: d for d in json.load(open(os.path.join(os.path.dirname(PRESETS), 'catalog.json'), encoding='utf-8'))['inst']}
    out = {'vxkit': kits(data, levels)}
    for t, more, level in (('vxsyn', SING, 'vol'), ('pno', PIANO, 'gain'), ('cortex', CORTEX, 'level')):
        first = data[t]['list'][0]['p']                       # the whole set of keys a preset of this instrument writes
        dials = {q['k']: q['s'] for q in cat[t]['p']}
        words = {c['k']: [str(o[0]) for o in c['o']] for c in cat[t]['sel'] if c['o']}
        out[t] = []
        for pid, name, group, v in more:
            for k, x in v.items():
                assert k in first, (t, pid, k)
                assert dials[k][0] <= x <= dials[k][1] if k in dials else k == 'leg' or str(x) in words[k], (t, pid, k, x)
            p = {**first, **v, level: levels.get(t, {}).get(pid, first[level])}
            if t == 'vxsyn':
                p['r'] = round(p['ar'] + .1 + (5.5 if p['rev'] else 3 if p['dly'] else 0), 4)    # how long it rings on after a note
            out[t].append({'id': pid, 'name': name, 'g': group, 'p': p})
    return out


def put(text, more):
    for t, new in more.items():
        ids = {p['id'] for p in new}
        assert len(ids) == len(new), (t, 'one id twice')
        head = re.search(r'"%s":\{"def".*?"list":\[\n' % t, text).end()
        end = text.index(']}', text.index('}}]}', head))      # the last preset, then the end of its list
        rows = [l.rstrip(',') for l in text[head:end].split('\n')]
        rows = [r for r in rows if json.loads(r)['id'] not in ids] + [json.dumps(p, separators=(',', ':'), ensure_ascii=False) for p in new]
        names = [json.loads(r)['name'] for r in rows]
        assert len(set(names)) == len(names), (t, 'two of one name', [n for n in names if names.count(n) > 1])
        text = text[:head] + ',\n'.join(rows) + text[end:]
    return text


# how loud a pad's single hit may be (loudest 400 ms, LUFS; highest peak, dB), as a mix has them: the kick leads, hats and rim stay behind
PAD_AIM = [(-15, -7), (-19, -8), (-29, -13), (-25, -13), (-21, -9), (-28, -12), (-18, -9)]
NOTES = [36, 38, 42, 46, 39, 37, 45]


def beat():
    s = 60 / 126 / 4
    hits = [(i * 4, 36, .95) for i in range(8)] + [(4 + i * 8, 38, .9) for i in range(4)] + [(i, 42, .8 if i % 4 == 0 else .5) for i in range(32) if i % 4 != 2]
    hits += [(2 + i * 4, 46, .7) for i in range(8)] + [(12, 39, .8), (28, 39, .8)] + [(i, 37, .6) for i in (3, 11, 19, 22, 27)] + [(i, 45, .8) for i in (14, 30, 31)]
    return 32 * s, [(t * s, .05, k, v) for t, k, v in sorted(hits)]


def play(program, rows):
    """rows: (type, id, seconds, notes) -> (LUFS, loudest 400 ms, peak) each, from inst_presets.json as it is now"""
    lines = ['%s %s %.3f %d ' % (t, i, s, len(n)) + ' '.join('%.5f %.5f %d %.2f' % x for x in n) for t, i, s, n in rows]
    parts = [list(range(k, len(lines), 4)) for k in range(4)]
    with ThreadPoolExecutor(4) as ex:
        done = list(ex.map(lambda q: subprocess.run([program, PRESETS], input='\n'.join(lines[i] for i in q) + '\n', capture_output=True, text=True, check=True).stdout.strip().split('\n'), parts))
    out = [None] * len(lines)
    for q, d in zip(parts, done):
        for i, l in zip(q, d):
            out[i] = tuple(map(float, l.split('\t')[2:5]))
    return out


def work_out(program):
    base = open(PRESETS, encoding='utf-8').read()
    first = {t: v['list'] for t, v in json.loads(base).items() if t in ('vxsyn', 'pno', 'cortex')}
    lv = {'vxkit': {k[0]: [.4] * 7 + [.9] for k in KITS}, **{t: {p[0]: 0. for p in l} for t, l in (('vxsyn', SING), ('pno', PIANO), ('cortex', CORTEX))}}
    key = {'vxsyn': ('vol', -24, 6), 'pno': ('gain', -24, 12), 'cortex': ('level', -60, 12)}

    def write():
        open(PRESETS, 'w', encoding='utf-8').write(put(base, lists(json.loads(base), lv)))

    def loud(t, ids):       # a phrase that fits the sound, and held notes for the slow ones, as preset_loudness.py measures
        group = {p['id']: p['g'] for p in json.load(open(PRESETS, encoding='utf-8'))[t]['list']}
        kind = {i: 'bass' if t != 'pno' and pl.kind(t, group[i]) == 'bass' else pl.kind(t, group[i]) for i in ids}
        rows = [(t, i, *pl.phrase(kind[i])) for i in ids]
        rows += [(t, i, 2.6, [(0, 2.4, 36, .85)]) if kind[i] == 'bass' else (t, i, 1.6, [(0, 1.4, n, 1) for n in (48, 55, 60, 64)]) for i in ids]
        m = play(program, rows)
        return {i: (max(a[0], b[1] - (0 if kind[i] == 'bass' else pl.CHORD)), max(a[2] + pl.PEAK_ROOM, b[2])) for i, a, b in zip(ids, m, m[len(ids):])}

    write()
    new = {t: [p[0] for p in l] for t, l in (('vxsyn', SING), ('pno', PIANO), ('cortex', CORTEX))}
    grands = [p['id'] for p in first['pno'] if p['id'] not in new['pno']]
    aim = {'vxsyn': pl.TARGET, 'cortex': pl.TARGET, 'pno': statistics.median(v[0] for v in loud('pno', grands).values())}   # the piano as loud as its first sounds
    print('the first piano sounds: %.1f LUFS' % aim['pno'])
    for _ in range(3):
        for t in new:
            k, lo, hi = key[t]
            for i, (l, peak) in loud(t, new[t]).items():
                lv[t][i] = round(min(hi, max(lo, lv[t][i] + min(aim[t] - l, pl.PEAK - peak))), 1)
        hits = play(program, [('vxkit', k[0], 1.5, [(0, .05, n, .9)]) for k in KITS for n in NOTES])
        for q, (_, l, peak) in enumerate(hits):
            kit, i = KITS[q // 7][0], q % 7
            lv['vxkit'][kit][i] = round(min(1, lv['vxkit'][kit][i] * 10 ** (min(PAD_AIM[i][0] - l, PAD_AIM[i][1] - peak) / 20)), 3)
        write()
    for _ in range(3):      # the whole kit: a beat with everything in it
        for k, (l, _, peak) in zip(KITS, play(program, [('vxkit', k[0], *beat()) for k in KITS])):
            lv['vxkit'][k[0]][7] = round(min(1.5, lv['vxkit'][k[0]][7] * 10 ** (min(-14 - l, -1 - peak) / 20)), 2)
        write()
    with open(LEVELS, 'w', encoding='utf-8') as f:
        f.write('{\n' + ',\n'.join('"%s": %s' % (t, json.dumps(r, separators=(',', ':'))) for t, r in lv.items()) + '\n}\n')
    for t in new:
        for i, (l, peak) in loud(t, new[t]).items():
            print('%-7s %-14s %6.1f LUFS  peak %5.1f dB  level %5.1f' % (t, i, l, peak, lv[t][i]))
    hits = play(program, [('vxkit', k[0], 1.5, [(0, .05, n, .9)]) for k in KITS for n in NOTES])
    for q, (k, (l, _, peak)) in enumerate(zip(KITS, play(program, [('vxkit', k[0], *beat()) for k in KITS]))):
        print('vxkit   %-14s %6.1f LUFS  peak %5.1f dB  gain %.2f  ' % (k[0], l, peak, lv['vxkit'][k[0]][7]), ' '.join('%6.1f/%5.1f' % h[1:] for h in hits[q * 7:q * 7 + 7]))


def main():
    if '--levels' in sys.argv:
        return work_out(sys.argv[sys.argv.index('--levels') + 1])
    text = open(PRESETS, encoding='utf-8').read()
    levels = json.load(open(LEVELS, encoding='utf-8')) if os.path.exists(LEVELS) else {}
    new = put(text, lists(json.loads(text), levels))
    data = json.loads(new)
    if '--check' in sys.argv:
        print('inst_presets.json', 'holds them' if new == text else 'lacks something: run this without --check')
        sys.exit(0 if new == text else 1)
    open(PRESETS, 'w', encoding='utf-8').write(new)
    print('written:', ', '.join('%s %d' % (t, len(data[t]['list'])) for t in ('vxkit', 'cortex', 'vxsyn', 'pno')))


if __name__ == '__main__':
    main()
