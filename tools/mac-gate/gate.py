#!/usr/bin/python3
"""One gate for all heavy background work on Ilja's Mac mini, and the watchdog behind it. See README.md.
  gate.py run [--name N] [--analysis] [--beside-ai] [--jobs N] [--mem GB] [--wait MIN] -- command ...
  gate.py pause [HOURS]   hold everything of ours now (no hours: until 'go');  gate.py go: carry on
  gate.py status          what runs, what is allowed right now, and why
  gate.py away | back   Ilja says they are leaving: analysis and the local AI start now, not after the quiet wait
  gate.py watch           the watchdog (LaunchAgent com.fortuan.gate)
  gate.py runner-start    GitHub runner hook: the job passes the same gate
Exit 75 = the gate did not start the job, or stopped it: use GitHub's Mac, or try again later."""
import ctypes, ctypes.util, fcntl, json, os, re, signal, struct, subprocess, sys, time

HOME = os.environ.get("GATE_HOME") or os.path.expanduser("~/.fortuan-gate")
LOCK, JOB, LOG, NOAI, BEAT, OFF, ROOM, PAUSE, HELD, LEAVING = (os.path.join(HOME, f) for f in ("lock", "job.json", "gate.log", "no-ai", "beat", "closed", "room.json", "pause", "held.json", "leaving"))
FAKE = os.environ.get("GATE_FAKE")  # tests only: a JSON file with made-up readings
GB = 1 << 30

START_LEVEL = 45      # % of memory that must be free before a job starts (16 GB: about 7 GB)
AWAY_LEVEL = 35       # the same for analysis with nobody there: the Mac rests near 42 % (measured 31 Dec)
STOP_LEVEL = 25       # below this the watchdog stops our work; macOS itself warns far later
KILL_LEVEL = 12       # below this it is ended without waiting for a clean exit
AI_LEVEL = 38         # loading the 4 GB model at 41 % free left 45 % (macOS compresses the rest, 31 Dec); 55 never came
AI_REST = 600         # after memory ran short the local AI waits this long, not loading again and again
QUIET = 600           # seconds without input (and no video playing) before the local AI and analysis may work (Ilja, 31 Dec)
OURS_MAX = 6 * GB     # one analysis may never hold more than this, day or night (31 Dec: ACE-Step held 12.3 GB)
OURS_BESIDE = 2 * GB  # held beside Ilja it still keeps its memory: above this it is ended
OURS_LIGHT = 180      # seconds of steady processor work before a program of ours counts as an analysis
SWAP_START, SWAP_STOP = 2 * GB, 5 * GB
DISK_START, DISK_STOP = 12 * GB, 5 * GB
AI_IN = "the local AI is still in memory"
AWAY = 300            # seconds without mouse or keyboard = nobody uses the Mac: our work may take all of it
CORES = os.cpu_count() or 8
SPARE = 2             # cores kept free on top of what Ilja's programs use, so a sudden need never waits
BESIDE = max(2, CORES - 4)  # at most this many beside Ilja: the big cores (4) stay theirs

HEAVY = re.compile(r"^(clang(\+\+)?(-\d+)?|cc1(plus)?|ld|ld64(\..*)?|lld|gnumake|gmake|make|cmake|ctest|ninja|cargo|rustc|swiftc|"
                   r"swift-(frontend|build|driver)|xcodebuild|dsymutil|lipo|rust-objcopy|wasm-ld|wasm-opt|pluginval|auval|auvaltool|"
                   r"clap-validator|fortuan_native_.*)$")
COMPILER = re.compile(r"^(clang(\+\+)?(-\d+)?|cc1(plus)?|ld|ld64(\..*)?|lld|rustc|swift-frontend|wasm-opt|dsymutil)$")
OUR_TOOL = re.compile(r"(/claude-code[^/]*/|/\.local/(bin|share)/claude|/Runner\.(Worker|Listener)$|/(codex|copilot|agy|vibe)$)")
OUR_DIRS = tuple(os.path.expanduser(p) for p in ("~/Desktop/Fortuan/", "~/actions-runner/", "~/.cache/fortuan-native/", "~/local-ai/")) + ("/Volumes/External SSD/Claude extra/",) + ("/private/tmp/claude-",)

libc = ctypes.CDLL("/usr/lib/libSystem.dylib", use_errno=True)

def sysctl(name, fmt):
    n = ctypes.c_size_t(struct.calcsize(fmt)); buf = ctypes.create_string_buffer(n.value)
    if libc.sysctlbyname(name.encode(), buf, ctypes.byref(n), None, ctypes.c_size_t(0)):
        raise OSError(name)
    return struct.unpack(fmt, buf.raw)

