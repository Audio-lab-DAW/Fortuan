#!/bin/bash
# A song opens with a double-click: macOS knows the type, a double-click starts Fortuan with it, and a second one goes to the
# Fortuan that is open. For GitHub's Macs only: it starts the app with the real settings folder.
#   tools/native-app/mac/test_open_song.sh "nui-out/Fortuan Native.app" song.421
set -u
[ "${GITHUB_ACTIONS:-}" = true ] || { echo "only on a build machine: it uses the real settings folder"; exit 2; }
APP=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); SONG=$2
DIR="$HOME/Library/Application Support/Fortuan Native"
T=$(mktemp -d /tmp/fortuan-songs.XXXX); T=$(cd "$T" && pwd -P)
cp "$SONG" "$T/One.421"; cp "$SONG" "$T/Two ä.421"
fails=0
check() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; fails=$((fails + 1)); fi; }
wait_for() { for _ in $(seq 1 40); do eval "$1" && return 0; sleep 1; done; return 1; }
cat > "$T/shown.py" <<'P'
import json, sys, unicodedata as u
def find(x):  # the list of tabs and which one is shown
    if isinstance(x, dict):
        if isinstance(x.get("tabs"), list) and "tab" in x: return x
        x = list(x.values())
    return next((f for f in map(find, x) if f), None) if isinstance(x, list) else None
s = find(json.load(open(sys.argv[1])))
sys.exit(not s or u.normalize("NFC", s["tabs"][s["tab"]]["path"].split("/")[-1]) != u.normalize("NFC", sys.argv[2]))
P
song() { python3 "$T/shown.py" "$DIR/session.json" "$1" 2> /dev/null; }
count() { pgrep -f "Contents/MacOS/Fortuan Native" | wc -l | tr -d ' '; }

/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$APP"
sleep 3
cat > "$T/type.swift" <<'S'
import AppKit
import UniformTypeIdentifiers
let f = URL(fileURLWithPath: CommandLine.arguments[1])
print((try? f.resourceValues(forKeys: [.contentTypeKey]).contentType?.identifier) ?? "none", NSWorkspace.shared.urlForApplication(toOpen: f)?.lastPathComponent ?? "none")
S
WHAT=$(swift "$T/type.swift" "$T/One.421"); echo "      macOS says: $WHAT"
check "a .421 is a Fortuan song and opens with Fortuan" '[ "$WHAT" = "com.fortuan.song Fortuan Native.app" ]'
open "$T/One.421"
check "a double-click starts Fortuan with the song" 'wait_for "song One.421"'
open "$T/Two ä.421"
check "the next one opens in the same Fortuan" 'wait_for "song \"Two ä.421\"" && [ "$(count)" = 1 ]'
osascript -e 'tell application "Fortuan Native" to quit' > /dev/null 2>&1 & sleep 6
pkill -f "Contents/MacOS/Fortuan Native"
[ $fails = 0 ] || { echo "--- session.json"; cat "$DIR/session.json"; ls -la "$DIR"; }
rm -rf "$T"
echo "$fails failed"; exit $((fails > 0))
