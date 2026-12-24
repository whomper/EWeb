#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""vid_frame_tb and vid_frame_t (EVideo's tiles' frames, decided 24 Dec 2026) against a model written here from
the frame's layout: random frames of tiles (new ones into a book of 2048 and the book's again, a column of tiles
all new, none changed, tile rows past a chunk of 32), 4, 6 and 8 planes, played by the 68000 code under
qemu-m68k -cpu m68000 into a window of a wider screen; the screen compared byte for byte, its surroundings
untouched (f6: planes 6 and 7 all ones). vid_frame_tb also as ColdFire code, and vid_frame_t (MOVEP), where the
program has it.

    python3 test_vidtile.py BUILD/test_vidtile [m]     (make test)
    VIDCOPY_CPU=cfv4e python3 test_vidtile.py BUILD/test_vidtile_cf
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

PROG = sys.argv[1]
MOVEP = len(sys.argv) > 2 and sys.argv[2] == "m"
CPU = os.environ.get("VIDCOPY_CPU", "m68000")
failed = 0


def check(ok, what):
    global failed
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    failed += not ok


def make(planes, tx, ty, frames, rnd):
    """the file for the C test, and the screen the model says: (file bytes, stride, bytes)"""
    tb = 8 * planes
    gout = 16 if planes > 4 else 8
    stride = (tx // 2 + 32) * gout
    scr = bytearray(stride * ty * 8)
    if planes == 6:
        for y in range(ty * 8):
            for g in range(tx // 2 + 32):
                scr[y * stride + g * 16 + 12:y * stride + g * 16 + 16] = b"\x00" * 4
    book = [bytes(tb)] * 2048
    out = struct.pack(">HHHH", planes, tx, ty, frames)
    for f in range(frames):
        kind = rnd.choice(["some", "some", "all", "none", "column"])
        grid = {}
        for x in range(tx):
            for y in range(ty):
                if kind == "all" or (kind == "column" and x == f % tx) or (kind == "some" and rnd.random() < 0.2):
                    grid[(x, y)] = None
        used = set()
        new = []
        for key in grid:
            if rnd.random() < 0.4 and any(book[k] != bytes(tb) for k in range(8)) and f:
                grid[key] = rnd.randrange(0, 2048) if rnd.random() < 0.5 else rnd.choice(sorted(used) or [0])
            else:
                k = rnd.randrange(2048)
                while k in used:
                    k = rnd.randrange(2048)
                used.add(k)
                new.append((k, bytes(rnd.randrange(256) for _ in range(tb))))
                grid[key] = k
        body = struct.pack(">H", len(new))
        for k, t in new:
            body += struct.pack(">H", k) + t
            book[k] = t
        for x in range(tx):
            for y0 in range(0, ty, 32):
                m, nums = 0, b""
                for r in range(32):
                    y = y0 + r
                    if y >= ty or (x, y) not in grid:
                        m |= 1 << (31 - r)
                    else:
                        nums += struct.pack(">H", grid[(x, y)])
                body += struct.pack(">L", m) + nums
        for (x, y), k in grid.items():
            t = book[k]
            for r in range(8):
                base = (y * 8 + r) * stride + (x >> 1) * gout + (x & 1)
                for q in range(planes):
                    scr[base + 2 * q] = t[r * planes + q]
                if planes == 6:
                    scr[base + 12] = scr[base + 14] = 0xff
        out += struct.pack(">L", len(body)) + body
    return out, bytes(scr)


def main():
    rnd = random.Random(24)
    work = tempfile.mkdtemp()
    for planes, name in ((4, "st4"), (6, "f6"), (8, "f8")):
        for tx, ty, frames in ((20, 17, 12), (30, 45, 8), (2, 1, 20)):
            data, want = make(planes, tx, ty, frames, rnd)
            src, dst = os.path.join(work, "in"), os.path.join(work, "out")
            open(src, "wb").write(data)
            if os.path.exists(dst):
                os.unlink(dst)
            args = ["qemu-m68k", "-cpu", CPU, PROG, src, dst] + (["m"] if MOVEP else [])
            r = subprocess.run(args, capture_output=True, timeout=120)
            got = open(dst, "rb").read() if os.path.exists(dst) else b""
            check(r.returncode == 0 and got == want,
                  "%s %dx%d tiles, %d frames%s: the screen as the model says (%s)" %
                  (name, tx, ty, frames, ", MOVEP" if MOVEP else "", r.stdout.decode().strip() or r.stderr.decode().strip()))
    print("vidtile: %s" % ("all passed" if not failed else "%d FAILED" % failed))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
