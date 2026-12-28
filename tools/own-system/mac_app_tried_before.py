#!/usr/bin/env python3
"""Has this same app code passed every trial before? Writes tried=<run id> for the workflow, or nothing: then all of them run.
Also package=yes when that run still holds the package it made: the same code, so the release gets that very file.
Same means, byte for byte, the whole folder tools/own-system/mac-app and what the workflow's job "trial" runs, and on which
machine. This file is outside that folder, so that a change here does not count. Any doubt counts as no."""
import base64, json, os, re, subprocess

FOLDER, FLOW = "tools/own-system/mac-app", ".github/workflows/own-system-mac-app.yml"
REPO = os.environ["GITHUB_REPOSITORY"]


def api(path):
    return json.loads(subprocess.run(["gh", "api", f"repos/{REPO}/{path}"], check=True, capture_output=True, text=True).stdout)


def trial_job(flow):
    """The trials' machine, list and steps out of the workflow's text."""
    job = re.search(r"^  trial:.*?(?=^  mac:)", flow, re.S | re.M).group(0)
    return re.search(r"runs-on: (\S+)", job).group(1), job[job.index("        part: "):]


def code(sha):
    up, name = os.path.split(FOLDER)
    folder = next(e["sha"] for e in api(f"contents/{up}?ref={sha}") if e["name"] == name)
    return folder, trial_job(base64.b64decode(api(f"contents/{FLOW}?ref={sha}")["content"]).decode())


def trials():
    wanted = json.loads(re.search(r"inputs\.parts \|\| '(\[.*?\])'", open(FLOW).read()).group(1))
    assert len(wanted) > 1
    return {f"trial ({w})" for w in wanted}


def before():
    now, wanted = code(os.environ["GITHUB_SHA"]), trials()
    flow = os.path.basename(FLOW)
    for run in api(f"actions/workflows/{flow}/runs?branch=main&event=workflow_dispatch&status=success&per_page=30")["workflow_runs"]:
        if run["head_repository"]["full_name"] != REPO or str(run["id"]) == os.environ.get("GITHUB_RUN_ID"):
            continue
        jobs = api(f"actions/runs/{run['id']}/jobs?per_page=100")["jobs"]
        if wanted <= {j["name"] for j in jobs if j["conclusion"] == "success"} and code(run["head_sha"]) == now:
            return run["id"]
    return None


if __name__ == "__main__":
    try:
        found = before()
    except Exception as e:   # the trials then run, which is always right
        print(f"::warning::could not look for an earlier run: {e}")
        found = None
    if found:
        print(f"::notice::all trials passed on this same code in run {found}")
        with open(os.environ["GITHUB_OUTPUT"], "a") as f:
            f.write(f"tried={found}\n")
            try:
                if any(a["name"] == "Fortuan-OS-MacBook-app" and not a["expired"] for a in api(f"actions/runs/{found}/artifacts")["artifacts"]):
                    f.write("package=yes\n")
            except Exception as e:   # then it is built again
                print(f"::warning::could not look for its package: {e}")
    else:
        print("not tried before: all trials run")
