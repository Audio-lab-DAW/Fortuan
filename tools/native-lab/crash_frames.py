"""Where a check of ours crashed on a Mac: the newest crash report of a program, for a public log. Only our own functions and the
system's are named; whatever else is in the stack (a plug-in) is "other". crash_frames.py al-apart-check [hours]"""
import json, os, re, sys, time
name, hours = sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 1
d = os.path.expanduser("~/Library/Logs/DiagnosticReports")
found = [os.path.join(d, f) for f in (os.listdir(d) if os.path.isdir(d) else []) if f.startswith(name) and f.endswith(".ips")]
found = sorted((f for f in found if time.time() - os.path.getmtime(f) < hours * 3600), key=os.path.getmtime)
print(len(found), "crash reports of", name)
SYSTEM = re.compile(r"^(/usr/lib/|/System/)")
for f in found[-3:]:
    text = open(f, errors="replace").read(); body = json.loads(text[text.index("\n"):])
    imgs = body.get("usedImages", [])
    print("--", time.strftime("%H:%M:%S", time.localtime(os.path.getmtime(f))), "UTC offset", time.strftime("%z"), body.get("exception", {}).get("type"), body.get("exception", {}).get("signal"), "parent:", body.get("parentProc") == name)
    for frames in [body.get("lastExceptionBacktrace") or []] + [t["frames"] for t in body.get("threads", []) if t.get("triggered")]:
        for k, r in enumerate(frames[:30]):
            i = imgs[r["imageIndex"]] if r.get("imageIndex", -1) < len(imgs) else {}
            p = i.get("path", ""); ours = i.get("name") == name
            print("  %2d %s" % (k, (i.get("name", "?") + "  " + str(r.get("symbol", hex(r.get("imageOffset", 0))))[:120]) if ours or SYSTEM.match(p) else "other"))
        print("  .")
