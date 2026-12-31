#!/usr/bin/env python3
"""Checks fortuan-pace on a pretended computer: its own folders in place of /sys, in a private mount namespace (needs root).
  pace_test.py <fortuan-pace>"""
import os, shutil, subprocess, sys, tempfile, time

if len(sys.argv) < 3:   # again, where nobody else sees the pretended folders
    sys.exit(subprocess.run(['unshare', '-m', '--propagation', 'private', sys.executable, os.path.realpath(__file__), os.path.realpath(sys.argv[1]), 'inside']).returncode)
T = tempfile.mkdtemp(); bad = []
def check(ok, what, got=''):
    print(('ok    ' if ok else 'FAIL  ') + what + (f'  ({got})' if got != '' else ''), flush=True)
    if not ok: bad.append(what)
def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True); open(path, 'w').write(text)
def get(path): return open(path).read().strip()
cpu, card, rapl, hw = (f'{T}/{n}' for n in ('cpu', 'drm', 'powercap', 'hwmon'))
for i in range(2):
    put(f'{cpu}/cpu{i}/cpufreq/scaling_governor', 'x'); put(f'{cpu}/cpu{i}/cpufreq/energy_performance_preference', 'x'); put(f'{cpu}/cpu{i}/cpufreq/scaling_cur_freq', '3000000')
put(f'{card}/card0/device/power_dpm_force_performance_level', 'x'); put(f'{card}/card0/device/pp_dpm_sclk', 'x'); put(f'{card}/card0/device/gpu_busy_percent', '6')
R = f'{rapl}/intel-rapl:0'
for name, v in {'name': 'package-0', 'energy_uj': '1000000', 'max_energy_range_uj': '262143328850', 'constraint_0_name': 'long_term', 'constraint_1_name': 'short_term', 'constraint_0_max_power_uw': '45000000', 'constraint_0_power_limit_uw': '100000000', 'constraint_1_power_limit_uw': '125000000'}.items(): put(f'{R}/{name}', v)
put(f'{hw}/hwmon0/name', 'amdgpu'); put(f'{hw}/hwmon0/power1_average', '10400000'); put(f'{hw}/hwmon0/freq1_input', '907000000'); put(f'{hw}/hwmon0/temp1_input', '61000')
put(f'{hw}/hwmon1/name', 'coretemp'); put(f'{hw}/hwmon1/temp1_input', '71000'); put(f'{hw}/hwmon2/name', 'applesmc'); put(f'{hw}/hwmon2/fan1_input', '2160'); put(f'{hw}/hwmon2/fan2_input', '2000')
places = ((cpu, '/sys/devices/system/cpu'), (card, '/sys/class/drm'), (rapl, '/sys/class/powercap'), (hw, '/sys/class/hwmon'))
if not all(os.path.isdir(b) for _, b in places):   # this computer lacks some: a /sys/class that can hold them
    for n in {*os.listdir('/sys/class'), 'drm', 'powercap', 'hwmon'}: os.makedirs(f'{T}/class/{n}', exist_ok=True)
    subprocess.run(['mount', '--bind', f'{T}/class', '/sys/class'], check=True)
for a, b in places: subprocess.run(['mount', '--bind', a, b], check=True)
os.makedirs(f'{T}/input'); os.mkfifo(f'{T}/input/event0'); os.makedirs('/dev/input', exist_ok=True); subprocess.run(['mount', '--bind', f'{T}/input', '/dev/input'], check=True)
key = os.open('/dev/input/event0', os.O_RDWR)
os.makedirs('/run/fortuan', exist_ok=True); subprocess.run(['mount', '-t', 'tmpfs', 'none', '/run/fortuan'], check=True)
gov, epp, level, clock = f'{cpu}/cpu1/cpufreq/scaling_governor', f'{cpu}/cpu1/cpufreq/energy_performance_preference', f'{card}/card0/device/power_dpm_force_performance_level', f'{card}/card0/device/pp_dpm_sclk'
def state(): return get(gov), get(level)
def soon(want, s=4):
    t = time.time()
    while time.time() - t < s:
        if state() == want: return time.time() - t
        time.sleep(0.005)
    return -1
