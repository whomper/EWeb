#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""A press in a snapshot from the Gateway's browser (DESIGN.md, Presses in a
snapshot; the owner, 7 Dec 2026): ewrender -R through a stand-in for
webgate, which answers a page as a snapshot (X-Gateway-Snapshot-URL,
X-Gateway-Press-Page, its Quick links marked data-gw-press) and POST
http://webgate/press as webgate does: the menu opened (what changed), GO
and the page the press went to, 409 (the browser has left the page: the
page asked for again), 404 (the click is EWeb's: the link followed).
The site's cookies go with the press (for the browser to have while it is
pressed). Then a page without a press page: no press asked for.

    tests/browse/press.py EWRENDER FNT
"""
import os
import subprocess
import sys
import tempfile
import threading
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PAGE = ("<!DOCTYPE html><html><head><title>Forum</title></head><body>"
        "<div id=nav><a href=\"#\" id=ql data-gw-press=1>Quick links</a>"
        "<div id=menu style=\"display:none\"></div></div>"
        "<p><a href=\"/next\" id=go data-gw-press=2>Go</a> <a href=\"/gone\" id=gone data-gw-press=3>Gone</a>"
        " <a href=\"/plain\" id=plain data-gw-press=4>Plain</a></p></body></html>")
MENU = ("<div id=nav class=open><a href=\"#\" id=ql data-gw-press=1>Quick links</a>"
        "<div id=menu><a href=\"/faq\" id=faq>Frequently asked</a></div></div>")
asked = []


class Gate(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def answer(self, code, body, ctype="text/html; charset=utf-8", more=()):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        for k, v in more:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urllib.parse.urlsplit(self.path)
        asked.append("GET " + u.path + (" snap" if self.headers.get("X-Gateway-Snapshot") else ""))
        if u.hostname == "webgate":
            return self.answer(200, b"webgate")
        snap = [("X-Gateway-Snapshot-URL", self.path), ("Cache-Control", "no-store")]
        if u.path == "/forum":
            return self.answer(200, PAGE.encode(), more=snap + [("X-Gateway-Press-Page", "abc123"),
                                                                ("Set-Cookie", "member=7; Path=/")])
        if u.path == "/bare":
            return self.answer(200, PAGE.encode(), more=snap)
        title = u.path.strip("/").capitalize()
        return self.answer(200, ("<title>%s</title><p>%s" % (title, title)).encode(), more=snap)

    def do_POST(self):
        u = urllib.parse.urlsplit(self.path)
        body = self.rfile.read(int(self.headers.get("Content-Length", "0"))).decode()
        asked.append("POST " + u.path + " " + body)
        if self.headers.get("Cookie"):
            asked.append("cookie " + self.headers["Cookie"])
        q = urllib.parse.parse_qs(body)
        if u.hostname != "webgate" or u.path != "/press" or q.get("page") != ["abc123"]:
            return self.answer(404, b"")
        el = q.get("el", [""])[0]
        if el == "1":
            m = MENU.encode()
            return self.answer(200, b"EWEB-CHANGES 1\nR 1.0 div %d\n%s\n" % (len(m), m), "application/x-gateway-changes")
        if el == "2":
            return self.answer(200, b"EWEB-CHANGES 1\nGO http://site.test/next\n", "application/x-gateway-changes")
        if el == "3":
            return self.answer(409, b"")
        return self.answer(404, b"")


def main():
    ewrender, font = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    srv = ThreadingHTTPServer(("127.0.0.1", 0), Gate)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    g = "127.0.0.1:%d" % srv.server_address[1]
    failed = passed = 0
    work = tempfile.mkdtemp(prefix="press")

    def run(url, *more):
        del asked[:]
        p = subprocess.run([ewrender, "-f", font, "-W", g, "-R", "-v", "-d"] + list(more) + [url], cwd=work,
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout + p.stderr

    def check(name, ok, out):
        nonlocal failed, passed
        if ok:
            passed += 1
        else:
            failed += 1
            print("press.py: %s failed\n%s\nasked: %r" % (name, out[-3000:], asked))

    forum = "http://site.test/forum"
    rc, out = run(forum, "-K", "ql")
    check("the menu opened in the page", rc == 0 and "press ql: changed" in out and "Frequently asked" in out
          and "POST /press page=abc123&el=1" in asked and asked.count("GET /forum snap") == 1
          and "cookie member=7" in asked, out)
    rc, out = run(forum, "-K", "go")
    check("GO: the page it went to", rc == 0 and "press go: loaded" in out and 'title "Next"' in out
          and "GET /next snap" in asked, out)
    rc, out = run(forum, "-K", "gone")
    check("409: the page asked for again", rc == 0 and "press gone: loaded" in out
          and asked.count("GET /forum snap") == 2 and "GET /gone snap" not in asked, out)
    rc, out = run(forum, "-K", "plain")
    check("404: the click is EWeb's", rc == 0 and "click plain" in out and 'title "Plain"' in out
          and "POST /press page=abc123&el=4" in asked, out)
    rc, out = run("http://site.test/bare", "-K", "ql")
    check("no press page: no press", rc == 0 and not any(a.startswith("POST") for a in asked)
          and "press ql" not in out, out)
    srv.shutdown()
    print("press.py: %d passed, %d failed" % (passed, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
