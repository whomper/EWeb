#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""The Bookmarks menu with many long titles (a user's report, 4 Dec 2026: a
bookmark file exported from Safari, two bombs as the menu dropped down).
The AES keeps what is under a drop-down in a buffer a quarter of the
screen's size, and a bigger drop-down overruns it; bm_items in ui/main.c
lists the bookmarks that fit. The bookmark file here is made up: 30
bookmarks in a folder, titles as long as a real export's (an em dash, an
ampersand, Hebrew, an address for a title). Cases on each machine:

  drops     the Bookmarks menu dropped down, held, closed and dropped again;
  alive     then ^B shows about:bookmarks: EWeb (and the machine) still go.

On the Falcon in 256 colours with TOS 4.04 and NVDI (as the report's;
"nvdi" after a machine) and the ST in monochrome with TOS 1.04 (EWEBST.PRG).
Its screenshots are in WORK/MACHINE/shots ("1-menu": the menu down).

    make && python3 tests/hatari/bmmenu.py WORK [--prg DIR] [MACHINE[,nvdi]...]
"""
import os, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "common", "tests", "speed"))
import speed  # noqa: E402

args = sys.argv[1:]
prg = os.path.join(ROOT, "binary")
if "--prg" in args:
    i = args.index("--prg")
    prg = args[i + 1]
    del args[i:i + 2]
work = os.path.abspath(args[0])
specs = args[1:] or ["Falcon:256,nvdi", "ST:mono"]
failed = 0


def check(ok, what):
    global failed
    print("%s %s" % ("ok  " if ok else "FAIL", what), flush=True)
    failed += not ok


def bookmarks():
    """30 made-up bookmarks, Netscape's format as Safari writes it"""
    titles = ["Manage \u2013 Some Site \u2014 WordPress.com", "SYNTH NEWS - Music Tech News, Reviews & More",
              "Dein Magazin seit 1999 - EXAMPLE online", "Preisvergleich Deutschland", "Falcon", "vidIQ",
              "@someone", "Homepage", "\u05d3\u05e3 \u05d4\u05d1\u05d9\u05ea \u05e9\u05dc \u05d4\u05d0\u05ea\u05e8",
              "Artist Studio", "", "Registrar - Domains & Hosting Control Panel", "Shop", "Assistant",
              "Social", "Forum One", "Forum Two"]
    out = ["<!DOCTYPE NETSCAPE-Bookmark-file-1>", '<META HTTP-EQUIV="Content-Type" CONTENT="text/html; charset=UTF-8">',
           "<Title>Bookmarks</Title>", "<H1>Bookmarks</H1>", "<DT><H3 FOLDED>Favorites</H3>", "<DL><p>"]
    for i in range(30):
        t = titles[i % len(titles)]
        t = t.replace("&", "&amp;")
        out.append('<DT><A HREF="https://site%d.example/a/rather/long/path/%d.html">%s</A>' % (i, i, t))
    out += ["</DL><p>", ""]
    return "\n".join(out).encode("utf-8")


def run(spec):
    machine, _, opt = spec.partition(",")
    st = machine.startswith("ST")
    name = "EWEBST.PRG" if st else "EWEB.PRG"
    r = speed.Rig(os.path.join(work, spec.replace(":", "_").replace(",", "_")), machine,
                  nvdi=opt == "nvdi", display=":93")
    r.put(os.path.join(prg, name), "EWEB")
    r.put(os.path.join(ROOT, "binary", "EWEB.FNT"), "EWEB")
    r.write(os.path.join("EWEB", "eweb.inf"), "HOME=\nNATFEATS=1\n")
    with open(os.path.join(r.hd, "EWEB", "bookmark.htm"), "wb") as f:
        f.write(bookmarks())
    print(r.describe(), name, flush=True)
    try:
        r.start("C:\\EWEB\\" + name, ready="EWEB shown ", boot=300 if r.nvdi else 150)
        r.shot("0-start")
        # the Bookmarks title, after " EWeb  File  Edit  View " (24 characters), 2 in
        x = (2 + 24 + 5) * 8
        r.xdo("mousemove", "--window", r.win(), str(x), "8")
        time.sleep(6)
        r.shot("1-menu")
        r.xdo("mousemove", "--window", r.win(), str(x), "300")
        time.sleep(3)
        r.xdo("mousemove", "--window", r.win(), str(x), "8")
        time.sleep(4)
        r.shot("2-again")
        # a click on the bar's empty end puts the menu away, choosing nothing
        r.click(600, 8)
        time.sleep(2)
        size = len(r.console())
        r.key("ctrl+b")
        alive = False
        for _ in range(60 if st else 30):
            time.sleep(1)
            if "EWEB shown about:bookmarks" in r.console()[size:]:
                alive = True
                break
        r.shot("3-after")
        check(alive, "%s: the Bookmarks menu dropped down twice, then ^B shows about:bookmarks" % spec)
    except (RuntimeError, SystemExit) as e:	# (no Hatari window: the machine halted and its dialog went)
        check(False, "%s: %s" % (spec, e))
    finally:
        r.stop()


for s in specs:
    run(s)
print("bmmenu: %d failed" % failed)
sys.exit(1 if failed else 0)
