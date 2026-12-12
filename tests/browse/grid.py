#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""make test's check of about:bookmarks' grid (decided 5 Dec 2026): the
bookmarks under their folders' headings, a site's icon fetched as EWeb
does it at rest (ewrender --fetch-icons: br_icons_step) from a server
here, kept (BMICONS\\, icons.txt) and shown in its tile, the others their
letter, each tile's corners rounded (the owner, 6 Dec 2026); ?edit a trash can and a pen
under each (10 Dec 2026), a pen's rename, a folder's by the pen by its
name (12 Dec 2026), none from another page. The ST edition's list stays a list.
The bookmarks are made up.

    tests/browse/grid.py EWRENDER EWEB.FNT [EWRENDERST]"""
import http.server
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import zlib


def png(w, h, rgb):
    """a PNG of one colour"""
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    row = b"\0" + bytes(rgb) * w
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(row * h)) + chunk(b"IEND", b""))


ICON = png(60, 60, (200, 90, 30))
MARK = png(32, 32, (40, 80, 200))


class Site(http.server.BaseHTTPRequestHandler):
    """127.0.0.1: an apple-touch-icon; localhost: none, its page names one"""
    asked = []

    def do_GET(self):
        host = self.headers.get("Host", "")
        Site.asked.append(host.split(":")[0] + self.path)
        if self.path == "/apple-touch-icon.png" and host.startswith("127.0.0.1"):
            body, kind = ICON, "image/png"
        elif self.path == "/page.html":
            body, kind = b'<html><head><link rel="icon" sizes="32x32" href="/mark.png"></head><body>x', "text/html"
        elif self.path == "/mark.png":
            body, kind = MARK, "image/png"
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


fails = 0


def check(ok, what, out=""):
    global fails
    if not ok:
        fails += 1
        print("grid: FAIL %s\n%s" % (what, "\n".join(out.splitlines()[:30])))


srv = http.server.HTTPServer(("127.0.0.1", 0), Site)
port = srv.server_address[1]
threading.Thread(target=srv.serve_forever, daemon=True).start()
work = tempfile.mkdtemp(prefix="grid")
try:
    bm = os.path.join(work, "bookmark.htm")
    with open(bm, "w", encoding="utf-8") as f:
        f.write('<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<META HTTP-EQUIV="Content-Type" CONTENT="text/html; '
                'charset=UTF-8">\n<TITLE>Bookmarks</TITLE><H1>Bookmarks</H1>\n'
                '<DT><H3>Favorites</H3>\n<DL><p>\n'
                '<DT><A HREF="http://127.0.0.1:%d/">An orange site</A>\n'
                '<DT><A HREF="http://localhost:%d/page.html">A blue one</A>\n'
                '<DT><A HREF="http://127.0.0.1:%d/second">The orange site again</A>\n'
                '</DL><p>\n<DT><H3>Music &amp; synths</H3>\n<DL><p>\n'
                '<DT><A HREF="http://localhost:1/">Nobody there</A>\n'
                '</DL><p>\n' % (port, port, port))
    icons = os.path.join(work, "bmicons")
    fnt = os.path.abspath(sys.argv[2])
    ewr = os.path.abspath(sys.argv[1])

    def render(url, *extra):
        p = subprocess.run([ewr, "-f", fnt, "-w", "608", "-d", "-m", bm, "--icons", icons] + list(extra) + [url],
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout + p.stderr

    rc, out = render("about:bookmarks", "--fetch-icons")
    check(rc == 0, "ewrender --fetch-icons", out)
    check("icon: http://127.0.0.1:%d/ got" % port in out, "the apple-touch-icon fetched", out)
    check("icon: http://localhost:%d/page.html got" % port in out, "the page's own icon fetched", out)
    check(Site.asked.count("127.0.0.1/apple-touch-icon.png") == 1 and "127.0.0.1/second" not in Site.asked,
          "each site once (the orange one's second bookmark: its icon already)", str(Site.asked))
    images = re.findall(r"^image \S+ 42x42 link \d+ \"\" file://\S+", out, re.M)
    check(len(images) == 3, "three tiles with their icons (52 px at 0.8)", out)
    corners = re.findall(r"^image \S+ 42x42 link \d+ \"\" (data:image/svg\S+)", out, re.M)
    check(len(corners) == 4 and len(set(corners)) == 1, "each tile's corners rounded, one picture for all", out)
    check(re.search(r'^text .* bold link 0 "Favorites"', out, re.M) is not None and
          re.search(r'^text .* bold link 0 "Music', out, re.M) is not None, "the folders' headings", out)
    check(re.search(r'^text \S+ \S+ #ffffff sans\d+ link \d+ "L"$', out, re.M) is not None,
          "the site not reached: its capital letter, not bold (Safari's)", out)
    try:
        lst = open(os.path.join(icons, "icons.txt")).read()
    except OSError:
        lst = ""
    check(lst.count("\tY\t") == 2 and "localhost:1" not in lst, "icons.txt: the two kept, the one not reached "
          "not kept", lst)
    rc, out = render("about:bookmarks")
    check(len(re.findall(r"^image .* file://", out, re.M)) == 3 and "icon: " not in out, "the next start: from the disk",
          out)
    rc, out = render("about:bookmarks?edit")
    marks = re.findall(r"^image \S+ 13x13 link \d+ \"\" (data:image/svg\S+)", out, re.M)
    check(len(marks) == 10 and len(set(marks)) == 3 and re.search(r'"Done"$', out, re.M),
          "?edit: a trash can and a pen under each (the owner, 10 Dec 2026), a pen by each folder's "
          "name (12 Dec 2026), and Done", "%d marks, %d kinds\n%s" % (len(marks), len(set(marks)), out))
    # a tile dragged (ui/win.c's tile_drag): the page's address moves it,
    # and the file is written in its new order
    def mark(url):
        h = 2166136261
        for c in url.encode():
            h = ((h ^ c) * 16777619) & 0xFFFFFFFF
        return "%08x" % h

    def order():
        d = open(bm, encoding="utf-8").read()
        return re.findall(r"<H3>([^<]*)</H3>|<A HREF=\"[^\"]*\">([^<]*)</A>", d)

    orange, blue = "http://127.0.0.1:%d/" % port, "http://localhost:%d/page.html" % port
    rc, out = render("about:bookmarks?move=0-%s&to=f1" % mark(orange))
    got = [a or b for a, b in order()]
    check(rc == 0 and got == ["Favorites", "A blue one", "The orange site again", "Music &amp; synths",
                              "Nobody there", "An orange site"], "onto a folder: at its end", str(got))
    rc, out = render("about:bookmarks?move=1-%s&to=0-%s" % (mark("http://127.0.0.1:%d/second" % port), mark(blue)))
    got = [a or b for a, b in order()]
    check(got[:3] == ["Favorites", "The orange site again", "A blue one"], "onto a tile: its place", str(got))
    rc, out = render("about:bookmarks?move=1-00000000&to=f0")
    check(order() == [] or [a or b for a, b in order()] == got, "a wrong mark: nothing moved", out)
    # a tile's pen: its name asked for by the front end, then given in
    # the address (percent-encoded, UTF-8)
    rc, out = render("about:bookmarks?edit&rename=1-%s&name=Blue%%20%%C3%%A9t%%C3%%A9+site" % mark(blue))
    got = [a or b for a, b in order()]
    check(rc == 0 and got[:3] == ["Favorites", "The orange site again", "Blue \u00e9t\u00e9 site"],
          "renamed by its pen's address", str(got))
    rc, out = render("about:bookmarks?edit&rename=1-00000000&name=X")
    check([a or b for a, b in order()] == got, "a wrong mark: nothing renamed", out)
    # a folder's pen (the owner, 12 Dec 2026): ?edit&rename=fK-MARK, its
    # mark its name's
    def fmark(name):
        return "%08x" % (int(mark_of(name), 16) ^ 0x5a5a5a5a)

    def mark_of(s):
        h = 2166136261
        for c in s.encode():
            h = ((h ^ c) * 16777619) & 0xFFFFFFFF
        return "%08x" % h

    rc, out = render("about:bookmarks?edit&rename=f1-%s&name=Synths%%20%%26%%20more" % fmark("Music & synths"))
    got = [a or b for a, b in order()]
    check(rc == 0 and "Synths &amp; more" in got and "Music &amp; synths" not in got and len(got) == 6,
          "a folder renamed by its pen's address", str(got))
    rc, out = render("about:bookmarks?edit&rename=f1-%s&name=Favorites" % fmark("Synths & more"))
    check([a or b for a, b in order()] == got, "another folder's name: nothing renamed", out)
    rc, out = render("about:bookmarks?edit&rename=f1-00000000&name=X")
    check([a or b for a, b in order()] == got, "a folder's wrong mark: nothing renamed", out)
    rc, out = render("http://127.0.0.1:%d/page.html" % port, "-N",
                     "about:bookmarks?rename=f1-%s&name=Gone" % fmark("Synths & more"))
    check([a or b for a, b in order()] == got, "a folder, from another page: nothing renamed", out)
    # from a site's page, a link to the same address changes nothing (only
    # about:bookmarks itself, or the first page given, does)
    rc, out = render("http://127.0.0.1:%d/page.html" % port, "-N",
                     "about:bookmarks?rename=1-%s&name=Gone" % mark(blue))
    check([a or b for a, b in order()] == got, "from another page: nothing renamed", out)
    rc, out = render("http://127.0.0.1:%d/page.html" % port, "-N",
                     "about:bookmarks?remove=1-%s" % mark(blue))
    check([a or b for a, b in order()] == got, "from another page: nothing removed", out)
    if len(sys.argv) > 3:
        p = subprocess.run([os.path.abspath(sys.argv[3]), "-f", fnt, "-w", "608", "-d", "-m", bm, "about:bookmarks"],
                           capture_output=True, text=True, timeout=120)
        out = p.stdout + p.stderr
        check(p.returncode == 0 and len(re.findall(r'"Remove"$', out, re.M)) == 4 and "image " not in out,
              "the ST edition: its list", out)
finally:
    srv.shutdown()
    shutil.rmtree(work, ignore_errors=True)
if fails:
    sys.exit("grid: %d failed" % fails)
print("grid: all as they should be")
