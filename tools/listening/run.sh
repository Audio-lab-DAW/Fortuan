#!/bin/bash
# run.sh PYTHON FFMPEG: the listening scan through the Mac gate, all the time, also while Ilja uses the Mac (their word,
# 31 Dec 2026). A normal job, not --analysis: beside them it gets the small cores and slow disk only, 2 GB at most, and the
# gate stops it when memory is short or they pause background work. 20 files a turn so builds get in between.
# Keeps looking every half hour for new files once all are measured. Stop it: kill the pid in run.pid, then the one in ../.results/scan.pid.
PY="$1"; FF="$2"; HERE="$(cd "$(dirname "$0")" && pwd)"; OUT="$HERE/../.results"; ROOT="/Volumes/External SSD"
export OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
echo $$ > "$HERE/run.pid"
while [ -d "$ROOT/Ilja's Picks" ]; do
  "$HOME/.fortuan-gate/heavy" --wait 60 --jobs 1 --mem 2 --name "music listening scan" -- \
    "$PY" "$HERE/scan.py" "$ROOT" "$OUT" --jobs 1 --limit 20 --ffmpeg "$FF"
  rc=$?
  left=$("$PY" -c 'import json,sys; p=json.load(open(sys.argv[1])); print(p["found"]-p["done"])' "$OUT/progress.json" 2>/dev/null || echo 1)
  if [ "$rc" != 0 ]; then sleep 600; elif [ "$left" = 0 ]; then sleep 1800; else sleep 60; fi
done
rm -f "$HERE/run.pid"
