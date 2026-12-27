#!/usr/bin/env python3
"""The worst first, from a sound_audit.cpp table. Two tables: what changed between them.

    python3 tools/native-lab/sound_audit_report.py NOW.tsv [BEFORE.tsv] > report.md
"""
import csv
import statistics
import sys

# Fold-back can only be read where the device does not move time or pitch and has no tail of its own.
# Devices whose job is new frequencies under a tone (gates that chop it, frequency shifters) are not read.
FOLD_FX = "eq drive filter filter2 comp ott limit clip gate mband trans deess reson duck glue sat dbus util imager crush bsig obsid comb".split()
DIRTY_ON_PURPOSE = ("crush", "bsig")


def load(path):
    rows = []
    with open(path, newline="") as f:
        for r in csv.DictReader(f, delimiter="\t"):
            for k, v in r.items():
                if k not in ("kind", "type", "preset"):
                    r[k] = float(v) if v else None
            rows.append(r)
    return rows


def by_type(rows, kind):
    out = {}
    for r in rows:
        if r["kind"] == kind:
            out.setdefault(r["type"], []).append(r)
    return out


def vals(rs, k):
    return [r[k] for r in rs if r[k] is not None]


def med(rs, k):
    v = vals(rs, k)
    return statistics.median(v) if v else None


def top(rs, k, low=False):
    v = [r for r in rs if r[k] is not None]
    return (min if low else max)(v, key=lambda r: r[k]) if v else None


def fmt(v, d=1):
    return "-" if v is None else f"{v:.{d}f}"


def table(head, rows):
    print("| " + " | ".join(head) + " |")
    print("|" + "---|" * len(head))
    for r in rows:
        print("| " + " | ".join(str(c) for c in r) + " |")
    print()


def report(rows):
    fx, inst = by_type(rows, "fx"), by_type(rows, "inst")
    everything = [("effect", t, rs) for t, rs in fx.items()] + [("instrument", t, rs) for t, rs in inst.items()]
    print(f"{len(rows)} cases: {len(fx)} effects, {len(inst)} instruments. 48 kHz, blocks of 128.\n")

    print("## CPU with sound running (ms of one core per second of sound; 1000 = a whole core)\n")
    w = sorted(everything, key=lambda e: -(top(e[2], "ms") or {"ms": 0})["ms"])[:20]
    table(["device", "median", "worst", "worst preset"],
          [[f"{t} ({k})", fmt(med(rs, "ms")), fmt(top(rs, "ms")["ms"]), top(rs, "ms")["preset"]] for k, t, rs in w])

    print("## Cost that stays when the input or the keys are silent (10 s later)\n")
    w = sorted(everything, key=lambda e: -(top(e[2], "idle") or {"idle": 0})["idle"])
    w = [e for e in w if top(e[2], "idle") and top(e[2], "idle")["idle"] > 1.0][:20]
    table(["device", "idle median", "idle worst", "worst preset", "its level then, dBFS"],
          [[f"{t} ({k})", fmt(med(rs, "idle")), fmt(top(rs, "idle")["idle"]), top(rs, "idle")["preset"], fmt(top(rs, "idle")["rest"], 0)]
           for k, t, rs in w])

    print("## Fold-back and noise, effects (dB under the whole; lower is cleaner; the reading's floor is about -91)\n")
    w = []
    for t, rs in fx.items():
        if t in FOLD_FX and top(rs, "fold2"):
            w.append((t, rs))
    w.sort(key=lambda e: -med(e[1], "fold2"))
    table(["effect", "hot 6311 Hz median", "worst", "997 Hz median", "worst", "worst preset at 6311", "dirty on purpose"],
          [[t, fmt(med(rs, "fold2")), fmt(top(rs, "fold2")["fold2"]), fmt(med(rs, "fold1")), fmt(top(rs, "fold1")["fold1"]),
            top(rs, "fold2")["preset"], "yes" if t in DIRTY_ON_PURPOSE else ""] for t, rs in w[:25]])

    print("## Fold-back, instruments: under the note at 48 kHz and gone at 96 kHz\n")
    print("Counted: over -50 dB under the whole at 48 kHz and at least 10 dB less at 96 kHz. Physical models can also differ with the rate for other reasons.\n")
    w = []
    for t, rs in inst.items():
        for key, note in (("low1", "C6"), ("low2", "C7")):
            read = [r for r in rs if r[key] is not None and r[key + "_96"] is not None]
            bad = [r for r in read if r[key] > -50 and r[key] - r[key + "_96"] >= 10]
            if bad:
                q = top(bad, key)
                w.append((q[key], t, note, len(bad), len(read), statistics.median(r[key] for r in bad), q))
    w.sort(key=lambda e: -e[0])
    table(["instrument", "note", "presets", "median of those, dB", "worst at 48", "same at 96", "worst preset"],
          [[t, note, f"{n} of {m}", fmt(mid), fmt(v), fmt(q["low1_96" if note == "C6" else "low2_96"]), q["preset"]] for v, t, note, n, m, mid, q in w])

    print("## Plain oscillators: what sounds under the note (dB under the whole)\n")
    table(["instrument", "C6 median", "C7 median", "C8 median"],
          [[t, fmt(med(inst[t], "low1")), fmt(med(inst[t], "low2")), fmt(med(inst[t], "low3"))]
           for t in "saw square pad strings pluck keys bass reese fm6 wtab sbass".split() if t in inst])

    print("## Level jump when an effect preset is switched in (LUFS out against in)\n")
    w = []
    for t, rs in fx.items():
        v = vals(rs, "lufs")
        if v:
            w.append((max(v) - min(v), t, rs))
    w.sort(key=lambda e: -max(abs(x) for x in vals(e[2], "lufs")))
    table(["effect", "median", "loudest", "its preset", "quietest", "its preset", "presets over +3 or under -6"],
          [[t, fmt(med(rs, "lufs")), fmt(top(rs, "lufs")["lufs"]), top(rs, "lufs")["preset"], fmt(top(rs, "lufs", True)["lufs"]),
            top(rs, "lufs", True)["preset"], sum(1 for x in vals(rs, "lufs") if x > 3 or x < -6)] for _, t, rs in w[:25]])

    print("## Loudness spread between an instrument's presets (LUFS of the same chord)\n")
    w = []
    for t, rs in inst.items():
        v = [x for x in vals(rs, "lufs") if x > -60]
        if len(v) > 3:
            v.sort()
            w.append((v[int(.95 * (len(v) - 1))] - v[int(.05 * (len(v) - 1))], t, rs, v))
    w.sort(key=lambda e: -e[0])
    table(["instrument", "spread of 9 in 10", "median", "quietest", "loudest", "silent with the chord"],
          [[t, fmt(s), fmt(statistics.median(v)), fmt(v[0]), fmt(v[-1]), sum(1 for x in vals(rs, "lufs") if x <= -60)] for s, t, rs, v in w[:25]])

    def flagged(title, key, test, note, unit, order):
        print(f"## {title}\n\n{note}\n")
        w = []
        for k, t, rs in everything:
            bad = [r for r in rs if r[key] is not None and test(r)]
            if bad:
                b = max(bad, key=lambda r: order(r[key]))
                w.append((order(b[key]), k, t, len(bad), len(rs), b))
        w.sort(key=lambda e: -e[0])
        table(["device", "presets past it", f"worst, {unit}", "worst preset"],
              [[f"{t} ({k})", f"{n} of {m}", fmt(b[key]), b["preset"]] for _, k, t, n, m, b in w[:25]])

    flagged("Lopsided left and right", "bal", lambda r: abs(r["bal"]) > 2 and (r["peak"] or -99) > -50,
            "Right side against left, past 2 dB.", "dB", abs)
    flagged("Lost in mono", "mono", lambda r: r["mono"] > 4 and (r["peak"] or -99) > -50,
            "Level lost when both sides are added, past 4 dB.", "dB", lambda v: v)
    flagged("Sound with nothing going in", "noise", lambda r: r["noise"] > -90,
            "Silence in (effects) or no key (instruments), past -90 dBFS. Some do it on purpose.", "dBFS", lambda v: v)
    flagged("Peak over +6 dBFS", "peak", lambda r: r["peak"] > 6, "Out of a signal at about -5 dBFS, or a four-note chord.", "dBFS", lambda v: v)
    flagged("Offset that stays after the sound stops (effects)", "after", lambda r: r["after"] > -60,
            "Mean of the 30th second, the input silent since the 2nd.", "dBFS", lambda v: v)
    flagged("Offset (DC) while sound runs", "dc", lambda r: r["dc"] > -40 and (r["peak"] or -99) > -50, "Mean of the output past -40 dBFS.", "dBFS", lambda v: v)

    print("## Silent and still running (output exactly zero from 11 s, over 0.5 ms per second of sound)\n")
    w = []
    for k, t, rs in everything:
        bad = [r for r in rs if r["idle"] is not None and r["idle"] > .5 and r["rest"] is not None and r["rest"] <= -200]
        if bad:
            w.append((statistics.median(r["idle"] for r in bad), k, t, len(bad), len(rs), max(r["idle"] for r in bad)))
    w.sort(key=lambda e: -e[0])
    table(["device", "presets", "median ms", "worst ms"], [[f"{t} ({k})", f"{n} of {m}", fmt(mid), fmt(worst)] for mid, k, t, n, m, worst in w[:30]])


