#!/usr/bin/env python3
"""Checks fortuan-pace on a pretended computer: its own folders in place of /sys, in a private mount namespace (needs root).
  pace_test.py <fortuan-pace>"""
import os, subprocess, sys, tempfile, time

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
# "how many cores work" is this real computer's: other work on it would hold the full speed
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
print(f'{len(bad)} failed'); sys.exit(1 if bad else 0)
