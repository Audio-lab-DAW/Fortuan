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
    for k, v in dict(level=30, disk=8 << 30, swap=3 << 30).items():
        set_(**{k: v}); beat(); ok(f"no start with {k} {v}", go(1, 1, "--wait", "0.02").wait(20) == 75)
    set_(idle=5, use=N - 4); beat(); c = go(6, 5); ok("a job starts beside Ilja with 2 compilers", until(lambda: len(names()) == 5) and until(lambda: beat() or running() == 2)); c.kill(); c.wait()
    ok("the gate itself is killed: the rest is left over", len(names()) == 5)
    st = {}; gate.tick(st); ok("outside the gate: 2 compilers go on, the others are held", until(lambda: sum(not p.stopped for p in names()) == 2, 3))
    ok("held ones follow until all are done", until(lambda: gate.tick(st) or not names(), 40))
    a = [subprocess.Popen([clang, "60"]) for _ in range(3)]; set_(level=20); st = {}; gate.tick(st); ok("memory low: all of them held first", until(lambda: len(names()) == 3 and all(p.stopped for p in names()), 3))
    for _ in range(3): gate.tick(st)
    ok("still low: they are ended", all(x.wait(5) != 0 for x in a)); set_()
    shutil.copy("/bin/bash", T + "/Runner.Worker"); beat()
    job = f'"{sys.executable}" "{gate.__file__}" runner-start --wait 0.05 || exit 9; for i in 1 2 3 4 5 6; do {clang} 30 & done; wait; exit 3'
    def runner(): return subprocess.Popen([T + "/Runner.Worker", "-c", job], stdout=subprocess.DEVNULL)
    set_(idle=5); open(gate.OFF, "w").write("test"); ok("a GitHub job is refused while the gate is closed", runner().wait(20) == 9); os.remove(gate.OFF)
    set_(idle=5, use=N - 6); beat(); w = runner(); ok("a GitHub job gets in beside Ilja, 4 of 6 compilers run", until(lambda: len(names()) == 6) and until(lambda: beat() or running() == 4))
    set_(level=5); gate.tick({}); ok("memory low: its compilers go, the runner itself lives on to report it", w.wait(25) == 3 and until(lambda: not names(), 8)); set_(); beat()
    os.utime(gate.BEAT, (0, 0)); ok("no watchdog, no job", go(1, 1, "--wait", "0.02").wait(20) == 75)
    real, stop, ended = gate.ai_loaded, gate.end, []; gate.ai_loaded = lambda ps: [1]; gate.end = lambda x, hard=False: ended.append(x)
    gate.Load.look = lambda self, own: 0; gate.tree = lambda ps, x: []
    def ai(n, **k):
        ended.clear(); st = {}; set_(**k)
        for _ in range(n): gate.tick(st)
        return bool(ended)
    ok("local AI, nobody there: a short dip passes", not ai(3, level=20)); ok("a longer one ends it", ai(4, level=20))
    ok("really short ends it at once", ai(1, level=14)); ok("Ilja there: a dip ends it at once", ai(1, level=20, idle=1))
    gate.ai_loaded, gate.end = real, stop
finally:
    for p in names(): os.kill(p.pid, signal.SIGKILL)
    shutil.rmtree(T, ignore_errors=True)
print("all good" if not bad else f"{bad} failed"); sys.exit(bool(bad))
