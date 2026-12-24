#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""settings.py [--prg EWEB.PRG] [WORK]: Settings under FreeMiNT + XaAES (ARAnyM, 800x600x32,
common's tests/aranym/run.py), the case of EMail 2.48's crash ("PROCESS ... KILLED: MEMORY
VIOLATION" when a dialog built a pick list or a sub-dialog over the open window dialog's
tree): Settings opened (^,), its Translate page's pick list ("Translate into", from a stand-in
translategate on this computer, tests/browse/fakexl.py bound to every address, EWEB.INF's
GATE= the run's HOST_IP) chosen from and left with Cancel, again and left with OK, then its
Languages dialog opened over Settings and closed with Esc, Settings closed with Cancel, EWeb
quit with ^Q. Passes when the run does (run.py: no CRASH.LOG, no kernel exception) and
aranym.log names no "KILLED", "MEMORY VIOLATION" or "BUS ERROR". Needs root (ip tuntap:
run.py --inet), aranym, Xvfb, xdotool, ImageMagick, mtools, iproute2."""
import os
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HOST_IP = "192.168.78.1"
OPEN = "ctrl comma; wait 4; click 213 353; wait 2"
STEPS = ("%s; click 470 238; wait 8; click 447 257; wait 2; shot; click 480 401; wait 4; shot; "
         "%s; click 470 238; wait 8; click 447 257; wait 2; click 575 401; wait 4; shot; "
         "%s; click 470 283; wait 8; shot; key Escape; wait 3; shot; click 480 401; wait 3; shot; "
         "ctrl Q; wait 8") % (OPEN, OPEN, OPEN)


def main():
    a = sys.argv[1:]
    prg = os.path.join(ROOT, "binary/EWEB.PRG")
    if "--prg" in a:
        i = a.index("--prg")
        prg = a[i + 1]
        del a[i:i + 2]
    work = a[0] if a else os.path.join(ROOT, "build/aranym/settings")
    tmp = tempfile.mkdtemp()
    inf = os.path.join(tmp, "eweb.inf")
    with open(inf, "w") as f:
        f.write("GATE=%s\nTRANSLATE=1\n" % HOST_IP)
    src = open(os.path.join(ROOT, "tests/browse/fakexl.py")).read().replace('("127.0.0.1", int', '("0.0.0.0", int')
    fake = os.path.join(tmp, "fakexl.py")
    with open(fake, "w") as f:
        f.write(src)
    srv = subprocess.Popen([sys.executable, fake, "8480", os.path.join(tmp, "xl.log")], stdout=subprocess.PIPE)
    srv.stdout.readline()
    try:
        subprocess.run(["rm", "-rf", work], check=True)
        r = subprocess.run([sys.executable, os.path.join(ROOT, "common/tests/aranym/run.py"), work, prg, "--inet",
                            "--copy", os.path.join(ROOT, "binary/EWEB.FNT"), os.path.join(ROOT, "binary/EWEBLIB.OVL"),
                            inf, "--wait", "45", "--steps", STEPS])
    finally:
        srv.terminate()
    bad = 0
    log = os.path.join(work, "aranym.log")
    if os.path.exists(log):
        for l in open(log, errors="replace"):
            if any(w in l.upper() for w in ("KILLED", "MEMORY VIOLATION", "BUS ERROR")):
                print("FAIL", l.strip())
                bad += 1
    if r.returncode or bad:
        print("settings.py: FAILED")
        return 1
    print("settings.py: passed (shots in %s/shots)" % work)
    return 0


if __name__ == "__main__":
    sys.exit(main())
