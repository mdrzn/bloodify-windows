"""Run with Windows Python 3 and clang. Only stdlib, local fixtures and a disposable DPAPI entry."""
import base64
import gzip
import hashlib
import http.server
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import threading
import time


class Endpoint(http.server.BaseHTTPRequestHandler):
    def handle(self):
        try:
            super().handle()
        except ConnectionResetError:
            pass  # The cancellation test resets the connection before sending.

    def log_message(self, *args):
        pass

    def do_POST(self):
        if (self.path != "/echo?a=b%20c" or self.headers.get("X-Test") != "hi"
                or self.rfile.read(int(self.headers["Content-Length"])) != b"bytes\0here"):
            self.send_error(400)
            return
        self.send_response(200)
        self.send_header("Retry-After", "7")
        self.send_header("Content-Length", "100000")
        self.end_headers()
        self.wfile.write((bytes(range(256)) * 391)[:100000])

    def do_GET(self):
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/unexpected")
            self.end_headers()
        elif self.path == "/range":
            if (self.headers.get("Range") != "bytes=3-5"
                    or self.headers.get("Accept-Encoding") != "identity"
                    or self.headers.get("Authorization") != "Bearer synthetic"):
                self.send_error(400)
                return
            self.send_response(206)
            self.send_header("Content-Range", "bytes 3-5/10")
            self.end_headers()
            self.wfile.write(b"345")
        elif self.path == "/gzip":
            self.send_response(200)
            self.send_header("Content-Encoding", "gzip")
            self.end_headers()
            self.wfile.write(gzip.compress(b"decoded"))
        elif self.path.startswith("/stall"):
            time.sleep(0.6)
        elif self.path == "/stream":
            self.websocket()
        else:
            self.send_error(404)

    def websocket(self):
        key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        accept = base64.b64encode(hashlib.sha1(key.encode()).digest()).decode()
        self.protocol_version = "HTTP/1.1"
        self.send_response(101)
        self.send_header("Connection", "Upgrade")
        self.send_header("Upgrade", "websocket")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        # One fragmented text message larger than a single WinHTTP read.
        for opcode, ch in [(1, b"a"), (128, b"b")]:
            self.wfile.write(struct.pack("!BBH", opcode, 126, 35000) + ch * 35000)
        answer = bytearray()
        for _ in range(2):
            op, length = self.rfile.read(2)
            assert op == 0x81 and length == 0x83
            mask = self.rfile.read(4)
            answer.extend(b ^ mask[j] for j, b in enumerate(self.rfile.read(3)))
        self.wfile.write(b"\x81\x06" + answer + b"\x88\x02\x03\xe8")


def main():
    cc = shutil.which("clang") or r"C:\Program Files\LLVM\bin\clang.exe"
    src = Path(__file__).with_name("check.c").resolve()
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work) / "check.exe"
        subprocess.run([cc, "-std=c17", "-Wall", "-Wextra", "-Werror", "-O2",
                        src, "-o", exe, "-lwinhttp", "-lcrypt32", "-lshell32"],
                       cwd=work, check=True)
        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Endpoint) as server:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                subprocess.run([exe, str(server.server_port)], cwd=work, check=True, timeout=30)
            finally:
                server.shutdown()


if __name__ == "__main__":
    if os.name != "nt":
        raise SystemExit("Run with Windows Python.")
    main()