def say(text): open('/run/fortuan/pace.d/say', 'w').write(text)
FULL, REST = ('performance', 'auto'), ('powersave', 'manual')
# "how many cores work" stands still too: other work on this real computer would hold the full speed
put(f'{T}/stat', open('/proc/stat').read()); subprocess.run(['mount', '--bind', f'{T}/stat', '/proc/stat'], check=True)
p = subprocess.Popen([sys.argv[1]], env={'PACE_AFTER': '2'}, stdout=subprocess.PIPE, text=True)
check(soon(FULL) >= 0, 'it starts at full speed', state())
check(get(f'{R}/constraint_0_power_limit_uw') == '45000000' and get(f'{R}/constraint_1_power_limit_uw') == '56250000', "the processor's limit is the one it was made for, a quarter more for short work", get(f'{R}/constraint_0_power_limit_uw'))
rested = soon(REST, 12) >= 0
for _ in range(100):   # the clock is written just after the level: a look in between is too early
    if get(clock) == '0': break
    time.sleep(0.01)
check(rested and get(epp) == 'balance_power' and get(clock) == '0', 'left alone it rests: the chip chooses its speed, the graphics clock is low', state())
os.write(key, b'x' * 24); t = soon(FULL)
check(0 <= t < 0.1, 'one key: full speed at once', f'{t * 1000:.0f} ms')
check(soon(REST, 12) >= 0, 'and it rests again', state())
say('busy'); t = soon(FULL); check(0 <= t < 0.1, 'Fortuan plays: full speed', f'{t * 1000:.0f} ms')
time.sleep(5); check(state() == FULL, 'as long as it plays', state())
p.kill(); p.wait(); p = subprocess.Popen([sys.argv[1]], env={'PACE_AFTER': '2'}, stdout=subprocess.PIPE, text=True); time.sleep(5)
check(state() == FULL, 'also when fortuan-pace itself was started again meanwhile', state())
say(''); check(soon(REST, 12) >= 0, 'after Stop it rests', state())
say('test even low'); time.sleep(3.5)
check(state() == ('powersave', 'low') and get(epp) == 'balance_performance', 'the heat test holds a setting', state())
heat = dict(l.split(' ', 1) for l in open('/run/fortuan/heat').read().splitlines())
check(1.5 < float(heat['secs']) < 5 and abs(float(heat['gpu_j']) / float(heat['secs']) - 10.4) < 0.1 and heat['fan'] == '2160' and heat['cpu_c'] == '71' and heat['set'] == 'even low', 'and its readings are there', heat)
say('test wrong words'); check(soon(FULL) >= 0, 'an unknown word is no test', state())
say(''); p.terminate(); p.wait()
put(f'{R}/constraint_0_power_limit_uw', '100000000')
p = subprocess.Popen([sys.argv[1]], env={'PACE': 'full', 'PACE_AFTER': '1'}); time.sleep(4)
check(state() == FULL and get(f'{R}/constraint_0_power_limit_uw') == '100000000', 'PACE=full: always full speed, and the limit stays', state())
p.terminate(); p.wait()
def limits(): return get(f'{R}/constraint_0_power_limit_uw'), get(f'{R}/constraint_1_power_limit_uw')
def until(want, s=4):
    t = time.time()
    while time.time() - t < s and limits() != want: time.sleep(0.01)
    return limits() == want
say('busy'); p = subprocess.Popen([sys.argv[1]], env={'PACE': 'quiet', 'PACE_AFTER': '1'})
QUIET = ('powersave', 'manual')
check(until(('25000000', '35000000')) and soon(QUIET) >= 0 and get(epp) == 'balance_performance', 'PACE=quiet: less power, also while it plays', (limits(), state(), get(epp)))
say('busy live'); check(until(('45000000', '56250000')) and soon(FULL) >= 0, 'but not while Live is on', (limits(), state()))
say('busy'); check(until(('25000000', '35000000')) and soon(QUIET) >= 0, 'and quiet again after it', limits())
p.terminate(); p.wait(); p = subprocess.Popen([sys.argv[1]], env={'PACE_AFTER': '1'})
check(until(('45000000', '56250000')), 'from quiet back to normal without a restart of the computer', limits())
p.terminate(); p.wait()

