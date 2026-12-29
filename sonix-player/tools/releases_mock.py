#!/usr/bin/env python3
"""GitHub's releases for the interface tests: a list with a stable version and a
test build of the firmware, and the files themselves. Local only.

    releases_mock.py PORT CONTROL_FILE

What it does wrong is a word in the control file, read again at each request:
    ok       nothing
    none     the list has only the version that is installed
    error    the list is refused, 503
    late     the list takes three seconds
    slow     the file takes some four seconds
    drop     the file's connection ends halfway, once in each download
    corrupt  one byte of the file is another
"""
import hashlib
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

PORT, CONTROL = int(sys.argv[1]), Path(sys.argv[2])
FILE = b"".join(hashlib.sha256(b"%d" % i).digest() for i in range(3 * 1024 * 32))  # 3 MB
MODELS = ("r1", "r3proii")
NOTES = """<!-- Sonix-Version: 9.9.0 -->
## Новое

- **Закладки книг** помнят место в каждой книге, даже если между ними слушали музыку
- Обновление прошивки [через Wi-Fi](https://example.invalid/)
  - с проверкой файла

## Исправлено

* Поиск: жест назад снова ведёт на `главный экран`

Спасибо всем, кто пишет об ошибках.
"""


def release(version, prerelease, body):
    tag = "v" + version
    return {"tag_name": tag, "name": "Сборка " + version, "draft": False, "prerelease": prerelease, "body": body, "assets": [
        {"name": model + ".upt", "state": "uploaded", "size": len(FILE), "digest": "sha256:" + hashlib.sha256(FILE).hexdigest(),
         "browser_download_url": f"http://127.0.0.1:{PORT}/owner/firmware/releases/download/{tag}/{model}.upt"} for model in MODELS]}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        mode = CONTROL.read_text().strip()
        print(mode, self.path, self.headers.get("Range", ""), flush=True)
        try:
            if self.path == "/repos/owner/firmware/releases?per_page=20":
                self.list(mode)
            elif self.path.endswith(".upt"):
                self.file(mode)
            else:
                self.send_error(404)
        except (BrokenPipeError, ConnectionResetError):
            pass  # stopped by the listener

    def list(self, mode):
        if mode == "late":
            time.sleep(3)
        if mode == "error":
            self.send_error(503)
            return
        releases = [release("1.0.0", False, "")]
        if mode != "none":
            releases = [release("9.9.1-beta1", True, ""), release("9.9.0", False, NOTES)] + releases
        body = json.dumps(releases).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def file(self, mode):
        first = 0
        asked = self.headers.get("Range", "")
        if asked.startswith("bytes="):
            first = int(asked[6:].split("-")[0])
        self.send_response(206 if first else 200)
        if first:
            self.send_header("Content-Range", f"bytes {first}-{len(FILE) - 1}/{len(FILE)}")
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(FILE) - first))
        self.end_headers()
        data = bytearray(FILE)
        if mode == "corrupt":
            data[1000000] ^= 1
        for at in range(first, len(data), 32768):
            if mode == "drop" and not first and at >= len(data) // 2:
                return
            if mode in ("slow", "drop"):
                time.sleep(0.04)
            self.wfile.write(data[at:at + 32768])


ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
