#!/usr/bin/env python3
"""The checks of `radio` with pretended nmcli, busctl and bluetoothctl: no root, no radio, a few seconds."""
import json, os, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
W = tempfile.mkdtemp()
bad = 0


def check(ok, say, more=""):
    global bad
    print(("ok    " if ok else "FAIL  ") + say + ("" if ok else f" ({more})"))
    bad |= not ok


for d in ("bin", "run", "data", "tools", "sys/class/bluetooth/hci0"):
    os.makedirs(f"{W}/{d}")
for t in ("radio", "settings"):
    shutil.copy(f"{HERE}/../system/usr/lib/fortuan-system/{t}", f"{W}/tools/")
open(W + "/data/settings.env", "w").close()


def fake(name, text):
    with open(f"{W}/bin/{name}", "w") as f:
        f.write(text)
    os.chmod(f"{W}/bin/{name}", 0o755)


fake("nmcli", r"""#!/bin/bash
echo "$*" >> $FAKE/told; f=$FAKE/net; a="$*"
case "$*" in
  "-t -f TYPE device") echo wifi; echo ethernet ;;
  "-t -f TYPE,STATE device") echo wifi:connected ;;
  "radio wifi") cat $f/radio ;;
  "radio wifi on") echo enabled > $f/radio ;;
  "radio wifi off") echo disabled > $f/radio; rm -f $f/now ;;
  "-t -f NAME,TYPE connection") sed 's/$/:802-11-wireless/' $f/known; echo "Cable:802-3-ethernet" ;;
  "-t -f UUID,TYPE,NAME connection") sed 's/.*/id-&:802-11-wireless:&/' $f/known ;;
  "connection delete uuid "*) grep -vx "${4#id-}" $f/known > $f/k; mv $f/k $f/known ;;
  "-t -f SSID device wifi list --rescan no") echo Home ;;
  *"device wifi list"*) n=$(cat $f/now 2>/dev/null)
    m() { [ "$n" = "$1" ] && echo '*' || echo ' '; }
    echo "$(m Stage):55:WPA2:Stage"; echo "$(m Home):40:WPA2:Home"; echo "$(m Home):80:WPA2:Home"; echo "$(m 'Bar: open'):90::Bar\\: open"; echo " :30:WPA2 802.1X:Office"; echo " :99:WPA2:" ;;
  *"connection up id "*) echo "${a##*id }" > $f/now ;;
  *"device wifi connect "*) [[ "$*" == *"password right"* || "$*" == *Bar* ]] || { echo "Stage" >> $f/known; echo "Error: Connection activation failed: (7) Secrets were required, but not provided." >&2; exit 4; }
    s=${a#*connect }; s=${s% password*}; echo "$s" >> $f/known; echo "$s" > $f/now ;;
esac
""")
fake("systemctl", """#!/bin/bash
echo "systemctl $*" >> $FAKE/told
case "$*" in "is-active -q bluetooth.service") [ -e $FAKE/bt/on ] ;; start*bluetooth*) touch $FAKE/bt/on ;; stop*bluetooth*) rm -f $FAKE/bt/on $FAKE/bt/power ;; esac
""")
fake("rfkill", "#!/bin/sh\n")
fake("ip", "#!/bin/sh\necho '3: wlp2s0    inet 192.168.1.23/24 brd 192.168.1.255 scope global dynamic wlp2s0'\n")
fake("busctl", """#!/usr/bin/env python3
import json, os
F = os.environ["FAKE"] + "/bt/"
v = lambda d: {k: {"type": "x", "data": x} for k, x in d.items()}
o = {"/org/bluez/hci0": {"org.bluez.Adapter1": v({"Powered": os.path.exists(F + "power")})}}
def dev(a, name, icon, rssi, uuids=(), battery=None):
    p = {"Address": a, "Alias": name or a.replace(":", "-"), "Paired": os.path.exists(F + "p" + a), "Connected": os.path.exists(F + "c" + a), "RSSI": rssi, "UUIDs": list(uuids)}
    if name: p["Name"] = name
    if icon: p["Icon"] = icon
    o["/org/bluez/hci0/" + a] = {"org.bluez.Device1": v(p)}
    if battery is not None: o["/org/bluez/hci0/" + a]["org.bluez.Battery1"] = v({"Percentage": battery})
if os.path.exists(F + "found"):
    dev("AA:00:00:00:00:01", "Magic Keyboard", "input-keyboard", -40, battery=80)
    dev("AA:00:00:00:00:02", "Headphones", "audio-headphones", -60)
    dev("AA:00:00:00:00:03", "AirTurn", "", -50, ["00001812-0000-1000-8000-00805f9b34fb"])
    dev("AA:00:00:00:00:04", "Somebody's phone", "phone", -30)
    dev("AA:00:00:00:00:05", "", "input-mouse", -30)
print(json.dumps({"type": "a{oa{sa{sv}}}", "data": [o]}))
""")
fake("bluetoothctl", r"""#!/usr/bin/env python3
import os, sys, time
F = os.environ["FAKE"] + "/bt/"
a = sys.argv[1:]
open(os.environ["FAKE"] + "/told", "a").write("bluetoothctl " + " ".join(a) + "\n")
if a[:1] == ["power"]:
    open(F + "power", "w") if a[1] == "on" else os.path.exists(F + "power") and os.unlink(F + "power")
elif "scan" in a: open(F + "found", "w")
elif a[:1] == ["connect"]: open(F + "c" + a[1], "w"); print("Connection successful")
elif a[:1] == ["disconnect"]: os.unlink(F + "c" + a[1])
elif a[:1] == ["remove"]: [os.path.exists(F + k + a[1]) and os.unlink(F + k + a[1]) for k in "pc"]
elif not a:
    def out(s): sys.stdout.write("\x1b[0;94m[bluetooth]\x1b[0m# " + s + "\r\n"); sys.stdout.flush()
    for l in sys.stdin:
        w = l.split()
        if w[0] == "default-agent": out("Default agent request successful")
        elif w[0] == "pair":
            if w[1].endswith("01"): out("[agent] Passkey: \x1b[1;90m\x1b[0m481516"); time.sleep(1)
            if w[1].endswith("02"):
                out("[agent] Confirm passkey 123456 (yes/no): ")
                if sys.stdin.readline().strip() != "yes": break
            if w[1].endswith("03"): out("Failed to pair: org.bluez.Error.AuthenticationFailed"); continue
            open(F + "p" + w[1], "w"); out("Pairing successful")
        elif w[0] == "trust": out("Changing " + w[1] + " trust succeeded")
        elif w[0] == "connect": open(F + "c" + w[1], "w"); out("Connection successful")
        elif w[0] == "quit": break
""")
os.makedirs(W + "/net"); os.makedirs(W + "/bt")
for n, t in (("radio", "disabled\n"), ("known", "Home\n")):
    open(f"{W}/net/{n}", "w").write(t)
