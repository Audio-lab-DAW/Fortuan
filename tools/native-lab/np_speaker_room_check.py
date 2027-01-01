"""Measure speakers through the engine command path on the null device."""
import json
import os
from pathlib import Path
import subprocess
import time

here = Path(__file__).resolve().parent
os.environ.update(AL_NULL_OUT_CH="4", AL_NULL_MIC_ALL="96", AL_NULL_MIC_DROP="3")
source = (here / "engine_project_test.py").read_text().split("results = []", 1)[0]
source = source.replace(
    'if "ev" in m: continue',
    'if "ev" in m: self.events = getattr(self, "events", []) + [m]; continue',
)
helpers = {"__file__": str(here / "engine_project_test.py")}
exec(compile(source, helpers["__file__"], "exec"), helpers)

e = helpers["Engine"]()


def room(action="status", **args):
    return e.cmd(cmd="speakerroom", action=action, **args)


def result():
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        for event in getattr(e, "events", []):
            if event["ev"] == "speakerroom":
                e.events.remove(event)
                return event
        time.sleep(0.05)
    raise AssertionError("speaker calibration did not finish")


def check(ok, label, actual):
    if not ok:
        raise AssertionError(f"{label}: {actual}")
    print(f"ok {label}", flush=True)


try:
    opened = e.cmd(cmd="open", rate=48000, buffer=256)
    check(opened.get("ok"), "null device opens", opened)
    speakers = [{"id": "small", "ch": 0, "l": 1, "r": 0}, {"id": "large", "ch": 3, "l": 0, "r": 1}]
    setup = e.cmd(cmd="speakers", list=json.dumps(speakers))
    check(setup.get("ok"), "two separate outputs", setup)

    started = room("measure")
    check(started.get("ok"), "measure each physical output", started)
    blocked_export = e.cmd(cmd="bounce")
    check(blocked_export.get("error") == "speaker calibration is running", "export is blocked during measurement", blocked_export)
    blocked_record = e.cmd(cmd="record")
    check(blocked_record.get("error") == "speaker calibration is running", "recording is blocked during measurement", blocked_record)
    event = result()
    status = room()
    check(event.get("ok") and [x["ch"] for x in status.get("curves", [])] == [0, 3],
          "the microphone identifies both outputs, including output four", (event, status))
    check(status["changes"][-1]["timeMs"] > 0 and status["changes"][-1]["ids"] == ["small", "large"],
          "measurement logged with time and speakers", status)

    frozen = room("freeze", on=True)
    refused = room("measure")
    refused_clear = room("clear")
    refused_undo = room("undo")
    check(frozen.get("frozen") and all(r.get("ok") is False for r in (refused, refused_clear, refused_undo))
          and room()["curves"] == status["curves"], "frozen curves hold", (frozen, refused, refused_clear, refused_undo))
    unfrozen = room("freeze", on=False)
    started = room("measure", id="small")
    check(started.get("ok") and room("stop").get("ok"), "stop a measurement", started)
    cancelled = result()
    check(cancelled.get("ok") is False and room()["curves"] == status["curves"],
          "cancellation leaves the previous curves", cancelled)

    started = room("measure", id="small")
    reopened = e.cmd(cmd="input", on=True, uid="al-null-1")
    check(started.get("ok") and reopened.get("ok"), "reopen the mic during calibration", (started, reopened))
    interrupted = result()
    check(interrupted.get("ok") is False and room()["changes"] == unfrozen["changes"]
          and e.cmd(cmd="status").get("inputOn"), "an input restart cancels calibration and leaves the new stream open", interrupted)

    bass = room("bass", **{"from": "small", "to": "large", "hz": 95})
    check(bass.get("bass") == {"from": "small", "to": "large", "hz": 95},
          "explicit bass transfer", bass)
    undo = room("undo")
    check(undo.get("bass", {}).get("hz") == 0 and undo.get("curves") == status["curves"],
          "undo restores the previous correction", undo)
    cleared = room("clear")
    restored = room("undo")
    check(cleared.get("curves") == [] and restored.get("curves") == status["curves"],
          "clearing and undo restore the complete measured batch", (cleared, restored))
finally:
    e.p.stdin.close()
    try:
        e.p.wait(timeout=10)
    except subprocess.TimeoutExpired:
        e.p.kill()
        e.p.wait()
