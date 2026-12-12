#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""make test's check of a ticked box (the owner's photo, 10 Dec 2026: a
forum's "Remember me", ticked, showed a speck in a big box, the font's
tick at the page's 11 px): tests/layout/tick.html through ewrender, the
dark pixels inside each box's control (its display list's place) in 256
colours and on the monochrome screen. A ticked box's tick covers a good
part of it, an empty box has none.

    tests/layout/tick.py EWRENDER EWEB.FNT"""
import os
import re
import subprocess
import sys
import tempfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = os.path.join(HERE, "tick.html")
fails = 0


def check(what, ok, detail=""):
    global fails
    print("%s  tick: %s%s" % ("ok  " if ok else "FAIL", what, "" if ok else " (%s)" % detail))
    if not ok:
        fails += 1


ewr, fnt = sys.argv[1], sys.argv[2]
out = subprocess.run([ewr, "-f", fnt, "-w", "320", "-d", PAGE], capture_output=True, text=True).stdout
boxes = [tuple(map(int, m)) for m in re.findall(r"^control (\d+),(\d+) (\d+)x(\d+) \S+ checkbox", out, re.M)]
check("three boxes in the list", len(boxes) == 3, out[:400])
with tempfile.TemporaryDirectory() as tmp:
    for pens in ("256", "2"):
        png = os.path.join(tmp, "t.png")
        subprocess.run([ewr, "-f", fnt, "-w", "320", "-p", pens, "-o", png, PAGE], check=True, capture_output=True)
        im = Image.open(png).convert("L")
        dark = []
        for x, y, w, h in boxes:
            px = im.crop((x, y, x + w, y + h)).tobytes()
            dark.append((sum(1 for v in px if v < 100), len(px)))
        if len(dark) == 3:
            check("%s pens: the ticked box at 11 px ticked across it (%d of %d dark)" % ((pens,) + dark[0]),
                  dark[0][0] * 8 >= dark[0][1])
            check("%s pens: the empty one empty (%d dark)" % (pens, dark[1][0]), dark[1][0] == 0)
            check("%s pens: the ticked box at 16 px (%d of %d dark)" % ((pens,) + dark[2]),
                  dark[2][0] * 8 >= dark[2][1])
if fails:
    sys.exit("tick: %d failed" % fails)
