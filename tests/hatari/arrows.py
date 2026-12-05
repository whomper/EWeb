#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""The window's arrows and track as a person uses them (the scroll check
of 1.37, the Orchestrator's, 5 Dec 2026: common's gem_emu.c, TOS's held
arrows kept, its and EmuTOS's echoes of one click dropped). On the news
page (tests/bench/mkpage.py), counting EWeb's "arrowed" lines (WM_ARROWED,
ui/win.c), each case RUNS times:

  click     one click on the down arrow (held 100 ms): one line;
  clicks    five separate short clicks: one line each;
  loading   three short clicks while a page's pictures come (the page
            shown, the throbber's timer running: a server here that sends
            each picture after 6 s): one line each (while the page itself
            is fetched the arrows are not taken, ui/win.c's WM_ARROWED:
            that page is about to go);
  held      the down arrow held 1.5 s: more than a click's one line (on
            the 8 MHz ST two or three, each line's scroll a few hundred ms;
            1.36 there: 3, 2, 2);
  track     one click on the track under the slider: one page.

EWEB.PRG on the stock Falcon (Falcon-4:16, TOS 4.04 where it is here) and
EWEBST.PRG on the 1040 ST (ST:mono, TOS 1.04), by default; screenshots in
WORK/MACHINE/shots.

    make && python3 tests/hatari/arrows.py WORK [--runs N] [--prg DIR] [MACHINE...]
