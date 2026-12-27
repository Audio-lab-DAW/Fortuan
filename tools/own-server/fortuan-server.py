#!/usr/bin/env python3
"""Fortuan's own small server: keeps songs for your computers, on a computer of yours. No account, nothing else needed.

    python3 fortuan-server.py                 start it; it shows an address and a code to type into Fortuan
    python3 fortuan-server.py code            a new code (also while it runs)
    python3 fortuan-server.py computers       who may use it
    python3 fortuan-server.py forget 2        computer 2 may not any more

    --folder DIR   where songs are kept (standard: "Fortuan Server" in your home folder)
    --port N       standard: 4210
    --only-here    answers this computer alone: for a web server (https) in front of it

At home it works as it is. To reach it from outside, put https in front (README.md): Fortuan sends no key unprotected.
It speaks the part of WebDAV that Fortuan uses. Python 3.8 or newer, no packages. GPL-3.0-or-later.
"""
import argparse, base64, hashlib, hmac, json, os, re, secrets, shutil, socket, sys, threading, time
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import quote, unquote, urlsplit
from xml.sax.saxutils import escape

BIGGEST = 16 << 20                 # Fortuan sends pieces of 8 MB at most
CODE_SIGNS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
CODE_TIME, CODE_TRIES = 600, 10
PART = re.compile(r"[A-Za-z0-9][A-Za-z0-9 ._-]{0,150}\Z")


def sha(s):
    return hashlib.sha256(s.encode()).hexdigest()


