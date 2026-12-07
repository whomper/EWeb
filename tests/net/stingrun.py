#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""A 2,000,000-byte application/octet-stream fetched by the Falcon's TCP
stand-in (tests/net/stingtcp.py: tun and root), Direct from an origin here
and through webgate (gateway/webgate.py, or WEBGATE=), each read as EWeb
reads it, the two times printed side by side. Its arguments go to
stingtcp.py as they are (e.g. --disk 500 --update no --loss 0.01).

    sudo tests/net/stingrun.py [--disk MS] [--turn MS] [--tick MS] [--update yes|no] [--loss P]"""
import http.server
import os
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
WEBGATE = os.environ.get("WEBGATE") or os.path.join(HERE, "..", "..", "gateway", "webgate.py")
ORIGIN, GATE = 18080, 18081
DATA = bytes((i * 7919) & 255 for i in range(2000000))


class Origin(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(DATA)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(DATA)

    def log_message(self, *a):
        pass


srv = http.server.ThreadingHTTPServer(("0.0.0.0", ORIGIN), Origin)
threading.Thread(target=srv.serve_forever, daemon=True).start()
gate = subprocess.Popen([sys.executable, WEBGATE, "--port", str(GATE), "--bind", "0.0.0.0", "--allow-local"],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    time.sleep(2)
    tcp = [sys.executable, os.path.join(HERE, "stingtcp.py")]
    for name, how in (("Direct", ["--port", str(ORIGIN)]),
                      ("Gateway", ["--port", str(GATE), "--proxy", "--hosthdr", "127.0.0.1:%d" % ORIGIN])):
        p = subprocess.run(tcp + how + sys.argv[1:], capture_output=True, text=True, timeout=300)
        print("%-8s %s" % (name, (p.stdout + p.stderr).strip().splitlines()[-1]))
finally:
    gate.terminate()
    srv.shutdown()
