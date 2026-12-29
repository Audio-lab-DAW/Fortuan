#!/usr/bin/env python3
"""Checks fortuan-server.py on this computer: joining, keys, files, and names that try to leave the folder."""
import base64, http.client, json, re, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).resolve().parent / "fortuan-server.py"
bad = 0


def check(ok, what):
    global bad
    print("ok  " if ok else "FAIL", what)
    bad += not ok


with tempfile.TemporaryDirectory() as tmp:
    run = [sys.executable, str(HERE), "--folder", tmp + "/s"]
    p = subprocess.Popen(run + ["--port", "0", "--only-here"], stdout=subprocess.PIPE, text=True)
    text = ""
    while "Ctrl" not in text:
        text += p.stdout.readline()
    port, code = int(re.search(r"127\.0\.0\.1:(\d+)", text)[1]), re.search(r"Code: +(\S+)", text)[1]

    def ask(method, path, body=b"", key=None, **headers):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        if key:
            headers["Authorization"] = "Basic " + base64.b64encode(key.encode()).decode()
        c.request(method, path, body, headers)
        r = c.getresponse()
        return r.status, r.read()

    try:
        check(ask("GET", "/")[0] == 200, "it answers")
        check(ask("PROPFIND", "/files/")[0] == 401, "nothing without a key")
        check(ask("POST", "/join", json.dumps({"code": "AAAA-AAAA"}))[0] == 403, "a wrong code is refused")
        s, b = ask("POST", "/join", json.dumps({"code": code.lower(), "name": "Studio"}))
        j = json.loads(b)
        key = j["user"] + ":" + j["key"]
        check(s == 200, "the code gives a key")
        check(ask("POST", "/join", json.dumps({"code": code}))[0] == 403, "a code works once")
        check(ask("PUT", "/files/a/b", b"x", key)[0] == 409, "no file without its folder")
        check(ask("MKCOL", "/files/a", key=key)[0] == 201 and ask("MKCOL", "/files/a/", key=key)[0] == 405, "folders")
        check(ask("PUT", "/files/a/b.json", b"hello", key)[0] == 201 and ask("GET", "/files/a/b.json", key=key) == (200, b"hello"), "a file goes in and comes back")
        s, b = ask("PROPFIND", "/files/a/", key=key, Depth="1")
        check(s == 207 and b"/files/a/b.json" in b and b"getetag" in b, "it is listed")
        for path in ("/files/../server.json", "/files/%2e%2e/server.json", "/files/a/..%2f..%2fserver.json", "/server.json", "/files/a/%00", "/files/.x"):
            check(ask("GET", path, key=key)[0] == 404, "no way out: " + path)
        check(ask("PUT", "/files/a/big", b"", key, **{"Content-Length": str(1 << 30)})[0] == 413, "too big is refused")
        check(ask("DELETE", "/files/", key=key)[0] == 404, "the folder itself stays")
        check(ask("DELETE", "/files/a", key=key)[0] == 204 and ask("GET", "/files/a/b.json", key=key)[0] == 404, "taken out")
        two = json.loads(ask("POST", "/code", b"{}", key)[1])["code"]
        for _ in range(10):
            ask("POST", "/join", json.dumps({"code": "BBBB-BBBB"}))
        check(ask("POST", "/join", json.dumps({"code": two}))[0] == 429, "ten wrong tries end a code")
        check("Studio" in subprocess.check_output(run + ["computers"], text=True), "the list of computers")
        subprocess.check_call(run + ["forget", "1"], stdout=subprocess.DEVNULL)
        check(ask("PROPFIND", "/files/", key=key)[0] == 401, "a forgotten computer is out")
    finally:
        p.kill()
print("%d failed" % bad)
sys.exit(bad > 0)