# the sound's own core: the last of four, a sound thread that is a sleeping program of that name, pretended interrupts
last = os.cpu_count() - 1; others = ','.join(str(i) for i in range(last)); all_ = f'{others},{last}'
for i in range(os.cpu_count()):
    put(f'{cpu}/cpu{i}/topology/thread_siblings_list', str(i)); put(f'{cpu}/cpu{i}/power/pm_qos_resume_latency_us', '0')
lines = {16: 'xhci_hcd', 17: 'snd_hda_intel:card0', 18: 'nvme0q1'}
for n in lines: put(f'{T}/irq/{n}/smp_affinity_list', 'x')
put(f'{T}/interrupts', '   CPU0\n' + ''.join(f' {n}:  5  IR-PCI-MSI  {w}\n' for n, w in lines.items()) + 'NMI:  0  Non-maskable\n')
subprocess.run(['mount', '--bind', f'{T}/irq', '/proc/irq'], check=True); subprocess.run(['mount', '--bind', f'{T}/interrupts', '/proc/interrupts'], check=True)
os.makedirs('/run/fortuan/disk/data'); shutil.copy('/usr/bin/sleep', f'{T}/fortuan-sound'); snd = subprocess.Popen([f'{T}/fortuan-sound', '1000'])
def irqs(): return [get(f'{T}/irq/{n}/smp_affinity_list') for n in lines]
def lane(): return get(f'{cpu}/cpu{last}/power/pm_qos_resume_latency_us'), irqs(), os.sched_getaffinity(snd.pid)
ON, OFF = ('20', [str(last), str(last), others], {last}), ('0', [all_] * 3, set(range(last + 1)))
def lanes(want, s=6):
    t = time.time()
    while time.time() - t < s and lane() != want: time.sleep(0.02)
    return lane() == want
E = {'PACE_AFTER': '1', 'LANE_CPUS': str(last), 'LANE_TURN': '1'}; kept = '/run/fortuan/disk/data/sound-lane'
def start(**more): return subprocess.Popen([sys.argv[1]], env={**E, **more}, stdout=subprocess.PIPE, text=True)
put('/run/fortuan/pace.d/sound', f'{snd.pid}\n'); say('busy'); p = start(LANE='on')
check(lanes(ON), "in use: the last core sleeps lightly, sound's interrupts and thread are there, the others are not", lane())
say(''); put('/run/fortuan/pace.d/sound', f'{snd.pid}\n'); t = time.time()
while time.time() - t < 6 and lane() != OFF: put('/run/fortuan/pace.d/sound', f'{snd.pid}\n'); time.sleep(0.2)
check(lane() == OFF, "the sound thread's number alone does not count as use", lane()); check(lanes(OFF, 15), 'at rest everything is as it was', lane()); check(not os.path.exists(kept), 'LANE=on measures nothing')
say('busy'); lanes(ON); p.kill(); p.wait(); say(''); p = start(LANE='off'); check(lanes(OFF), 'killed and started again: nothing is left behind', lane()); p.terminate(); p.wait()
say('busy'); p = start(); t = time.time(); saw = False
while time.time() - t < 15 and not os.path.exists(kept): saw = saw or lane() == ON; time.sleep(0.05)
k = get(kept).split() if os.path.exists(kept) else []
check(saw and len(k) == 6 and k[0] == ('on' if int(k[5]) <= int(k[3]) and int(k[4]) < int(k[2]) else 'off'), 'while it plays it measures both ways and keeps the better one', k)
check(k and lanes(ON if k[0] == 'on' else OFF), 'and the computer stands that way', lane()); p.terminate(); p.wait()
put(kept, 'on - 900 5 40 0'); say('busy'); p = start(); check(lanes(ON), 'the next start knows it', lane()); p.terminate(); p.wait()
put(kept, 'on old 900 5 40 0'); p = start(LANE_TURN='60'); time.sleep(3); check(lane() == OFF, 'another version of the system measures again', lane()); p.terminate(); p.wait(); snd.kill()
print(f'{len(bad)} failed'); sys.exit(1 if bad else 0)