E = dict(os.environ, PATH=W + "/bin:" + os.environ["PATH"], FAKE=W, FORTUAN_RUN=W + "/run", FORTUAN_DATA=W + "/data", FORTUAN_SYS=W + "/sys", FORTUAN_PASS=W + "/pass")


def radio(*a):
    p = subprocess.run([W + "/tools/radio", *a], env=E, capture_output=True, text=True)
    if p.returncode or p.stderr:
        check(False, " ".join(a), p.stderr)
    return json.loads(p.stdout) if p.stdout else {}


told = lambda: open(W + "/told").read()
s = radio("state")
check(s["wifi"] == {"there": True, "on": False, "now": "", "address": "", "list": []} and s["bt"] == {"there": True, "on": False, "list": []}, "both off", s)
check("list" not in told(), "and then nothing is asked for networks")
s = radio("wifi", "on")["wifi"]
check([n["name"] for n in s["list"]] == ["Home", "Bar: open", "Stage", "Office"], "known first, then the strongest; one line for each name", s)
check(s["list"][0]["signal"] == 80 and s["list"][0]["known"] and not s["list"][1]["lock"] and s["list"][3]["company"], "signal, lock, known")
s = radio("wifi", "join", "Home")
check(s["err"] == "" and s["wifi"]["now"] == "Home" and s["wifi"]["address"] == "192.168.1.23", "a known one without a password", s)
open(W + "/pass", "w").write("wrong")
s = radio("wifi", "join", "Stage")
check(s["err"] == "Wrong password" and not any(n["known"] for n in s["wifi"]["list"] if n["name"] == "Stage"), "a wrong password: said, and not kept", s)
check(not os.path.exists(W + "/pass"), "the password's file is taken away")
open(W + "/pass", "w").write("right")
s = radio("wifi", "join", "Stage")
check(s["err"] == "" and s["wifi"]["now"] == "Stage" and s["wifi"]["list"][0]["name"] == "Stage", "the right one", s)
check(radio("wifi", "join", "Bar: open")["wifi"]["now"] == "Bar: open", "an open one, with a colon in its name")
s = radio("wifi", "forget", "Stage")
check(not any(n["known"] for n in s["wifi"]["list"] if n["name"] == "Stage"), "forgotten")
s = radio("bt", "on")["bt"]
check(s["on"] and s["list"] == [] and "BLUETOOTH=on" in open(W + "/data/settings.env").read(), "Bluetooth on, also at the next start", s)
s = radio("bt", "look")["bt"]
check([(n["name"], n["kind"]) for n in s["list"]] == [("Magic Keyboard", "keys"), ("AirTurn", "keys"), ("Headphones", "sound")], "what it finds: no phones, nothing without a name", s)
K = "AA:00:00:00:00:0"
t = time.time()
s = radio("bt", "pair", K + "1")
check(s.get("code") == "481516" and time.time() - t < 3, "a keyboard: the code is said at once", s)
s = radio("bt", "wait")
check(s["err"] == "" and s["bt"]["list"][0] == {"id": K + "1", "name": "Magic Keyboard", "kind": "keys", "known": True, "now": True, "battery": 80, "signal": -40}, "and then it is connected", s)
s = radio("bt", "pair", K + "2")
check("code" not in s and s["err"] == "" and sum(n["now"] for n in s["bt"]["list"]) == 2, "headphones: no code", s)
check(radio("bt", "pair", K + "3")["err"] == "It did not take the code", "a failure is said")
check(radio("bt", "pair", "; reboot")["err"] == "Not an address", "only addresses")
radio("bt", "stage")
check(radio("state")["bt"]["on"], "Live: on, because something is connected")
for n in "12":
    radio("bt", "disconnect", K + n)
radio("bt", "stage")
check(not radio("state")["bt"]["on"], "Live: off when nothing is")
radio("bt", "offstage")
check(radio("state")["bt"]["on"], "and on again after it")
check(not any(n["known"] for n in radio("bt", "forget", K + "1")["bt"]["list"] if n["id"] == K + "1"), "forgotten")
radio("start")
check("systemctl start --no-block bluetooth.service" in told(), "the next start switches it on")
radio("bt", "off")
check(not radio("state")["bt"]["on"], "off")
shutil.rmtree(W)
print("all good" if not bad else "not good")
sys.exit(bad)