def fake():
    return json.load(open(FAKE)) if FAKE else {}

def idle():
    if FAKE:
        return fake().get("idle", 9999)
    out = subprocess.run(["/usr/sbin/ioreg", "-c", "IOHIDSystem", "-d", "4"], capture_output=True, text=True, errors="ignore").stdout
    m = re.search(r'"HIDIdleTime" = (\d+)', out)
    return int(m[1]) / 1e9 if m else 0

def awake():  # [(pid, name)] of the programs that keep the screen on
    if FAKE:
        return fake().get("awake", [[1, "film"]] if fake().get("video") else [])
    out = subprocess.run(["/usr/bin/pmset", "-g", "assertions"], capture_output=True, text=True, errors="ignore").stdout
    return [(int(m[1]), m[2]) for m in re.finditer(r"pid (\d+)\((.*?)\).* (?:PreventUserIdleDisplaySleep|NoDisplaySleepAssertion) ", out)]

def testing(pid):  # Fortuan started for a test: its song playing is not Ilja's
    return bool(re.search(r" --(bench|selftest)", subprocess.run(["/bin/ps", "-ww", "-o", "command=", "-p", str(pid)], capture_output=True, text=True, errors="ignore").stdout))

def watching(ps, inside):
    """A film needs no mouse: an app that keeps the screen on counts as Ilja being there, unless we started it (inside: the job's programs)."""
    return any(name not in ("caffeinate", "powerd", "Claude") and pid not in inside and not (pid in ps and (ours(ps, ps[pid]) or testing(pid)))
               for pid, name in awake())

def windows():  # the programs with a window on the screen now; None: could not look
    try:
        cg = ctypes.CDLL("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics"); cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
        V = ctypes.c_void_p
        cg.CGWindowListCopyWindowInfo.restype = V; cg.CGWindowListCopyWindowInfo.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
        cf.CFArrayGetCount.restype = ctypes.c_long; cf.CFArrayGetCount.argtypes = [V]
        cf.CFArrayGetValueAtIndex.restype = V; cf.CFArrayGetValueAtIndex.argtypes = [V, ctypes.c_long]
        cf.CFDictionaryGetValue.restype = V; cf.CFDictionaryGetValue.argtypes = [V, V]
        cf.CFNumberGetValue.argtypes = [V, ctypes.c_long, V]; cf.CFRelease.argtypes = [V]
        key, out, n = V.in_dll(cg, "kCGWindowOwnerPID"), set(), ctypes.c_int32()
        a = cg.CGWindowListCopyWindowInfo(1, 0)  # on the screen only
        if not a:
            return None
        for i in range(cf.CFArrayGetCount(a)):
            v = cf.CFDictionaryGetValue(cf.CFArrayGetValueAtIndex(a, i), key)
            if v and cf.CFNumberGetValue(v, 3, ctypes.byref(n)):
                out.add(n.value)
        cf.CFRelease(a); return out
    except (OSError, ValueError, AttributeError):
        return None

def shown(own):  # does one of these programs have a window? Stopped, it would look like a frozen app
    w = windows()
    return any(app(p) if w is None else p.pid in w for p in own)

def leaving():  # Ilja said they are leaving; over with the first real input after 3 minutes
    try:
        age = time.time() - os.path.getmtime(LEAVING)
    except OSError:
        return False
    if age > 180 and idle() < 30:
        os.remove(LEAVING); return False
    return True

def paused():  # Ilja's own pause button, with or without an end
    try:
        t = open(PAUSE).read().strip()
        if t and float(t) < time.time():
            os.remove(PAUSE); return False
        return True
    except ValueError:
        return True
    except OSError:
        return False

def swap_bad(r, limit):  # macOS leaves old pages in swap for hours: only a sign of trouble while memory is short too
    return r["swap"] > limit and (r["level"] < 50 or r["pressure"] > 1)

def short(r):  # macOS says "warning" for a long time after a rush: that counts only while little memory is free
    return r["level"] < STOP_LEVEL or r["pressure"] >= 4 or r["pressure"] > 1 and r["level"] < STOP_LEVEL + 10 or swap_bad(r, SWAP_STOP) or r["disk"] < DISK_STOP

def reading():
    s = os.statvfs(os.path.expanduser("~"))
    r = {"level": sysctl("kern.memorystatus_level", "i")[0], "pressure": sysctl("kern.memorystatus_vm_pressure_level", "i")[0],
         "swap": sysctl("vm.swapusage", "QQQIi")[2], "disk": s.f_bavail * s.f_frsize}
    r.update(fake()); return r

