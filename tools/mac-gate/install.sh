#!/bin/bash
# Puts the gate on this Mac and starts its watchdog. Run again after a change. No administrator rights, no system setting.
#   tools/mac-gate/install.sh          install or update
#   tools/mac-gate/install.sh remove   take the watchdog away again
set -euo pipefail
D="$HOME/.fortuan-gate"; A="$HOME/Library/LaunchAgents/com.fortuan.gate.plist"; H="$(cd "$(dirname "$0")" && pwd)"
launchctl bootout "gui/$UID/com.fortuan.gate" 2>/dev/null || true
if [ "${1:-}" = remove ]; then rm -f "$A"; echo "watchdog removed; $D stays"; exit 0; fi
mkdir -p "$D"; install -m 755 "$H/gate.py" "$H/heavy" "$H/runner-start.sh" "$D/"
cat > "$A" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>com.fortuan.gate</string>
<key>ProgramArguments</key><array><string>/usr/bin/python3</string><string>$D/gate.py</string><string>watch</string></array>
<key>RunAtLoad</key><true/><key>KeepAlive</key><true/><key>ProcessType</key><string>Interactive</string>
<key>StandardOutPath</key><string>$D/watch.out</string><key>StandardErrorPath</key><string>$D/watch.out</string>
</dict></plist>
P
for i in 1 2 3 4 5; do launchctl bootstrap "gui/$UID" "$A" 2>/dev/null && break; sleep 1; done
E="$HOME/actions-runner/.env"; N="$(sysctl -n hw.ncpu)"  # the gate holds back what is too much
if [ -f "$E" ] && ! grep -q JOB_STARTED "$E"; then
  [ -z "$(tail -c1 "$E")" ] || echo >> "$E"
  printf 'ACTIONS_RUNNER_HOOK_JOB_STARTED=%s/runner-start.sh\nCMAKE_BUILD_PARALLEL_LEVEL=%s\nCARGO_BUILD_JOBS=%s\nFN_JOBS=%s\n' "$D" "$N" "$N" "$N" >> "$E"
  echo "the GitHub runner reads this when it starts next"
fi
sleep 2; "$D/gate.py" status