"""
import http.server, os, re, struct, sys, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "common", "tests", "speed"))
import speed  # noqa: E402

args = sys.argv[1:]


def opt(name, default):
    if name in args:
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v
    return default


RUNS = int(opt("--runs", "3"))
PRG = opt("--prg", os.path.join(ROOT, "binary"))
work = os.path.abspath(args[0])
specs = args[1:] or ["Falcon-4:16", "ST:mono"]
failed = 0
PORT = 18295
WAIT = 6


def png(w, h, rgb):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress((b"\0" + bytes(rgb) * w) * h)) + chunk(b"IEND", b""))


PAGE = (b"<!DOCTYPE html><title>Pictures</title><h1>Pictures that come slowly</h1>" +
        b"<p><img src=a%d.png width=64 height=64 alt=a> <img src=b%d.png width=64 height=64 alt=b>" +
        b"".join(b"<p>Line %d of a page long enough to scroll while its pictures come." % i
                 for i in range(200)))


class Slow(http.server.BaseHTTPRequestHandler):
    """/picsN.html at once, its pictures each after WAIT seconds"""
    def do_GET(self):
        if self.path.endswith(".png"):
            time.sleep(WAIT)
            body, kind = png(64, 64, (200, 90, 30)), "image/png"
        else:
            # (pics2.html's are a2.png and b2.png: each run's its own,
            # none kept from the run before)
            n = int(re.sub(r"\D", "", self.path) or 0)
            body, kind = PAGE % (n, n), "text/html"
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except OSError:
            pass

    def log_message(self, *a):
        pass


srv = http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Slow)
threading.Thread(target=srv.serve_forever, daemon=True).start()


def check(ok, what, more=""):
    global failed
    print("%s %s%s" % ("ok  " if ok else "FAIL", what, "" if ok or not more else "\n      " + more), flush=True)
    failed += not ok
    return ok


def events(r):
    return [l.strip()[5:] for l in r.console().splitlines() if l.startswith("EWEB ")]


def wait(r, pattern, since, most):
    for _ in range(int(most / 0.5)):
        for e in events(r)[since:]:
            if re.match(pattern, e):
                return e
        time.sleep(0.5)
    return None


def press(r, x, y, ms):
    """the button down at x, y (the Hatari window's) for ms, then up"""
    g = dict(l.split("=") for l in r.xdo("getwindowgeometry", "--shell", r.win()).split())
    r.xdo("mousemove", str(int(g["X"]) + x), str(int(g["Y"]) + y))
    time.sleep(0.4)
    r.xdo("mousedown", "1")
    time.sleep(ms / 1000.0)
    r.xdo("mouseup", "1")


def steps(r, mark):
    return [e for e in events(r)[mark:] if e.startswith("arrowed ")]


def run(spec):
    st = spec.startswith("ST")
    name = "EWEBST.PRG" if st else "EWEB.PRG"
    r = speed.Rig(os.path.join(work, spec.replace(":", "_")), spec, display=":95")
    r.put(os.path.join(PRG, name), "EWEB")
    r.put(os.path.join(ROOT, "binary", "EWEB.FNT"), "EWEB")
    for f in ("NEWS.HTM", "NEWS.CSS"):
        r.put(os.path.join(ROOT, "build", "news", f))
    r.extra += r.m.network()
    r.write(os.path.join("EWEB", "eweb.inf"), "HOME=file:///C:/NEWS.HTM\nNATFEATS=1\n")
    print(r.describe(), name, flush=True)
    try:
        r.start("C:\\EWEB\\" + name, ready="EWEB shown file:///C:/NEWS.HTM", boot=600 if st else 300)
        shown = [e for e in events(r) if e.startswith("shown file:///C:/NEWS.HTM")]
        a = re.search(r" area (\d+) (\d+) (\d+) (\d+) ", shown[-1] if shown else "")
        if not check(a is not None, "%s: the news page shown" % spec, str(events(r)[-4:])):
            return
        ax, ay, aw, ah = (int(v) for v in a.groups())
        # the down arrow under the bar's end, the track above it (TOS 4's
        # 3D bar a few pixels wider than TOS 1's)
        bx = ax + aw + (9 if st else 12)
        down = (bx, ay + ah + (9 if st else 11))
        track = (bx, ay + ah - 40)
        time.sleep(3)
        r.shot("0-news")
        for n in range(1, RUNS + 1):
            if n > 1:
                r.key("ctrl+l")
                time.sleep(1)
                r.type("file:///C:/NEWS.HTM")
                mark = len(events(r))
                r.key("Return")
                wait(r, r"shown file:///C:/NEWS.HTM", mark, 300)
            r.key("Home")
            time.sleep(3)
            mark = len(events(r))
            press(r, down[0], down[1], 100)
            time.sleep(3)
            s = steps(r, mark)
            check(len(s) == 1 and s[0].startswith("arrowed 3 "),
                  "%s run %d: one click on the down arrow, one line" % (spec, n), str(s))
            mark = len(events(r))
            for _ in range(5):
                press(r, down[0], down[1], 100)
                time.sleep(0.8)
            time.sleep(3)
            s = steps(r, mark)
            check(len(s) == 5 and all(e.startswith("arrowed 3 ") for e in s),
                  "%s run %d: five separate clicks, a line each" % (spec, n), str(s))
            mark = len(events(r))
            press(r, down[0], down[1], 1500)
            time.sleep(3)
            s = steps(r, mark)
            check(len(s) >= 2 and all(e.startswith("arrowed 3 ") for e in s),
                  "%s run %d: the down arrow held 1.5 s, several lines (%d)" % (spec, n, len(s)), str(s[:4]))
            r.shot("%d-held" % n)
            r.key("Home")
            time.sleep(3)
            mark = len(events(r))
            press(r, track[0], track[1], 100)
            time.sleep(3)
            s = steps(r, mark)
            check(len(s) == 1 and s[0].startswith("arrowed 1 "),
                  "%s run %d: one click on the track, one page" % (spec, n), str(s))
            # a page whose pictures come slowly (the page shown, the
            # throbber's timer meanwhile): three short clicks, a line each
            r.key("ctrl+l")
            time.sleep(1)
            r.type("http://127.0.0.1:%d/pics%d.html" % (PORT, n))
            mark = len(events(r))
            r.key("Return")
            shown = wait(r, r"shown http://127\.0\.0\.1:%d/pics%d\.html" % (PORT, n), mark, 120)
            time.sleep(1)
            for _ in range(3):
                press(r, down[0], down[1], 100)
                time.sleep(0.8)
            coming = not any(e.startswith("pictures ") for e in events(r)[mark:])
            done = wait(r, r"pictures http://127\.0\.0\.1:%d/pics%d\.html" % (PORT, n), mark, 120)
            time.sleep(2)
            s = steps(r, mark)
            check(shown is not None and coming and done is not None and len(s) == 3 and
                  all(e.startswith("arrowed 3 ") for e in s),
                  "%s run %d: three clicks while the pictures come, a line each" % (spec, n),
                  "shown %s, pictures still coming %s, came %s, %s" % (shown is not None, coming, done is not None, s))
        r.shot("9-end")
    except (RuntimeError, SystemExit) as e:
        check(False, "%s: %s" % (spec, e))
    finally:
        r.stop()


for s in specs:
    run(s)
srv.shutdown()
print("arrows: %d failed" % failed)
sys.exit(1 if failed else 0)