class P:
    __slots__ = ("pid", "ppid", "name", "start", "stopped")

def procs():  # every process, without starting one: about 1 ms
    n = libc.proc_listallpids(None, 0) + 64
    pids = (ctypes.c_int * n)(); n = libc.proc_listallpids(pids, ctypes.sizeof(pids))
    out, buf = {}, ctypes.create_string_buffer(136)
    for pid in pids[:n]:
        if libc.proc_pidinfo(pid, 3, ctypes.c_uint64(0), buf, 136) != 136:
            continue  # gone, or not ours to see
        b = buf.raw; p = P()
        p.pid, p.ppid, p.stopped = pid, struct.unpack_from("I", b, 16)[0], struct.unpack_from("I", b, 4)[0] == 4
        p.name = (b[64:96].split(b"\0")[0] or b[48:64].split(b"\0")[0]).decode(errors="ignore")
        p.start = struct.unpack_from("Q", b, 120)[0]
        out[pid] = p
    return out

def path(pid):
    b = ctypes.create_string_buffer(4096)
    return b.value.decode(errors="ignore") if libc.proc_pidpath(pid, b, 4096) > 0 else ""

def cwd(pid):  # PROC_PIDVNODEPATHINFO
    b = ctypes.create_string_buffer(2352)
    return b.raw[152:1176].split(b"\0")[0].decode(errors="ignore") if libc.proc_pidinfo(pid, 9, ctypes.c_uint64(0), b, 2352) == 2352 else ""

def footprint(pid):  # what Activity Monitor shows, compressed memory included
    b = (ctypes.c_uint64 * 64)()
    return b[9] if libc.proc_pid_rusage(pid, 0, b) == 0 else 0

def cpu(pid):  # seconds of processor time so far
    b = (ctypes.c_uint64 * 64)()
    return (b[2] + b[3]) * TICK if libc.proc_pid_rusage(pid, 0, b) == 0 else 0

def timebase():
    b = (ctypes.c_uint32 * 2)(); libc.mach_timebase_info(b); return b[0] / b[1] / 1e9
TICK = timebase()

class Load:
    """How many cores everything except our own work uses. Up at once, down slowly, so a short quiet moment frees nothing."""
    def __init__(self):
        self.t, self.busy, self.own, self.use = None, 0, {}, CORES
    def look(self, own):
        if FAKE:
            return fake().get("use", 0)
        b, n = (ctypes.c_uint32 * 4)(), ctypes.c_uint32(4)
        libc.host_statistics(HOST, 3, b, ctypes.byref(n))  # HOST_CPU_LOAD_INFO: user, system, idle, nice in 1/100 s, all cores
        t, busy = time.time(), (b[0] + b[1] + b[3]) / 100
        new = {(p.pid, p.start): cpu(p.pid) for p in own}
        if self.t and t > self.t:
            mine = sum(max(0, c - self.own.get(k, 0 if k[1] >= self.t - 1 else c)) for k, c in new.items())
            now = min(CORES, max(0, busy - self.busy - mine) / (t - self.t))
            self.use = now if now > self.use else self.use * 0.7 + now * 0.3
        self.t, self.busy, self.own = t, busy, new
        return self.use
HOST = libc.mach_host_self()

def share(use, away, r):  # how many cores our work may use at this moment
    n = CORES - use if away else min(BESIDE, CORES - SPARE - use)
    if paused():
        return 0
    if r["level"] < STOP_LEVEL + 10:
        n = min(n, 2)  # memory gets short: fewer compilers long before anything has to be ended
    return max(1, int(n + 0.5))

def room():  # the watchdog's latest answer: (cores, nobody there, analysis may work)
    try:
        if time.time() - os.path.getmtime(ROOM) < 20:
            d = json.load(open(ROOM)); return d["cores"], d["away"], d["quiet"]
    except (OSError, ValueError, KeyError):
        pass
    return 1, False, False

def rank(pid, away):  # background class = small cores and slow disk only; off while nobody is there
    libc.setpriority(4, pid, 0 if away else 0x1000)  # PRIO_DARWIN_PROCESS, PRIO_DARWIN_BG

def chain(ps, pid):  # the process and its parents
    seen = 0
    while pid in ps and pid > 1 and seen < 60:
        yield ps[pid]; pid = ps[pid].ppid; seen += 1

