#!/usr/bin/env python3
"""The use log of Fortuan (native/app/crash/use_log.h, docs/native-ui/use-log.md), read beside the app. No AI, no network, no libraries.

  use.py watch            one look: what is new since the last one; a trouble becomes a small text file. launchd runs it every minute
  use.py list             the troubles found, the most frequent first
  use.py tail [N]         the newest N lines (default 60)
  use.py around HH:MM[:SS] [SECONDS]   what was done around a time of day (today), default 60 seconds before and 20 after
  use.py install          Mac: switch the log on in Fortuan, and start watching (needs no password)
  use.py remove           stop watching (the log itself is switched off in Fortuan)

Folders: FORTUAN_USE_LOG (the log, default Fortuan's settings folder) and FORTUAN_TROUBLES (what is found)."""
import datetime, json, os, re, struct, subprocess, sys, time
from pathlib import Path

HOME = Path.home()
SETTINGS = HOME / "Library/Application Support/Fortuan Native"
LOG = Path(os.environ.get("FORTUAN_USE_LOG", SETTINGS / "use-log"))
OUT = Path(os.environ.get("FORTUAN_TROUBLES", LOG / "troubles"))
LABEL = "com.fortuan.use-log"
KEEP = 200            # trouble files
HANG = 3.0            # seconds one thing may take
STALL = 400           # ms: shorter ones stay in the log only
GAPS, SLOW = 8, 5     # sound gaps, and seconds with slow pictures (worst over 50 ms), within SPAN seconds
SPAN = 300
UNDOS = 5             # in ten seconds
DEAD = 4              # presses on the same thing in four seconds, and nothing came of them


class File:
    """One file: head (pid, start, busy, used) and its lines."""

    def __init__(self, path):
        self.path, self.ok, self.lines = path, False, []
        with open(path, "rb") as f:
            head = f.read(64)
            if len(head) < 64 or head[:7] != b"FNUSE1\n":
                return
            self.pid, self.start, self.busy, self.used = struct.unpack_from("<QQII", head, 8)
            self.raw = f.read(max(0, self.used - 64))
        self.ok = True

    def read(self, since=0):
        """Lines from byte `since` on, as (ms since 1970, kind, text); returns where it stopped."""
        cut = self.raw.rfind(b"\n") + 1
        for l in self.raw[since:cut].decode("utf-8", "replace").splitlines():
            p = l.split(" ", 2)
            if len(p) == 3 and p[0].isdigit():
                self.lines.append((self.start + int(p[0]), p[1], p[2]))
        return cut


def files():
    return sorted(LOG.glob("*.use")) if LOG.is_dir() else []


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True


