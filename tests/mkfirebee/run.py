#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""tools/mkfirebee.py --chdir: a program whose Makefile is in fixture/sub, with paths relative to it, is
built as a 68000 program and then as ColdFire code. Checks: the ColdFire ELF exists under the build folder's
cf/, its ELF header says ColdFire (not the 68000), its code has no 68020 libgcc member, ll64.c isn't linked
twice (the program has it as an object), and OUT is a TOS program (header word 0x601a). Then the same program with a flat Makefile through the old path
(no --chdir).

    run.py            (needs the cross compiler; a copy of the fixture is made under build/)"""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.path.normpath(os.path.join(HERE, "..", ".."))
W = os.path.join(HERE, "build", "work")


def run(*a, **k):
    p = subprocess.run(a, capture_output=True, text=True, **k)
    if p.returncode:
        sys.exit("FAIL: %s\n%s%s" % (" ".join(a), p.stdout, p.stderr))
    return p.stdout


def flat():
    """without --chdir: a flat Makefile at the root, as before (the 64-bit multiply goes through the added ll64.c)"""
    w = os.path.join(HERE, "build", "flat")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w)
    shutil.copy(os.path.join(HERE, "fixture", "flat", "Makefile"), w)
    shutil.copy(os.path.join(HERE, "fixture", "sub", "prog.c"), w)
    os.symlink(COMMON, os.path.join(w, "common"))
    os.chdir(w)
    run("make")
    out = os.path.join(w, "T.PRG")
    run(sys.executable, os.path.join(COMMON, "tools", "mkfirebee.py"), "--elf", "build/t.elf", out)
    cf = "build/cf/t.elf"
    ok = [("flat: ColdFire ELF", ", cf" in ", " + run("m68k-linux-gnu-readelf", "-h", cf).split("Flags:")[1].split("\n")[0]),
          ("flat: ll64 added", os.path.exists("build/cf/rt/ll64.o")),
          ("flat: no libgcc member", not re.search(r"libgcc\.a\(", open(cf + ".map").read())),
          ("flat: TOS program", open(out, "rb").read(2) == b"\x60\x1a")]
    for n, v in ok:
        print("%s: %s" % (n, "ok" if v else "FAIL"))
    return [n for n, v in ok if not v]


def main():
    shutil.rmtree(W, ignore_errors=True)
    os.makedirs(W)
    shutil.copytree(os.path.join(HERE, "fixture", "sub"), os.path.join(W, "sub"))
    os.symlink(COMMON, os.path.join(W, "common"))
    os.chdir(W)
    run("make", "-C", "sub")
    elf = "build/sub/t.elf"
    assert ", cf" not in run("m68k-linux-gnu-readelf", "-h", elf), "the 68000 build is already ColdFire"
    out = os.path.join(W, "T.PRG")
    r = run(sys.executable, os.path.join(COMMON, "tools", "mkfirebee.py"), "--chdir", "sub", "--elf", "../build/sub/t.elf", out)
    cf = "build/cf/sub/t.elf"
    hdr = run("m68k-linux-gnu-readelf", "-h", cf)
    flags = hdr.split("Flags:")[1].split("\n")[0]
    ok = [("the ColdFire ELF is under build/cf/", os.path.exists(cf)),
          ("its flags say ColdFire", ", cf" in ", " + flags.strip()),
          ("no libgcc member linked", not re.search(r"libgcc\.a\(", open(cf + ".map").read())),
          ("ll64 once", open(cf + ".map").read().count("ll64.o") >= 1 and not os.path.exists("build/cf/rt/ll64.o")),
          ("OUT is a TOS program", open(out, "rb").read(2) == b"\x60\x1a")]
    bad = [n for n, v in ok if not v]
    for n, v in ok:
        print("%s: %s" % (n, "ok" if v else "FAIL"))
    print(r.strip().splitlines()[-1])
    bad += flat()
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