def units(progs):
    """The compilers, oldest first, each with what it started: clang waits for its own 'clang -cc1', so the two count as one and stop and go on together."""
    comp, out = {p.pid: p for p in progs if COMPILER.match(p.name)}, {}
    for p in comp.values():
        top, seen = p, 0
        while top.ppid in comp and seen < 60:
            top = comp[top.ppid]; seen += 1
        out.setdefault(top.pid, []).append(p)
    return [out[k] for k in sorted(out, key=lambda k: (comp[k].start, k))]

def tree(ps, root):
    kids = {}
    for p in ps.values():
        kids.setdefault(p.ppid, []).append(p)
    out, todo = [], [root]
    while todo:
        x = todo.pop()
        for k in kids.get(x, []):
            out.append(k); todo.append(k.pid)
    return out

def ours(ps, p):  # started by one of our threads or the runner, never by Ilja
    up = list(chain(ps, p.pid))
    if any(OUR_TOOL.search(path(a.pid)) for a in up[1:]):
        return True
    top = up[-1]  # its starter is gone: then the folder it works in or lives in decides
    return top.ppid == 1 and not app(top) and ((cwd(p.pid) + "/").startswith(OUR_DIRS) or path(p.pid).startswith(OUR_DIRS))

def app(p):  # a program with a window; Python calls itself Python.app, and Apple's tools live inside Xcode.app
    return ".app/" in path(p.pid).replace("/Python.app/", "/").replace(".app/Contents/Developer/", "/")

def groups(ps, inside):
    """Everything of ours outside the gate that is not a compiler, by the command it belongs to: {(pid, start): [programs]}"""
    out = {}
    for p in ps.values():
        if p.pid in inside or p.pid == os.getpid() or p.name == "ollama" or HEAVY.match(p.name) or not path(p.pid):
            continue
        if app(p) or OUR_TOOL.search(path(p.pid)) or p.name.startswith("Runner.") or not ours(ps, p):
            continue
        top = p
        for a in chain(ps, p.pid):
            if OUR_TOOL.search(path(a.pid)) or app(a):
                break
            top = a
        out.setdefault((top.pid, top.start), []).append(p)
    return out

def log(text):
    line = time.strftime("%d %b %H:%M:%S ") + text
    with open(LOG, "a") as f:
        f.write(line + "\n")
    return line

def send(pid, sig):
    try:
        os.kill(pid, sig)
    except OSError:
        pass

def end(ps_list, hard=False):  # ask first, then make sure
    was = {p.pid: p.start for p in ps_list}
    for pid in was:
        send(pid, signal.SIGKILL if hard else signal.SIGTERM); send(pid, signal.SIGCONT)
    t = time.time()
    while not hard and time.time() - t < 5:
        now = procs()
        if not any(i in now and now[i].start == s for i, s in was.items()):
            return
        time.sleep(0.5)
    now = procs()
    for i, s in was.items():
        if i in now and now[i].start == s:
            send(i, signal.SIGKILL)

def job():  # the job inside the gate, or None
    try:
        j = json.load(open(JOB)); os.kill(j["gate"], 0); return j
    except (OSError, ValueError, KeyError):
        return None

def ai_loaded(ps):  # the model itself is the 'runner' child of 'ollama serve'
    return [p for p in ps.values() if p.name == "ollama" and p.ppid in ps and ps[p.ppid].name == "ollama"]

def why_not(analysis=False, beside_ai=False):  # reasons a job may not start at this moment
    r, out = reading(), []
    if os.path.exists(OFF):
        out.append("the gate is closed: " + open(OFF).read().strip())
    if paused():
        out.append("Ilja paused all background work")
    if analysis and not room()[2]:
        out.append("Ilja is using the Mac, analysis waits")
    need = AWAY_LEVEL if (analysis or beside_ai) and room()[2] else START_LEVEL
    if r["level"] < need or r["pressure"] > 1:
        out.append(f"only {r['level']} % of memory free, {need} needed")
    if swap_bad(r, SWAP_START):
        out.append(f"{r['swap'] / GB:.1f} GB swapped out")
    if r["disk"] < DISK_START:
        out.append(f"only {r['disk'] / GB:.0f} GB of disk free, {DISK_START // GB} needed")
    if time.time() - (os.path.getmtime(BEAT) if os.path.exists(BEAT) else 0) > 60:
        out.append("the watchdog is not running")
    if not beside_ai and ai_loaded(procs()):
        out.append(AI_IN)
    return out