def keyed(rows):   # two presets of one device can share a name: told apart by their order
    seen, out = {}, {}
    for r in rows:
        k = (r["kind"], r["type"], r["preset"])
        seen[k] = seen.get(k, 0) + 1
        out[k + (seen[k],)] = r
    return out


def compare(now, before):
    old = keyed(before)
    now = keyed(now)
    print("## Changes against the earlier table\n")
    limits = {"after": ("offset after stop, dB", 6), "dc": ("offset, dB", 6), "ms": ("CPU, ms", None), "idle": ("idle, ms", None), "fold1": ("fold 997, dB", 3), "fold2": ("fold 6311, dB", 3),
              "low2": ("under C7, dB", 3), "lufs": ("loudness, LU", .5), "bal": ("balance, dB", .5), "mono": ("mono loss, dB", .5),
              "peak": ("peak, dB", .5), "noise": ("noise, dB", 6)}
    for key, (label, lim) in limits.items():
        w = []
        for k, r in now.items():
            q = old.get(k)
            if not q or r.get(key) is None or q.get(key) is None:
                continue
            d = r[key] - q[key]
            if lim is None:
                if abs(d) < 1 or abs(d) < .25 * max(q[key], 1):
                    continue
            elif abs(d) < lim or (key in ("fold1", "fold2", "low2", "noise") and max(r[key], q[key]) < -85) or (key in ("after", "dc") and max(r[key], q[key]) < -70):
                continue
            w.append((abs(d), r, q[key], r[key]))
        if not w:
            continue
        w.sort(key=lambda e: -e[0])
        print(f"### {label}: {len(w)} cases changed\n")
        table(["device", "preset", "before", "now"], [[r["type"], r["preset"], fmt(a), fmt(b)] for _, r, a, b in w[:20]])
    gone = set(old) - set(now)
    if gone:
        print(f"{len(gone)} cases of the earlier table are not in this one.\n")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rows = load(sys.argv[1])
    if len(sys.argv) > 2:
        compare(rows, load(sys.argv[2]))
    else:
        report(rows)
