#!/usr/bin/python3
"""Light test of the gate and the watchdog: made-up readings and sleeping stand-ins called 'clang-421'. Never fills memory, builds nothing."""
import json, os, shutil, signal, subprocess, sys, tempfile, time
sys.dont_write_bytecode = True
T = tempfile.mkdtemp(prefix="gate-test-"); os.environ.update(GATE_HOME=T, GATE_FAKE=T + "/fake.json")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import gate
G = [sys.executable, os.path.abspath(gate.__file__)]; bad = 0
def set_(**k): json.dump({"level": 70, "pressure": 1, "swap": 0, "disk": 50 << 30, "idle": 9999, **k}, open(T + "/fake.json", "w"))
def ok(what, yes):
    global bad; bad += not yes; print(("ok   " if yes else "FAIL ") + what, flush=True)
clang = T + "/clang-421"; S = "/bin/sleep"; shutil.copy(S, clang)
def names(): return [p for p in gate.procs().values() if p.name == "clang-421" and gate.path(p.pid).endswith(os.path.basename(T) + "/clang-421")]
def go(sec, n=1, *opt): return subprocess.Popen(G + ["run", "--name", "test", *opt, "--", "/bin/bash", "-c", f"for i in $(seq {n}); do {clang} {sec} & done; wait"], stderr=subprocess.PIPE, text=True)
def beat(): gate.tick({})  # the watchdog looks once
def running(): return sum(not p.stopped for p in names())
def until(f, s=12):
    t = time.time()
    while time.time() - t < s:
        if f(): return True
        time.sleep(0.2)
    return False