class Gate:
    """Holds the lock and looks after one job: its size, and as many compilers as the Mac can spare each second."""
    def __init__(self, name, jobs=CORES, mem=6, wait=8, analysis=False, beside_ai=False):
        self.analysis, self.beside_ai = analysis, beside_ai; self.name, self.mem = name, min(mem, 6) * GB
        self.jobs = max(1, min(jobs, CORES)); self.wait = wait * 60
        self.fd = None

    def enter(self):  # "" when inside, else the reason
        os.makedirs(HOME, exist_ok=True)
        f, t, said = open(LOCK, "a"), time.time(), None
        ask = os.path.join(HOME, "waiting-%d" % os.getpid())  # the watchdog frees the local AI's memory for it
        try:
            while True:
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB); mine = True
                except OSError:
                    mine = False
                if mine:
                    why = why_not(self.analysis, self.beside_ai)
                    if why == [AI_IN]:
                        open(ask, "w").close()
                    if not why:
                        self.fd = f; return ""
                    fcntl.flock(f, fcntl.LOCK_UN); why = "; ".join(why)
                else:
                    j = job() or {}; why = f"another job is running: {j.get('name', '?')}"
                if why != said:
                    print("gate: waiting, " + why, file=sys.stderr, flush=True); said = why
                if time.time() - t >= self.wait:
                    return why
                time.sleep(min(5, max(0.2, self.wait / 10)))
        finally:
            if os.path.exists(ask):
                os.remove(ask)

    def look_after(self, root, alive, group):
        """Until alive() is False. group: end everything under root (our own command); else only its heavy programs (the runner)."""
        json.dump({"gate": os.getpid(), "root": root, "name": self.name, "beside_ai": self.beside_ai, "since": time.time()}, open(JOB + ".new", "w"))
        os.rename(JOB + ".new", JOB)
        if os.path.exists(os.path.join(HOME, "stop")):
            os.remove(os.path.join(HOME, "stop"))  # meant for an earlier job
        log(f"start: {self.name} (up to {self.jobs} compile jobs, {self.mem / GB:.0f} GB)")
        t0, peak, over, reason, mine, was, most, least, stood = time.time(), 0, 0, "", {}, None, 0, CORES, False
        try:
            while alive():
                ps = procs(); kids = tree(ps, root)
                own = kids + ([ps[root]] if group and root in ps else [])
                mine = {p.pid: p.start for p in own if group or HEAVY.match(p.name)}
                size = sum(footprint(p.pid) for p in own); peak = max(peak, size)
                cores, away, quiet = room(); hold = self.analysis and not quiet or cores == 0
                if away != was:
                    was = away; log(f"{self.name}: " + ("nobody at the Mac, all it can give" if away else f"beside Ilja, {cores} cores now"))
                if hold != stood:
                    if hold and group and shown(own):  # never a dead window on Ilja's screen
                        reason = "Ilja paused all background work" if paused() else "Ilja is using the Mac and it has a window, which would look frozen"
                        end(own); break
                    stood = hold; log(f"{self.name}: " + ("stands still" + (", paused by Ilja" if paused() else " while Ilja uses the Mac") if hold else "goes on"))
                for p in own:
                    rank(p.pid, away)
                comp = units(own)
                over = (over or time.time()) if size > self.mem else 0
                may = 0 if hold else 1 if over or size > self.mem * 0.8 else min(self.jobs, cores); most, least = max(most, may), min(least, may)
                for i, u in enumerate(comp):  # the oldest go on, the others wait: 'make -j' cannot flood the Mac
                    for p in u:
                        if (i >= may) != p.stopped:
                            send(p.pid, signal.SIGSTOP if i >= may else signal.SIGCONT)
                for p in own:  # the rest of it stands still too
                    if not COMPILER.match(p.name) and p.name != "Runner.Worker" and (group or HEAVY.match(p.name)) and hold != p.stopped:
                        send(p.pid, signal.SIGSTOP if hold else signal.SIGCONT)
                if hold and size > OURS_BESIDE:
                    reason = f"Ilja is using the Mac and it held {size / GB:.1f} GB"
                elif over and time.time() - over > 15:
                    reason = f"it used {size / GB:.1f} GB, {self.mem / GB:.0f} allowed"
                elif os.path.exists(os.path.join(HOME, "stop")):
                    reason = open(os.path.join(HOME, "stop")).read().strip() or "stopped by the watchdog"
                if reason:
                    end([ps[i] for i in mine if i in ps]); break
                time.sleep(1)
        finally:
            now = procs()  # nothing of the job stays behind, not even stopped
            left = [now[i] for i, s in mine.items() if i in now and now[i].start == s and i != root]
            if left:
                end(left)
            for f in (JOB, os.path.join(HOME, "stop")):
                if os.path.exists(f):
                    os.remove(f)
            print(log(f"{'STOPPED' if reason else 'end'}: {self.name}{', ' + reason if reason else ''} "
                      f"({(time.time() - t0) / 60:.1f} min, at most {peak / GB:.1f} GB, {least} to {most} compilers)"), file=sys.stderr, flush=True)
        return reason