class Book:
    """who may use the server, and the code for the next computer: one small file, read again when it changed"""

    def __init__(self, folder):
        self.file = folder / "server.json"
        self.lock = threading.Lock()
        self.stamp = None
        self.data = {"computers": [], "code": None}
        self.read()

    def read(self):
        try:
            st = self.file.stat()
            if (st.st_mtime_ns, st.st_size) != self.stamp:
                self.data = json.loads(self.file.read_text("utf-8"))
                self.stamp = (st.st_mtime_ns, st.st_size)
        except FileNotFoundError:
            pass

    def write(self):
        part = self.file.with_suffix(".new")
        fd = os.open(part, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(self.data, f, indent=1)
        os.replace(part, self.file)
        st = self.file.stat()
        self.stamp = (st.st_mtime_ns, st.st_size)

    def new_code(self):
        with self.lock:
            self.read()
            code = "".join(secrets.choice(CODE_SIGNS) for _ in range(8))
            self.data["code"] = {"sha": sha(code), "until": time.time() + CODE_TIME, "tries": 0}
            self.write()
        return code[:4] + "-" + code[4:]

    def join(self, code, name):
        """(user, key), or how it was refused"""
        with self.lock:
            self.read()
            c = self.data.get("code")
            if not c or time.time() > c["until"]:
                return 403
            if c["tries"] >= CODE_TRIES:
                return 429
            if not hmac.compare_digest(c["sha"], sha(re.sub(r"[^A-Z0-9]", "", str(code).upper()))):
                c["tries"] += 1
                self.write()
                return 403
            number = max([x["number"] for x in self.data["computers"]], default=0) + 1
            key = secrets.token_urlsafe(32)
            self.data["computers"].append({"number": number, "name": re.sub(r"[\x00-\x1f]", "", str(name))[:60], "key": sha(key), "since": int(time.time())})
            self.data["code"] = None  # one computer per code
            self.write()
        return "computer%d" % number, key

    def knows(self, header):
        try:
            kind, value = header.split(" ", 1)
            user, key = base64.b64decode(value).decode().split(":", 1)
        except (ValueError, AttributeError):
            return False
        with self.lock:
            self.read()
            return kind.lower() == "basic" and any(
                user == "computer%d" % c["number"] and hmac.compare_digest(c["key"], sha(key)) for c in self.data["computers"])

    def forget(self, number):
        with self.lock:
            self.read()
            n = len(self.data["computers"])
            self.data["computers"] = [c for c in self.data["computers"] if c["number"] != number]
            self.write()
            return len(self.data["computers"]) < n


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version, sys_version = "Fortuan", ""
    timeout = 120
    book = files = None

    def log_message(self, *a):
        pass

    def answer(self, status, body=b"", kind="text/plain; charset=utf-8", headers=()):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Content-Type", kind)
        for k, v in headers:
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def body(self, most):
        """what was sent, or None: refused, and the line is closed because the rest of it was not read"""
        size = self.headers.get("Content-Length") or "0"
        if self.headers.get("Transfer-Encoding") or not size.isdigit() or int(size) > most:
            self.close_connection = True
            self.answer(413)
            return None
        data = self.rfile.read(int(size))
        if len(data) < int(size):
            self.close_connection = True
            return None
        return data

    def place(self):
        """the file asked for, inside the folder for songs whatever was typed; None = no such name"""
        path = unquote(urlsplit(self.path).path)
        if path != "/files" and not path.startswith("/files/"):
            return None
        parts = [p for p in path[len("/files"):].split("/") if p]
        if len(parts) > 6 or any(not PART.match(p) for p in parts):
            return None
        return self.files.joinpath(*parts)

    def run(self, most=0):
        data = self.body(most)
        if data is None:
            return None
        if not self.book.knows(self.headers.get("Authorization")):
            time.sleep(0.5)
            self.answer(401, headers=[("WWW-Authenticate", 'Basic realm="Fortuan"')])
            return None
        to = self.place()
        if to is None:
            self.answer(404)
            return None
        return to, data

    def do_POST(self):
        data = self.body(4096)
        if data is None:
            return
        path = urlsplit(self.path).path
        if path == "/join":
            try:
                q = json.loads(data)
                r = self.book.join(q["code"], q.get("name", ""))
            except (ValueError, KeyError, TypeError):
                return self.answer(400)
            if isinstance(r, int):
                time.sleep(0.5)
                return self.answer(r)
            print("%s joined" % (q.get("name") or "A computer"), flush=True)
            return self.answer(200, json.dumps({"user": r[0], "key": r[1]}).encode(), "application/json")
        if path == "/code":
            if not self.book.knows(self.headers.get("Authorization")):
                time.sleep(0.5)
                return self.answer(401)
            return self.answer(200, json.dumps({"code": self.book.new_code()}).encode(), "application/json")
        self.answer(404)

    def do_GET(self):
        if urlsplit(self.path).path == "/":
            return self.answer(200, b"Fortuan server. Type this address into Fortuan: File > Cloud.\n")
        if (r := self.run()) is None:
            return
        try:
            self.answer(200, r[0].read_bytes(), "application/octet-stream")
        except OSError:
            self.answer(404)

    do_HEAD = do_GET

    def do_PUT(self):
        if (r := self.run(BIGGEST)) is None:
            return
        to, data = r
        if to == self.files or to.is_dir() or not to.parent.is_dir():
            return self.answer(409)
        part = to.parent / (".~" + secrets.token_hex(8))
        try:
            part.write_bytes(data)
            os.replace(part, to)
        except OSError as e:
            part.unlink(missing_ok=True)
            return self.answer(507 if e.errno == 28 else 500)
        self.answer(201)

    def do_MKCOL(self):
        if (r := self.run()) is None:
            return
        try:
            r[0].mkdir()
            self.answer(201)
        except FileExistsError:
            self.answer(405)
        except OSError:
            self.answer(409)

    def do_DELETE(self):
        if (r := self.run()) is None:
            return
        to = r[0]
        if to == self.files or not to.exists():
            return self.answer(404)
        try:
            shutil.rmtree(to) if to.is_dir() else to.unlink()
        except OSError:
            return self.answer(500)
        self.answer(204)

    def do_PROPFIND(self):
        if (r := self.run(65536)) is None:
            return
        to = r[0]
        if not to.exists():
            return self.answer(404)
        base = "/files/" + "".join(p + "/" for p in to.relative_to(self.files).parts)
        rows = [(base, to)]
        if to.is_dir() and self.headers.get("Depth") != "0":
            rows += [(base + p.name + ("/" if p.is_dir() else ""), p) for p in sorted(to.iterdir()) if PART.match(p.name)]
        out = ['<?xml version="1.0" encoding="utf-8"?><d:multistatus xmlns:d="DAV:">']
        for href, p in rows:
            try:
                st = p.stat()
            except OSError:
                continue
            what = "<d:resourcetype><d:collection/></d:resourcetype>" if p.is_dir() else (
                '<d:resourcetype/><d:getetag>"%x-%x"</d:getetag><d:getcontentlength>%d</d:getcontentlength>' % (st.st_mtime_ns, st.st_size, st.st_size))
            when = datetime.fromtimestamp(st.st_mtime, timezone.utc).strftime("%a, %d %b %Y %H:%M:%S GMT")
            out.append("<d:response><d:href>%s</d:href><d:propstat><d:prop>%s<d:getlastmodified>%s</d:getlastmodified></d:prop>"
                       "<d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>" % (escape(quote(href)), what, when))
        out.append("</d:multistatus>")
        self.answer(207, "".join(out).encode(), "application/xml; charset=utf-8")


def my_address():
    """this computer's address at home (nothing is sent)"""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try:
            s.connect(("192.0.2.1", 9))
            return s.getsockname()[0]
        except OSError:
            return "127.0.0.1"


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("what", nargs="?", default="start", choices=["start", "code", "computers", "forget"])
    a.add_argument("number", nargs="?", type=int)
    a.add_argument("--folder", type=Path, default=Path.home() / "Fortuan Server")
    a.add_argument("--port", type=int, default=4210)
    a.add_argument("--only-here", action="store_true")
    o = a.parse_args()
    files = o.folder / "files"
    files.mkdir(parents=True, exist_ok=True)
    book = Book(o.folder)
    if o.what == "code":
        print("Code: %s   (for one computer, 10 minutes)" % book.new_code())
    elif o.what == "computers":
        for c in book.data["computers"]:
            print("%3d  %s  since %s" % (c["number"], c["name"] or "?", time.strftime("%d %b %Y", time.localtime(c["since"]))))
    elif o.what == "forget":
        print("Done" if o.number is not None and book.forget(o.number) else "No computer has that number. See: fortuan-server.py computers")
    else:
        Handler.book, Handler.files = book, files
        try:
            server = ThreadingHTTPServer(("127.0.0.1" if o.only_here else "0.0.0.0", o.port), Handler)
        except OSError as e:
            sys.exit("Port %d can't be used (%s). Is the server running already? Another port: --port 4211" % (o.port, e.strerror))
        server.daemon_threads = True
        print("Fortuan server is on. Songs are kept in %s\n" % files)
        print("In Fortuan: File > Cloud > Your own server")
        print("  Address:  %s:%d" % ("127.0.0.1" if o.only_here else my_address(), server.server_address[1]))
        print("  Code:     %s   (for one computer, 10 minutes)\n" % book.new_code())
        print("Another computer later: Add a Computer in Fortuan, or: python3 fortuan-server.py code")
        print("Stop it with Ctrl + C", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