try:
    set_(); beat()
    c = go(3, 1); ok("a job runs and ends with 0", c.wait(20) == 0)
    N, B = gate.CORES, gate.BESIDE
    # clang as it really is: a driver that waits for the child doing the work
    shutil.copy("/bin/bash", T + "/clang"); drv = f'for i in $(seq 8); do {T}/clang -c "{clang} 4; :" & done; wait'
    set_(idle=1, use=N - 4); beat(); c = subprocess.Popen(G + ["run", "--name", "pairs", "--", "/bin/bash", "-c", drv], stderr=subprocess.DEVNULL)
    def pairs(): ps = gate.procs(); return [(ps[p.ppid].stopped, p.stopped) for p in names() if p.ppid in ps]
    ok("8 drivers with a child each: 2 pairs run, both halves", until(lambda: beat() or (len(pairs()) >= 2 and pairs().count((False, False)) == 2 and all(a == b for a, b in pairs()))))
    ok("and the build gets to its end", until(lambda: beat() or c.poll() is not None, 60) and c.returncode == 0); set_(); beat()
    c = go(60, 14); ok("14 compilers start", until(lambda: len(names()) == 14))
    ok(f"nobody there: {N} may run", until(lambda: beat() or running() == N))
    d = go(1, 1, "--wait", "0.05"); ok("a second job is refused while one runs", d.wait(20) == 75)
    for use, n in ((0, B), (3, min(B, N - 5)), (N - 3, 1), (N, 1), (1, B)):
        set_(idle=1, use=use); ok(f"Ilja is there and uses {use} cores: {n} may run", until(lambda: beat() or running() == n))
    set_(idle=1, level=33); ok("memory gets shorter: 2 may run", until(lambda: beat() or running() == 2))
    set_(); ok("Ilja leaves: all of it again", until(lambda: beat() or running() == N))
    set_(level=20); st = {}; gate.tick(st); ok("one low reading stops nothing", len(names()) == 14); gate.tick(st)
    ok("memory runs low: the job ends with 75", c.wait(25) == 75); ok("and nothing of it stays", until(lambda: not names(), 3))
    print("     said:", c.stderr.read().strip().splitlines()[-1])
    ok("old swap with much memory free blocks nothing", not gate.swap_bad({"swap": 8 << 30, "level": 70, "pressure": 1}, gate.SWAP_STOP))
    for k in (dict(level=30), dict(disk=8 << 30), dict(swap=3 << 30, level=48)):
        set_(**k); beat(); ok(f"no start with {k}", go(1, 1, "--wait", "0.02").wait(20) == 75)
    set_(idle=5, use=N - 4); beat(); c = go(6, 5); ok("a job starts beside Ilja with 2 compilers", until(lambda: len(names()) == 5) and until(lambda: beat() or running() == 2)); c.kill(); c.wait()
    ok("the gate itself is killed: the rest is left over", len(names()) == 5)
    st = {}; gate.tick(st); ok("outside the gate: 2 compilers go on, the others are held", until(lambda: sum(not p.stopped for p in names()) == 2, 3))
    ok("held ones follow until all are done", until(lambda: gate.tick(st) or not names(), 40))
    a = [subprocess.Popen([clang, "60"]) for _ in range(3)]; set_(level=20); st = {}; gate.tick(st); ok("memory low: all of them held first", until(lambda: len(names()) == 3 and all(p.stopped for p in names()), 3))
    for _ in range(3): gate.tick(st)
    ok("still low: small ones are not ended, that frees nothing", len(names()) == 3)
    f0 = gate.footprint; gate.footprint = lambda pid: gate.GB // 4; gate.tick(st); gate.footprint = f0
    ok("large ones are ended", all(x.wait(5) != 0 for x in a)); set_()
    shutil.copy("/bin/bash", T + "/Runner.Worker"); beat()
    job = f'"{sys.executable}" "{gate.__file__}" runner-start --wait 0.05 || exit 9; for i in 1 2 3 4 5 6; do {clang} 30 & done; wait; exit 3'
    def runner(): return subprocess.Popen([T + "/Runner.Worker", "-c", job], stdout=subprocess.DEVNULL)
    set_(idle=5); open(gate.OFF, "w").write("test"); ok("a GitHub job is refused while the gate is closed", runner().wait(20) == 9); os.remove(gate.OFF)
    set_(idle=5, use=N - 6); beat(); w = runner(); ok("a GitHub job gets in beside Ilja, 4 of 6 compilers run", until(lambda: len(names()) == 6) and until(lambda: beat() or running() == 4))
    set_(level=5); gate.tick({}); ok("memory low: its compilers go, the runner itself lives on to report it", w.wait(25) == 3 and until(lambda: not names(), 8)); set_(); beat()
    os.utime(gate.BEAT, (0, 0)); ok("no watchdog, no job", go(1, 1, "--wait", "0.02").wait(20) == 75)
    real, stop, ended = gate.ai_loaded, gate.end, []; gate.ai_loaded = lambda ps: [1]; gate.end = lambda x, hard=False: ended.append(x)
    gate.Load.look = lambda self, own: 0; real_t = gate.tree; gate.tree = lambda ps, x: []; gate.groups = lambda ps, i: {}
    def ai(n, **k):
        ended.clear(); st = {}; set_(**k)  # its own state each time
        for _ in range(n): gate.tick(st)
        return bool(ended)
    ok("local AI, nobody there: a short dip passes", not ai(3, level=20)); ok("a longer one ends it", ai(4, level=20))
    ok("really short ends it at once", ai(1, level=14)); ok("Ilja there: it goes at once", ai(1, level=90, idle=1)); ok("a film playing counts as Ilja", ai(1, video=True))
    gate.ai_loaded, gate.end, gate.tree = real, stop, real_t
    R = lambda **k: {"level": 70, "pressure": 1, "swap": 0, "disk": 50 << 30, **k}
    ok("macOS's warning with 45 % free stops nothing, with 30 % it does", not gate.short(R(level=45, pressure=2)) and gate.short(R(level=30, pressure=2)))
    x = subprocess.Popen(["/bin/bash", "-c", "sleep 20; :", "x", "--bench", "all"]); y = subprocess.Popen([S, "20"]); time.sleep(0.5); ps = gate.procs(); o = gate.ours; gate.ours = lambda *_: False
    set_(awake=[[y.pid, "VLC"]]); film = gate.watching(ps, set()); job_ = gate.watching(ps, {y.pid}); set_(awake=[[x.pid, "Fortuan Native"]]); bench = gate.watching(ps, set())
    gate.ours = o; ok("VLC counts, a program of the job and Fortuan with --bench do not", film and not job_ and not bench)
    for p in (x, y): p.kill(); p.wait()
    w = gate.windows(); ok(f"the windows on the screen can be read ({len(w or ())} programs)", bool(w))
    set_(); beat(); c = go(60, 3, "--analysis"); ok("analysis through the gate runs while nobody is there", until(lambda: beat() or running() == 3))
    set_(idle=1); ok("Ilja comes back: it stands still", until(lambda: beat() or running() == 0)); beat()
    ok("and none starts", "analysis waits" in "; ".join(gate.why_not(True)) and not gate.why_not(False))
    set_(); ok("Ilja leaves: it goes on", until(lambda: beat() or running() == 3))
    subprocess.run(G + ["pause", "1"], stdout=subprocess.DEVNULL); ok("Ilja's pause holds it, away or not", until(lambda: beat() or running() == 0))
    subprocess.run(G + ["go"], stdout=subprocess.DEVNULL); ok("and 'go' lets it on", until(lambda: beat() or running() == 3)); c.terminate(); c.wait(20)
    set_(idle=1); beat(); subprocess.run(G + ["away"], stdout=subprocess.DEVNULL, check=True); beat()
    ok("'away' starts analysis at once, keys or not", gate.room()[2])
    os.utime(gate.LEAVING, (time.time() - 200,) * 2); beat(); ok("first input after 3 minutes ends it", not gate.room()[2] and not os.path.exists(gate.LEAVING))
    set_(level=40); beat(); ok("analysis starts at 40 % free with nobody there, a build does not", not gate.why_not(True) and gate.why_not(False))
    x = subprocess.Popen(["/usr/bin/python3", "-c", "import time; time.sleep(20)"], cwd=T); time.sleep(1); ps = gate.procs()
    ok("Apple's Python is a program, not an app", not gate.app(ps[x.pid])); x.kill(); x.wait()
    # a program that never asked the gate, with a made-up size
    x = subprocess.Popen([S, "90"]); ps = gate.procs(); g = {(x.pid, ps[x.pid].start): None}; big = [0]; real_f = gate.footprint
    gate.footprint = lambda pid: big[0]; st = {}; logs = []
    def look(gb, quiet, low=0, level=70):
        big[0] = int(gb * gate.GB); ps = gate.procs(); st["low"] = low
        gate.analysis(st, {k: [ps[k[0]]] for k in g if k[0] in ps}, quiet, {"level": level}, bool(low), "test"); time.sleep(0.2)
        return "gone" if x.poll() is not None else "held" if gate.procs()[x.pid].stopped else "runs"
    ok("a small program of ours is left alone", look(0.1, False) == "runs"); ok("1.5 GB beside Ilja: held", look(1.5, False) == "held")
    ok("nobody there: it goes on", look(1.5, True) == "runs"); ok("4 GB, nobody there: runs", look(4, True) == "runs")
    ok("12 GB: ended, also at night", look(12, True) == "gone")
    x = subprocess.Popen([S, "90"]); ps = gate.procs(); g = {(x.pid, ps[x.pid].start): None}; ok("3 GB when Ilja is there: ended", look(3, False) == "gone")
    shutil.copy(S, T + "/git")
    x = subprocess.Popen([T + "/git", "90"]); time.sleep(0.3); ps = gate.procs(); g = {(x.pid, ps[x.pid].start): None}
    ok("git with 3 GB beside Ilja goes on", look(3, False) == "runs"); ok("git with 7 GB: ended", look(7, False) == "gone")
    gate.footprint = real_f
    # a job with a window is ended, never left standing on the screen
    real_s = gate.shown; gate.shown = lambda own: True; set_(); beat(); c = subprocess.Popen([S, "60"]); m = gate.Gate("window", analysis=True); set_(idle=1); beat()
    why = m.look_after(c.pid, lambda: c.poll() is None, True); ok("a job with a window: ended when Ilja is back", "window" in why and c.wait(5) != 0); gate.shown = real_s
finally:
    for p in names(): os.kill(p.pid, signal.SIGKILL)
    shutil.rmtree(T, ignore_errors=True)
print("all good" if not bad else f"{bad} failed"); sys.exit(bool(bad))
