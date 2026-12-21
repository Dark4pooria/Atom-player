"""Stands in for GitHub on 127.0.0.1 and can misbehave on purpose. For tests only.

    python tests/feed_server.py <folder> [port]

Serves AtomPlayer-Setup-<version>.exe and AtomPlayer-<version>.update from the folder and prints its port first.
/latest describes the newest version there like GitHub does (404 without one). What goes wrong is part of the address:

    http://127.0.0.1:<port>/latest?feed=<fault>&manifest=<fault>&setup=<fault>

Faults: 404, 500, garbage, huge (50 MB), truncate, endless, slow, silent, larger, hops-<n> (that many good redirects),
loop, foreign, plain (redirect to http://github.com), file (redirect to file:), relative.
Every request is added to <folder>/requests.log as one line with all its headers.
"""
import http.server
import json
import pathlib
import re
import socketserver
import sys
import threading
import time
import urllib.parse

CHUNK = 64 * 1024
REDIRECTS = {"foreign": "https://evil.example/x", "plain": "http://github.com/x", "file": "file:///C:/Windows/win.ini", "relative": "/latest"}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    folder: pathlib.Path
    log_lock = threading.Lock()                  # on Windows, lines that are added at the same moment overwrite each other

    def do_GET(self):
        address = urllib.parse.urlsplit(self.path)
        self.query = dict(urllib.parse.parse_qsl(address.query))
        with self.log_lock, open(self.folder / "requests.log", "a", encoding="utf-8") as log:
            log.write(" | ".join([self.path, *(f"{name}: {value}" for name, value in self.headers.items())]) + "\n")
        name = address.path.rsplit("/", 1)[-1]
        try:
            if name == "latest":
                self.reply(self.latest(), self.query.get("feed", ""))
            else:
                file = self.folder / name
                self.reply(file.read_bytes() if file.is_file() else None, self.query.get("fault", ""))
        except OSError:
            pass                                 # the player hung up

    def latest(self):
        setups = {tuple(map(int, m[1].split("."))): f for f in self.folder.iterdir() if (m := re.fullmatch(r"AtomPlayer-Setup-(\d+\.\d+\.\d+)\.exe", f.name))}
        if not setups:
            return None
        version = ".".join(map(str, max(setups)))
        files = {"setup": setups[max(setups)], "manifest": self.folder / f"AtomPlayer-{version}.update"}
        base = f"http://127.0.0.1:{self.server.server_address[1]}/download/v{version}/"
        assets = [{"name": f.name, "size": int(self.query.get("size", f.stat().st_size)) if kind == "setup" else f.stat().st_size,
                   "browser_download_url": base + f.name + "?fault=" + self.query.get(kind, "")}
                  for kind, f in files.items() if f.is_file()]
        return json.dumps({"tag_name": "v" + version, "draft": False, "prerelease": False, "assets": assets}).encode()

    def reply(self, body, fault):
        if fault in ("404", "500") or body is None:
            self.headers_only(int(fault) if fault == "500" else 404, 0)
        elif fault == "loop":
            self.redirect(f"http://127.0.0.1:{self.server.server_address[1]}{self.path}")
        elif fault in REDIRECTS:
            self.redirect(REDIRECTS[fault])
        elif fault.startswith("hops-") and (left := int(fault[5:])) > 0:
            self.redirect(f"http://127.0.0.1:{self.server.server_address[1]}{self.path.replace(fault, f'hops-{left - 1}')}")
        elif fault == "silent":
            time.sleep(60)
        elif fault == "garbage":
            self.send(bytes(range(256)) * 4)
        elif fault == "huge":
            self.send(b'{"tag_name": "' + b"9" * (50 << 20) + b'"}')
        elif fault == "larger":
            self.send(body + b"x")
        elif fault == "truncate":
            self.headers_only(200, len(body))
            self.wfile.write(body[:len(body) // 2])
        elif fault == "endless":
            self.headers_only(200, None)
            while True:
                self.wfile.write(b"x" * CHUNK)
        elif fault == "slow":
            self.headers_only(200, len(body))
            piece = min(CHUNK, len(body) // 20 + 1)      # at least four seconds
            for at in range(0, len(body), piece):
                self.wfile.write(body[at:at + piece])
                time.sleep(0.2)
        else:
            self.send(body)

    def send(self, body):
        self.headers_only(200, len(body))
        self.wfile.write(body)

    def redirect(self, target):
        self.headers_only(302, 0, ("Location", target))

    def headers_only(self, status, length, *more):
        self.send_response(status)
        self.send_header("Connection", "close")          # also makes the server close it
        for header in more:
            self.send_header(*header)
        if length is not None:
            self.send_header("Content-Length", str(length))
        self.send_header("Set-Cookie", "track=me")
        self.end_headers()

    def log_message(self, *_):
        pass


class Server(socketserver.ThreadingTCPServer):   # http.server's own would ask the network for this PC's name
    daemon_threads = True
    request_queue_size = 50

    def handle_error(self, request, client_address):
        pass                                     # the player hung up


if __name__ == "__main__":
    Handler.folder = pathlib.Path(sys.argv[1])
    with Server(("127.0.0.1", int(sys.argv[2]) if len(sys.argv) > 2 else 0), Handler) as server:
        print(server.server_address[1], flush=True)
        server.serve_forever()
