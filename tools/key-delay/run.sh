#!/bin/bash
# every idle output of this Mac, silent; a virtual device that hears itself also with chirps (nobody hears those)
CU="$1"
"$CU" list | while IFS= read -r l; do
  uid=$(echo "$l" | sed -E 's/.*\| uid (.*) \| in [0-9]+ out.*/\1/'); in=$(echo "$l" | sed -E 's/.*\| in ([0-9]+) out.*/\1/'); out=$(echo "$l" | sed -E 's/.* out ([0-9]+) \|.*/\1/')
  [ "$out" -gt 0 ] || continue
  loop=""; case "$l" in *BlackHole*|*Loopback*) [ "$in" -gt 0 ] && loop=--loop;; esac
  echo "== $l"
  "$CU" run --uid "$uid" --secs 4 $loop < /dev/null
  "$CU" run --uid "$uid" --secs 4 --buffers 128 --work .3 $loop < /dev/null
done
true