def run(a):
    if os.environ.get("FORTUAN_GATE"):  # already inside
        os.execvp(a.command[0], a.command)
    g = Gate(a.name or os.path.basename(a.command[0]), a.jobs, a.mem, a.wait, a.analysis, a.beside_ai)
    why = g.enter()
    if why:
        print("gate: NOT started, " + why + ". Use GitHub's Mac, or try later.", file=sys.stderr); return 75
    env = {**os.environ, "FORTUAN_GATE": "1", "CMAKE_BUILD_PARALLEL_LEVEL": str(g.jobs), "CARGO_BUILD_JOBS": str(g.jobs), "FN_JOBS": str(g.jobs)}
    c = subprocess.Popen(["/usr/bin/nice", "-n", "15"] + a.command, env=env, start_new_session=True)
    rank(c.pid, room()[1])  # beside Ilja the screen and the sound always go first; what it starts inherits this
    def leave(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, leave); signal.signal(signal.SIGHUP, leave)
    try:
        reason = g.look_after(c.pid, lambda: c.poll() is None, True)
    except KeyboardInterrupt:
        if c.poll() is None:
            end([p for p in procs().values() if p.pid == c.pid])
        return 130
    code = c.wait()
    return 75 if reason else code if code >= 0 else 128 - code

def runner_start(a):
    ps = procs(); up = [p.pid for p in chain(ps, os.getpid()) if p.name == "Runner.Worker"]
    if not up:
        print("gate: no runner job found"); return 1
    r, w = os.pipe(); os.set_inheritable(w, True)
    env = {k: v for k, v in os.environ.items() if k != "RUNNER_TRACKING_ID"}  # else the runner ends it with the first step
    name = "GitHub job " + os.environ.get("GITHUB_REF_NAME", "?") + " " + os.environ.get("GITHUB_RUN_ID", "")
    subprocess.Popen([sys.executable, os.path.abspath(__file__), "runner-hold", str(up[0]), str(w), name, str(a.wait)], env=env, pass_fds=(w,), start_new_session=True,
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(w); why = os.fdopen(r).read()
    if why != "ok":
        print(f"::error title=Mac mini gate::not started, {why or 'the gate failed'}. Start it with machine: github."); return 1
    print("gate: this job is in"); return 0

def runner_hold(worker, w, name, wait):
    rank(worker, False)
    g = Gate(name, wait=wait); why = g.enter()
    os.write(w, (why or "ok").encode()); os.close(w)
    if not why:
        start = procs()[worker].start
        def alive():
            p = procs().get(worker); return bool(p) and p.start == start
        g.look_after(worker, alive, False)

def analysis(state, gs, quiet, r, low, text):
    """Programs of ours that never asked the gate (Python, ffmpeg, a music AI): any that work long or hold much memory."""
    now, seen, size = time.time(), state.setdefault("seen", {}), {}
    for k in [k for k in seen if k not in gs]:
        del seen[k]
    state["mine"], held = [], []
    for k, own in gs.items():
        size[k] = sum(footprint(p.pid) for p in own); used = {p.pid: cpu(p.pid) for p in own}
        g = seen.setdefault(k, {"t": now, "used": used, "work": 0, "is": False})
        dt = now - g["t"]
        if dt >= 5 or FAKE:
            busy = sum(max(0, c - g["used"].get(i, 0)) for i, c in used.items()) / max(dt, 0.1)
            g["work"] = max(0, g["work"] + (dt if busy > 0.4 else -dt)); g["t"], g["used"] = now, used
        name = next((p.name for p in own if footprint(p.pid) * 2 > size[k]), own[0].name)
        git = name.startswith("git")  # short, and ended halfway it breaks a push: only its size and short memory count
        if not g["is"] and (g["work"] > OURS_LIGHT or size[k] > GB):
            g["is"] = True; log(f"counts as analysis, not started through the gate: {name}, {size[k] / GB:.1f} GB, in {cwd(own[-1].pid)}")
        if not g["is"]:
            continue
        rest = quiet or git
        why = (f"it held {size[k] / GB:.1f} GB, {OURS_MAX // GB} allowed" if size[k] > OURS_MAX else
               f"Ilja is using the Mac and it held {size[k] / GB:.1f} GB" if not rest and size[k] > OURS_BESIDE else
               "memory or disk is short" if low and state["low"] >= 3 and size[k] > GB // 2 or r["level"] < KILL_LEVEL else "")
        if why:
            log(f"STOPPED: {name}, {why} ({text})"); end(own, hard=low); continue
        state["mine"] += own
        if not rest:
            held += [p.pid for p in own]
        if g.get("held", False) == rest:
            g["held"] = not rest; log(f"{'goes on' if rest else 'held while Ilja uses the Mac'}: {name}")
        for p in own:
            rank(p.pid, quiet)
            if p.stopped == rest:
                send(p.pid, signal.SIGCONT if rest else signal.SIGSTOP)
    if held != state.get("held2", []):
        state["held2"] = held
        with open(HELD, "w") as f:
            json.dump(held, f)

def tick(state):
    """One look of the watchdog. Stops only our own heavy programs; Ilja's are never touched."""
    r = reading(); ps = procs(); j = job(); ai = ai_loaded(ps)
    low = short(r)
    inside = {p.pid for p in tree(ps, j["root"])} | {j["root"]} if j else set()
    state["low"] = state.get("low", 0) + 1 if low else 0
    text = f"{r['level']} % memory free, {r['swap'] / GB:.1f} GB swapped, {r['disk'] / GB:.0f} GB disk free"
    waiting = False
    for f in os.listdir(HOME):
        if f.startswith("waiting-"):
            try:
                os.kill(int(f[8:]), 0); waiting = True
            except (OSError, ValueError):
                os.remove(os.path.join(HOME, f))
    # the local AI: never beside a job, and only with room for it
    gone = leaving()
    here = idle() < AWAY and not gone
    # loading the model takes memory for a moment: with nobody there it gets about 6 s, unless it is really short
    dip = low and ai and not here and state["low"] < 4 and r["level"] >= 15 and r["pressure"] < 4 and r["disk"] >= DISK_STOP
    quiet = not here and not paused() and (gone or idle() >= QUIET)
    if quiet and not gone and time.time() - state.get("asked", 0) > 30:
        state["asked"], state["video"] = time.time(), watching(ps, inside)
    quiet = quiet and (gone or not state.get("video"))
    if low and ai and not dip:
        state["rest"] = time.time() + AI_REST
    need = 0 if ai else AI_LEVEL
    ai_no = ("Ilja paused all background work" if paused() else "Ilja is using the Mac" if not quiet else "a build is running or waiting" if j and not j.get("beside_ai") or waiting else
             "too little memory or disk" if low and not dip else "memory was short, it rests for 10 minutes" if state.get("rest", 0) > time.time() else
             f"{r['level']} % of memory free, {need} needed" if r["level"] < need else "")
    if ai_no:
        with open(NOAI, "w") as f:
            f.write(ai_no)
        if ai:
            log(f"local AI unloaded: {ai_no} ({text})"); end(ai, hard=low)
    elif os.path.exists(NOAI):
        os.remove(NOAI)
    # heavy programs of ours that did not come through the gate
    stray = [p for p in ps.values() if HEAVY.match(p.name) and p.pid not in inside and (FAKE or p.name != "clang-421") and ours(ps, p)]  # clang-421: the test's stand-in
    analysis(state, groups(ps, inside), quiet, r, low, text)
    # what Ilja's programs use right now decides how much ours may take
    use = state.setdefault("load", Load()).look([p for p in ps.values() if p.pid in inside] + stray + ai + state["mine"])
    cores = share(use, not here, r)
    with open(ROOM + ".new", "w") as f:  # ai: the part of the time the local AI may work
        json.dump({"cores": cores, "away": not here, "quiet": quiet, "use": round(use, 1), "ai": 1.0}, f)
    os.replace(ROOM + ".new", ROOM)
    state["busy"] = bool(j or stray or ai or state["mine"])
    # held back, not ended: it may be the build of a chat Ilja works in. All of them together get what is free (1 beside a job)
    may = 0 if low else 1 if j else cores
    comp = units(stray)
    state["held"] = [p.pid for u in comp[may:] for p in u]
    for n, u in enumerate(comp):
        for p in u:
            rank(p.pid, not here)
            if (n >= may) != p.stopped:
                send(p.pid, signal.SIGSTOP if n >= may else signal.SIGCONT)
    where = {cwd(u[0].pid) for u in comp[:1]}
    if comp and time.time() - state.get("told", 0) > 300:
        state["told"] = time.time(); log(f"held to {may} compilers, not started through the gate: {where.pop()} ({text})")
    # a small one (xcrun asking xcodebuild for a path) frees nothing: only what holds memory is ended
    heavy = [p for p in stray if footprint(p.pid) > GB // 20]
    if heavy and (r["level"] < KILL_LEVEL or state["low"] >= 4 and sum(footprint(p.pid) for p in heavy) > GB // 2):
        log(f"STOPPED, memory or disk is short: {', '.join(sorted({p.name for p in heavy}))} in {cwd(heavy[0].pid)} ({text})")
        end(heavy, hard=True)
    # memory runs low: our job goes, long before the Mac slows down
    if j and (state["low"] >= 2 or r["level"] < KILL_LEVEL):
        with open(os.path.join(HOME, "stop"), "w") as f:
            f.write("the Mac ran low: " + text)
        if state["low"] >= 4 or r["level"] < KILL_LEVEL:  # its gate did not manage
            end([p for p in ps.values() if p.pid in inside and HEAVY.match(p.name)], hard=True)
    open(BEAT, "w").close()

def watch():
    os.makedirs(HOME, exist_ok=True); log("watchdog started"); state = {}
    try:  # a watchdog that was killed may have left something held
        for pid in json.load(open(HELD)):
            send(pid, signal.SIGCONT)
    except (OSError, ValueError):
        pass
    def leave(*_):  # nothing stays held when the watchdog is taken away
        for pid in state.get("held", []) + state.get("held2", []):
            send(pid, signal.SIGCONT)
        sys.exit(0)
    signal.signal(signal.SIGTERM, leave)
    while True:
        try:
            tick(state)
            if os.path.getsize(LOG) > 1 << 20:
                os.replace(LOG, LOG + ".old")
        except Exception as e:
            try:
                log(f"watchdog: {e!r}")
            except OSError:
                pass
        time.sleep(2 if state.get("low") else 1 if state.get("held") or state.get("busy") else 5)

def status():
    j = job(); why = why_not(); r = reading()
    print(f"{r['level']} % memory free, pressure {r['pressure']}, {r['swap'] / GB:.1f} GB swapped, {r['disk'] / GB:.0f} GB disk free")
    c, away, quiet = room(); print(f"our work may use {c} of {CORES} cores now, " + ("nobody is at the Mac" if away else "beside Ilja") + "; local AI and analysis: " + ("yes" if quiet else "paused by Ilja" if paused() else "wait until nobody uses the Mac"))
    print(f"running: {j['name']}" if j else "running: nothing"); print("a job may start: " + ("no, " + "; ".join(why) if why else "yes"))
    if os.path.exists(LOG):
        print("".join(open(LOG).readlines()[-8:]), end="")

def main():
    import argparse
    if sys.argv[1:2] == ["runner-hold"]:
        return runner_hold(int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], float(sys.argv[5]))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); sub = ap.add_subparsers(dest="do", required=True)
    s = sub.add_parser("run"); s.add_argument("--name"); s.add_argument("--now", action="store_true", help="no longer needed: every job runs beside Ilja now")
    s.add_argument("--jobs", type=int, default=CORES); s.add_argument("--mem", type=float, default=6); s.add_argument("--wait", type=float, default=8, help="minutes")
    s.add_argument("command", nargs=argparse.REMAINDER)
    s.add_argument("--analysis", action="store_true", help="scans, listening, music AI: works only while nobody uses the Mac")
    s.add_argument("--beside-ai", action="store_true", help="a light job: the local AI may stay loaded beside it")
    sub.add_parser("away"); sub.add_parser("back")
    s = sub.add_parser("pause"); s.add_argument("hours", nargs="?", type=float); sub.add_parser("go")
    s = sub.add_parser("runner-start"); s.add_argument("--wait", type=float, default=10)
    sub.add_parser("status"); sub.add_parser("watch"); a = ap.parse_args()
    if a.do == "run":
        a.command = a.command[1:] if a.command[:1] == ["--"] else a.command
        if not a.command:
            ap.error("no command")
        return run(a)
    if a.do == "away":
        open(LEAVING, "w").close()
        return print("away: analysis and the local AI start now, until the mouse or keys move (after 3 minutes)")
    if a.do == "back":
        if os.path.exists(LEAVING):
            os.remove(LEAVING)
        return print("back")
    if a.do == "pause":
        with open(PAUSE, "w") as f:
            f.write(str(time.time() + a.hours * 3600) if a.hours else "")
        return print("everything of ours stands still" + (f" for {a.hours:g} h" if a.hours else " until 'gate.py go'"))
    if a.do == "go":
        if os.path.exists(PAUSE):
            os.remove(PAUSE)
        return print("background work may go on")
    return {"status": status, "watch": watch, "runner-start": lambda: runner_start(a)}[a.do]()

if __name__ == "__main__":
    sys.exit(main())