def clock(ms, day=False):
    t = datetime.datetime.fromtimestamp(ms / 1000)
    return t.strftime("%d %b %H:%M:%S" if day else "%H:%M:%S.") + ("" if day else "%d" % (ms % 1000 // 100))


def text(lines):
    return "\n".join("%s  %-6s %s" % (clock(t), k, w) for t, k, w in lines)


def find(lines):
    """The troubles in some lines, as (when, kind, what). Every rule is one a person would call trouble; add rules here."""
    out, gaps, slow, undo, press = [], [], [], [], []
    began = -1e18
    for t, k, w in lines:
        if k == "start":
            began = t
        elif k == "gap":
            gaps = [g for g in gaps if t - g[0] < SPAN * 1000] + [(t, int(w.split()[0]))]
            if sum(n for _, n in gaps) >= GAPS:
                out.append((t, "gaps", "the sound had gaps"))
                gaps = []
        elif k == "slow":
            m = re.search(r"worst (\d+) ms", w)
            if m and int(m[1]) > 50 and t - began > 15000:
                slow = [s for s in slow if t - s < SPAN * 1000] + [t]
                if len(slow) >= SLOW:
                    out.append((t, "slow", "pictures came late"))
                    slow = []
        elif k == "stall":
            m = re.match(r"(\d+) ms in (.*)", w)
            if m and int(m[1]) >= STALL and t - began > 15000:
                out.append((t, "stall", "it stood still in " + m[2] + after(lines, t)))
        elif k == "says" and w[:1].isdigit() and int(w[0]) >= 3:
            out.append((t, "error", re.sub(r"\d+", "#", w[2:])[:90]))
        if k == "do" and w == "command edit.undo":
            undo = [u for u in undo if t - u < 10000] + [t]
            if len(undo) >= UNDOS:
                out.append((t, "undo", "undone %d times in a row" % UNDOS))
                undo = []
        if k == "press":
            m = re.match(r"(\S+)(?: x\d+)? (-?\d+),(-?\d+) (.*)", w)
            if not m:
                continue
            x, y, thing = int(m[2]), int(m[3]), m[4]
            press = [p for p in press if t - p[0] < 4000 and p[1] == thing and abs(p[2] - x) + abs(p[3] - y) < 8] + [(t, thing, x, y)]
            if len(press) >= DEAD:
                out.append((t, "nothing", "pressed again and again, nothing happened: " + thing[:70]))
                press = []
        elif k in ("do", "edit", "drag", "says", "wheel", "key"):
            press = []
    return out


def after(lines, t):
    """What was done last before a time."""
    for a, k, w in reversed(lines):
        if a <= t and k in ("do", "edit"):
            return ", after " + re.sub(r"(=)\S+", r"\1", w.split(" | ")[0])[:60] if t - a < 5000 else ""
    return ""


def note(book, when, kind, what, lines, more=""):
    """One trouble: counted, and written with what was done before it, once an hour for the same one."""
    e = book["seen"].setdefault(kind + ": " + what, {"n": 0, "wrote": 0, "first": when})
    e["n"] += 1
    e["last"] = when
    if when - e["wrote"] < 3600000 and e["wrote"]:
        return
    e["wrote"] = when
    OUT.mkdir(parents=True, exist_ok=True)
    near = [l for l in lines if when - 60000 <= l[0] <= when + 5000][-120:]
    about = next((w for _, k, w in lines if k == "start"), "")
    state = next((w for t, k, w in reversed(lines) if k == "state" and t <= when), "")
    e["file"] = datetime.datetime.fromtimestamp(when / 1000).strftime("%Y-%m-%d %H.%M.%S ") + kind + ".txt"
    (OUT / e["file"]).write_text("%s\n%s, %s\n%s\nSong: %s\n\n%s\n%s" % (what, kind, clock(when, True), about, state, text(near), more), encoding="utf-8")


def crash_report(when):
    """The system's own report of a crash at that time, its first part."""
    try:
        for p in sorted((HOME / "Library/Logs/DiagnosticReports").glob("Fortuan*.ips"), key=lambda p: -p.stat().st_mtime)[:3]:
            if abs(p.stat().st_mtime - when / 1000) < 180:
                return "\nThe system's report: %s\n" % p
    except OSError:
        pass
    return ""


def sample(pid):
    """Where the program is standing right now (Mac)."""
    try:
        p = subprocess.run(["/usr/bin/sample", str(pid), "1", "-mayDie"], capture_output=True, text=True, timeout=20)
        return "\nWhere it stands:\n" + "\n".join(p.stdout.splitlines()[:140])
    except (OSError, subprocess.SubprocessError):
        return ""


def watch():
    mark = LOG / "watched.json"
    all_ = files()
    if not all_:
        return
    try:
        book = json.loads(mark.read_text())
    except (OSError, ValueError):
        book = {"at": {}, "seen": {}}
    names = {p.name for p in all_}
    book["at"] = {k: v for k, v in book["at"].items() if k in names}
    before = json.dumps(book)
    for i, p in enumerate(all_):
        was = book["at"].get(p.name, {"to": 0, "closed": False, "told": 0})
        if was["closed"]:
            continue
        try:
            f = File(p)
        except OSError:
            continue
        if not f.ok:
            book["at"][p.name] = {**was, "closed": True}
            continue
        # some of what was read already comes along: a trouble can begin before the last look. It counts once (told)
        to = f.read()
        new = [x for x in find(f.lines) if x[0] > was["told"]] if to > was["to"] else []
        told = max([x[0] for x in new] + [was["told"]])
        for when, kind, what in new:
            note(book, when, kind, what, f.lines)
        # a hang: the same thing since more than HANG seconds, seen twice
        if f.busy and alive(f.pid) and time.time() * 1000 - f.start - f.busy > HANG * 1000:
            time.sleep(1.5)
            if File(p).busy == f.busy and was.get("hung") != f.busy:
                when = f.start + f.busy
                note(book, when, "hang", "it hangs" + after(f.lines, when), f.lines, sample(f.pid))
                was["hung"] = f.busy
        last = f.lines[-1] if f.lines else (f.start, "", "")
        stem = p.name.rsplit("-", 1)[0]
        goes_on = any(q.name.startswith(stem + "-") for q in all_[i + 1:])
        closed = last[1] == "end" or goes_on or not alive(f.pid)
        if closed and last[1] != "end" and not goes_on:
            how = "it ended without closing" + ("" if f.busy else ", while it was waiting")
            note(book, last[0], "crash", how + after(f.lines, last[0]), f.lines, crash_report(last[0]))
        book["at"][p.name] = {**was, "to": to, "told": told, "closed": closed}
    if json.dumps(book) == before:
        return
    tmp = mark.with_suffix(".tmp")
    tmp.write_text(json.dumps(book))
    tmp.replace(mark)
    if OUT.is_dir() and book["seen"]:
        for p in sorted(OUT.glob("20*.txt"))[:-KEEP]:
            p.unlink()
        (OUT / "List.txt").write_text(listing(book), encoding="utf-8")


ORDER = ["crash", "hang", "error", "gaps", "stall", "slow", "nothing", "undo"]


def listing(book):
    rows = sorted(book["seen"].items(), key=lambda x: (ORDER.index(x[0].split(":")[0]), -x[1]["n"]))
    return "\n".join("%4d x  %s  (last %s, %s)" % (e["n"], k, clock(e["last"], True), e.get("file", "")) for k, e in rows) + "\n"


def newest():
    out = []
    for p in reversed(files()):
        f = File(p)
        if f.ok:
            f.read()
            out = f.lines + out
        if len(out) > 20000:
            break
    return out


def install():
    LOG.mkdir(parents=True, exist_ok=True)
    (LOG / "on").touch()
    me = LOG / "use.py"  # a copy: the repository's folder comes and goes, and macOS keeps launchd out of the Desktop
    if Path(__file__).resolve() != me.resolve():
        me.write_bytes(Path(__file__).read_bytes())
    plist = HOME / "Library/LaunchAgents" / (LABEL + ".plist")
    plist.parent.mkdir(exist_ok=True)
    OUT.mkdir(exist_ok=True)
    way = HOME / "Desktop/Fortuan/Troubles"  # a way in from the folder Ilja keeps; the watcher itself may not write to the Desktop
    if way.parent.is_dir() and not way.exists():
        way.symlink_to(OUT)
    plist.write_text('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
                     "<plist version=\"1.0\"><dict><key>Label</key><string>%s</string><key>ProgramArguments</key><array><string>/usr/bin/python3</string><string>%s</string><string>watch</string></array>"
                     "<key>StartInterval</key><integer>60</integer><key>ProcessType</key><string>Background</string><key>LowPriorityIO</key><true/><key>Nice</key><integer>19</integer></dict></plist>\n" % (LABEL, me))
    who = "gui/%d" % os.getuid()
    subprocess.run(["launchctl", "bootout", who + "/" + LABEL], capture_output=True)
    subprocess.run(["launchctl", "bootstrap", who, str(plist)], check=True)
    print("Watching. Troubles go to %s. Fortuan records from its next start." % OUT)


def remove():
    subprocess.run(["launchctl", "bootout", "gui/%d/%s" % (os.getuid(), LABEL)], capture_output=True)
    (HOME / "Library/LaunchAgents" / (LABEL + ".plist")).unlink(missing_ok=True)


def main(a):
    what = a[0] if a else ""
    if what == "watch":
        watch()
    elif what == "list":
        print(listing(json.loads((LOG / "watched.json").read_text())), end="")
    elif what == "tail":
        print(text(newest()[-(int(a[1]) if len(a) > 1 else 60):]))
    elif what == "around" and len(a) > 1:
        h = [int(x) for x in a[1].split(":")] + [0]
        t = datetime.datetime.now().replace(hour=h[0], minute=h[1], second=h[2], microsecond=0).timestamp() * 1000
        s = int(a[2]) if len(a) > 2 else 60
        print(text([l for l in newest() if t - s * 1000 <= l[0] <= t + 20000]))
    elif what == "install":
        install()
    elif what == "remove":
        remove()
    else:
        print(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
