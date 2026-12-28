#!/usr/bin/env python3
"""Has this same app code passed every trial before? Writes tried=<run id> for the workflow, or nothing: then all of them run.
Same means the whole folder tools/own-system/mac-app and the workflow file, byte for byte. Any doubt counts as no."""
import json, os, re, subprocess

FOLDER, FLOW = "tools/own-system/mac-app", ".github/workflows/own-system-mac-app.yml"
REPO = os.environ["GITHUB_REPOSITORY"]


def api(path):
    return json.loads(subprocess.run(["gh", "api", f"repos/{REPO}/{path}"], check=True, capture_output=True, text=True).stdout)


def code(sha):
    """The numbers git gives the folder and the workflow file at a commit."""
    ids = []
    for path in (FOLDER, FLOW):
        up, name = os.path.split(path)
        ids.append(next(e["sha"] for e in api(f"contents/{up}?ref={sha}") if e["name"] == name))
    return ids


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
    else:
        print("not tried before: all trials run")
