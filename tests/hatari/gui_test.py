#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""EWEB.PRG in Hatari, on the family's machines (common/tools/machines.py):

- browse (the Falcon, 16 colours, in a window on an X display so that
  xdotool can move the mouse): pages from tests/net/server.py through
  FAKESTNG, a link clicked, Undo back, an address typed after ^L with an
  anchor on the page, a secure page (TLS on the emulated 68030 and DSP),
  a slow download stopped with Esc, a page of pictures (fetched after the
  page is shown, the window scrolled meanwhile), forms (a field clicked
  and typed into, Return sends it with GET; Back shows it as it was;
  Tab from field to field, a box ticked with Space and its label clicked,
  sent with POST by its button clicked), saving (^S and the file
  selector's OK: the page as it came; Alternate-click: a link's file; a
  file EWeb doesn't show, opened: saved; one its server says to save,
  under its filename's name; a link with a download attribute, clicked:
  saved under its name), bookmarks (^D adds the page,
  BOOKMARK.HTM written; ^B shows them, the Bookmarks menu has it; Remove
  clicked), the history (^Y shows it; HISTORY.TXT written at quit, the
  pages in it), Edit > Find on it (^F, ^G, Shift-^G), text selected (a
  drag over the links of the files page: no link followed, ^C copies it
  as ewrender's -x has it, into the clipboard's SCRAP.TXT; Select all
  (^A) on the history), a page that names
  no encoding read again in Windows-1255
  (View > Encoding..., its popup by the keyboard), ^Q;
- scripts (the Falcon with its 68882, SCRIPTS= naming the test server):
  a page whose script makes tabs, one clicked (the page laid out again),
  a button whose onclick says hello in an alert, answered with Return; a
  page whose script clicks its <a download> as it loads: drawn, then its
  file saved; on every site (RUNSCRIPTS=2) a site not chosen runs its
  scripts, on no site (0) a chosen one doesn't;
- screens: a page from the disk drawn on the Falcon in 256 colours and in
  true colour (640x200 on an RGB monitor), on the TT in its medium mode
  and on its monochrome monitor; each must say it showed the page; then
  the page of pictures from the disk, each picture in the screen's own
  colours, the page of translucent colours and opacity
  (tests/layout/alpha.html), mixed through the screen's own palette, and
  the page of CSS gradients (tests/layout/gradients.html), dithered to it;
- details (the Falcon, 16 colours, in a window; then EWEBST.PRG on the
  1040 ST): tests/layout/details.html from the disk, a closed details'
  summary clicked (it opens, the page taller, the window where it was),
  clicked again (closed, the page as tall as before); then the page
  typed with a #fragment in a closed details (it opens, the window
  there), a summary further down clicked (the window still there), and a
  #fragment of the same page in another closed details typed (it opens
  and the window goes there, the page laid out again).

- refresh (the Falcon, pages from the disk): a page whose <meta
  http-equiv=refresh> goes on to another in 20 s, said on the status line,
  then shown in its place in the history (Undo goes to the page before
  it); a page with pictures says it again once they are in (and the
  ribbon goes); Esc keeps a page whose refresh waits; while the address
  field has the keyboard it waits, and goes on after Tab; a page that
  refreshes itself at once waits for its picture (read again, not decoded
  again), and stops after five, saying so; two that send each other on
  stop after five too, and the status line says so after the pictures of
  the one they stop on. The status line is read from the "status" lines
  win_status() logs at each change.

EWEB.PRG says what it does as "EWEB ..." lines through NatFeats; each step
waits for the line it expects, then a screenshot goes to OUT.

    tests/hatari/gui_test.py OUT [browse] [scripts] [screens] [st] [gateway] [falcon] [deep] [refresh] [details]"""
import os
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "common", "tools"))
sys.path.insert(0, os.path.join(ROOT, "tests", "net"))
import machines  # noqa: E402
import slots  # noqa: E402  (HISTORY.TXT in two slots: src/net/slots.c)
from PIL import Image  # noqa: E402

OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "build/gui")
WHICH = sys.argv[2:] or ["browse", "scripts", "screens", "st", "gateway", "live", "falcon", "falcon4", "deep", "refresh",
                         "details", "wide", "bmdrag", "playtos", "press", "boxes", "dialogs", "translate", "firebee", "library"]
# GUI_SLOT=N gives the rigs their own ports (the test server's untrusted
# and ECDSA ones are HTTPS + 1 and + 2) and X display, so two trees can
# run them at once
SLOT = int(os.environ.get("GUI_SLOT", "0"))
HTTP, HTTPS, GATE, XLATE = (p + 1000 * SLOT for p in (18280, 18643, 18289, 18480))
DISPLAY = ":%d" % (98 - SLOT)
CTRL, SHIFT = 0x1D, 0x2A
L, Q, C, S, D, B, ALT = 0x26, 0x10, 0x2E, 0x1F, 0x20, 0x30, 0x38
Y, F, G, A, N, W, U, R = 0x15, 0x21, 0x22, 0x1E, 0x31, 0x11, 0x16, 0x13
COMMA, ESC = 0x33, 0x01
RETURN, UNDO, DOWN, SPACE, TAB, UP = 0x1C, 0x61, 0x50, 0x39, 0x0F, 0x48
BACKSPACE, LEFT, RIGHT = 0x0E, 0x4B, 0x4D

# the keys for a URL's characters on the US keyboard: Hatari's keypress
# takes letters and digits as they are
KEYS = {":": (SHIFT, 0x27), "/": (None, 0x35), ".": (None, 0x34), "#": (SHIFT, 0x04), "-": (None, 0x0C),
        "*": (SHIFT, 0x09)}


def hd_for(name, home, inf=""):
    hd = os.path.join(OUT, name)
    shutil.rmtree(hd, ignore_errors=True)
    os.makedirs(hd)
    if os.environ.get("EAT_KB"):
        # the margin (the hub, 21 Nov 2026): EAT_KB=N keeps N KB resident
        # from C:\AUTO\EAT.PRG at the boot, as speed.py's --eat, the
        # memory the run has that much less
        machines.write_prg(os.path.join(hd, "AUTO", "EAT.PRG"), bytes.fromhex(
            "3F3C0000" "2F3C%08X" % (int(os.environ["EAT_KB"]) * 1024) + "3F3C0031" "4E41"))
    for f in ("EWEB.PRG", "EWEB60.PRG", "EWEBJS.OVL", "EWEBJS60.OVL", "EWEBTW.OVL", "EWEBBM.OVL", "EWEBLIB.OVL", "TLS.OVL", "EWEBST.PRG", "EWEB.FNT",
              "EWEBFB.PRG"):   # named as a release has them (6.6)
        if os.path.exists(os.path.join(ROOT, "binary", f)):
            shutil.copy(os.path.join(ROOT, "binary", f), os.path.join(hd, f if f.endswith(".PRG") else f.lower()))
    shutil.copy(os.path.join(ROOT, "tests/layout/tables.html"), os.path.join(hd, "TABLES.HTM"))
    shutil.copy(os.path.join(ROOT, "tests/layout/text.html"), os.path.join(hd, "TEXT.HTM"))
    shutil.copy(os.path.join(ROOT, "tests/layout/alpha.html"), os.path.join(hd, "ALPHA.HTM"))
    shutil.copy(os.path.join(ROOT, "tests/layout/gradients.html"), os.path.join(hd, "GRAD.HTM"))
    # two flat colours for true colour's byte order (a light grey shows a
    # swap at once: #dddddd turned is pink)
    with open(os.path.join(hd, "SWAP.HTM"), "w") as f:
        f.write("<!DOCTYPE html><title>swap</title><body style='margin:0;background:#dddddd'>"
                "<div style='height:60px;background:#2060c0'></div></body>\n")
    # a page in Windows-1252, its accented letters two bytes each in UTF-8
    # after runs of ASCII of every length: at odd places in the parser's
    # copy too (atari-home.de, 13 Nov 2026: a long move there was an
    # address error on the 68000, the ST edition's bombs on any such page)
    with open(os.path.join(hd, "LATIN.HTM"), "wb") as f:
        f.write(b"<!DOCTYPE html><meta charset=windows-1252><title>Latin</title><p>" +
                b" ".join(b"x" * n + b"\xe4\xf6\xfc" for n in range(8)) +
                b" Gr\xfc\xdfe aus M\xfcnchen, \x93Anf\xfchrung\x94 \x80 \xe9t\xe9.</p>\n")
    with open(os.path.join(ROOT, "tests/layout/svg.html"), "rb") as f:
        page = f.read().replace(b"img/star.svg", b"IMG/STAR.SVG").replace(b"img/missing.svg", b"IMG/MISSING.SVG")
    with open(os.path.join(hd, "SVG.HTM"), "wb") as f:
        f.write(page)
    os.makedirs(os.path.join(hd, "IMG"), exist_ok=True)
    shutil.copy(os.path.join(ROOT, "tests/layout/img/one.png"), os.path.join(hd, "IMG", "ONE.PNG"))
    shutil.copy(os.path.join(ROOT, "tests/layout/img/star.svg"), os.path.join(hd, "IMG", "STAR.SVG"))
    import server
    with open(os.path.join(hd, "PICS.HTM"), "wb") as f:
        f.write(server.PICS_PAGE)
    for k, (data, _) in server.PICS.items():
        os.makedirs(os.path.dirname(os.path.join(hd, k.upper())), exist_ok=True)
        with open(os.path.join(hd, k.upper()), "wb") as f:
            f.write(data)
    with open(os.path.join(hd, "eweb.inf"), "w") as f:
        # (NATFEATS=1: EWeb's events on the emulator's console, where the rig
        # reads them; never on a real Atari: common's nf.S, 15 Nov 2026)
        f.write("HOME=%s\r\nNATFEATS=1\r\n%s" % (home, inf))
    return hd


class Mouse:
    """xdotool on the X display, in Atari screen coordinates (EHypView's)"""

    def __init__(self):
        self.env = dict(os.environ, DISPLAY=DISPLAY)
        self.origin = None

    def xdo(self, *args):
        return subprocess.run(["xdotool", *args], env=self.env, capture_output=True, text=True).stdout

    def window(self):
        for _ in range(100):
            if self.origin:
                return self.origin
            found = (self.xdo("search", "--name", "Hatari") or self.xdo("search", "--class", "hatari")).split()
            if found:
                geo = dict(l.split("=") for l in self.xdo("getwindowgeometry", "--shell", found[0]).split())
                self.origin = (int(geo["X"]), int(geo["Y"]))
            else:
                time.sleep(0.2)
        raise RuntimeError("no Hatari window")

    def move(self, x, y):
        """glide there: the AES sees the mouse only when it moves"""
        wx, wy = self.window()
        loc = dict(l.split("=") for l in self.xdo("getmouselocation", "--shell").split())
        x0, y0 = int(loc["X"]), int(loc["Y"])
        for i in range(1, 13):
            self.xdo("mousemove", str(x0 + (wx + x - x0) * i // 12), str(y0 + (wy + y - y0) * i // 12))
            time.sleep(0.03)
        time.sleep(0.4)

    def click(self, x, y, button="1"):
        self.move(x, y)
        self.click_here(button)
        time.sleep(0.4)

    def click_here(self, button="1"):
        """a click where the pointer is, then a pixel's move there and
        back. This is the rig's, not a fix in EWeb: after a pointer
        correction (the emulated pointer off the host's) Hatari can lose
        the release's packet, and TOS then holds the button down until the
        next packet (an AES trace: graf_mkstate said held for 158 s after a
        click on the download box's Stop). The move's packets carry the
        button's state, as a real mouse's next ones would"""
        self.xdo("click", button)
        time.sleep(0.1)
        self.xdo("mousemove_relative", "1", "0")
        self.xdo("mousemove_relative", "--", "-1", "0")

    def drag(self, x0, y0, x1, y1):
        """pressed at one place, let go at another"""
        self.move(x0, y0)
        self.xdo("mousedown", "1")
        time.sleep(0.4)
        self.move(x1, y1)
        self.xdo("mouseup", "1")
        time.sleep(0.4)


class Run:
    """Hatari with EWEB.PRG, its events and its command FIFO"""

    def __init__(self, name, spec, hd, windowed=False, network=False, truecolour=False, prg="EWEB.PRG",
                 cpu060=False, nvdi=False):
        self.name = name
        self.fifo = os.path.join(OUT, name + ".fifo")
        self.log = os.path.join(OUT, name + ".log")
        for p in (self.fifo,):
            if os.path.exists(p):
                os.remove(p)
        # EWeb alone: no other AERA program or accessory beside it (the owner,
        # 8 Nov 2026, the guidelines' 1.2; the hub's family checks run them
        # together)
        self.m = machines.Machine(spec, hd)
        if nvdi and not self.m.nvdi():	# (the reference NVDI: tools/screenshot.py's)
            raise RuntimeError("no NVDI on this computer")
        args = ["hatari"] + self.m.args() + (["--cpulevel", "6", "--fpu", "internal"] if cpu060 else []) + \
            ["--natfeats", "yes", "--statusbar", "no", "--log-level", "fatal",
                                             "--cmd-fifo", self.fifo, "--auto", "C:\\" + prg]
        if truecolour:
            # the Falcon on an RGB monitor, 640x200 in 16-bit colour: the
            # NVRAM's mode (16 bits, 80 columns, PAL; EmuTOS stopped at
            # boot with 640x400 interlaced)
            nv = os.path.join(self.m.home, ".config", "hatari", "hatari.nvram")
            b = bytearray(open(nv, "rb").read())
            b[14:16] = struct.pack(">H", 0x002C)
            s = sum(b[:48]) & 0xFF
            b[48], b[49] = ~s & 0xFF, s
            open(nv, "wb").write(b)
            args[args.index("--monitor") + 1] = "rgb"
            # TOS 4's desktop takes the mode from NEWDESK.INF's #E line
            # (machines.py writes one for a real TOS): the same mode there
            inf = os.path.join(hd, "NEWDESK.INF")
            if os.path.exists(inf):
                t = open(inf, newline="").read()
                t = re.sub(r"#E (\w\w) (\w\w) (\w\w) (\w\w) \w\w \w\w", r"#E \1 \2 \3 \4 00 2C", t)
                open(inf, "w", newline="").write(t)
        if network:
            args += self.m.network()
        args += os.environ.get("GUI_HATARI_ARGS", "").split()
        env = self.m.env()
        if windowed:
            env["DISPLAY"] = DISPLAY
            env.pop("SDL_VIDEODRIVER")
            args += ["-w", "--borders", "no", "--zoom", "1"]
        else:
            args += ["--fast-forward", "yes"]
        self.h = subprocess.Popen(args, env=env, stdout=open(self.log, "w"), stderr=subprocess.STDOUT)
        for _ in range(100):
            if os.path.exists(self.fifo):
                break
            time.sleep(0.1)
        self.ctl = open(self.fifo, "w")
        self.seen = 0
        self.mouse = Mouse() if windowed else None

    def send(self, cmd):
        self.ctl.write(cmd + "\n")
        self.ctl.flush()
        time.sleep(0.25)

    def events(self):
        with open(self.log, errors="replace") as f:
            return [l.strip()[5:] for l in f if l.startswith("EWEB ")]

    def wait(self, pattern, timeout=120):
        """the next event matching pattern (a regular expression); None"""
        deadline = time.time() + timeout
        while time.time() < deadline:
            evs = self.events()
            for i in range(self.seen, len(evs)):
                if re.match(pattern, evs[i]):
                    self.seen = i + 1
                    return evs[i]
            if self.h.poll() is not None:
                break
            time.sleep(0.3)
        return None

    def key(self, scan, mods=()):
        for m in mods:
            self.send("hatari-event keydown 0x%x" % m)
        self.send("hatari-event keypress 0x%x" % scan)
        for m in reversed(mods):
            self.send("hatari-event keyup 0x%x" % m)

    def type(self, text):
        for c in text:
            if c in KEYS:
                mod, scan = KEYS[c]
                self.key(scan, (mod,) if mod else ())
            else:
                self.send("hatari-event keypress %s" % c)
            time.sleep(0.15)

    def regs(self):
        """the Falcon's 256 colour registers (VIDEL, $FF9800: R, G, 0, B
        a pen), read through Hatari's debugger: a list of (r, g, b)"""
        mark = "> m $ff9800-$ff9c00"
        n0 = open(self.log, errors="replace").read().count(mark)
        self.send("hatari-debug m $ff9800-$ff9c00")
        for _ in range(40):
            t = open(self.log, errors="replace").read()
            if t.count(mark) > n0 and "\n00FF9BF0:" in t.rsplit(mark, 1)[1]:
                break
            time.sleep(0.25)
        b = []
        for line in t.rsplit(mark, 1)[1].split("\n"):
            m = re.match(r"00FF9[89AB][0-9A-F]0: ((?:[0-9a-f]{2} ){16})", line)
            if m:
                b += [int(x, 16) for x in m.group(1).split()]
        return [(b[i], b[i + 1], b[i + 3]) for i in range(0, min(len(b), 1024), 4)]

    def shot(self, n):
        path = os.path.join(OUT, "%s-%02d.png" % (self.name, n))
        self.send("hatari-debug screenshot %s" % path)
        time.sleep(1)
        return path

    def end(self):
        try:
            self.send("hatari-debug quit")
        except BrokenPipeError:
            pass
        try:
            self.h.wait(15)
        except subprocess.TimeoutExpired:
            self.h.kill()
        self.m.stop()


fails = 0


def check(name, ok, detail=""):
    global fails
    print("%s  %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "\n      " + detail))
    if not ok:
        fails += 1
    return ok


skipped = 0


def skip(reason):
    """a step that can't run here: said, and counted in the summary (never
    "all passed" over it: the guidelines' 1.2, 7 Nov 2026)"""
    global skipped
    skipped += 1
    print("SKIPPED: %s" % reason)


def link_point(url, area, top, text, extra=()):
    """where on the screen the link with this text is: ewrender's display
    list of the same page, at the window's width"""
    x0, y0, w, _ = area
    p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                        "-w", str(w), "-d"] + list(extra) + [url], capture_output=True, text=True, timeout=60)
    for line in p.stdout.splitlines():
        m = re.match(r'text (\d+),(\d+) (\d+)x(\d+) \S+ .* link (\d+) "(.*)"$', line)
        if m and m.group(5) != "0" and text in m.group(6):
            x, base = int(m.group(1)), int(m.group(2))
            return x0 + x + 4, y0 + base - top - 4
    return None


def icon_point(url, area, top, k, extra=()):
    """where on the screen the k-th small mark that is a link is (about:bookmarks?edit's
    trash cans and pens, 13 by 13): ewrender's display list of the same page"""
    x0, y0, w, _ = area
    p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                        "-w", str(w), "-d"] + list(extra) + [url], capture_output=True, text=True, timeout=60)
    marks = re.findall(r"^image (\d+),(\d+) 13x13 link [1-9]\d* ", p.stdout, re.M)
    if k >= len(marks):
        return None
    x, y = int(marks[k][0]), int(marks[k][1])
    return x0 + x + 6, y0 + y - top + 6


def numbered_page(hd):
    """C:\\NUM.HTM: 400 lines, each numbered, on a ground of its own"""
    with open(os.path.join(hd, "NUM.HTM"), "w") as f:
        f.write("<!doctype html><title>numbered</title><body style='font: 13px sans-serif'>")
        for i in range(1, 401):
            f.write("<p style='margin:2px; background:#%02x%02x%02x'>line %04d %s</p>" %
                    ((i * 37) % 200 + 55, (i * 91) % 200 + 55, (i * 53) % 200 + 55, i, "x" * (i % 37)))


def held_scroll(r, group, name, settle):
    """the window's down arrow held (WM_ARROWED one on another): taken
    while it is still held, the window shows the page's lines once each,
    in order, but for the rows the last step brought in; 0.57 drew those
    only at a turn of the main loop that never came while it was held,
    and moved them along with the rest at each step, the same lines
    repeated down the window (decided 1 Nov 2026). Each band of 16 rows
    with text in most of them must be the window's only such band"""
    mark = len(r.events())
    r.key(L, (CTRL,))
    time.sleep(2)
    r.type("file:///C:/NUM.HTM")
    r.key(RETURN)
    shown = r.wait(r"shown file:///C:/NUM\.HTM", 300)
    if not check("%s: %s, the numbered page for the held arrow" % (group, name), shown is not None,
                 str(r.events()[mark:][-4:])):
        return
    time.sleep(settle + 2)
    x, y, w, h = (int(v) for v in re.search(r"area (\d+) (\d+) (\d+) (\d+)", shown).groups())
    r.mouse.move(x + w + 9, y + h + 9)     # (the down arrow, under the bar's end)
    time.sleep(1)
    r.mouse.xdo("mousedown", "1")
    time.sleep(2.0 if settle < 10 else 6.0)
    # three pictures a third of a second apart while it is held: a step's
    # copy on the screen (by the CPU, from the top down) taken half done
    # shows one band twice where the copy has got to, gone a moment later
    # (one picture in a run at most); the fault this looks for stays on
    # the screen while the arrow is held (the same lines down the window:
    # 0.57 shows it in at least two of the three on TOS 4.04, EmuTOS and
    # TOS 1.04), so two pictures of three with a band twice fail it
    shots = []
    for n in range(3):
        if n:
            time.sleep(0.33)
        shots.append(Image.open(r.shot(95 + n)).convert("RGB"))
    r.mouse.xdo("mouseup", "1")
    r.mouse.move(x + w // 2, y + h // 2)
    tops = [e for e in r.events()[mark:] if e.startswith("arrowed ")]

    def twice(held):
        rows = [tuple(held.crop((x, y + k, x + w, y + k + 1)).getdata()) for k in range(h - 120)]
        textured = [len(set(row)) > 1 for row in rows]
        seen, same = {}, []
        for k in range(0, len(rows) - 16):
            if sum(textured[k:k + 16]) < 10:
                continue
            key = hash(tuple(rows[k:k + 16]))
            if key in seen and rows[seen[key]:seen[key] + 16] == rows[k:k + 16]:
                same.append((seen[key], k))
            seen.setdefault(key, k)
        return same
    same = [twice(im) for im in shots]
    check("%s: %s, the down arrow held: no line twice in the window while it is held" % (group, name),
          len(tops) > 3 and sum(1 for x in same if x) < 2, "%d steps; the same rows in each picture at %s" %
          (len(tops), [s[:4] for s in same]))
    time.sleep(settle)


def family_ui(r, group, name, settle):
    """the family's shared pieces (AERA-Atari's UI decisions of 9 and 10
    Nov 2026): a toolbar button's tip after the pointer rests on it
    (D18, common's tooltip.c: 0.7 s), and Insert opening the page's menu
    (D17), closed with Esc"""
    tb = [e for e in r.events() if e.startswith("toolbar ")]
    if not check("%s: %s, the toolbar for the tip" % (group, name), tb, str(r.events()[-4:])):
        return
    bx, by, bw, bh, step = (int(v) for v in re.findall(r"-?\d+", tb[-1])[:5])
    hx = bx + 3 * step     # (Home, the fourth)
    mark = len(r.events())
    r.mouse.move(hx + bw // 2, by + bh // 2)
    time.sleep(3 + settle)
    r.shot(80)
    tips = [e for e in r.events()[mark:] if e.startswith("tip ")]
    check("%s: %s, the pointer resting on Home shows its tip (D18)" % (group, name), "tip Home" in tips, str(tips))
    r.mouse.move(hx + bw // 2, by + 200)
    time.sleep(1 + settle)
    mark = len(r.events())
    r.key(0x52)                        # Insert
    menu = r.wait(r"insert menu at ", 30)
    time.sleep(2 + settle)
    r.shot(81)
    r.key(0x01)                        # (Esc: the menu closed, nothing chosen)
    time.sleep(1 + settle)
    check("%s: %s, Insert opens the page's menu (D17)" % (group, name), menu is not None,
          "\n".join(r.events()[mark:]))


def held_presses(r, group, name, page, settle):
    """the guidelines' 5.8 by the screen's pixels: a link and a toolbar
    button (Home) pressed and held still for a second show pressed before
    the release (TOS's AES holds wind_update(BEG_UPDATE) back while the
    button is held still, so a press drawn under it showed only at the
    release: common's press_update_begin, EHypView's finding of 1 Nov
    2026); moved off them and let go, nothing follows"""
    shown = [e for e in r.events() if e.startswith("shown ")]
    tb = [e for e in r.events() if e.startswith("toolbar ")]
    if not check("%s: %s, the page and the toolbar for the held presses" % (group, name), shown and tb,
                 str(r.events()[-4:])):
        return
    m = re.search(r"height (\d+) .*area (\d+) (\d+) (\d+) (\d+) top", shown[-1])
    area = tuple(int(m.group(i)) for i in range(2, 6))
    bx, by, bw, bh, step = (int(v) for v in re.findall(r"-?\d+", tb[-1])[:5])
    hx = bx + 3 * step     # (Home, the fourth)
    r.key(0x47, (SHIFT,))  # (Shift-ClrHome: the page's end, where its links are)
    time.sleep(settle + 2)
    pt = link_point(page, area, max(0, int(m.group(1)) - area[3]), "a link")
    presses = [("a toolbar button (Home)", (hx + bw // 2, by + bh // 2), (hx, by, hx + bw, by + bh))]
    if pt is not None and area[1] <= pt[1] < area[1] + area[3]:
        presses.insert(0, ("a link", pt, (pt[0] - 4, pt[1] - 12, pt[0] + 60, pt[1] + 6)))
    else:
        check("%s: %s, a link on the screen to press" % (group, name), False, str(pt))
    for k, (what, at, box) in enumerate(presses):
        r.mouse.move(*at)
        time.sleep(settle)
        before = Image.open(r.shot(90 + 2 * k)).convert("RGB").crop(box)
        r.mouse.xdo("mousedown", "1")
        time.sleep(1.0)
        held = Image.open(r.shot(91 + 2 * k)).convert("RGB").crop(box)     # (the button still down)
        changed = sum(1 for a, b in zip(list(before.getdata()), list(held.getdata())) if a != b)
        mark = len(r.events())
        r.mouse.move(at[0], at[1] + 60)
        r.mouse.xdo("mouseup", "1")
        time.sleep(settle)
        went = [e for e in r.events()[mark:] if e.startswith("shown ") or e.startswith("load ")]
        check("%s: %s, %s held still a second shows pressed, let go off it nothing follows (5.8)" % (group, name, what),
              changed > 5 and not went, "%d pixels changed; %s" % (changed, went))


def text_point(url, area, top, text):
    """where on the screen some text of the page is"""
    x0, y0, w, _ = area
    p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                        "-w", str(w), "-d", url], capture_output=True, text=True, timeout=60)
    for line in p.stdout.splitlines():
        m = re.match(r'text (\d+),(\d+) .* "(.*)"$', line)
        if m and text in m.group(3):
            return x0 + int(m.group(1)) + 4, y0 + int(m.group(2)) - top - 4
    return None


def ctl_point(url, area, top, n, right=False):
    """where on the screen the page's control n (in the order drawn) is:
    its middle, or near its right end"""
    x0, y0, w, _ = area
    p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                        "-w", str(w), "-d", url], capture_output=True, text=True, timeout=60)
    ctls = [re.match(r"control (\d+),(\d+) (\d+)x(\d+) ", line) for line in p.stdout.splitlines()
            if line.startswith("control ")]
    if n >= len(ctls):
        return None
    x, y, cw, ch = (int(ctls[n].group(i)) for i in range(1, 5))
    return x0 + x + (cw - 4 if right else cw // 2), y0 + y + ch // 2 - top


def browse():
    import server  # the pages and files
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("browse: the test server", False)
    xvfb = machines.xvfb(DISPLAY)    # once it answers (None: one was there)
    site = "http://127.0.0.1:%d/site/" % HTTP
    # (the home page's search box: its words to the test site's echo)
    hd = hd_for("browse", site, "SEARCH=%secho?q=%%s\r\n" % site + os.environ.get("GUI_INF", "").replace("\\n", "\r\n"))
    shutil.copy(os.path.join(work, "CACERT.PEM"), os.path.join(hd, "cacert.pem"))      # the test authority
    def dl_case(how):
        name = "CHUNKED" if how == "Esc" else "TRICKLE.ZIP"
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/%s" % (HTTP, "chunked" if how == "Esc" else "trickle"))
        r.key(RETURN)
        sv = r.wait(r"save link", 120)
        time.sleep(3)		# the file selector
        r.key(RETURN)
        box = r.wait(r"download box [A-Z]", 60)
        closed = None
        time.sleep(8)
        if how.startswith("Esc"):
            r.shot(5)
            r.key(0x01)
        elif box is not None:
            bx, by, bw, bh = (int(v) for v in box.split()[-4:])
            r.shot(6)		# (the bar part of the way, by the file's size)
            # (the emulated pointer may sit off the host's after a long run:
            # the box logs where each press came, and a press off Cancel is
            # followed by one moved by the difference)
            tx, ty = bx + bw // 2, by + bh // 2
            r.mouse.move(tx, ty)
            time.sleep(2)
            for _ in range(3):
                r.mouse.click_here()
                got = r.wait(r"download box (click|closed)", 20)
                if got and got.startswith("download box closed"):
                    closed = got
                    break
                m = re.match(r"download box click (-?\d+) (-?\d+) on (-?\d+)", got or "")
                if not m:
                    # (no press reached the box at all: the 1.40 gate's full
                    # browse run, its three cases after this one failing in
                    # turn as the file came whole. The pointer glided off
                    # and back, so that the AES sees it move and the
                    # button's state is sent again, then pressed once more)
                    print("note  downloads: the press on Cancel not seen, pressed again", flush=True)
                    r.mouse.move(tx, ty - bh * 3)
                    r.mouse.move(tx, ty)
                    time.sleep(1)
                    continue
                if int(m.group(3)) >= 0 and abs(int(m.group(1)) - tx) < bw // 2 and \
                        abs(int(m.group(2)) - ty) < bh // 2:
                    break
                loc = dict(l.split("=") for l in r.mouse.xdo("getmouselocation", "--shell").split())
                r.mouse.xdo("mousemove", str(int(loc["X"]) + tx - int(m.group(1))),
                            str(int(loc["Y"]) + ty - int(m.group(2))))
                time.sleep(2)
        closed = closed or r.wait(r"download box closed ", 120)
        ev = r.wait(r"stopped", 30)
        check("downloads: the box, %s stops the file" % how, sv is not None and box is not None and
              box.startswith("download box %s %s cancel " % (name, "-1" if how == "Esc" else len(server.BIG))) and
              ev is not None and closed is not None and closed.startswith("download box closed 2 ") and
              int(closed.split()[4]) > 0 and not os.path.exists(os.path.join(hd, name)) and
              not os.path.exists(os.path.join(hd, name.lower())) and
              (how.startswith("Esc") or "download cancelled at " in " ".join(r.events())), str(r.events()[-8:]))
        time.sleep(3)		# (the machine at rest again before the next keys)

    def dl_click(when):
        # the mouse still the AES's after the box: a link on the start page
        # clicked is followed (a press the box took and kept would leave
        # the button held for good)
        r.key(L, (CTRL,))
        r.type(site)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        pt2 = link_point(site, tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5)),
                         "the second page") if m else None
        if pt2 is not None:
            r.mouse.move(0, 0)
            time.sleep(1)
            r.mouse.click(*pt2)
        ev = r.wait(r"shown ", 15)
        if ev is None and pt2 is not None:
            # (the rig's, not EWeb's: with the emulated serial line at full
            # speed Hatari can lose the mouse's packets, the button's
            # release among them, and TOS then takes the next press as no
            # change (click_here's note). The first click after the box was
            # lost in 3 runs of 6 with 1.28 and taken at once the second
            # time (27 Nov 2026): a press EWeb kept would lose both)
            print("note  downloads: the click after the box (%s) clicked again" % when, flush=True)
            r.mouse.click(*pt2)
            ev = r.wait(r"shown ", 60)
        ev = ev or r.wait(r"shown ", 60)
        check("downloads: a click taken after the box (%s)" % when, ev is not None and "two.html" in ev, str(r.events()[-6:]))
        r.shot(69 if when == "Cancel" else 68)


    def downloads():
        # 2 MB that come slowly over the serial line, a file EWeb doesn't
        # show: the file selector, then the download's box (the owner, 9 Nov
        # 2026: its name, a bar by its size, Cancel) as it comes; Esc stops
        # it, nothing is left on the disk, and the page before stays; the
        # box's Cancel stops it too
        # (Cancel on /trickle, which comes slowly with its size: the
        # emulated serial line at full speed loses the mouse's packets)
        dl_case("Cancel")
        # Esc while the data comes steadily (/trickle's 8 KB every 0.2 s, no read comes
        # back empty: common's conn.c fill() looked at the stop only then, until
        # AERA-Atari d6df3b9f, 22 Dec 2026)
        dl_case("Esc steady")
        # the same file from the secure site: the box is up before the
        # second request (the first stopped at its headers), so through its
        # handshake too; Esc then leaves no file and no connection open
        # (the bridge's log: each one opened to the secure port since is
        # closed by the Atari)
        blog = os.path.join(OUT, "browse.bridge.log")
        mark = len(open(blog).read().splitlines()) if os.path.exists(blog) else 0
        time.sleep(5)
        r.key(L, (CTRL,))
        r.type("https://127.0.0.1:%d/trickle" % HTTPS)
        r.key(RETURN)
        sv = r.wait(r"save link", 600)
        time.sleep(3)		# the file selector
        r.key(RETURN)
        box = r.wait(r"download box [A-Z]", 60)
        r.key(0x01)		# at once: in the second request's handshake
        closed = r.wait(r"download box closed ", 300)
        time.sleep(3)
        lines = open(blog).read().splitlines()[mark:] if os.path.exists(blog) else []
        opened = [l.split()[2].rstrip(":") for l in lines if l.endswith(":%d" % HTTPS) and ": open " in l]
        left = [c for c in opened
                if not any(l.startswith("bridge: conn %s: closed by the Atari" % c) or
                           l.startswith("bridge: conn %s closed by the server" % c)
                           for l in lines[max(i for i, l in enumerate(lines)
                                              if l.startswith("bridge: conn %s: open" % c)):])]
        check("downloads: the box up through the second handshake, Esc there leaves nothing",
              sv is not None and box is not None and box.startswith("download box TRICKLE.ZIP %d " % len(server.BIG)) and
              closed is not None and closed.startswith("download box closed 2 0 ") and len(opened) >= 2 and
              not left and not os.path.exists(os.path.join(hd, "TRICKLE.ZIP")) and
              not os.path.exists(os.path.join(hd, "trickle.zip")),
              str(r.events()[-8:]) + "\n" + "\n".join(lines))
        dl_click("Cancel and https")
        dl_case("Esc")
        dl_click("Esc on a file at the line's full speed")

    r = Run("browse", "Falcon:16", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown ", 300)
        check("browse: the start page over the network", ev is not None and ev.startswith("shown " + site + " "),
              str(r.events()))
        r.shot(0)
        if ev is None:
            return
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev)
        area = tuple(int(m.group(i)) for i in range(1, 5))
        pt = link_point(site, area, int(m.group(5)), "the second page")
        if not check("browse: the link found on the page", pt is not None):
            return
        if os.environ.get("GUI_DL_ONLY"):
            downloads()		# (the download box's cases alone)
            return
        # the guidelines' 5.8: pressed, the link is drawn at once in
        # :active's red; moved off it while held and let go, nothing is
        # followed (a drag: text selected)
        r.mouse.move(*pt)
        r.mouse.xdo("mousedown", "1")
        time.sleep(0.5)
        im = Image.open(r.shot(30)).convert("RGB").crop((pt[0] - 4, pt[1] - 12, pt[0] + 60, pt[1] + 6))
        red = sum(1 for px in im.getdata() if px[0] > 180 and px[1] < 80 and px[2] < 80)
        r.mouse.move(pt[0], pt[1] + 60)
        r.mouse.xdo("mouseup", "1")
        ev = r.wait(r"shown ", 3)
        check("browse: a link drawn pressed at the press, not followed when let go off it (5.8)",
              red > 5 and ev is None, "%d red pixels, %s" % (red, ev))
        r.mouse.click(*pt)
        ev = r.wait(r"shown ", 120)
        check("browse: a link clicked", ev is not None and ev.startswith("shown %stwo.html " % site), str(r.events()))
        r.shot(1)
        r.key(UNDO)
        ev = r.wait(r"shown ", 120)
        check("browse: Undo goes back", ev is not None and ev.startswith("shown %s " % site), str(r.events()))
        r.shot(2)
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/two.html#end" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        top = int(re.search(r"top (\d+)", ev).group(1)) if ev else 0
        check("browse: an address typed, scrolled to its anchor",
              ev is not None and ev.startswith("shown %stwo.html#end " % site) and top > 1000, str(r.events()))
        r.shot(3)
        # a long page scrolled the way people do: Down a line at a time,
        # Shift-Down and Space a page (what stays on the screen is moved,
        # the new rows drawn), then Back from memory; EWEB.PRG still answers
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/page" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("browse: a long page", ev is not None and ev.startswith("shown http://127.0.0.1:%d/page " % HTTP),
              str(r.events()))
        for _ in range(25):
            r.key(DOWN)
        for _ in range(6):
            r.key(DOWN, (SHIFT,))
        for _ in range(6):
            r.key(SPACE)
        for _ in range(4):
            r.key(SPACE, (SHIFT,))
        time.sleep(3)
        r.shot(6)
        r.key(UNDO)
        ev = r.wait(r"shown ", 120)
        ms = re.search(r"fetch (\d+)", ev or "")
        check("browse: scrolled, then Back from memory",
              ev is not None and ev.startswith("shown %stwo.html#end " % site) and ms is not None and
              int(ms.group(1)) < 200, str(r.events()))
        # a secure page: the TLS handshake on the emulated 68030 and DSP,
        # the window alive meanwhile
        r.key(L, (CTRL,))
        r.type("https://127.0.0.1:%d/site/" % HTTPS)
        r.key(RETURN)
        ev = r.wait(r"shown ", 600)
        check("browse: a secure page", ev is not None and ev.startswith("shown https://127.0.0.1:%d/site/ " % HTTPS),
              str(r.events()))
        r.shot(4)
        # a page of pictures: shown first, its pictures after, the window
        # scrolled while they come (Down doesn't stop them)
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/pics.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("browse: a page of pictures shown", ev is not None and ev.startswith("shown %spics.html " % site),
              str(r.events()))
        r.key(DOWN)
        r.key(DOWN, (SHIFT,))
        ev = r.wait(r"pictures ", 600)
        evs = r.events()
        dec = [e for e in evs if e.startswith("picture %s" % site) and " decoded at " in e]
        check("browse: its pictures, with the window scrolled meanwhile",
              ev is not None and ev.endswith(" 6") and len(dec) == 5 and
              any(e.startswith("picture %sgone.png failed" % site) for e in evs) and
              any(e.startswith("relaid ") for e in evs), "\n".join(evs[-14:]))
        # the throbber went round while they came (each 110 ms)
        thr = r.wait(r"throbber ", 30)
        check("browse: the throbber moved while the pictures came", thr is not None and int(thr.split()[1]) >= 8,
              thr or "no throbber line")
        r.key(0x47)		# ClrHome: the top
        time.sleep(2)
        r.shot(7)
        # the toolbar's Stop lit while a page's pictures come, and pressed
        # it stops them as Esc does (decided 27 Oct 2026: it was lit only
        # while the page itself came)
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/lazy.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        time.sleep(0.5)
        r.mouse.click(4 + 5 * 38 + 18, 60)
        pics = r.wait(r"pictures ", 120)
        evs = r.events()
        check("browse: Stop pressed while the pictures come stops them",
              ev is not None and ev.startswith("shown %slazy.html " % site) and pics is not None and
              int(pics.split()[-1]) < 8 and any(e.startswith("status Pictures stopped.") for e in evs),
              "%r\n%s" % (pics, "\n".join(evs[-6:])))
        # keys typed while the pictures come (over TLS, where a
        # picture's step reads several keys before it stops): each put off
        # till the picture has stopped, none lost (demozoo.org, 26 Oct
        # 2026: only the first was kept, and an address typed then lost a
        # character)
        r.key(L, (CTRL,))
        r.type("https://127.0.0.1:%d/site/lazy.html" % HTTPS)
        r.key(RETURN)
        ev = r.wait(r"shown ", 600)
        time.sleep(4)
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/form.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 300)
        check("browse: an address typed while the pictures come, every key kept",
              ev is not None and ev.startswith("shown %sform.html " % site), str(ev))
        # a frameset: its frames fetched after it, as tall as the window;
        # the menu's link naming the main frame loads there (the address
        # the same), Back (Undo) shows the main frame's page before
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/fs.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        r.wait(r"pictures ", 300)
        evs = r.events()
        check("frames: a frameset's frames fetched after it", ev is not None and ev.startswith("shown %sfs.html " % site) and
              any(e.startswith("frame %sfsmenu.html shown" % site) for e in evs) and
              any(e.startswith("frame %sfsmain.html shown" % site) for e in evs), "\n".join(evs[-10:]))
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        pt = None
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            pt = link_point(site + "fs.html", area, int(m.group(5)), "One in main", ("-H", str(area[3])))
        if pt is not None:
            r.mouse.click(*pt)
            one = r.wait(r"frame \S+ (shown|failed)", 300)
            r.wait(r"pictures ", 300)
            time.sleep(2)
            r.shot(27)
            check("frames: a link into the main frame", one is not None and
                  one.startswith("frame %sfsone.html shown" % site), "\n".join(r.events()[-10:]))
            r.key(UNDO)
            back = r.wait(r"frame \S+ (shown|failed)", 300)
            r.wait(r"shown ", 120)	# (the page shown again: not the next step's)
            time.sleep(2)
            r.shot(28)
            check("frames: Back shows the main frame's page before", back is not None and
                  back.startswith("frame %sfsmain.html shown" % site), "\n".join(r.events()[-10:]))
        else:
            check("frames: the menu's link found", False, str(ev))
        # windows: ^N opens another, with the home page; a link whose
        # target is _blank opens one too, and one naming a window opens
        # it once, then loads there; ^W tops the next window, ^U closes
        # the window in front (the guidelines' 3.2, 27 Oct 2026)
        r.key(N, (CTRL,))
        nw = r.wait(r"window \d+ of ", 60)
        ev = r.wait(r"shown ", 120)
        time.sleep(3)
        r.shot(29)
        check("windows: ^N opens another with the home page", nw is not None and nw.startswith("window 2 of ") and
              ev is not None, "\n".join(r.events()[-8:]))
        mark = len(r.events())
        r.key(W, (CTRL,))
        time.sleep(2)
        r.shot(70)
        r.key(W, (CTRL,))
        time.sleep(2)
        nexts = [e for e in r.events()[mark:] if e == "next window"]
        check("windows: ^W tops the next window, in turn", len(nexts) == 2, "\n".join(r.events()[mark:]))
        # the Window menu (decided 14 Nov 2026): the windows' commands (New
        # window, Close window, Next window: rows 0 to 2, decided 3 Dec 2026)
        # and a line, then EWeb's windows, the oldest first, the one in front
        # ticked (the newest, after two ^W); choosing one brings it to the
        # front
        mark = len(r.events())
        r.mouse.move(8 * len(" EWeb  File  Edit  View  Bookmarks  Win"), 5)	# the Window menu, dropped
        time.sleep(1)
        r.shot(71)
        r.mouse.click(8 * len(" EWeb  File  Edit  View  Bookmarks  Window"), 20 + 4 * 16 + 8)	# the first window
        time.sleep(2)
        r.mouse.move(8 * len(" EWeb  File  Edit  View  Bookmarks  Win"), 5)
        time.sleep(1)
        r.shot(72)
        r.mouse.click(8 * len(" EWeb  File  Edit  View  Bookmarks  Window"), 20 + 5 * 16 + 8)	# the second
        time.sleep(2)
        picks = [e for e in r.events()[mark:] if " from the Window menu" in e]
        check("windows: the Window menu lists them, each brought to the front",
              picks == ["window 1 from the Window menu", "window 2 from the Window menu"], "\n".join(r.events()[mark:]))
        # Window > Next window (its third row) as ^W
        mark = len(r.events())
        r.mouse.move(8 * len(" EWeb  File  Edit  View  Bookmarks  Win"), 5)
        time.sleep(1)
        r.mouse.click(8 * len(" EWeb  File  Edit  View  Bookmarks  Window"), 20 + 2 * 16 + 8)
        time.sleep(2)
        check("windows: Window > Next window tops the one behind",
              "next window" in r.events()[mark:], "\n".join(r.events()[mark:]))
        # ^W back to the second, so ^U closes it and the first window (in its
        # own place, which the cases after count on) is left
        mark = len(r.events())
        r.key(W, (CTRL,))
        time.sleep(2)
        r.key(U, (CTRL,))
        cl = r.wait(r"window closed", 30)
        check("windows: ^U closes the window in front", cl is not None, "\n".join(r.events()[-6:]))
        # Esc in the address: the page's address back (3.5's exception)
        r.key(L, (CTRL,))
        r.type("zzz")
        r.key(ESC)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("windows: Esc in the address puts the page's address back", ev is not None and
              "zzz" not in ev and ev.startswith("shown http"), str(ev))
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/blank.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            pt = link_point(site + "blank.html", area, int(m.group(5)), "One in a new window")
            r.mouse.click(*pt)
            nw = r.wait(r"window \d+ of ", 60)
            ev2 = r.wait(r"shown ", 120)
            r.wait(r"pictures ", 300)
            time.sleep(2)
            r.shot(30)
            check("windows: a _blank link opens a window", nw is not None and nw.startswith("window 2 of ") and
                  ev2 is not None and ev2.startswith("shown %sfsone.html " % site), "\n".join(r.events()[-8:]))
            r.key(U, (CTRL,))
            cl = r.wait(r"window closed", 30)
            time.sleep(1)
            pt = link_point(site + "blank.html", area, int(m.group(5)), "Main in the side window")
            r.mouse.click(*pt)
            nw = r.wait(r"window \d+ of ", 60)
            ev2 = r.wait(r"shown ", 120)
            check("windows: a link naming a window opens it", cl is not None and nw is not None and
                  ev2 is not None and ev2.startswith("shown %sfsmain.html " % site), "\n".join(r.events()[-8:]))
            r.key(U, (CTRL,))
            r.wait(r"window closed", 30)
        else:
            check("windows: the page of links shown", False, str(ev))
        # a picture button three screens tall (webgate's live view's):
        # clicked near its top, the place sent is there. The page went to
        # the button's end first, and the place was worked out after it
        # (decided 20 Nov 2026: the Gateway's browser was clicked on the page's foot)
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/tall.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        im = None
        if m and ev.startswith("shown %stall.html " % site):
            x0, y0, w, _ = (int(m.group(i)) for i in range(1, 5))
            p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                                "-w", str(w), "-d", site + "tall.html"], capture_output=True, text=True, timeout=60)
            im = re.search(r"^image (\d+),(\d+) (\d+)x(\d+) .*the picture button", p.stdout, re.M)
        if im:
            r.mouse.click(x0 + int(im.group(1)) + 40, y0 + int(im.group(2)) - int(m.group(5)) + 30)
            ev = r.wait(r"shown ", 120)
            got = re.search(r"at\.x=(\d+)&at\.y=(\d+)$", ev or "")
            # (in the picture's own pixels: 40 and 30 on the screen are
            # 50 and 37 at the rig's zoom of 80; the button's end is 1500)
            gx, gy = (int(got.group(1)), int(got.group(2))) if got else (0, 0)
            check("forms: a picture button three screens tall, clicked near its top, sends where",
                  got is not None and 35 <= gx <= 60 and gy < 100 and abs(gy * 40 - gx * 30) <= 4 * 40,
                  str(ev))
            r.key(UNDO)
            r.wait(r"shown ", 120)
        else:
            check("forms: a picture button three screens tall, clicked near its top, sends where", False,
                  "page or button not found: %s" % ev)
        # forms: the search field clicked at its end, typed into, Return
        # sends it with GET; Back shows it as it was left
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/form.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("forms: the page shown", ev is not None and ev.startswith("shown %sform.html " % site), str(r.events()))
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            pt = ctl_point(site + "form.html", area, int(m.group(5)), 0, right=True)
            r.mouse.click(*pt)
            r.type("st")
            r.shot(8)
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            # (the log has no query: what was typed stays out of it, 7.3;
            # the echo page's title says what came)
            check("forms: typed into a field, sent with Return", ev is not None and
                  ev.startswith("shown %secho " % site) and "atarist" not in ev.split(" title ")[0] and
                  ev.endswith("title GET||q=atarist&go=Find"), str(r.events()))
            r.key(UNDO)
            ev = r.wait(r"shown ", 120)
            check("forms: Back to the form", ev is not None and ev.startswith("shown %sform.html " % site),
                  str(r.events()))
            # the Hebrew keyboard (F10, as the family's apps: the owner, 5 Nov
            # 2026): 'a' types shin, sent as UTF-8; F10 again, off. Its
            # badge at the info line's right end while it is on (the owner,
            # 6 Nov 2026), gone when it is off
            r.mouse.click(*ctl_point(site + "form.html", area, int(m.group(5)), 0, right=True))
            time.sleep(1)
            def foot(n):
                im = Image.open(r.shot(n)).convert("RGB")
                return im.crop((im.width - 80, im.height - 48, im.width, im.height))
            off_before = foot(60)
            r.key(0x44)
            time.sleep(1)
            on = foot(61)
            r.type("a")
            r.key(0x44)
            time.sleep(1)
            off_after = foot(62)
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            same = lambda a, b: list(a.getdata()) == list(b.getdata())
            check("forms: the Hebrew keyboard's letter typed (F10), its badge on the info line", ev is not None and
                  ev.endswith("title GET||q=atarist%D7%A9&go=Find") and
                  not same(off_before, on) and same(off_before, off_after), str(r.events()))
            r.key(UNDO)
            ev = r.wait(r"shown ", 120)
            check("forms: Back to the form again", ev is not None and ev.startswith("shown %sform.html " % site),
                  str(r.events()))
            # the login: its name typed, Tab to the password, Tab to the
            # box, Space ticks it; its button clicked sends it with POST
            r.mouse.click(*ctl_point(site + "form.html", area, int(m.group(5)), 2))
            r.type("alex")
            r.key(TAB)
            r.type("pw")
            r.key(TAB)
            r.key(SPACE)
            # its label's words clicked twice: off, then on again
            lp = text_point(site + "form.html", area, int(m.group(5)), "Keep me")
            r.mouse.click(*lp)
            r.mouse.click(*lp)
            r.shot(9)
            r.mouse.click(*ctl_point(site + "form.html", area, int(m.group(5)), 7))
            ev = r.wait(r"shown ", 120)
            check("forms: a login sent with POST", ev is not None and ev.startswith("shown %secho " % site) and
                  ev.endswith("title POST|application/x-www-form-urlencoded|user=alex&pw=pw&keep=on&lang=en"
                              "&note=a&login=Log+in"), str(r.events()))
            # (its password offered to be kept: Esc, the alert's last
            # button, Not now)
            offer = r.wait(r"passwords offer", 30)
            r.key(ESC)
            check("forms: the login's password offered, Not now", offer is not None and
                  offer.startswith("passwords offer save"), str(r.events()[-4:]))
            r.shot(10)
            # a file sent: Back to the form, its file control clicked (the
            # file selector: TABLES.HTM, next to EWEB.PRG, typed in its
            # selection line, Return), its name on the control, the form
            # sent: the echo page has its every byte
            r.key(UNDO)
            ev = r.wait(r"shown ", 120)
            if ev is not None and ev.startswith("shown %sform.html " % site):
                r.mouse.click(*ctl_point(site + "form.html", area, int(m.group(5)), 9))
                time.sleep(3)		# the file selector
                r.type("TABLES.HTM")
                r.key(RETURN)
                chosen = r.wait(r"a file chosen for a control", 30)
                time.sleep(1)
                r.shot(11)
                r.mouse.click(*ctl_point(site + "form.html", area, int(m.group(5)), 10))
                ev = r.wait(r"shown ", 120)
                data = open(os.path.join(ROOT, "tests/layout/tables.html"), "rb").read()
                import hashlib
                check("forms: a file chosen with the file selector and sent", chosen is not None and
                      ev is not None and ev.endswith('title POST|multipart/form-data|title=x;f=(file "TABLES.HTM")'
                                                     '[%d text/html %s];up=Send'
                                                     % (len(data), hashlib.sha1(data).hexdigest()[:12])),
                      str(r.events()[-6:]))
            else:
                check("forms: Back to the form for a file", False, str(ev))
        # saved passwords (decided 10 Dec 2026): a login sent, Save, a new
        # master password twice; passwords.dat has neither the user name
        # nor the password in the clear; the page again: filled at once,
        # sent as it was filled, nothing offered; about:passwords lists it
        def login_page():
            r.key(L, (CTRL,))
            r.type("127.0.0.1:%d/site/login.html" % HTTP)
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            return ev, m
        ev, m = login_page()
        check("passwords: the login page shown", ev is not None and ev.startswith("shown %slogin.html " % site),
              str(r.events()[-3:]))
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            r.mouse.click(*ctl_point(site + "login.html", area, int(m.group(5)), 0))
            r.type("sam")
            r.key(TAB)
            r.type("Falcon030")
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            offer = r.wait(r"passwords offer", 30)
            check("passwords: a login sent, its password offered", ev is not None and
                  ev.endswith("title POST|application/x-www-form-urlencoded|user=sam&pass=Falcon030") and
                  offer is not None and offer.startswith("passwords offer save"), str(r.events()[-4:]))
            r.key(RETURN)			# (Save, the default)
            ask = r.wait(r"passwords ask new", 30)
            time.sleep(1)
            r.shot(84)
            r.type("a long master")
            r.key(RETURN)
            again = r.wait(r"passwords ask again", 30)
            r.type("a long master")
            r.key(RETURN)
            made = r.wait(r"passwords made", 60)
            saved_at = r.wait(r"passwords saved", 30)
            dat = os.path.join(hd, "passwords.dat")
            data = open(dat, "rb").read() if os.path.exists(dat) else b""
            check("passwords: Save, a master password made (asked twice), the login kept",
                  ask is not None and again is not None and made is not None and made.startswith("passwords made yes")
                  and saved_at is not None and data.startswith(b"EWEB PASSWORDS 1") and b"login" not in data
                  and b"sam" not in data and b"Falcon030" not in data and b"a long master" not in data
                  and b"http://127.0.0.1:%d" % HTTP in data, "%s %s %r" % (made, saved_at, data[:40]))
            ev, m = login_page()
            filled = r.wait(r"passwords filled", 30)
            time.sleep(1)
            r.shot(85)
            check("passwords: the page again, filled at once (the master password not asked again)",
                  filled is not None and not any(e.startswith("passwords ask") for e in r.events()[-4:]),
                  str(r.events()[-4:]))
            if m:
                area = tuple(int(m.group(i)) for i in range(1, 5))
                r.mouse.click(*ctl_point(site + "login.html", area, int(m.group(5)), 2))
                ev = r.wait(r"shown ", 120)
                time.sleep(2)
                check("passwords: sent as filled, nothing offered (the same as kept)", ev is not None and
                      ev.endswith("user=sam&pass=Falcon030") and
                      not any(e.startswith("passwords offer") for e in r.events()[-3:]), str(r.events()[-3:]))
            # Fill saved login... (the owner, 12 Dec 2026): the user name
            # changed by hand, then the field's menu (a right-click, Up to
            # its last item, Return) fills the saved login over it
            ev, m = login_page()
            r.wait(r"passwords filled", 30)
            if m:
                area = tuple(int(m.group(i)) for i in range(1, 5))
                pt = ctl_point(site + "login.html", area, int(m.group(5)), 0)
                r.mouse.click(*pt)
                r.type("xyz")
                r.mouse.click(*pt, button="3")
                time.sleep(1)
                r.shot(87)
                r.key(UP)
                r.key(RETURN)
                asked = r.wait(r"passwords fill asked", 30)
                filled = r.wait(r"passwords filled", 30)
                r.mouse.click(*ctl_point(site + "login.html", area, int(m.group(5)), 2))
                ev = r.wait(r"shown ", 120)
                check("passwords: Fill saved login... in a field's menu fills it over what was typed",
                      asked is not None and filled is not None and ev is not None and
                      ev.endswith("user=sam&pass=Falcon030"), "%s %s %s" % (asked, filled, ev))
            r.key(L, (CTRL,))
            r.type("about:passwords")
            r.key(RETURN)
            ev = r.wait(r"shown ", 60)
            time.sleep(1)
            r.shot(86)
            check("passwords: about:passwords lists it", ev is not None and ev.startswith("shown about:passwords ")
                  and ev.endswith("title Passwords"), str(ev))
        # saving: the page shown (^S, the file selector's OK), a link's
        # file (Alternate-click), a file EWeb doesn't show (opened)
        def saved(name):
            path = os.path.join(hd, name)
            return open(path, "rb").read() if os.path.exists(path) else None
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/files.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("saving: the page shown", ev is not None and ev.startswith("shown %sfiles.html " % site),
              str(r.events()))
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            # selecting: a drag from one link's text into another's
            # selects (neither followed); ^C copies it, as ewrender's -x
            # selects it from the same places
            top = int(m.group(5))
            a = link_point(site + "files.html", area, top, "A big")
            b = link_point(site + "files.html", area, top, "A small")
            if check("selecting: the links' places", a is not None and b is not None):
                r.mouse.drag(a[0] + 16, a[1], b[0] + 40, b[1])
                sel = r.wait(r"selected", 60)
                time.sleep(1)
                r.shot(21)
                r.key(C, (CTRL,))
                cp = r.wait(r"copied ", 30)
                want = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f",
                                       os.path.join(ROOT, "binary/EWEB.FNT"), "-w", str(area[2]), "-d", "-x",
                                       "%d,%d,%d,%d" % (a[0] + 16 - area[0], a[1] - area[1] + top,
                                                        b[0] + 40 - area[0], b[1] - area[1] + top),
                                       site + "files.html"], capture_output=True, text=True, timeout=60).stdout
                wm = re.search(r'^selected: item \d+ \d+ to item \d+ \d+ "(.*)"$', want, re.M)
                clip = None
                for _ in range(20):
                    clip = saved("CLIPBRD/SCRAP.TXT")
                    if clip:
                        break
                    time.sleep(0.5)
                check("selecting: a drag over links selects, none followed", sel is not None and
                      sel.startswith("selected: ") and r.wait(r"shown ", 2) is None, str(r.events()))
                check("selecting: ^C copies it, as ewrender selects it", wm is not None and cp is not None and
                      clip is not None and clip.decode("latin-1") == wm.group(1).replace("\\n", "\r\n"),
                      "%r %r %r" % (wm.group(1) if wm else want, cp, clip))
            r.key(S, (CTRL,))
            time.sleep(3)		# the file selector
            r.shot(11)
            r.key(RETURN)
            ev = r.wait(r"saved ", 60)
            check("saving: ^S, the page as it came", ev == "saved %d" % len(server.FILES_PAGE) and
                  saved("FILES.HTM") == server.FILES_PAGE, str(r.events()))
            r.send("hatari-event keydown 0x%x" % ALT)
            r.mouse.click(*link_point(site + "files.html", area, int(m.group(5)), "A small file"))
            r.send("hatari-event keyup 0x%x" % ALT)
            time.sleep(3)
            r.key(RETURN)
            ev = r.wait(r"saved ", 120)
            check("saving: Alternate-click, a link's file", ev == "saved %d" % len(server.SMALL) and
                  saved("SMALL.BIN") == server.SMALL, str(r.events()))
            r.key(L, (CTRL,))
            r.type("127.0.0.1:%d/site/small.zip" % HTTP)
            r.key(RETURN)
            dl = r.wait(r"save link", 120)
            time.sleep(3)
            r.key(RETURN)
            box = r.wait(r"download box [A-Z]", 60)
            ev = r.wait(r"saved ", 60)
            check("saving: a file EWeb doesn't show, in the download's box, its size",
                  dl is not None and box is not None and
                  box.startswith("download box SMALL.ZIP %d cancel " % len(server.SMALL)) and
                  ev == "saved %d" % len(server.SMALL) and saved("SMALL.ZIP") == server.SMALL, str(r.events()))
            # a text file its server says to save (Content-Disposition:
            # attachment): the file selector offers its filename's name
            r.key(L, (CTRL,))
            r.type("127.0.0.1:%d/site/dl/report" % HTTP)
            r.key(RETURN)
            dl = r.wait(r"save link", 120)
            time.sleep(3)
            r.shot(17)
            r.key(RETURN)
            ev = r.wait(r"saved ", 60)
            check("saving: attachment, its filename", dl is not None and
                  ev == "saved %d" % len(server.REPORT) and saved("REPORT20.TXT") == server.REPORT,
                  str(r.events()))
            # a link with a download attribute, clicked: saved as it comes
            # under its name, not shown; Undo goes back to the files
            r.key(L, (CTRL,))
            r.type("127.0.0.1:%d/site/dl/links.html" % HTTP)
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            m2 = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            pt = link_point(site + "dl/links.html", tuple(int(m2.group(i)) for i in range(1, 5)),
                            int(m2.group(5)), "named") if m2 else None
            if check("saving: the download links shown", ev is not None and
                     ev.startswith("shown %sdl/links.html " % site) and pt is not None, str(r.events())):
                r.mouse.click(*pt)
                sv = r.wait(r"save link", 60)
                time.sleep(3)
                r.shot(18)
                r.key(RETURN)
                ev = r.wait(r"saved ", 120)
                check("saving: <a download>, its name", sv is not None and ev == "saved %d" % len(server.SMALL) and
                      saved("MYFILE.BIN") == server.SMALL, str(r.events()))
                r.key(UNDO)
                ev = r.wait(r"shown ", 60)
                check("saving: Back to the files", ev is not None and ev.startswith("shown %sfiles.html " % site),
                      str(r.events()))
            # bookmarks: ^D adds the page shown (on the disk at once), ^B
            # shows them; the Bookmarks menu has it; Remove takes it away
            # (the bookmark's icon, fetched behind the scenes at rest: the
            # server holds it 10 s, below)
            open(os.path.join(OUT, "server", "slowicon"), "w").close()
            r.key(D, (CTRL,))
            ev = r.wait(r"bookmarked ", 30)
            bm = (saved("bookmark.htm") or b"").decode("utf-8", "replace")
            check("bookmarks: ^D adds the page", ev == "bookmarked 1 1" and
                  'HREF="%sfiles.html">Files</A>' % site in bm, str(r.events()) + "\n" + bm)
            r.key(D, (CTRL,))
            check("bookmarks: once", r.wait(r"bookmarked ", 30) == "bookmarked -1 1", str(r.events()))
            # the icon asked for at rest and held by the server: ^B during
            # it stops it at once (the Orchestrator, 5 Dec 2026): EWeb's
            # stretches between event calls while it comes, and the key's
            # wait, within the guidelines' 50 ms for a key; the page shown
            # long before the server would have answered
            asked = os.path.join(OUT, "server", "icon-asked")
            for _ in range(60):
                if os.path.exists(asked):
                    break
                time.sleep(0.5)
            check("bookmarks: the icon asked for at rest", os.path.exists(asked), str(r.events()))
            t0 = time.time()
            r.key(B, (CTRL,))
            stop = r.wait(r"icons stopped", 30)
            m = re.match(r"icons stopped: most (\d+) ms, the user's event (\d+) ms after it came", stop or "")
            check("bookmarks: a key during the icon's fetch stops it within 50 ms, the stretches within 50 ms",
                  m is not None and int(m.group(1)) <= 50 and int(m.group(2)) <= 50, str(stop))
            ev = r.wait(r"shown ", 60)
            check("bookmarks: ^B done at once, not after the icon", ev is not None and time.time() - t0 < 6,
                  "%.1f s" % (time.time() - t0))
            try:
                os.remove(asked)
            except OSError:
                pass
            check("bookmarks: ^B shows them", ev is not None and ev.startswith("shown about:bookmarks ") and
                  ev.endswith("title Bookmarks"), str(r.events()))
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            if m:
                area = tuple(int(m.group(i)) for i in range(1, 5))
                # (the grid made again with the icon that came at rest, its
                # picture decoded: the pointer moved only after, as Hatari's
                # pointer, moved meanwhile, came to rest off the host's and
                # the clicks below missed, twice, 5 Dec 2026)
                r.wait(r"pictures about:bookmarks ", 15)
                time.sleep(1)
                r.mouse.move(8 * len(" EWeb  File  Edit  View  Book"), 5)	# the Bookmarks menu, dropped
                r.shot(12)
                # a click on the page's empty part closes it (TOS 4 holds a
                # dropped menu until one)
                r.mouse.click(area[0] + area[2] // 2, area[1] + area[3] - 20)
                time.sleep(0.5)
                # (the grid: Edit puts a Remove under each tile; the ST
                # edition's list has a Remove beside each already)
                page = "about:bookmarks"
                pt = link_point(page, area, int(m.group(5)), "Edit", ("-m", os.path.join(hd, "bookmark.htm")))
                if pt is not None:
                    # (the grid may be shown again first: the site's icon
                    # came at rest, made again with it)
                    r.mouse.click(*pt)
                    ev = r.wait(r"shown about:bookmarks .* links 4 ", 60)
                    # (the log has no query, 7.3: the page with a trash can
                    # and a pen under the tile has two links more, and Done
                    # for Edit: the owner, 10 Dec 2026)
                    check("bookmarks: Edit", ev is not None and ev.startswith("shown about:bookmarks ") and
                          " links 4 " in ev, str(r.events()))
                    m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "") or m
                    page = "about:bookmarks?edit"
                    # the pen: the name asked for (Esc empties the field,
                    # 3.5), a new one given, the grid made again with it
                    pt = icon_point(page, area, int(m.group(5)), 1, ("-m", os.path.join(hd, "bookmark.htm")))
                    if check("bookmarks: the pen found on the page", pt is not None):
                        r.mouse.click(*pt)
                        time.sleep(2)	# the dialog
                        r.shot(82)
                        r.key(ESC)
                        r.type("Renamed")
                        r.key(RETURN)
                        ev = r.wait(r"shown about:bookmarks .* links 4 ", 60)
                        check("bookmarks: the pen renames it", ev is not None and
                              ">Renamed</A>" in (saved("bookmark.htm") or b"").decode("utf-8", "replace"),
                              str(r.events()))
                        r.shot(83)
                        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "") or m
                if page.endswith("?edit"):
                    pt = icon_point(page, area, int(m.group(5)), 0, ("-m", os.path.join(hd, "bookmark.htm")))
                else:
                    pt = link_point(page, area, int(m.group(5)), "Remove", ("-m", os.path.join(hd, "bookmark.htm")))
                r.shot(13)
                if check("bookmarks: Remove found on the page", pt is not None):
                    r.mouse.click(*pt)
                    ev = r.wait(r"shown about:bookmarks .* links 0 ", 60)
                    check("bookmarks: Remove takes it away", ev is not None and
                          ev.startswith("shown about:bookmarks ") and
                          "HREF" not in (saved("bookmark.htm") or b"HREF").decode("utf-8", "replace"),
                          str(r.events()))
                    r.shot(14)
        # the history: ^Y shows it (written at quit: below)
        r.key(Y, (CTRL,))
        ev = r.wait(r"shown ", 60)
        check("history: ^Y shows it", ev is not None and ev.startswith("shown about:history ") and
              ev.endswith("title History"), str(r.events()))
        r.shot(19)
        # Edit > Find: ^F, the words, Return: the first marked; ^G the
        # next, Shift-^G the one before ("History", "HISTORY.TXT",
        # "Forget history")
        r.key(F, (CTRL,))
        time.sleep(2)		# the dialog
        r.type("history")
        r.key(RETURN)
        ev = r.wait(r"found ", 60)
        check("find: ^F and the words", ev == "found 1 of 3", str(r.events()))
        r.shot(20)
        r.key(G, (CTRL,))
        check("find: ^G the next", r.wait(r"found ", 60) == "found 2 of 3", str(r.events()))
        r.key(G, (CTRL, SHIFT))
        check("find: Shift-^G the one before", r.wait(r"found ", 60) == "found 1 of 3", str(r.events()))
        # Select all (^A, the address not being typed in): the page's
        # text; ^C copies it
        r.key(A, (CTRL,))
        ev = r.wait(r"selected all", 30)
        r.shot(22)
        r.key(C, (CTRL,))
        cp = r.wait(r"copied ", 30)
        time.sleep(1)
        clip = (saved("CLIPBRD/SCRAP.TXT") or b"").decode("latin-1")
        check("selecting: ^A all the page's text, ^C copies it", ev is not None and
              int(ev.split()[-1]) > 20 and cp is not None and "HISTORY.TXT" in clip,
              "%r %r %r" % (ev, cp, clip[:200]))
        # EWeb's home page: its links, the pages opened lately among them;
        # the words typed in its search box (Tab: the page's first field)
        # go to SEARCH=
        r.key(L, (CTRL,))
        r.type("about:start")
        r.key(RETURN)
        ev = r.wait(r"shown ", 60)
        m = re.search(r" links (\d+) ", ev or "")
        check("home: the home page, with the pages opened lately", ev is not None and
              ev.startswith("shown about:start ") and m is not None and int(m.group(1)) >= 26, str(r.events()[-3:]))
        r.shot(23)
        # the toolbar wakes under the mouse: Home lit (yellow in 16
        # colours), then as it was once the mouse has gone
        home = (4 + 3 * 38 + 18, 60)
        r.mouse.move(*home)
        time.sleep(1)
        lit = Image.open(r.shot(24)).convert("RGB").crop((home[0] - 15, home[1] - 12, home[0] + 15, home[1] + 12))
        r.mouse.move(home[0], 200)
        time.sleep(1)
        dark = Image.open(r.shot(25)).convert("RGB").crop((home[0] - 15, home[1] - 12, home[0] + 15, home[1] + 12))
        yellow = lambda im: sum(1 for p in (im.get_flattened_data() if hasattr(im, "get_flattened_data")
                                            else im.getdata()) if p == (255, 255, 0))
        check("home: the toolbar's Home lit under the mouse, not when it has gone",
              yellow(lit) > 20 and yellow(dark) == 0, "%d %d" % (yellow(lit), yellow(dark)))
        r.key(TAB)
        r.type("atari")
        r.key(SPACE)
        r.type("falcon")
        r.key(RETURN)
        ev = r.wait(r"shown ", 60)
        check("home: its search box sends the words to the search engine", ev is not None and
              ev.startswith("shown %secho " % site) and ev.endswith("title GET||q=atari+falcon"),
              str(r.events()[-3:]))
        # a page drawn while it loads: its first part, then 2.5 s later the
        # rest; its start is shown (a preview, with the site's sheet EWeb
        # has) before the page
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/slow.html" % HTTP)
        r.key(RETURN)
        pv = r.wait(r"preview ", 60)
        r.shot(26)
        ev = r.wait(r"shown ", 60)
        check("preview: a slow page's start shown before it has all come", pv is not None and ev is not None and
              ev.startswith("shown %sslow.html " % site), "%r %r" % (pv, ev))
        downloads()		# (before View > Encoding's pop-up, whose press may linger)
        # a page in windows-1255 that names no encoding: windows-1252 here
        # (not under .il); View > Encoding... reads it again in windows-1255
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/enc/w1255.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        check("encoding: a page that names none, read as windows-1252", ev is not None and
              ev.startswith("shown %senc/w1255.html " % site) and ev.endswith("title \u00f9\u00ec\u00e5\u00ed "
                                                                          "\u00f2\u00e5\u00ec\u00ed"),
              str(r.events()))
        r.mouse.move(16 + 8 * len(" EWeb  File  Edit  Vi"), 5)	# the View menu, dropped
        r.mouse.click(16 + 8 * len(" EWeb  File  Edit  View"), 19 + 10 * 16 + 8)	# Encoding... (Desktop width above it since 1.29, Passwords since 1.42)
        time.sleep(1)
        for _ in range(5):		# Auto, UTF-8, Western twice, Hebrew (Windows-1255)
            r.key(DOWN)
        r.shot(15)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        evs = r.events()
        check("encoding: View > Encoding... reads it in windows-1255", ev is not None and
              "encoding windows-1255" in evs and ev.startswith("shown %senc/w1255.html " % site) and
              ev.endswith("title \u05e9\u05dc\u05d5\u05dd \u05e2\u05d5\u05dc\u05dd"), str(evs[-6:]))
        r.shot(16)
        # View > Page source (decided 21 Nov 2026): TOS's desktop speaks no
        # AV, so EWeb shows it itself, in a window of its own, from the page
        # in memory (decided 22 Nov 2026): view-source:URL, read in the page's encoding
        # (windows-1255, chosen above), nothing read back or fetched
        n = len(r.events())
        r.mouse.move(16 + 8 * len(" EWeb  File  Edit  Vi"), 5)	# the View menu, dropped
        r.mouse.click(16 + 8 * len(" EWeb  File  Edit  View"), 19 + 11 * 16 + 8)	# Page source
        ev = r.wait(r"shown view-source:", 120)
        time.sleep(2)
        r.shot(17)
        evs = r.events()[n:]
        check("source: View > Page source, the page as it came in a window of EWeb's own, from memory",
              ev is not None and ev.startswith("shown view-source:%senc/w1255.html " % site) and
              "window 2 of" in " ".join(evs) and
              not [e for e in evs if e.startswith("status Reading the file") or e.startswith("status Opening")],
              "%r %r" % (ev, evs[-8:]))
        written = [f for _, _, fs in os.walk(hd) for f in fs if f.lower().startswith("source.")]
        check("source: TOS's desktop answers no AV, so no file is written", not written, str(written))
        check("source: its text read in the page's encoding (windows-1255), once",
              "source shown here, from memory, in windows-1255" in evs and
              len([e for e in evs if e.startswith("shown ")]) == 1, str(evs[-8:]))
        # Reload: view-source: loaded again, the page fetched and shown as its text
        n = len(r.events())
        r.key(R, (CTRL,))
        ev = r.wait(r"shown view-source:", 120)
        check("source: Reload shows it again as its text",
              ev is not None and ev.startswith("shown view-source:%senc/w1255.html " % site), str(r.events()[n:][-6:]))
        r.key(U, (CTRL,))		# (that window closed: the page's again in front)
        time.sleep(2)
        # File > Import cookies... (1.30; the owner, 28 Nov 2026): the
        # lines in turns of the event loop, "Importing cookies... N%"
        # and the bar in the status line; Esc stops it with nothing added,
        # then a whole import, its alert's Delete taking the file away
        with open(os.path.join(hd, "IMPORT.TXT"), "w", newline="\n") as f:
            f.write("# Netscape HTTP Cookie File\n")
            for i in range(400):
                f.write(".site%03d.example.org\tTRUE\t/\tFALSE\t1900000000\tk%d\t%s\n" % (i, i, "v" * 60))

        def import_file():
            n0 = len(r.events())
            r.mouse.move(16 + 8 * len(" EWeb  Fi"), 5)	# the File menu, dropped
            r.mouse.click(16 + 8 * len(" EWeb  File"), 19 + 3 * 16 + 8)	# Import cookies...
            ev = r.wait(r"geom ", 60)
            time.sleep(2)
            r.type("IMP*")			# (the mask: IMPORT.TXT alone)
            time.sleep(1)
            r.key(A, (CTRL,))		# (its files: Down would take the first folder)
            r.key(RETURN)
            return ev, n0
        ev, n0 = import_file()
        st = r.wait(r"status Importing cookies\.\.\. [1-9]", 120)
        r.key(ESC)
        stop = r.wait(r"cookies: the import stopped", 120)
        time.sleep(2)
        r.shot(18)
        r.key(RETURN)			# (the alert: Import stopped)
        check("cookies: File > Import cookies... shows its bar in the status line, and Esc stops it",
              ev is not None and st is not None and stop is not None, str(r.events()[n0:][-8:]))
        time.sleep(2)
        ev, n0 = import_file()
        done = r.wait(r"cookies imported ", 600)
        time.sleep(2)
        r.shot(19)
        r.key(RETURN)			# (the alert: Delete the file)
        dele = r.wait(r"cookies: the imported file deleted", 60)
        evs = r.events()[n0:]
        pcs = set(e for e in evs if e.startswith("status Importing cookies... "))
        check("cookies: a whole import, its percentages moving, every site's, the file deleted",
              done == "cookies imported 400 for 1 sites" and len(pcs) >= 3 and dele is not None and
              not os.path.exists(os.path.join(hd, "IMPORT.TXT")), "%r %r %r" % (done, sorted(pcs)[:4], evs[-6:]))
        r.key(Q, (CTRL,))
        check("browse: ^Q quits", r.wait(r"quit$", 60) is not None, str(r.events()))
        hist = ""
        for _ in range(40):		# (written after the log's "quit")
            hist = (slots.read(os.path.join(hd, "history.txt")) or b"").decode("utf-8", "replace")
            if "enc/w1255.html" in hist:
                break
            time.sleep(0.5)
        check("history: HISTORY.TXT written at quit, the pages in it",
              "\t%sfiles.html\tFiles\n" % site in hist and "\t%senc/w1255.html\t" % site in hist and
              "about:" not in hist, hist[-600:])
        # the bookmarks' icons: the bookmarked site's fetched at rest,
        # behind the scenes, kept in BMICONS\ with its list (at quit)
        try:
            icons = open(os.path.join(hd, "bmicons", "icons.txt")).read()
        except OSError:
            icons = ""
        got = re.search(r"^%s\tY\t(\w+\.png)\t" % re.escape(site.split("/site/")[0]), icons, re.M)
        kept = os.path.join(hd, "bmicons", got.group(1)) if got else ""
        check("bookmarks: the site's icon fetched behind the scenes, kept",
              got is not None and os.path.isfile(kept) and
              os.path.getsize(kept) == len(server.PICS["logo.png"][0]), icons)
    finally:
        r.end()
        if xvfb is not None:
            xvfb.terminate()
        srv.stdin.close()
        srv.wait(10)


def scripts():
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("scripts: the test server", False)
    xvfb = machines.xvfb(DISPLAY)
    site = "http://127.0.0.1:%d/site/" % HTTP
    try:
        scripts_run(site)
        scripts_without(site)
        scripts_modes(site)
        scripts_note(site)
        scripts_060(site)
        launch_060(site)
    finally:
        if xvfb is not None:
            xvfb.terminate()
        srv.stdin.close()
        srv.wait(10)


def scripts_060(site):
    """a page's scripts on a 68060 (a CT60's: Hatari's 68060 in a Falcon,
    EmuTOS, as TOS 4.04 has no 68060's code, and with it no support package
    for what the 68060 hasn't), in EWEB60.PRG, from its own EWEBJS60.OVL"""
    hd = hd_for("scripts060", site + "tabs.html", "SCRIPTS=127.0.0.1\r\n")
    keep = os.environ.get("AERA_TOS")
    os.environ["AERA_TOS"] = "emutos"
    try:
        r = Run("scripts060", "Falcon:16", hd, windowed=True, network=True, prg="EWEB60.PRG", cpu060=True)
    finally:
        if keep is None:
            del os.environ["AERA_TOS"]
        else:
            os.environ["AERA_TOS"] = keep
    try:
        ran = r.wait(r"scripts ran ", 300)
        ev = r.wait(r"shown ", 120)
        check("scripts: on a 68060, the page's ran", ran is not None and ev is not None and
              ev.endswith("title Tabs ready"), str(r.events()[-8:]))
        check("scripts: on a 68060, from EWEBJS60.OVL",
              any(e.lower().startswith("js: ewebjs60.ovl loaded at ") for e in r.events()),
              str([e for e in r.events() if e.startswith("js:")]))
        r.shot(0)
    finally:
        r.end()


def launch_060(site):
    """EWEB.PRG on a 68060 (1.48; the guidelines' 7.4: the one program every
    Atari starts): it hands over to EWEB60.PRG beside it, with the command
    line; without that file it says which to copy; the accessory stays the
    68030's and the ST's and 68030's EWEB.PRG start as before"""
    keep = os.environ.get("AERA_TOS")
    os.environ["AERA_TOS"] = "emutos"
    try:
        for name, with60, spec, cpu060 in (("launch060", True, "Falcon:16", True),
                                           ("launch060no", False, "Falcon:16", True),
                                           ("launch030", True, "Falcon:16", False)):
            hd = hd_for(name, site + "tabs.html", "SCRIPTS=127.0.0.1\r\n")
            if not with60:
                os.remove(os.path.join(hd, "EWEB60.PRG"))
            r = Run(name, spec, hd, windowed=True, network=True, cpu060=cpu060)
            try:
                if name == "launch060no":
                    time.sleep(40)
                    ev = r.events()
                    check("launch: on a 68060 without EWEB60.PRG nothing started (the alert said so)",
                          not any(e.startswith("shown ") for e in ev), str(ev[:6]))
                    r.shot(0)
                    continue
                shown = r.wait(r"shown ", 300)
                ev = r.events()
                got60 = any(e == "program 68060 code" for e in ev)
                check("launch: on a 68060 EWEB.PRG handed over to EWEB60.PRG" if cpu060 else
                      "launch: on a 68030 EWEB.PRG stays the 68030's",
                      shown is not None and got60 == cpu060, str(ev[:8]))
                r.shot(0)
            finally:
                r.end()
    finally:
        if keep is None:
            del os.environ["AERA_TOS"]
        else:
            os.environ["AERA_TOS"] = keep


def scripts_run(site):
    """a page's scripts on the Falcon, from EWEBJS.OVL"""
    hd = hd_for("scripts", site + "tabs.html", "SCRIPTS=127.0.0.1\r\n")
    r = Run("scripts", "Falcon:16", hd, windowed=True, network=True)
    try:
        ran = r.wait(r"scripts ran ", 300)
        ev = r.wait(r"shown ", 120)
        check("scripts: the page's ran (%s)" % (ran or "")[12:], ran is not None and ev is not None and
              ev.endswith("title Tabs ready"), str(r.events()))
        check("scripts: from EWEBJS.OVL, loaded for them",
              any(e.lower().startswith("js: ewebjs.ovl loaded at ") for e in r.events()),
              str(r.events()[:8]))
        r.shot(0)
        if ev is None:
            return
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev)
        area = tuple(int(m.group(i)) for i in range(1, 5))
        r.mouse.click(*text_point(site + "tabs.html", area, int(m.group(5)), "Second"))
        ev = r.wait(r"scripted ", 120)
        check("scripts: a tab clicked shows its words", ev is not None and ev.endswith("title Tab t2"),
              str(r.events()))
        r.shot(1)
        r.mouse.click(*ctl_point(site + "tabs.html", area, int(m.group(5)), 0))
        ev = r.wait(r"script alert", 120)
        time.sleep(2)
        r.shot(2)
        r.key(RETURN)
        check("scripts: onclick's alert, answered", ev is not None, str(r.events()))
        # a page whose script clicks its <a download> as it loads ("your
        # download starts now"): the window draws the page first, then the
        # file selector comes; saved under the link's name
        import server
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/dl/starts.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        sv = r.wait(r"save link", 60)
        time.sleep(3)
        r.shot(3)
        r.key(RETURN)
        got = r.wait(r"saved ", 120)
        path = os.path.join(hd, "GOT.BIN")
        check("scripts: a download clicked as the page loads: the page drawn, then saved", ev is not None and
              ev.startswith("shown %sdl/starts.html " % site) and ev.endswith("title Your download") and
              sv is not None and got == "saved %d" % len(server.SMALL) and os.path.exists(path) and
              open(path, "rb").read() == server.SMALL, str(r.events()))
        r.shot(4)
        # window.open from a click (decided 7 Nov 2026): a new window, the
        # page its script wrote shown in it; ^U closes it
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/popup.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            r.mouse.click(*ctl_point(site + "popup.html", area, int(m.group(5)), 0))
            nw = r.wait(r"window \d+ of ", 60)
            ev2 = r.wait(r"shown ", 120)
            time.sleep(2)
            r.shot(5)
            check("scripts: window.open from a click opens a window with the page it wrote",
                  nw is not None and nw.startswith("window 2 of ") and ev2 is not None and
                  ev2.startswith("shown about:blank ") and ev2.endswith("title Opened"), "\n".join(r.events()[-8:]))
            r.key(U, (CTRL,))
            r.wait(r"window closed", 30)
        else:
            check("scripts: the popup page shown", False, str(ev))
        # HTML's drag and drop (webdriveruniversity.com's Priority Board):
        # the card dragged to the column, its drop answered by the page
        r.key(L, (CTRL,))
        r.type("127.0.0.1:%d/site/board.html" % HTTP)
        r.key(RETURN)
        ev = r.wait(r"shown ", 120)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if m:
            area = tuple(int(m.group(i)) for i in range(1, 5))
            a = text_point(site + "board.html", area, int(m.group(5)), "The card to drag")
            b = text_point(site + "board.html", area, int(m.group(5)), "In Progress")
            if a and b:
                r.mouse.drag(a[0] + 10, a[1], b[0] + 10, b[1] + 40)
            dr = r.wait(r"dropped: ", 60)
            ev2 = r.wait(r"scripted ", 60)
            time.sleep(2)
            r.shot(6)
            check("scripts: a card dragged to a column (HTML's drag and drop), its drop taken",
                  a is not None and b is not None and dr == "dropped: 1" and
                  any(e.endswith("title Dropped Card") for e in r.events()), "\n".join(r.events()[-8:]))
        else:
            check("scripts: the board page shown", False, str(ev))
        r.key(Q, (CTRL,))
        check("scripts: ^Q quits", r.wait(r"quit$", 60) is not None, str(r.events()))
    finally:
        r.end()


def scripts_without(site):
    """without EWEBJS.OVL: the page as with its scripts off, and the status
    line says why"""
    hd = hd_for("scriptsnoovl", site + "tabs.html", "SCRIPTS=127.0.0.1\r\n")
    os.remove(os.path.join(hd, "ewebjs.ovl"))
    r = Run("scriptsnoovl", "Falcon:16", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown ", 300)
        said = r.wait(r"note ", 60)
        check("scripts: without EWEBJS.OVL the page shows without them (%s)" % (said or "")[5:],
              ev is not None and ev.startswith("shown %stabs.html " % site) and
              not any(e.startswith("scripts ran") for e in r.events()) and
              said is not None and "EWEBJS.OVL is missing" in said and "status " + said[5:] in r.events(),
              str(r.events()[-8:]))
        r.shot(0)
        r.key(Q, (CTRL,))
        check("scripts: without EWEBJS.OVL, ^Q quits", r.wait(r"quit$", 60) is not None, str(r.events()[-5:]))
    finally:
        r.end()


def scripts_note(site):
    """a site not chosen, its page all but empty without its scripts: the
    status line says the page needs them, and a click on it runs them"""
    hd = hd_for("scriptsnote", site + "tabs.html", "RUNSCRIPTS=1\r\n")
    r = Run("scriptsnote", "Falcon:16", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown ", 300)
        said = r.wait(r"note ", 60)
        check("scripts: a page that needs them says so (%s)" % (said or "")[5:],
              ev is not None and said is not None and "needs its scripts" in said and
              not any(e.startswith("scripts ran") for e in r.events()), str(r.events()[-8:]))
        time.sleep(2)
        r.shot(0)
        if ev is None or said is None:
            return
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top", ev)
        x, y, w, h = (int(m.group(i)) for i in range(1, 5))
        r.mouse.click(x + 40, y + h + 7)
        ran = r.wait(r"scripts ran ", 300)
        ev = r.wait(r"shown ", 120)
        check("scripts: the note clicked runs them", "scripts note clicked" in r.events() and ran is not None and
              ev is not None and ev.endswith("title Tabs ready"), str(r.events()[-8:]))
        r.shot(1)
        r.key(Q, (CTRL,))
        r.wait(r"quit$", 60)
    finally:
        r.end()


def scripts_modes(site):
    """Settings > Scripts: on every site (RUNSCRIPTS=2), a site not in
    SCRIPTS= runs its scripts; on no site (0), one in it doesn't"""
    hd = hd_for("scriptsall", site + "tabs.html", "RUNSCRIPTS=2\r\n")
    r = Run("scriptsall", "Falcon:16", hd, windowed=True, network=True)
    try:
        ran = r.wait(r"scripts ran ", 300)
        ev = r.wait(r"shown ", 120)
        check("scripts: on every site, a site not chosen runs them", ran is not None and ev is not None and
              ev.endswith("title Tabs ready"), str(r.events()[-8:]))
        # Settings > Scripts (looked at in its screenshot): the fourth page
        # in the list, after General, Look and Gateway (640x480's 8x16
        # characters: rows 2, 4, 6 and 8, half a character between them);
        # Undo keeps them (Esc would empty a field: 3.5)
        r.key(COMMA, (CTRL,))
        at = r.wait(r"dialog at ", 60)
        if at is not None:
            dx, dy = (int(v) for v in at.split()[2:4])
            time.sleep(2)
            r.mouse.click(dx + 5 * 8, dy + 8 * 16 + 3 * 8 + 8)
            time.sleep(2)
            r.shot(0)
        r.key(UNDO)
        check("scripts: Settings > Scripts shown, Undo keeps them", at is not None and
              r.wait(r"settings ", 60) == "settings kept" and "dialog too big" not in r.events(),
              str(r.events()[-5:]))
        r.key(Q, (CTRL,))
        r.wait(r"quit$", 60)
    finally:
        r.end()
    inf = open(os.path.join(hd, "eweb.inf"), "rb").read().decode("latin-1")
    check("scripts: RUNSCRIPTS= kept in EWEB.INF", "\r\nRUNSCRIPTS=2\r\n" in inf, repr(inf[:300]))
    hd = hd_for("scriptsnone", site + "tabs.html", "RUNSCRIPTS=0\r\nSCRIPTS=127.0.0.1\r\n")
    r = Run("scriptsnone", "Falcon:16", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown ", 300)
        time.sleep(3)
        check("scripts: on no site, a chosen site's don't run", ev is not None and
              ev.startswith("shown %stabs.html " % site) and
              not any(e.startswith("scripts ran") or e.startswith("js: ") for e in r.events()),
              str(r.events()[-8:]))
        r.key(Q, (CTRL,))
        check("scripts: on no site, ^Q quits", r.wait(r"quit$", 60) is not None, str(r.events()[-5:]))
    finally:
        r.end()


def big_page():
    """a news page as big as most of the page set's (about 130 KB, 2,300
    elements, 300 links), the same bytes every time"""
    words = ("falcon atari window picture river garden network bread family museum engine desk city "
             "solar train joystick reader build tracker energy paper science photo flower holiday").split()
    out = ["<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Big</title><style>"
           ".story{margin:0 0 1em;border-bottom:1px solid #ccc} .story h2{font-size:1.2em} "
           "td{padding:2px 6px} .kicker{color:#a00;text-transform:uppercase}</style></head><body>"]
    k = 0
    for i in range(150):
        text = []
        for j in range(65):
            text.append(words[(i * 7 + j * 3 + k) % len(words)])
            k += 1
        out.append("<div class=\"story\"><p class=\"kicker\">Section %d</p><h2><a href=\"s%d.html\">Story %d: %s</a>"
                   "</h2><p>%s.</p><ul><li><a href=\"r%d.html\">Related %d</a></li><li>%s</li></ul>"
                   "<table><tr><td>%d</td><td>%s</td><td><em>%s</em></td></tr></table></div>" %
                   (i % 12, i, i, " ".join(text[:5]), " ".join(text), i, i, " ".join(text[5:15]), i,
                    " ".join(text[15:25]), " ".join(text[25:30])))
    out.append("</body></html>")
    return "\n".join(out).encode()


def falcon4():
    """EWEB.PRG on the stock Falcon (16 MHz, no FPU, 4 MB of ST RAM, no TT
    RAM, TOS 4.04; decided 23 Oct 2026: one EWEB.PRG for every Falcon): the
    window drawn in bands, a page as big as most of the page set's from the
    disk and loaded again, scripts off (no FPU: EWEBJS.OVL never loaded),
    the pictures' page, then ^Q"""
    name = "falcon4"
    hd = hd_for(name, r"C:\BIG.HTM", "SCRIPTS=file\r\n")
    with open(os.path.join(hd, "BIG.HTM"), "wb") as f:
        f.write(big_page())
    xvfb = machines.xvfb(DISPLAY)
    r = Run(name, "Falcon-4:16", hd, windowed=True)
    try:
        ready = r.wait(r"ready ", 300)
        ev = r.wait(r"shown ", 600)
        m = re.search(r"height (\d+) links (\d+) ", ev or "")
        check("falcon4: a big page shows (%s)" % (ready or "?")[6:],
              ready is not None and " buf 32 " in ready and ev is not None and
              ev.startswith("shown file:///C:/BIG.HTM ") and m is not None and int(m.group(2)) == 300 and
              int(m.group(1)) > 20000, str(r.events()[-6:]))
        time.sleep(2)
        r.shot(0)
        # one click on the window's own track below its slider: one page
        # on, one WM_ARROWED (TOS 4.04's AES sends each such click twice;
        # common's evnt_multi_ drops the echo: the guidelines' 5.1, the owner's
        # "still jumping two positions", 28 Oct 2026)
        a = re.search(r" area (\d+) (\d+) (\d+) (\d+) ", ev or "")
        if a:
            ax, ay, aw, ah = (int(v) for v in a.groups())
            r.mouse.click(ax + aw + 12, ay + ah - 40)
            time.sleep(3)
            steps = [e for e in r.events() if e.startswith("arrowed ")]
            check("falcon4: one click on the window's track, one page down",
                  len(steps) == 1 and steps[0].startswith("arrowed 1 ") and
                  0 < int(steps[0].split()[3]) < ah, str(steps))
            r.key(0x47)                        # ClrHome: back to the top
            time.sleep(2)
            # and one on its down arrow, just under the track: one line
            # step (line_step in ui/win.c, three rows of the AES's font)
            r.mouse.click(ax + aw + 12, ay + ah + 11)
            time.sleep(3)
            steps = [e for e in r.events() if e.startswith("arrowed ")][1:]
            check("falcon4: one click on the window's down arrow, one line down",
                  len(steps) == 1 and steps[0].startswith("arrowed 3 ") and
                  0 < int(steps[0].split()[3]) < ah // 4, str(steps))
            r.key(0x47)
            time.sleep(2)
        else:
            check("falcon4: one click on the window's track, one page down", False, ev or "no page")
            check("falcon4: one click on the window's down arrow, one line down", False, ev or "no page")
        # Options > Write a log (the family's, as ECal's and EContact's):
        # the log begins at once, LOG=1 kept in EWEB.INF (decided 29 Oct 2026)
        r.mouse.move(8 * len(" EWeb  File  Edit  View  Bookmarks  Window  Opt"), 5)	# the Options menu
        time.sleep(1)
        r.shot(2)
        r.mouse.click(8 * len(" EWeb  File  Edit  View  Bookmarks  Window  Options"), 20 + 4 * 16 + 8)	# its 5th row (Settings, a line, Direct, Run scripts, Write a log: D6, D13)
        time.sleep(2)
        inf = open(os.path.join(hd, "eweb.inf"), "rb").read().decode("latin-1")
        check("falcon4: Options > Write a log, LOG=1 kept", "\nLOG=1\r\n" in inf,
              re.findall(r"\nLOG=.*", inf).__repr__())
        n = len([e for e in r.events() if e.startswith("shown ")])
        r.key(0x13, (CTRL,))                   # ^R
        t0 = time.time()
        while time.time() - t0 < 600 and len([e for e in r.events() if e.startswith("shown ")]) == n:
            time.sleep(2)
        last = [e for e in r.events() if e.startswith("shown ")][-1]
        check("falcon4: the big page loaded again", last.startswith("shown file:///C:/BIG.HTM ") and
              " links 300 " in last, last)
        check("falcon4: no FPU, so no scripts and no EWEBJS.OVL",
              not any(e.startswith("js: EWEBJS.OVL") for e in r.events()) and
              not any(e.startswith("scripts ran") for e in r.events()), str(r.events()[-6:]))
        r.key(L, (CTRL,))
        r.type("file:///C:/PICS.HTM")
        r.key(RETURN)
        ev = r.wait(r"pictures ", 1200)
        shown = [e for e in r.events() if e.startswith("shown file:///C:/PICS.HTM ")]
        check("falcon4: the pictures' page", ev is not None and len(shown) == 1, "\n".join(r.events()[-8:]))
        time.sleep(2)
        r.shot(1)
        r.key(Q, (CTRL,))
        check("falcon4: ^Q quits", r.wait(r"quit$", 120) is not None and
              not os.path.exists(os.path.join(hd, "crash.log")), str(r.events()[-5:]))
        log = ""
        for _ in range(20):		# (written after the log's "quit")
            if os.path.exists(os.path.join(hd, "eweb.log")):
                log = open(os.path.join(hd, "eweb.log"), "rb").read().decode("latin-1")
                if "quit:" in log:
                    break
            time.sleep(0.5)
        check("falcon4: EWEB.LOG from the menu's Write a log, to the quit",
              ": the log started" in log and "quit:" in log, log[-400:])
        # the quit's box (decided 29 Oct 2026): each step said, the bar
        # going up to the end
        steps = [e for e in r.events() if e.startswith("quit box ")]
        at = [int(e.split()[2]) for e in steps]
        check("falcon4: the quit's box, each step and the bar to the end",
              len(steps) >= 3 and steps[0].endswith("Closing connections and windows...") and
              at == sorted(at) and steps[-1] == "quit box 1000 Done.", str(steps))
    finally:
        r.end()
        if xvfb is not None:
            xvfb.terminate()


def falcon4_secure():
    """EWEB.PRG on the stock Falcon with a Direct connection: a secure page
    at the start, from a server with an ECDSA certificate (P-256, signed
    with P-384, as Cloudflare's sites have): TLS.OVL loaded and the roots,
    the seed and SIGS.DAT read before the connection is opened, the
    curves on the DSP (the owner's demozoo.org, 26 Oct 2026: no rig had a
    stock Falcon's secure page)"""
    work = os.path.join(OUT, "server4")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS), "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)],
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("falcon4: the test server", False)
    page = "https://127.0.0.1:%d/site/" % (HTTPS + 2)
    hd = hd_for("falcon4tls", page)
    shutil.copy(os.path.join(work, "CACERT.PEM"), os.path.join(hd, "cacert.pem"))
    r = Run("falcon4tls", "Falcon-4:16", hd, network=True)
    try:
        ev = r.wait(r"shown ", 900)
        check("falcon4: a secure page, Direct, an ECDSA certificate", ev is not None and ev.startswith("shown " + page),
              "\n".join(r.events()[-8:]))
        time.sleep(2)
        r.shot(0)
        r.key(Q, (CTRL,))
        check("falcon4: ^Q quits after it", r.wait(r"quit$", 120) is not None and
              not os.path.exists(os.path.join(hd, "crash.log")), str(r.events()[-5:]))
    finally:
        r.end()
        srv.stdin.close()
        srv.wait(10)


def dialogs():
    """the guidelines' 5.6 and 3.5: the Settings (and Find, another of
    EWeb's own dialogs) in the AES's 3D look where it has one, with no
    setting for it (an old INF's DIALOGS3D= read without it and gone at
    the next save): TOS 4.04, and EmuTOS 1.4, whose AES draws 3D objects
    as TOS 4's does; flat on TOS 1.04 (EWEBST.PRG on the ST). In a field
    Esc empties it and the dialog stays; Undo cancels"""
    saved = os.environ.get("AERA_TOS")
    xvfb = machines.xvfb(DISPLAY)
    try:
        for name, spec, prg, tos, in3d in (("dialogs3d", "Falcon:16", "EWEB.PRG", None, True),
                                           ("dialogsemu", "Falcon:16", "EWEB.PRG", "emutos", True),
                                           ("dialogsst", "ST:mono", "EWEBST.PRG", None, False)):
            if tos is None:
                os.environ.pop("AERA_TOS", None)
                if saved is not None:
                    os.environ["AERA_TOS"] = saved
            else:
                os.environ["AERA_TOS"] = tos
            hd = hd_for(name, r"C:\TEXT.HTM", "DIALOGS3D=0\r\n")
            numbered_page(hd)
            r = Run(name, spec, hd, windowed=True, prg=prg)
            try:
                if tos is None and not r.m.real:
                    skip("dialogs: %s needs the reference TOS in ~/.aera/tos" % name)
                    continue
                check("dialogs: %s starts" % r.m.describe(), r.wait(r"shown ", 300) is not None, str(r.events()[-3:]))
                # the 8 MHz ST takes seconds to draw the page again once a
                # dialog has gone, and keys typed meanwhile may be Esc's to
                # stop it
                settle = 3 if prg == "EWEB.PRG" else 20

                where = {}

                def settings(n):
                    """the Settings shown (8x16 characters) and their
                    background where nothing is drawn on it: right of OK
                    (its row H - 2), and right of the General page's
                    first row (its words end by column 48, its address
                    field on the row under it by 55)"""
                    r.key(COMMA, (CTRL,))
                    at = r.wait(r"dialog at ", 120)
                    if at is None:
                        return []
                    dx, dy, dw, dh = (int(v) for v in at.split()[2:4] + at.split()[5:7])
                    where.update(x=dx, y=dy, w=dw, h=dh)
                    time.sleep(3)
                    im = Image.open(r.shot(n)).convert("RGB")
                    return [im.getpixel((dx + 58 * 8 + 2, dy + (dh // 16 - 2) * 16 + 8)),
                            im.getpixel((dx + 56 * 8, dy + 2 * 16 + 2 + 8))]

                def tab(k):
                    """the list's page k (0: General), rows 2, 4, 6 ... half a
                    character lower each step"""
                    r.mouse.click(where["x"] + 5 * 8, where["y"] + (2 + 2 * k) * 16 + k * 8 + 8)
                    time.sleep(2 if prg == "EWEB.PRG" else 6)

                def dialog_shot(n):
                    im = Image.open(r.shot(n)).convert("RGB")
                    return im.crop((where["x"], where["y"], where["x"] + where["w"], where["y"] + where["h"]))

                white = lambda px: px and all(p == (255, 255, 255) for p in px)
                grey = lambda px: px and all(p[0] == p[1] == p[2] and 64 < p[0] < 255 for p in px)
                # Find: words typed, Esc empties the field (the dialog
                # stays), others typed and Return: those are found
                r.key(F, (CTRL,))
                time.sleep(3)
                r.type("zzz")
                r.key(ESC)
                time.sleep(1)
                r.shot(5)
                r.type("Centre")
                r.key(RETURN)
                ev = r.wait(r"found ", 120)
                check("dialogs: %s, Find: Esc empties the field, the dialog stays" % name,
                      ev is not None and ev.startswith("found 1 of "), "\n".join(r.events()[-4:]))
                time.sleep(settle)
                mark = len(r.events())
                px = settings(0)
                check("dialogs: %s, Settings %s" % (name, "in 3D" if in3d else "flat"),
                      grey(px) if in3d else white(px), str(px))
                crowded = [e for e in r.events()[mark:] if e.startswith("dialog crowded ")]
                check("dialogs: %s, Settings: no page's object in the row of air or outside its area" % name,
                      crowded == ["dialog crowded 0"], str(crowded))
                # each page shown from General, the fullest, and again from
                # another: the same (nothing of General left after a switch;
                # decided 2 Dec 2026)
                npages = 5 if prg == "EWEB.PRG" else 3
                same = []
                for k in range(1, npages):
                    tab(k)
                    a = dialog_shot(20 + k)
                    tab(npages - 1 if k != npages - 1 else 1)
                    tab(k)
                    b = dialog_shot(30 + k)
                    same.append(a.tobytes() == b.tobytes())
                    tab(0)
                check("dialogs: %s, Settings: each page from General as from another page (nothing left)" % name,
                      all(same) and len(same) == npages - 1, str(same))
                r.key(RETURN)
                saved_ok = r.wait(r"settings ", 120) == "settings changed"
                time.sleep(settle)
                inf = open(os.path.join(hd, "eweb.inf"), "rb").read().decode("latin-1")
                check("dialogs: %s, an old INF's DIALOGS3D= gone at the next save" % name,
                      saved_ok and "ZOOM=" in inf and "DIALOGS3D" not in inf, repr(inf[:600]))
                # the Settings again: Esc empties the text size (the
                # dialog stays), Undo cancels: nothing changed
                mark = len(r.events())
                settings(1)
                r.key(ESC)
                time.sleep(3)
                r.shot(2)
                stayed = not any(e in ("settings kept", "settings changed") for e in r.events()[mark:])
                r.key(UNDO)
                ev = r.wait(r"settings ", 120)
                check("dialogs: %s, Settings: Esc empties a field and stays, Undo cancels" % name,
                      stayed and ev == "settings kept", "\n".join(r.events()[mark:]))
                time.sleep(settle)
                # an empty text size and OK: refused with an alert that
                # says what to type (the UI standards' D30), the dialog
                # stays; Return answers the alert, Undo cancels
                mark = len(r.events())
                settings(3)
                tab(1)			# (Look: its text size the field the cursor is in)
                r.key(ESC)
                time.sleep(1)
                r.key(RETURN)
                ref = r.wait(r"settings refused: ", 60)
                time.sleep(3)
                r.shot(4)
                r.key(RETURN)
                time.sleep(2)
                kept = not any(e == "settings changed" for e in r.events()[mark:])
                r.key(UNDO)
                ev = r.wait(r"settings (kept|changed)$", 120)
                check("dialogs: %s, Settings: a text size out of range refused by an alert, nothing changed" % name,
                      ref is not None and ref == "settings refused: page 2" and kept,
                      "\n".join(r.events()[mark:]))
                check("dialogs: %s, Settings: after the alert Undo cancels" % name,
                      kept and ev == "settings kept", "\n".join(r.events()[mark:]))
                time.sleep(settle)
                held_presses(r, "dialogs", name, os.path.join(ROOT, "tests/layout/text.html"),
                             1 if prg == "EWEB.PRG" else 4)
                held_scroll(r, "dialogs", name, settle)
                if prg == "EWEB.PRG":
                    family_ui(r, "dialogs", name, settle)
                r.key(Q, (CTRL,))
                check("dialogs: %s quits" % name, r.wait(r"quit$", 120) is not None, str(r.events()[-4:]))
            finally:
                r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()
        os.environ.pop("AERA_TOS", None)
        if saved is not None:
            os.environ["AERA_TOS"] = saved


def svg_page(r, group, name, shot):
    """the page of SVG drawings (tests/layout/svg.html), from the disk: a
    file at two sizes and as a background, inline ones (one in a link's
    colour, two from a sprite), a broken one drawn as far as it goes, the
    missing one said (looked at in its screenshot)"""
    r.key(L, (CTRL,))
    r.type("file:///C:/SVG.HTM")
    r.key(RETURN)
    ev = r.wait(r"pictures ", 600)
    evs = r.events()
    dec = [e for e in evs if re.search(r"^picture (file:///C:/IMG/STAR\.SVG|data:) decoded at ", e)]
    check("%s: %s SVG drawings" % (group, name), ev is not None and len(dec) >= 7 and
          any(e.startswith("picture file:///C:/IMG/MISSING.SVG failed") for e in evs) and
          not os.path.exists(os.path.join(OUT, name, "crash.log")), "\n".join(evs[-14:]))
    time.sleep(2)
    r.shot(shot)


def swap_colours(r, name):
    """true colour: the page's colours as they are on the screen, where
    the VDI says how its pixels are laid out (NVDI's vq_scrninfo: run
    with AERA_WITH_NVDI=1) and where it doesn't (TOS's VDI)"""
    r.key(L, (CTRL,))
    r.type("file:///C:/SWAP.HTM")
    r.key(RETURN)
    ev = r.wait(r"shown ", 120)
    time.sleep(2)
    im = Image.open(r.shot(6)).convert("RGB")
    # each colour's pixels, wherever the window is on the screenshot (its
    # borders and scale are Hatari's): a band 60 px tall and the page's
    # ground both cover thousands; turned bytes give neither
    want = [(0x20, 0x60, 0xc0), (0xdd, 0xdd, 0xdd)]
    got = [sum(1 for p in im.getdata() if all(abs(a - b) <= 12 for a, b in zip(p, w))) for w in want]
    check("screens: %s colours in their byte order%s" % (name, " (NVDI)" if os.environ.get("AERA_WITH_NVDI") else ""),
          ev is not None and ev.startswith("shown file:///C:/SWAP.HTM ") and all(n >= 2000 for n in got),
          "pixels of %s: %s" % (want, got))


def screens():
    for name, spec, tc in (("falcon256", "Falcon:256", False), ("truecolour", "Falcon:16", True),
                           ("ttmed", "TT:ttmed", False), ("ttmono", "TT:mono", False)):
        hd = hd_for(name, r"C:\TABLES.HTM")
        if name == "falcon256":
            # another program's window (a test accessory, not one of the
            # family's: the guidelines' 1.2) to put over EWeb's (5.2)
            shutil.copy(os.path.join(ROOT, "build/hatari/TOPACC.ACC"), os.path.join(hd, "TOPACC.ACC"))
        r = Run(name, spec, hd, truecolour=tc)
        try:
            ready = r.wait(r"ready ", 120)
            ev = r.wait(r"shown ", 120)
            check("screens: %s (%s)" % (name, ready.split(" ", 1)[1] if ready else "?"),
                  ev is not None and ev.startswith("shown file:///C:/TABLES.HTM "), str(r.events()))
            # drawn whole off screen: buffers for the screen's height
            m = re.search(r"(\d+)x(\d+) buf (\d+)", ready or "")
            check("screens: %s draws the window in one go" % name, m is not None and m.group(2) == m.group(3),
                  ready or "no ready line")
            if tc:
                # a mode TOS didn't take must not pass as true colour
                check("screens: %s is true colour" % name, ready is not None and "true colour" in ready,
                      ready or "no ready line")
            if name == "falcon256":
                # EWeb's own 256 colours (PALETTE=1, as it starts)
                check("screens: falcon256 in EWeb's own colours", ready is not None and
                      "256 colours (EWeb's)" in ready, ready or "no ready line")
            time.sleep(2)
            r.shot(0)
            # the page of pictures, from the disk: dithered to the screen's
            # colours (true colour: as they are)
            r.key(L, (CTRL,))
            r.type("file:///C:/PICS.HTM")
            r.key(RETURN)
            ev = r.wait(r"pictures ", 300)
            dec = [e for e in r.events() if " decoded at " in e]
            check("screens: %s pictures" % name, ev is not None and len(dec) == 5, "\n".join(r.events()[-10:]))
            time.sleep(2)
            r.shot(1)
            if name == "falcon256":
                lent_regs = lend_colours(r, hd, name)
            # translucent colours and opacity, mixed with what is under them
            # through the screen's palette (looked at in its screenshot)
            r.key(L, (CTRL,))
            r.type("file:///C:/ALPHA.HTM")
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            check("screens: %s translucent colours" % name,
                  ev is not None and ev.startswith("shown file:///C:/ALPHA.HTM "), str(r.events()[-5:]))
            r.wait(r"pictures ", 120)
            time.sleep(2)
            r.shot(3)
            # CSS gradients, in the screen's colours (looked at in its
            # screenshot)
            r.key(L, (CTRL,))
            r.type("file:///C:/GRAD.HTM")
            r.key(RETURN)
            ev = r.wait(r"shown ", 120)
            check("screens: %s gradients" % name,
                  ev is not None and ev.startswith("shown file:///C:/GRAD.HTM "), str(r.events()[-5:]))
            time.sleep(2)
            r.shot(5)
            if tc:
                swap_colours(r, name)
            svg_page(r, "screens", name, 7)
            if name == "falcon256":
                # ^, the Settings dialog (looked at in its screenshot); Esc
                # leaves it as it was
                r.key(COMMA, (CTRL,))
                ev = r.wait(r"settings shown", 60)
                time.sleep(2)
                r.shot(2)
                r.key(UNDO)
                check("screens: ^, shows the Settings, Undo keeps them", ev is not None and
                      r.wait(r"settings ", 60) == "settings kept", str(r.events()[-5:]))
                # the search address holds more than its field shows (40;
                # the guidelines' 5.4): typed in whole and saved whole
                r.key(COMMA, (CTRL,))
                ev = r.wait(r"settings shown", 60)
                time.sleep(2)  # (drawn and waiting for keys)
                # (the search address is General's first field, where the dialog starts: decided 3 Dec 2026)
                for _ in range(45):	# (DuckDuckGo Lite's address, 38, since 1.29)
                    r.key(BACKSPACE)
                long_search = "http://search.example.com/the/words/typed/in/the/address/go/here/s"
                r.type(long_search)
                time.sleep(1)
                r.shot(6)
                r.key(RETURN)
                saved = r.wait(r"settings ", 60) == "settings changed"
                time.sleep(2)
                inf = open(os.path.join(OUT, name, "eweb.inf"), "rb").read().decode("latin-1")
                check("screens: the search address holds more than its field shows",
                      ev is not None and saved and "\r\nSEARCH=%s\r\n\r\n" % long_search in inf,
                      repr(inf[:400]))
            r.key(Q, (CTRL,))
            check("screens: %s quits" % name, r.wait(r"quit$", 60) is not None, str(r.events()))
            if name == "falcon256":
                check("screens: falcon256 gives TOS's colours back", r.wait(r"colours given back", 30) is not None,
                      str(r.events()[-4:]))
                time.sleep(2)
                tos = r.regs()
                # under another's window the pens EWeb sets (pixel values
                # 16 to 254) held TOS's colours exactly, as after the quit
                bad = [i for i in range(16, 255) if lent_regs and lent_regs[i] != tos[i]]
                check("screens: falcon256's pens 16-254 under another's window are TOS's, as after the quit",
                      lent_regs is not None and len(tos) == 256 and not bad,
                      "differ at %s" % bad[:12])
        finally:
            r.end()
        if name == "falcon256":
            cached_pictures(name, spec, dec)
    system_colours()


def lend_colours(r, hd, name):
    """another program's window on top (TOPACC.ACC, a test accessory, not
    one of the family's: the guidelines' 1.2) over the page of pictures:
    EWeb's colours given back to the system's while it is, and set again
    when EWeb's window is on top once more (the guidelines' 5.2; decided
    24 Nov 2026). The Falcon's colour registers read through Hatari's
    debugger on top, under the other window and on top again (after
    EPlay's palkeep); under the other window they are compared with TOS's
    after the quit (screens()). Each change's time is in its event.
    Returns the registers under the other window, or None"""
    on = r.regs()
    open(os.path.join(hd, "TOPON.TXT"), "w").close()
    lent = r.wait(r"colours lent", 30)
    time.sleep(1)
    under = r.regs()
    r.shot(8)
    open(os.path.join(hd, "TOPOFF.TXT"), "w").close()
    back = r.wait(r"colours on top", 30)
    time.sleep(1)
    again = r.regs()
    r.shot(9)
    changed = sum(1 for i in range(16, 255) if on[i] != under[i]) if len(on) == len(under) == 256 else 0
    check("screens: %s gives its colours back under another's window (%s), and takes them again (%s)" %
          (name, lent.split("(")[-1].rstrip(")") if lent else "?", back.split("(")[-1].rstrip(")") if back else "?"),
          lent is not None and back is not None, str(r.events()[-6:]))
    check("screens: %s's pens on top again are as before, the pictures' and the page's (%d changed under the "
          "other window)" % (name, changed),
          len(on) == 256 and again == on and changed > 100, "differ at %s" %
          [i for i in range(256) if len(on) == len(again) == 256 and on[i] != again[i]][:12])
    return under if lent is not None and len(under) == 256 else None


def system_colours():
    """PALETTE=0: in 256 colours, the system's own (TOS's) as they are, the
    page of translucent colours and the pictures in them (looked at beside
    falcon256's screenshots)"""
    name = "falcon256tos"
    r = Run(name, "Falcon:256", hd_for(name, r"C:\ALPHA.HTM", "PALETTE=0\r\n"))
    try:
        ready = r.wait(r"ready ", 120)
        ev = r.wait(r"shown ", 120)
        check("screens: falcon256 with PALETTE=0 in the system's colours", ready is not None and
              "256 colours" in ready and "(EWeb's)" not in ready and ev is not None and
              ev.startswith("shown file:///C:/ALPHA.HTM "), str(r.events()[-5:]))
        r.wait(r"pictures ", 120)
        time.sleep(2)
        r.shot(0)
        r.key(Q, (CTRL,))
        check("screens: falcon256 with PALETTE=0 quits, with no colours to give back",
              r.wait(r"quit$", 60) is not None and not r.wait(r"colours given back", 5), str(r.events()[-4:]))
    finally:
        r.end()


def cached_pictures(name, spec, dec):
    """the next run on the same disk: the page of pictures again, each read
    as the screen showed it from the cache (but the small one, decoded each
    time); the times of both, for DESIGN.md"""
    hd = os.path.join(OUT, name)
    r = Run(name + "-again", spec, hd)
    try:
        r.wait(r"shown ", 120)
        r.key(L, (CTRL,))
        r.type("file:///C:/PICS.HTM")
        r.key(RETURN)
        ev = r.wait(r"pictures ", 300)
        again = [e for e in r.events() if e.startswith("picture ") and " at " in e]
        ms = lambda evs: sum(int(e.rsplit(" ", 1)[1]) for e in evs if " decode " in e)
        print("  pictures in %s: decoded %d ms, from the cache %d ms" % (name, ms(dec), ms(again)))
        check("screens: %s pictures read back from the cache" % name, ev is not None and
              sum(" from the cache at " in e for e in again) == 4 and sum(" decoded at " in e for e in again) == 1,
              "\n".join(again or r.events()[-10:]))
        r.key(Q, (CTRL,))
        r.wait(r"quit$", 60)
    finally:
        r.end()


def st_cpu():
    """EWEB.PRG (68030 code) started on the 1040 ST: its main() is common's
    cpucheck.c, 68000 code, which says in an alert that this is the wrong
    edition, and Return goes back to the desktop (it used to die at
    appl_init with an illegal instruction: the hub, 27 Oct 2026). Seen in
    the screenshots: the alert a white box mid-screen, the desktop its
    pattern again with its menu bar"""
    def white(n):
        im = Image.open(r.shot(n)).convert("L")
        mid = im.crop((200, 150, 440, 250)).histogram()
        bar = im.crop((0, 0, 240, 18)).histogram()
        return sum(mid[129:]) / sum(mid), sum(bar[:128])
    r = Run("stcpu", "ST:mono", hd_for("stcpu", "about:start"))
    try:
        seen = None
        for n in range(20):
            time.sleep(2)
            mid, _ = white(n)
            if 0.75 < mid < 0.97:     # a white box with words, not a white screen
                seen = n
                break
        check("st: EWEB.PRG on an ST says it needs a Falcon or a TT", seen is not None and not r.events(),
              "no alert in %s-*.png; events %s" % (r.name, r.events()))
        r.key(RETURN)
        back = False
        for n in range(20, 30):
            time.sleep(2)
            mid, bar = white(n)
            if 0.35 < mid < 0.65 and bar > 100:
                back = True
                break
        check("st: Return quits to the desktop", back and r.h.poll() is None and not r.events(),
              "no desktop in %s-*.png; events %s" % (r.name, r.events()))
    finally:
        r.end()


def fb_cpu(spec, prg="EWEBFB.PRG", says="says it is the FireBee's"):
    """EWEBFB.PRG (ColdFire code) started on an Atari: its main() is
    common's cpucheck_cf.S, the same bytes for a 68000 and a ColdFire, which
    finds no _CF_ cookie and says in an alert that this is the FireBee's;
    Return goes back to the desktop. Seen in the screenshots as st_cpu's.
    And the other way: EWEB.PRG or EWEB60.PRG on the FireBee stand-in (the
    _CF_ cookie): common's cpucheck.c says to install EWeb's FireBee
    package (cpu_cf_alert in ui/main.c), where the 68030's code stopped at
    its first 64-bit mulu.l (the hub, 15 Nov 2026). Each names the other
    package (the guidelines' 7.4, 22 Nov 2026: the FireBee's EWEB.PRG is
    in a package of its own), its words read from the program itself"""
    words = b"install EWeb's standard" if prg == "EWEBFB.PRG" else b"install EWeb's FireBee"
    check("firebee: %s names the other package" % prg,
          words in open(os.path.join(ROOT, "binary", prg), "rb").read(), words.decode())
    r = Run("fbcpu-" + prg.split(".")[0].lower() + "-" + spec.replace(":", "-"), spec,
            hd_for("fbcpu", "about:start"), prg=prg)

    def white(n):
        im = Image.open(r.shot(n)).convert("L")
        w, h = im.size
        mid = im.crop((w // 2 - 120, h // 2 - 50, w // 2 + 120, h // 2 + 50)).histogram()
        bar = im.crop((0, 0, 240, 18)).histogram()
        # (the light pixels: the alert's grey and white; a Falcon's green
        # desktop is darker, an ST's pattern half light)
        return sum(mid[180:]) / sum(mid), sum(bar[:128])
    try:
        seen = None
        for n in range(20):
            time.sleep(2)
            mid, _ = white(n)
            if 0.75 < mid < 0.97:
                seen = n
                break
        check("firebee: %s on %s %s" % (prg, spec, says), seen is not None and not r.events(),
              "no alert in %s-*.png; events %s" % (r.name, r.events()))
        r.key(RETURN)
        back = False
        for n in range(20, 30):
            time.sleep(2)
            mid, bar = white(n)
            if mid < 0.7 and bar > 100:
                back = True
                break
        check("firebee: %s on %s, Return quits to the desktop" % (prg, spec), back and r.h.poll() is None and not r.events(),
              "no desktop in %s-*.png; events %s" % (r.name, r.events()))
    finally:
        r.end()


def st():
    """EWEBST.PRG, the ST edition, on the owner's 1040 ST (68000 at 8 MHz, 4 MB,
    TOS 1.04): a page and its pictures from the disk in monochrome and in
    medium resolution, and the pages of
    translucent colours and opacity (tests/layout/alpha.html) and of CSS
    gradients (tests/layout/gradients.html); then, over
    the network, a secure page through AERA-Gateway's webgate (the ST has
    no TLS of its own)"""
    if not os.path.exists(os.path.join(ROOT, "binary/EWEBST.PRG")):
        return check("st: EWEBST.PRG made", False, "make binary/EWEBST.PRG first")
    for name, spec in (("stmono", "ST:mono"), ("stmed", "ST:med")):
        r = Run(name, spec, hd_for(name, r"C:\TABLES.HTM"), prg="EWEBST.PRG")
        try:
            ready = r.wait(r"ready ", 300)
            ev = r.wait(r"shown ", 300)
            check("st: %s (%s)" % (name, ready.split(" ", 1)[1] if ready else "?"),
                  ev is not None and ev.startswith("shown file:///C:/TABLES.HTM "), str(r.events()))
            time.sleep(2)
            r.shot(0)
            r.key(L, (CTRL,))
            r.type("file:///C:/PICS.HTM")
            r.key(RETURN)
            ev = r.wait(r"pictures ", 1200)
            dec = [e for e in r.events() if " decoded at " in e]
            # the 800x600 PNG: since its rows are unpacked one at a time
            # (common's png.c, 26 Oct) it needs no buffer its size, and a
            # 4 MB ST shows it too, in slices (about 100 s in monochrome,
            # the page usable meanwhile)
            big = [e for e in r.events() if "big.png decoded at " in e]
            check("st: %s pictures (the big one too)" % name,
                  ev is not None and len(dec) == 5 and len(big) == 1, "\n".join(r.events()[-10:]))
            time.sleep(2)
            r.shot(1)
            # translucent colours and opacity as the ST edition's 68000
            # code mixes them: monochrome's patterns, medium's 4 colours
            # (looked at in its screenshot)
            r.key(L, (CTRL,))
            r.type("file:///C:/ALPHA.HTM")
            r.key(RETURN)
            ev = r.wait(r"shown ", 300)
            check("st: %s translucent colours" % name,
                  ev is not None and ev.startswith("shown file:///C:/ALPHA.HTM "), str(r.events()[-5:]))
            r.wait(r"pictures ", 300)
            time.sleep(2)
            r.shot(4)
            # CSS gradients as the ST edition draws them: those to a
            # side or at right angles a row or a column at a time, any
            # other its colours' average (DESIGN.md, CSS gradients;
            # make test checks the pixels, tests/layout/gradients.py);
            # here that the page shows (looked at in its screenshot)
            r.key(L, (CTRL,))
            r.type("file:///C:/GRAD.HTM")
            r.key(RETURN)
            ev = r.wait(r"shown ", 300)
            check("st: %s gradients" % name,
                  ev is not None and ev.startswith("shown file:///C:/GRAD.HTM "), str(r.events()[-5:]))
            time.sleep(3)
            r.shot(5)
            # a page in a charset of a byte a character, its accented
            # letters at odd places in the parser's copy (LATIN.HTM)
            r.key(L, (CTRL,))
            r.type("file:///C:/LATIN.HTM")
            r.key(RETURN)
            ev = r.wait(r"shown |crashed", 300)
            check("st: %s a Windows-1252 page" % name,
                  ev is not None and ev.startswith("shown file:///C:/LATIN.HTM ") and
                  not os.path.exists(os.path.join(r.m.hd, "crash.log")), str(r.events()[-5:]))
            svg_page(r, "st", name, 6)
            if name == "stmono":
                # a secure page with no gateway set: said plainly, the page
                # stays (the hub, 20 Oct 2026)
                r.key(L, (CTRL,))
                r.type("https://example.com/")
                r.key(RETURN)
                ev = r.wait(r"secure page", 120)
                time.sleep(2)
                r.shot(2)
                r.key(RETURN)
                check("st: a secure page without the gateway says it needs it",
                      ev == "secure page: needs the gateway", str(r.events()[-5:]))
                r.key(COMMA, (CTRL,))
                ev = r.wait(r"settings shown", 120)
                time.sleep(3)
                r.shot(3)
                r.key(UNDO)
                check("st: ^, shows the Settings, Undo keeps them", ev is not None and
                      r.wait(r"settings ", 120) == "settings kept", str(r.events()[-5:]))
                # the search address longer than its field, its first and
                # last characters put in with Shift+left and Shift+right
                # (TOS 1.04's AES gives them no Shift: field.c reads it from
                # the key's character)
                r.key(COMMA, (CTRL,))
                ev = r.wait(r"settings shown", 120)
                # (the search address is General's first field, where the dialog starts: decided 3 Dec 2026)
                for _ in range(30):
                    r.key(BACKSPACE)
                long_search = "http://search.example.com/the/words/typed/in/the/address/go/here/s"
                r.type(long_search[1:-1])
                r.key(LEFT, (SHIFT,))
                r.type(long_search[0])
                r.key(RIGHT, (SHIFT,))
                r.type(long_search[-1])
                time.sleep(2)
                r.shot(4)
                r.key(RETURN)
                saved = r.wait(r"settings ", 120) == "settings changed"
                time.sleep(3)
                inf = open(os.path.join(OUT, name, "eweb.inf"), "rb").read().decode("latin-1")
                check("st: the search address holds more than its field shows, Shift+arrows at its ends",
                      ev is not None and saved and "\r\nSEARCH=%s\r\n\r\n" % long_search in inf,
                      repr(inf[:400]))
            r.key(Q, (CTRL,))
            check("st: %s quits" % name, r.wait(r"quit$", 120) is not None, str(r.events()))
        finally:
            r.end()
    webgate = os.environ.get("WEBGATE") or os.path.join(ROOT, "gateway", "webgate.py")
    if not os.path.exists(webgate):
        skip("st: through the gateway (no webgate at %s)" % webgate)
        return
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("st: the test server", False)
    env = {k: v for k, v in os.environ.items() if k.lower() not in ("https_proxy", "http_proxy")}
    # the Gateway's pens (aerapens behind its socket, tests/net/penssock.py), when this webgate makes them
    tool = os.path.join(ROOT, "common", "tools", "pens", "build", "aerapens")
    pens = "--pens-socket" in open(webgate).read() and os.access(tool, os.X_OK)
    sock = os.path.join(work, "pens.sock")
    penssock = None
    if pens:
        penssock = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/penssock.py"), sock, tool],
                                    stdout=subprocess.PIPE, text=True)
        pens = penssock.stdout.readline().strip() == "ready"
    gate = subprocess.Popen([sys.executable, webgate, "--port", str(GATE), "--bind", "127.0.0.1", "--allow-local",
                             "--cafile", os.path.join(work, "CACERT.PEM")] +
                            (["--pens-socket", sock] if pens else []),
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    site = "https://127.0.0.1:%d/site/" % HTTPS
    r = Run("stnet", "ST:mono", hd_for("stnet", site, "GATE=127.0.0.1\r\nGATEPORT=%d\r\n" % GATE), network=True,
            prg="EWEBST.PRG")
    try:
        ev = r.wait(r"shown ", 600)
        check("st: a secure page through the gateway", ev is not None and ev.startswith("shown " + site + " ")
              and ev.endswith("title EWeb site"), str(r.events()))
        time.sleep(2)
        r.shot(0)
        if pens:
            # its pictures as the screen's pens, made on the Gateway: all five,
            # the big one too (its pens fit where its decoded pixels didn't)
            r.key(L, (CTRL,))
            r.type(site + "pics.html")
            r.key(RETURN)
            ev = r.wait(r"pictures ", 1200)
            got = [e for e in r.events() if " pens from the Gateway at " in e]
            check("st: pictures through the gateway as the Gateway's pens", ev is not None and len(got) == 5,
                  "\n".join(r.events()[-12:]))
            time.sleep(2)
            r.shot(1)
        else:
            skip("st: the Gateway's pens (no aerapens, or a webgate without them)")
        r.key(Q, (CTRL,))
        check("st: quits after the network", r.wait(r"quit$", 120) is not None, str(r.events()))
    finally:
        r.end()
        gate.terminate()
        gate.wait(10)
        if penssock is not None:
            penssock.terminate()
            penssock.wait(10)
        srv.stdin.close()
        srv.wait(10)


def gateway():
    """EWEB.PRG on the reference Falcon in 256 colours, through AERA-Gateway's
    webgate (the Direct connection off) on a page as superbooth.com's, its big
    pictures made smaller by the Gateway (PENS=0: JPEG and PNG, decoded on the
    DSP) and as the screen's pens (PENS=1, aerapens behind its socket):
    every picture shown, and EWeb quits, CACHE written"""
    webgate = os.environ.get("WEBGATE") or os.path.join(ROOT, "gateway", "webgate.py")
    if not os.path.exists(webgate):
        skip("gateway: no webgate at %s" % webgate)
        return
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("gateway: the test server", False)
    env = {k: v for k, v in os.environ.items() if k.lower() not in ("https_proxy", "http_proxy")}
    tool = os.path.join(ROOT, "common", "tools", "pens", "build", "aerapens")
    sock = os.path.join(work, "gwpens.sock")
    penssock = None
    if "--pens-socket" in open(webgate).read() and os.access(tool, os.X_OK):
        penssock = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/penssock.py"), sock, tool],
                                    stdout=subprocess.PIPE, text=True)
        penssock.stdout.readline()
    gate = subprocess.Popen([sys.executable, webgate, "--port", str(GATE), "--bind", "127.0.0.1", "--allow-local",
                             "--cafile", os.path.join(work, "CACERT.PEM")] +
                            (["--pens-socket", sock] if penssock else []),
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    page = "http://127.0.0.1:%d/site/gwpics.html" % HTTP
    wiki = "http://127.0.0.1:%d/site/wiki.html" % HTTP
    try:
        for pens in (0, 1) if penssock else (0,):
            name = "gwpens%d" % pens
            inf = "FALCON=0\r\nGATE=127.0.0.1\r\nGATEPORT=%d\r\nPENS=%d\r\n" % (GATE, pens)
            hd = hd_for(name, page, inf)
            r = Run(name, "Falcon:256", hd, network=True)
            try:
                ev = r.wait(r"pictures ", 1800)
                evs = r.events()
                got = [e for e in evs if re.search(r"^picture \S+ (decoded|pens from the Gateway) at ", e)]
                time.sleep(2)
                r.shot(0)
                # then a page as a Wikipedia article's, and back
                r.key(L, (CTRL,))
                r.type(wiki)
                r.key(RETURN)
                wev = r.wait(r"pictures ", 1800)
                time.sleep(2)
                r.shot(1)
                check("gateway: %s, a page as Wikipedia's after it" % name, wev is not None and
                      not os.path.exists(os.path.join(hd, "crash.log")), "\n".join(r.events()[-25:]))
                r.key(UNDO)
                r.wait(r"shown ", 600)
                r.key(Q, (CTRL,))
                quit = r.wait(r"quit$", 300)
                if quit is None:
                    r.shot(2)
                # (the test server's pictures can't be kept by HTTP's rules:
                # only pictures decoded here are kept, as EWeb's own)
                check("gateway: %s, every picture %s, quits" % (
                      name, "as the Gateway's pens" if pens else "the Gateway's JPEG and PNG, decoded"),
                      ev is not None and len(got) == 5 and quit is not None and
                      all(("pens from the Gateway" in e) == bool(pens) for e in got) and
                      not os.path.exists(os.path.join(hd, "crash.log")) and
                      (pens or os.path.isdir(os.path.join(hd, "cache"))), "\n".join(r.events()[-20:]))
                # Translate off (as it starts: AERA-Atari's
                # standards/TRANSLATION-SERVICE.md, "Off means as today"):
                # none of translation's code ran, for the page or at quit,
                # and the setting kept
                tr = [e for e in r.events() if e.startswith("translation ")]
                inf = os.path.join(hd, "eweb.inf")
                inf = open(inf, errors="replace").read() if os.path.exists(inf) else ""
                check("gateway: %s, Translate off: no translation code run, TRANSLATE=0 kept" % name,
                      len(tr) >= 2 and all(e == "translation 0" for e in tr) and
                      re.search(r"^TRANSLATE=0\r?$", inf, re.M) is not None, "\n".join(tr))
                if not pens:
                    # the quit's bar moving as the cache's pictures are
                    # written, not standing still the whole step (the owner,
                    # 30 Oct 2026): a step for them, the bar on within it
                    steps = [e for e in r.events() if e.startswith("quit box ")]
                    at = [int(e.split()[2]) for e in steps]
                    store = [e for e in steps if e.endswith("Storing the cache's pages and pictures...")]
                    check("gateway: %s, the quit's bar moves as the cache is written" % name,
                          len(store) >= 3 and at == sorted(at) and len(set(int(e.split()[2]) for e in store)) >= 3,
                          "\n".join(steps))
            finally:
                r.end()
    finally:
        gate.terminate()
        gate.wait(10)
        if penssock is not None:
            penssock.terminate()
            penssock.wait(10)
        srv.stdin.close()
        srv.wait(10)


def live():
    """live view (webgate --browser, its extension a stand-in here: a
    picture, one link in its view, a field with the keyboard), EWEB.PRG on
    the Falcon in 256 colours through the Gateway (decided 21 Nov 2026): the
    link is a link over the picture (the status line names it as the
    pointer comes over it, the pointing hand); what is typed goes to the
    Gateway's browser (xdotool, a stand-in that writes down what it is told);
    the next page is shown once its picture is in, the one before kept
    meanwhile ("live shown"); a click on the link is a click there"""
    import http.client
    import json
    import threading
    import urllib.request
    webgate = os.environ.get("WEBGATE") or os.path.join(ROOT, "gateway", "webgate.py")
    if not os.path.exists(webgate) or "X-Live-Areas" not in open(webgate).read():
        skip("live: no webgate with live view's links at %s" % webgate)
        return
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("live: the test server", False)
    lgate, lext = GATE + 30, GATE + 31
    # xdotool for webgate: a stand-in that writes down what it is told (the
    # rig's own xdotool drives Hatari's window)
    tools = os.path.join(work, "livebin")
    os.makedirs(tools, exist_ok=True)
    told = os.path.join(work, "xdotool.log")
    open(told, "w").close()
    with open(os.path.join(tools, "xdotool"), "w") as f:
        f.write("#!/bin/sh\necho \"$*\" >> %s\n" % told)
    os.chmod(os.path.join(tools, "xdotool"), 0o755)
    env = {k: v for k, v in os.environ.items() if k.lower() not in ("https_proxy", "http_proxy")}
    env["PATH"] = tools + os.pathsep + env.get("PATH", "")
    gate = subprocess.Popen([sys.executable, webgate, "--port", str(lgate), "--bind", "127.0.0.1", "--allow-local",
                             "--cafile", os.path.join(work, "CACERT.PEM"), "--browser", "--browser-port", str(lext)],
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    stop = []
    jpeg = urllib.request.build_opener(urllib.request.ProxyHandler({})).open(
        "http://127.0.0.1:%d/site/photo.jpg" % HTTP).read()

    def extension():
        while not stop:
            try:
                c = http.client.HTTPConnection("127.0.0.1", lext, timeout=30)
                c.request("GET", "/next")
                rr = c.getresponse()
                body = rr.read()
                if rr.status != 200:
                    c.close()
                    continue
                w = json.loads(body)
                if w.get("shot"):
                    c.request("POST", "/shot?id=%s&w=1024" % w["id"], body=jpeg, headers={
                        "X-Live-Areas": json.dumps({"areas": [[100, 50, 300, 60]], "typing": True, "dpr": 1})})
                else:
                    url = w["url"] or "http://127.0.0.1:%d/site/two.html" % HTTP
                    c.request("POST", "/snapshot?id=" + w["id"], body=json.dumps(
                        {"url": url, "title": "Made by script", "html": "<!DOCTYPE html><title>Made by script</title>"}).encode())
                c.getresponse().read()
                c.close()
            except OSError:
                time.sleep(0.2)

    t = threading.Thread(target=extension, daemon=True)
    t.start()
    live_url = "http://webgate/live?url=" + urllib.request.quote("http://127.0.0.1:%d/site/two.html" % HTTP, safe="") + "&pic=1"
    inf = "FALCON=0\r\nGATE=127.0.0.1\r\nGATEPORT=%d\r\nPENS=0\r\n" % lgate
    hd = hd_for("live", live_url, inf)
    xvfb = machines.xvfb(DISPLAY)
    r = Run("live", "Falcon:256", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown http://webgate/live", 600)
        r.wait(r"pictures ", 600)
        time.sleep(2)
        r.shot(0)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        area = None
        if m:
            x0, y0, w, _ = (int(m.group(i)) for i in range(1, 5))
            top = int(m.group(5))
            p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                                "-w", str(w), "-W", "127.0.0.1:%d" % lgate, "-d", live_url],
                               capture_output=True, text=True, timeout=120, env=env)
            area = re.search(r"^fill (\d+),(\d+) (\d+)x(\d+) #00000000 link \d+$", p.stdout, re.M)
        if area:
            ax = x0 + int(area.group(1)) + int(area.group(3)) // 2
            ay = y0 + int(area.group(2)) + int(area.group(4)) // 2 - top
            r.mouse.move(ax, ay)
            seen = r.wait(r"status http://webgate/live/click", 30)	# (the log has no query: 7.3)
            check("live: the Gateway's link a link over its picture (the pointer over it names it)", seen is not None,
                  "\n".join(r.events()[-10:]))
            # typed: to the Gateway's field once the keys pause, the next page
            # shown in one go once its picture is in
            r.mouse.move(x0 + 4, y0 + 4)
            r.type("ab")
            shown = r.wait(r"live shown", 300)
            time.sleep(1)
            log = open(told).read()
            check("live: typed letters go to the Gateway's field, the next page shown once its picture is in",
                  "type --delay 40 -- ab" in log and shown is not None, log + "\n".join(r.events()[-12:]))
            r.shot(1)
            open(told, "w").close()
            r.mouse.click(ax, ay)
            r.wait(r"live shown", 300)
            log = open(told).read()
            check("live: a click on the Gateway's link is a click there", "click 1" in log, log)
        else:
            check("live: the Gateway's link a link over its picture (the pointer over it names it)", False,
                  "no page or area: %s" % ev)
        r.key(Q, (CTRL,))
        r.wait(r"quit$", 300)
    finally:
        r.end()
        if xvfb is not None:
            xvfb.terminate()
        stop.append(1)
        gate.terminate()
        gate.wait(10)
        srv.stdin.close()
        srv.wait(10)


def falcon():
    """EWEB.PRG on the reference Falcon in 256 colours with a Direct connection (TLS on the
    68030 and the DSP, no gateway), a secure page as a Wikipedia
    article's with its pictures from another secure host (its SVG drawn
    here): the DSP turns
    from the handshakes' arithmetic to the JPEGs and the dither and back;
    scrolled while the pictures come, then the page loaded again"""
    work = os.path.join(OUT, "server")
    os.makedirs(work, exist_ok=True)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/net/server.py"), work, "--http", str(HTTP),
                            "--https", str(HTTPS),
                            "--untrusted", str(HTTPS + 1), "--ecdsa", str(HTTPS + 2)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("falcon: the test server", False)
    page = "https://127.0.0.1:%d/site/wikitls.html" % HTTPS
    hd = hd_for("falconwiki", page)
    shutil.copy(os.path.join(work, "CACERT.PEM"), os.path.join(hd, "cacert.pem"))
    r = Run("falconwiki", "Falcon:256", hd, network=True)
    try:
        ev = r.wait(r"shown ", 1200)
        # the TT RAM (decided 4 Nov 2026): all but TTLEAVE= per cent of what
        # was free at the start (50 as it starts), half the rest for the
        # pages kept, a quarter for the pictures, no ceiling
        mem = [e for e in r.events() if e.startswith("memory: ")]
        m = re.match(r"memory: TT RAM (\d+) KB, (\d+)% left, pages (\d+) KB, pictures (\d+) KB", mem[0] if mem else "")
        check("falcon: the TT RAM but its share for others keeps pages and pictures",
              m is not None and int(m.group(1)) > 100 * 1024 and m.group(2) == "50" and
              abs(int(m.group(3)) - int(m.group(1)) // 4) < 64 and abs(int(m.group(4)) - int(m.group(1)) // 8) < 64,
              str(mem))
        for _ in range(12):             # scrolled while the pictures come
            r.key(DOWN)
            time.sleep(1)
        pv = r.wait(r"pictures ", 2400)
        r.shot(0)
        evs = r.events()
        dec = [e for e in evs if re.search(r"^picture \S+ decoded at ", e)]
        r.key(L, (CTRL,))
        r.type(page)
        r.key(RETURN)
        again = r.wait(r"shown ", 1200)
        r.wait(r"pictures ", 120)       # none when they are all still in memory
        r.shot(1)
        r.key(Q, (CTRL,))
        quit = r.wait(r"quit$", 300)
        check("falcon: a secure page's pictures from another secure host on the DSP, scrolled, again",
              ev is not None and pv is not None and len(dec) >= 7 and again is not None and quit is not None and
              any(re.search(r"/site/wiki\.svg decoded at \d+x\d+ 12x12 ", e) for e in dec) and
              not os.path.exists(os.path.join(hd, "crash.log")), "\n".join(r.events()[-30:]))
    finally:
        r.end()
        srv.stdin.close()
        srv.wait(10)


def deep():
    """a page nested 1000 deep, from the disk, on the Falcon and the 1040 ST
    (256 KB of stack each): shown cut at the stack's floor (the
    log's "deep"), not crashed, and the next page shown after it (DESIGN.md,
    The stack: such a page ran off the stack's end and bombed); on the
    Falcon then a long page (45,000 tags), Esc pressed while it is laid
    out: stopped, the page before staying"""
    page = "<!DOCTYPE html><title>Deep</title>" + "<div>level" * 1000 + "</div>" * 1000
    long_page = "<!DOCTYPE html><title>Long</title>" + "".join(
        "<p>Paragraph %d with <b>bold</b> and <a href=#x>a link</a>.</p>" % i for i in range(15000))
    for name, spec, prg in (("deepfalcon", "Falcon:256", "EWEB.PRG"), ("deepst", "ST:mono", "EWEBST.PRG")):
        hd = hd_for(name, r"C:\DEEP.HTM")
        with open(os.path.join(hd, "DEEP.HTM"), "w") as f:
            f.write(page)
        with open(os.path.join(hd, "LONG.HTM"), "w") as f:
            f.write(long_page)
        r = Run(name, spec, hd, prg=prg)
        try:
            ev = r.wait(r"(shown|stopped) ", 600)
            cut = r.wait(r"deep ", 30) if ev and ev.startswith("shown ") else None
            r.shot(0)
            r.key(L, (CTRL,))
            r.type("file:///C:/TEXT.HTM")
            r.key(RETURN)
            after = r.wait(r"shown file:///C:/TEXT.HTM ", 600)
            if name == "deepfalcon" and after is not None:
                # Esc while a long page is laid out: stopped, the page
                # before stays (the window's turn comes meanwhile)
                r.key(L, (CTRL,))
                r.type("file:///C:/LONG.HTM")
                r.key(RETURN)
                laying = r.wait(r"status Laying the page out", 600)
                r.key(ESC)
                stop = r.wait(r"(stopped|shown) ", 600)
                r.shot(1)
                check("deep: %s, Esc while a long page is laid out stops it" % name, laying is not None and
                      stop is not None and stop.startswith("stopped "), "\n".join(r.events()[-8:]))
            r.key(Q, (CTRL,))
            quit = r.wait(r"quit$", 300)
            ok = after is not None and quit is not None and not os.path.exists(os.path.join(hd, "crash.log"))
            check("deep: %s, a page 1000 deep cut, then the next page" % name, ok and cut is not None,
                  "\n".join(r.events()[-10:]))
        finally:
            r.end()


def bar_of(url, area, top, n, extra=(), axis="y"):
    """box n's scroll bar (from 1) on the screen, from ewrender's display
    list: its x, y, w, h and its thumb's ends along it, else None (extra:
    "-a", the AES's bar width, as EWEB.PRG lays it out)"""
    x0, y0, w, _ = area
    p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                        "-w", str(w), "-d"] + list(extra) + [url], capture_output=True, text=True, timeout=60)
    for line in p.stdout.splitlines():
        m = re.match(r"bar %s (\d+),(\d+) (\d+)x(\d+) box (\d+) reach (\d+),(\d+) .* thumb (\d+)-(\d+)$" % axis, line)
        if m and int(m.group(5)) == n:
            bx, by, bw, bh, reach, t0, t1 = (int(m.group(i)) for i in (1, 2, 3, 4, 7 if axis == "y" else 6, 8, 9))
            return x0 + bx, y0 + by - top, bw, bh, t0, t1, reach
    return None


def pb_slider(bar, ah, sy):
    """panebar's slider on a box's bar (pb_slider; the guidelines' 5.1): its
    top and bottom on the screen, the box scrolled to sy"""
    bx, by, bw, bh, t0, t1, reach = bar
    ty, th = by + ah, bh - 2 * ah
    shown, total = bh, bh + reach
    sh = min(th, max(ah // 2 if ah // 2 > 4 else 4, th * shown // total))
    top = ty + (th - sh) * sy // reach if reach else ty
    return top, top + sh


def boxes():
    """a box that scrolls (overflow auto, 96 px high, more lines than that)
    on the Falcon in 16 colours, its bar panebar's (the AES's objects: the
    guidelines' 5.1): a click on its track below the slider scrolls it a
    boxful on (the log's "box N scrolled to X,Y"); its down arrow a line;
    the link brought into view in it, clicked where it now is, is followed;
    Back, and its slider dragged to the top scrolls it back; a second box,
    scrolling both ways, its bar across: its right arrow, its track"""
    xvfb = machines.xvfb(DISPLAY)
    page = ("<!DOCTYPE html><title>Boxes</title><style>div{height:96px;overflow:auto;width:300px;"
            "border:1px solid #000}</style><p>Above the box.</p><div>one<br>two<br>three<br>four<br>five<br>"
            "six<br>seven<br>eight<br>nine<br>ten<br>eleven<br>twelve<br>thirteen<br>"
            "<a href=text.htm>Deep link</a></div><p>Below the box.</p>"
            "<div style=white-space:nowrap>A line much longer than the box is wide, which scrolls across "
            "to its far end<br>2<br>3<br>4<br>5<br>6<br>7<br>8</div>")
    try:
        hd = hd_for("boxes", r"C:\BOXES.HTM")
        with open(os.path.join(hd, "BOXES.HTM"), "w") as f:
            f.write(page)
        path = os.path.join(OUT, "boxes.htm")
        with open(path, "w") as f:
            f.write(page)
        r = Run("boxes", "Falcon:16", hd, windowed=True)
        try:
            pb = re.match(r"box bars (\d+) wide, arrows (\d+), across (\d+) high", r.wait(r"box bars ", 300) or "")
            ev = r.wait(r"shown ", 300)
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            if not check("boxes: the page shown, its bars %s" % (pb.group(0) if pb else "?"),
                         m is not None and pb is not None, str(r.events())):
                return
            aw, ah, ahh = int(pb.group(1)), int(pb.group(2)), int(pb.group(3))
            sizes = ("-a", "%d,%d" % (aw, ahh))
            area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
            bar = bar_of(path, area, top, 1, sizes)
            if not check("boxes: the box has a bar as wide as the AES's", bar is not None and bar[2] == aw, str(bar)):
                return
            bx, by, bw, bh, t0, t1, reach = bar
            time.sleep(2)
            r.shot(2)
            # the AES's down arrow: a line on
            r.mouse.click(bx + bw // 2, by + bh - ah // 2)
            ev = r.wait(r"box 1 scrolled to ", 60)
            m = re.match(r"box 1 scrolled to 0,(\d+)", ev or "")
            check("boxes: its down arrow scrolls the box a line", m is not None and 0 < int(m.group(1)) <= 32,
                  str(r.events()[-5:]))
            if m is None:
                return
            sy = int(m.group(1))
            for _ in range(8):		# the track below the slider: a boxful on, to its end
                if sy >= reach:
                    break
                s0, s1 = pb_slider(bar, ah, sy)
                r.mouse.click(bx + bw // 2, (s1 + by + bh - ah) // 2)
                m = re.match(r"box 1 scrolled to 0,(\d+)", r.wait(r"box 1 scrolled to 0,(?!%d$)" % sy, 60) or "")
                if m is None:
                    break
                sy = int(m.group(1))
            check("boxes: clicks on the track below the slider take the box to its end", sy == reach,
                  "%d of %d" % (sy, reach))
            time.sleep(2)
            r.shot(0)
            pt = link_point(path, area, top, "Deep link", sizes + ("-O", "1:0:%d" % sy))
            if check("boxes: the deep link now in the box", pt is not None and by <= pt[1] < by + bh, str(pt)):
                r.mouse.click(*pt)
                ev = r.wait(r"shown ", 120)
                check("boxes: the link in the box clicked is followed", ev is not None and
                      re.match(r"shown file:///C:/text\.htm ", ev, re.I) is not None, str(r.events()[-5:]))
                r.key(UNDO)
                r.wait(r"shown ", 120)
                time.sleep(2)
                s0, s1 = pb_slider(bar, ah, sy)
                r.mouse.drag(bx + bw // 2, (s0 + s1) // 2, bx + bw // 2, by - 20)
                ev = r.wait(r"box 1 scrolled to 0,0$", 60)
                check("boxes: its slider dragged to the top scrolls it back", ev is not None,
                      str(r.events()[-5:]))
                time.sleep(2)
                r.shot(1)
            # the second box scrolls both ways: its bar across, its right
            # arrow a line on, its track beyond the slider to the end; the
            # square where its bars meet (looked at in the screenshot)
            across = bar_of(path, area, top, 2, sizes, axis="x")
            if check("boxes: the second box has a bar across as high as the AES's",
                     across is not None and across[3] == ahh, str(across)):
                bx, by, bw, bh, t0, t1, reach = across
                r.mouse.click(bx + bw - aw // 2, by + bh // 2)
                m = re.match(r"box 2 scrolled to (\d+),0", r.wait(r"box 2 scrolled to ", 60) or "")
                check("boxes: the right arrow scrolls the box across a line", m is not None and
                      0 < int(m.group(1)) <= 32, str(r.events()[-5:]))
                sx = int(m.group(1)) if m else 0
                for _ in range(12):
                    if sx >= reach:
                        break
                    r.mouse.click(bx + bw - aw - 3, by + bh // 2)
                    m = re.match(r"box 2 scrolled to (\d+),", r.wait(r"box 2 scrolled to (?!%d,)" % sx, 60) or "")
                    if m is None:
                        break
                    sx = int(m.group(1))
                check("boxes: the track across takes the box to its far end", sx == reach, "%d of %d" % (sx, reach))
                time.sleep(2)
                r.shot(3)
            r.key(Q, (CTRL,))
            r.wait(r"quit$", 300)
        finally:
            r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def wide():
    """a page wider than the window (a table 1400 px wide) on the Falcon in
    16 colours: Right, then Shift+Right to the end, move it sideways (the
    log's "sideways LEFT of MAX"); a link that was off to the right,
    clicked where it is now, is followed; Left back to the start"""
    xvfb = machines.xvfb(DISPLAY)
    page = ("<!DOCTYPE html><title>Wide</title><table width=1400><tr><td>Left edge</td>"
            "<td align=right><a href=text.htm>Far right link</a></td></tr></table>"
            "<p>A paragraph as wide as the window.</p>")
    try:
        hd = hd_for("wide", r"C:\WIDE.HTM")
        with open(os.path.join(hd, "WIDE.HTM"), "w") as f:
            f.write(page)
        path = os.path.join(OUT, "wide.htm")
        with open(path, "w") as f:
            f.write(page)
        r = Run("wide", "Falcon:16", hd, windowed=True)
        try:
            ev = r.wait(r"shown ", 300)
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            if not check("wide: the page shown", m is not None, str(r.events())):
                return
            area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
            pt = text_point(path, area, top, "A paragraph")
            r.mouse.click(*pt)		# the keyboard to the page
            time.sleep(1)
            r.key(RIGHT)
            ev = r.wait(r"sideways ", 60)
            m = re.match(r"sideways (\d+) of (\d+)", ev or "")
            check("wide: Right moves it sideways", m is not None and int(m.group(1)) > 0 and
                  int(m.group(2)) > 300, str(r.events()[-5:]))
            if m is None:
                return
            for _ in range(8):
                if m is None or m.group(1) == m.group(2):
                    break
                r.key(RIGHT, (SHIFT,))
                m = re.match(r"sideways (\d+) of (\d+)", r.wait(r"sideways ", 60) or "")
            check("wide: Shift+Right to its right end", m is not None and m.group(1) == m.group(2),
                  str(r.events()[-5:]))
            time.sleep(2)
            r.shot(0)
            left = int(m.group(1)) if m else 0
            pt = link_point(path, (area[0] - left, area[1], area[2], area[3]), top, "Far right link")
            ok = pt is not None and area[0] <= pt[0] < area[0] + area[2]
            if check("wide: the far link now in the window", ok, str(pt)):
                r.mouse.click(*pt)
                ev = r.wait(r"shown ", 120)
                check("wide: the far link clicked is followed", ev is not None and
                      re.match(r"shown file:///C:/text\.htm ", ev, re.I) is not None, str(r.events()[-5:]))
                time.sleep(2)
                r.shot(1)
                r.key(Q, (CTRL,))
                r.wait(r"quit$", 300)
        finally:
            r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def bmdrag():
    """about:bookmarks' tiles moved by dragging (the owner, 5 Dec 2026:
    "Drag anywhere"): on the Falcon in 16 colours, a grid of two folders;
    Gamma dragged onto Alpha takes its place (One: Gamma, Alpha, Beta),
    then Beta dragged onto the second folder's heading goes to its end
    (Two: Delta, Beta); BOOKMARK.HTM saved each time. A press without a
    move opens the tile"""
    xvfb = machines.xvfb(DISPLAY)
    marks = ("<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks</H1>\n<DL><p>\n"
             "<DT><H3>One</H3>\n<DL><p>\n"
             "<DT><A HREF=\"file:///C:/TEXT.HTM\">Alpha</A>\n<DT><A HREF=\"file:///C:/TABLES.HTM\">Beta</A>\n"
             "<DT><A HREF=\"file:///C:/GRAD.HTM\">Gamma</A>\n</DL><p>\n"
             "<DT><H3>Two</H3>\n<DL><p>\n<DT><A HREF=\"file:///C:/ALPHA.HTM\">Delta</A>\n</DL><p>\n</DL><p>\n")

    def order(hd):
        d = open(os.path.join(hd, "bookmark.htm"), encoding="utf-8", errors="replace").read()
        return " ".join(h or a for h, a in re.findall(r"<H3>([^<]*)</H3>|<A HREF=\"[^\"]*\">([^<]*)</A>", d))

    def heading(hd, area, top, text):
        p = subprocess.run([os.path.join(ROOT, "build/host/ewrender"), "-f", os.path.join(ROOT, "binary/EWEB.FNT"),
                            "-w", str(area[2]), "-d", "-m", os.path.join(hd, "bookmark.htm"), "about:bookmarks"],
                           capture_output=True, text=True, timeout=60)
        for line in p.stdout.splitlines():
            m = re.match(r'text (\d+),(\d+) .* "(.*)"$', line)
            if m and m.group(3) == text:
                return area[0] + int(m.group(1)) + 4, area[1] + int(m.group(2)) - top - 4
        return None

    try:
        hd = hd_for("bmdrag", "about:bookmarks")
        with open(os.path.join(hd, "bookmark.htm"), "w") as f:
            f.write(marks)
        r = Run("bmdrag", "Falcon:16", hd, windowed=True)
        try:
            ev = r.wait(r"shown about:bookmarks ", 300)
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
            if not check("bmdrag: the grid shown", m is not None and "EWEBBM.OVL is missing" not in str(r.events()),
                         str(r.events())):
                return
            area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
            bm = ("-m", os.path.join(hd, "bookmark.htm"))
            a, g = link_point("about:bookmarks", area, top, "Alpha", bm), link_point("about:bookmarks", area, top,
                                                                                    "Gamma", bm)
            if not check("bmdrag: the tiles found", a is not None and g is not None, str((a, g))):
                return
            time.sleep(2)
            r.shot(0)
            r.mouse.drag(g[0], g[1] - 30, a[0], a[1] - 30)	# (by the icon, above the title)
            ev = r.wait(r"shown about:bookmarks ", 60)
            time.sleep(1)
            check("bmdrag: a tile dropped on another takes its place", ev is not None and
                  order(hd) == "One Gamma Alpha Beta Two Delta", order(hd))
            r.shot(1)
            m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "") or m
            top = int(m.group(5))
            b, two = link_point("about:bookmarks", area, top, "Beta", bm), heading(hd, area, top, "Two")
            if check("bmdrag: Beta and the second folder found", b is not None and two is not None, str((b, two))):
                r.mouse.drag(b[0], b[1] - 30, two[0], two[1])
                ev = r.wait(r"shown about:bookmarks ", 60)
                time.sleep(1)
                check("bmdrag: a tile dropped on a folder goes to its end", ev is not None and
                      order(hd) == "One Gamma Alpha Two Delta Beta", order(hd))
                r.shot(2)
            a = link_point("about:bookmarks", area, top, "Alpha", bm)
            if a is not None:
                r.mouse.click(*a)
                ev = r.wait(r"shown ", 120)
                check("bmdrag: a press without a move opens the tile", ev is not None and
                      re.match(r"shown file:///C:/text\.htm ", ev, re.I) is not None, str(r.events()[-5:]))
            r.key(Q, (CTRL,))
            r.wait(r"quit$", 300)
        finally:
            r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def playtos():
    """a page's audio to EPlay on a single-tasking AES (ui/play.c; the
    owner, 7 Dec 2026: on plain TOS EWeb and EPlay can't run together):
    on the Falcon's TOS 4.04, C:\\PLAY.HTM's two links to audio files on
    the disk, "Play in EPlay" pressed: EWeb ends and EPlay is started in
    its place with C:\\EWEB.M3U, which lists both (EPlay's stand-in,
    tests/hatari/backtrip/eplay.c: EPlay itself isn't run beside EWeb, the
    guidelines' 1.2), and --back= with EWeb's path; the stand-in starts it
    again with --resume (4.6, EPlay 1.72), and EWeb opens the page it was
    on, at its place; without EPLAY.PRG, EWeb says so and stays"""
    xvfb = machines.xvfb(DISPLAY)
    stand = os.path.join(OUT, "stand")
    subprocess.run(["make", "-s", "-C", os.path.join(HERE, "backtrip"), "B=" + stand], check=True, capture_output=True)
    page = ("<!doctype html><title>tracks</title><body><h1>Two tracks</h1>"
            "<p><a href=\"MUSIC/ONE.MP3\">One</a></p><p><a href=\"MUSIC/TWO.MP3\">Two</a></p>")
    try:
        for eplay in (True, False):
            name = "playtos" if eplay else "playtos-none"
            hd = hd_for(name, "file:///C:/PLAY.HTM")
            with open(os.path.join(hd, "PLAY.HTM"), "w") as f:
                f.write(page)
            os.makedirs(os.path.join(hd, "MUSIC"))
            for t in ("ONE.MP3", "TWO.MP3"):
                open(os.path.join(hd, "MUSIC", t), "wb").write(b"\xff\xfb" + bytes(400))
            if eplay:
                shutil.copy(os.path.join(stand, "EPLAY.PRG"), os.path.join(hd, "EPLAY.PRG"))
            r = Run(name, "Falcon:16", hd, windowed=True)
            try:
                ev = r.wait(r"shown file:///C:/PLAY\.HTM ", 300)
                m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
                if not check("%s: the page shown" % name, m is not None and " links 3 " in ev, str(ev)):
                    continue
                area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
                time.sleep(2)
                p = link_point("file://" + os.path.join(hd, "PLAY.HTM"), area, top, "Play in EPlay")
                if not check("%s: Play in EPlay found" % name, p is not None, str(p)):
                    continue
                r.mouse.click(*p)
                if eplay:
                    for _ in range(120):
                        time.sleep(0.5)
                        if "EPLAY list" in open(r.log, errors="replace").read():
                            break
                    time.sleep(1)
                    log = [l.strip() for l in open(r.log, errors="replace")]
                    check("playtos: the page's two tracks written for EPlay",
                          any(l.endswith("play: 2 tracks to EPlay") for l in log), str(r.events()[-5:]))
                    check("playtos: EWeb ends for EPlay", any(l.endswith("play: EWeb ends for EPlay") for l in log) and
                          any(re.match(r"EWEB .*quit$", l) for l in log), str(r.events()[-5:]))
                    started = [l for l in log if l.startswith("EPLAY started ")]
                    check("playtos: EPlay started with EWeb's track list",
                          bool(started) and started[0].split(" --back=")[0].upper().endswith("C:\\EWEB.M3U"), str(started))
                    check("playtos: the list there, #EXTM3U first", "EPLAY list #EXTM3U" in log,
                          str([l for l in log if l.startswith("EPLAY")]))
                    m3u = open(os.path.join(hd, "eweb.m3u"), errors="replace").read()
                    check("playtos: both files in it", "ONE.MP3" in m3u.upper() and "TWO.MP3" in m3u.upper(), m3u)
                    # the round trip (4.6): EWeb's path to EPlay, EWeb
                    # started again with --resume, back at the page
                    back = [l for l in log if l.startswith("EPLAY back ")]
                    check("playtos: --back= with EWeb's own path, in capitals",
                          bool(back) and back[0].endswith("C:\\EWEB.PRG"), str(back))
                    ev = r.wait(r"resume file:///C:/PLAY\.HTM top \d+$", 300)
                    check("playtos: started again with --resume, the page it was on asked for", ev is not None,
                          str(r.events()[-5:]))
                    ev = r.wait(r"shown file:///C:/PLAY\.HTM .* top \d+ ms", 300)
                    check("playtos: back at the page", ev is not None, str(r.events()[-5:]))
                    r.shot(0)
                    time.sleep(2)
                    r.key(Q, (CTRL,))
                    r.wait(r"quit$", 120)
                    inf = open(os.path.join(hd, "eweb.inf"), errors="replace").read()
                    check("playtos: the page and its place kept in EWEB.INF for the way back",
                          re.search(r"^RESUME=\d+ file:///C:/PLAY\.HTM\r?$", inf, re.M) is not None,
                          str([l for l in inf.splitlines() if "RESUME" in l]))
                else:
                    ev = r.wait(r"play: no EPlay$", 60)
                    check("playtos-none: no EPLAY.PRG: EWeb says so", ev is not None, str(r.events()[-5:]))
                    r.shot(0)
                    r.key(RETURN)
                    time.sleep(2)
                    r.key(Q, (CTRL,))
                    check("playtos-none: EWeb stays, then quits", r.wait(r"quit$", 120) is not None,
                          str(r.events()[-5:]))
            finally:
                r.end()
        # a YouTube page's Play in EVideo (the owner, 10 Dec 2026; ui/play.c's
        # play_video): the link as yt_page makes it, on a page on the disk;
        # EWeb ends and EVideo's stand-in is started in its place with
        # --back= and EWeb's path first, then the video's address (EVideo
        # 0.10), and starts EWeb again with --resume; without EVIDEO.PRG
        # EWeb says so (the owner's words) and stays
        vpage = ("<!doctype html><title>a video</title><body><h1>A video</h1>"
                 "<p><a href=\"about:evideo?v=AERAsample1\">Play in EVideo</a><br>EVideo plays it on this "
                 "Atari, through the Gateway's video service.</p>")
        for ev_on in (True, False):
            name = "playvideo" if ev_on else "playvideo-none"
            hd = hd_for(name, "file:///C:/VIDEO.HTM")
            with open(os.path.join(hd, "VIDEO.HTM"), "w") as f:
                f.write(vpage)
            if ev_on:
                shutil.copy(os.path.join(stand, "EVIDEO.PRG"), os.path.join(hd, "EVIDEO.PRG"))
            r = Run(name, "Falcon:16", hd, windowed=True)
            try:
                ev = r.wait(r"shown file:///C:/VIDEO\.HTM ", 300)
                m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
                if not check("%s: the page shown" % name, m is not None, str(ev)):
                    continue
                area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
                time.sleep(2)
                p = link_point("file://" + os.path.join(hd, "VIDEO.HTM"), area, top, "Play in EVideo")
                if not check("%s: Play in EVideo found" % name, p is not None, str(p)):
                    continue
                r.mouse.click(*p)
                if ev_on:
                    for _ in range(120):
                        time.sleep(0.5)
                        if "EVIDEO video" in open(r.log, errors="replace").read():
                            break
                    time.sleep(1)
                    log = [l.strip() for l in open(r.log, errors="replace")]
                    check("playvideo: EWeb ends for EVideo", any(l.endswith("play: EWeb ends for EVideo") for l in log) and
                          any(re.match(r"EWEB .*quit$", l) for l in log), str(r.events()[-5:]))
                    started = [l for l in log if l.startswith("EVIDEO started ")]
                    check("playvideo: EVideo started with --back= first, then the video's address",
                          bool(started) and re.match(r"EVIDEO started --back=\S+ https://www\.youtube\.com/watch\?v="
                                                     r"AERAsample1$", started[0]) is not None, str(started))
                    back = [l for l in log if l.startswith("EVIDEO back ")]
                    check("playvideo: --back= with EWeb's own path, in capitals",
                          bool(back) and back[0].endswith("C:\\EWEB.PRG"), str(back))
                    ev = r.wait(r"resume file:///C:/VIDEO\.HTM top \d+$", 300)
                    check("playvideo: started again with --resume, the page it was on asked for", ev is not None,
                          str(r.events()[-5:]))
                    ev = r.wait(r"shown file:///C:/VIDEO\.HTM .* top \d+ ms", 300)
                    check("playvideo: back at the page", ev is not None, str(r.events()[-5:]))
                    r.shot(0)
                    time.sleep(2)
                    r.key(Q, (CTRL,))
                    r.wait(r"quit$", 120)
                else:
                    ev = r.wait(r"play: no EVideo$", 60)
                    check("playvideo-none: no EVIDEO.PRG: EWeb says so", ev is not None, str(r.events()[-5:]))
                    r.shot(0)
                    r.key(RETURN)
                    time.sleep(2)
                    r.key(Q, (CTRL,))
                    check("playvideo-none: EWeb stays, then quits", r.wait(r"quit$", 120) is not None,
                          str(r.events()[-5:]))
            finally:
                r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def press():
    """a press in a snapshot from the Gateway's browser (DESIGN.md, Presses in a
    snapshot; the owner, 7 Dec 2026: atari-forum.com's Quick links): EWEB.PRG
    on the Falcon in 256 colours through the Gateway with View > Through
    the Gateway's browser on, a stand-in for webgate (tests/browse/press.py's)
    whose page has Quick links marked; a click on them is POSTed to
    http://webgate/press, and the menu it sends back put into the page,
    drawn, with no page loaded again"""
    import importlib.util
    import threading
    from http.server import ThreadingHTTPServer
    spec = importlib.util.spec_from_file_location("pressgate", os.path.join(ROOT, "tests/browse/press.py"))
    pg = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pg)
    port = GATE + 40
    srv = ThreadingHTTPServer(("127.0.0.1", port), pg.Gate)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    xvfb = machines.xvfb(DISPLAY)
    forum = "http://site.test/forum"
    inf = "FALCON=0\r\nGATE=127.0.0.1\r\nGATEPORT=%d\r\nPENS=0\r\nSNAPSHOT=1\r\n" % port
    hd = hd_for("press", forum, inf)
    r = Run("press", "Falcon:256", hd, windowed=True, network=True)
    try:
        ev = r.wait(r"shown http://site\.test/forum ", 600)
        m = re.search(r"area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev or "")
        if not check("press: the snapshot shown", m is not None, str(ev)):
            return
        area, top = tuple(int(m.group(i)) for i in range(1, 5)), int(m.group(5))
        time.sleep(2)
        r.shot(0)
        p = link_point(forum, area, top, "Quick links", ("-W", "127.0.0.1:%d" % port, "-R"))
        if not check("press: Quick links found", p is not None, str(p)):
            return
        del pg.asked[:]
        r.mouse.click(*p)
        done = r.wait(r"scripted http://site\.test/forum ", 120)
        time.sleep(2)
        r.shot(1)
        evs = r.events()
        check("press: pressed in the Gateway's browser, the menu put in and drawn, no page loaded",
              done is not None and any(e.startswith("press 1: 200 application/x-gateway-changes") for e in evs) and
              "POST /press page=abc123&el=1" in pg.asked and not any(a.startswith("GET") for a in pg.asked) and
              not os.path.exists(os.path.join(hd, "crash.log")), "\n".join(evs[-12:]) + "\nasked: %r" % pg.asked)
        check("press: the status line at rest after it", bar(r) in ("", None) or "Pressing" not in bar(r), str(bar(r)))
        r.key(Q, (CTRL,))
        check("press: quits", r.wait(r"quit$", 120) is not None, "\n".join(r.events()[-5:]))
    finally:
        r.end()
        srv.shutdown()
        if xvfb is not None:
            xvfb.terminate()


def bar(r):
    """what the status bar says now: win_status() logs each change ("status ...")"""
    said = [e for e in r.events() if e == "status" or e.startswith("status ")]
    return said[-1][7:] if said else None


LOOP_NOTE = "This page sends EWeb on at once again and again: it stays here."


def refresh():
    """a refresh (<meta http-equiv=refresh>) on the Falcon, from the disk:
    the idle loop's timer, the status line, Esc, the loop stopped"""
    hd = hd_for("refresh", r"C:\TABLES.HTM")
    pages = {"REFRESH.HTM": "<meta http-equiv=refresh content='20; url=TEXT.HTM'><p>On to the text in 20 s.",
             "STAY.HTM": "<meta http-equiv=refresh content='600; url=TABLES.HTM'><p>Esc keeps this page."
                         "<p><img src=PHOTO.JPG width=120 height=80 alt=photo> <img src=LOGO.PNG alt=logo>",
             # (a picture this group shows nowhere else: not yet decoded)
             "LOOP.HTM": "<meta http-equiv=refresh content=0><p>Again and again. <img src=PROG.JPG width=80 alt=p>",
             # two that send each other on at once; the one it stops on has
             # pictures shown nowhere else in the group, which come after
             # the message
             "ONE.HTM": "<meta http-equiv=refresh content='0; url=TWO.HTM'><p>One. <img src=BIG.PNG width=200 alt=big>",
             "TWO.HTM": "<meta http-equiv=refresh content='0; url=ONE.HTM'><p>Two. <img src=ANIM.GIF alt=gif>"
                        " <img src=COUNTER.PNG width=40 height=40 alt=counter>"}
    for name, body in pages.items():
        with open(os.path.join(hd, name), "w") as f:
            f.write("<!DOCTYPE html><title>%s</title>%s" % (name[:-4].title(), body))
    r = Run("refresh", "Falcon:16", hd)
    try:
        ev = r.wait(r"shown ", 600)
        if not check("refresh: the start page", ev is not None and ev.startswith("shown file:///C:/TABLES.HTM "),
                     str(r.events())):
            return
        r.key(L, (CTRL,))
        r.type("file:///C:/REFRESH.HTM")
        mark = len(r.events())
        r.key(RETURN)
        ev = r.wait(r"shown ", 300)
        t0 = time.time()
        time.sleep(0.5)
        r.shot(0)
        said = [e for e in r.events()[mark:] if e.startswith("status ")]
        check("refresh: a page that goes on, said on the status line", ev is not None and
              ev.startswith("shown file:///C:/REFRESH.HTM ") and
              "status Going on to TEXT.HTM in 20 s: Esc stays here." in said and
              re.match(r"Going on to TEXT\.HTM in (20|1?\d) s: Esc stays here\.$", bar(r) or "") is not None,
              "\n".join(r.events()[mark:]))
        went = r.wait(r"refresh ", 120)
        span = time.time() - t0     # the emulated 20 s, in real seconds (fast-forward)
        ev = r.wait(r"shown ", 300)
        r.shot(1)
        check("refresh: on to the page it names when its time is up", went == "refresh 20 file:///C:/TEXT.HTM" and
              ev is not None and ev.startswith("shown file:///C:/TEXT.HTM "), str(r.events()))
        r.key(UNDO)
        ev = r.wait(r"shown ", 300)
        check("refresh: in the page's place (Undo goes to the one before)", ev is not None and
              ev.startswith("shown file:///C:/TABLES.HTM "), str(r.events()))
        r.key(L, (CTRL,))
        r.type("file:///C:/STAY.HTM")
        r.key(RETURN)
        ev = r.wait(r"shown ", 300)
        mark = r.seen
        # its pictures' lines on the status bar, then the refresh again
        pics = r.wait(r"pictures file:///C:/STAY\.HTM ", 300)
        time.sleep(1)
        r.shot(5)
        check("refresh: said again once the pictures are in", pics is not None and
              any(e.startswith("status Pictures: ") for e in r.events()[mark:]) and
              bar(r) == "Going on to TABLES.HTM in 10 min: Esc stays here.", "\n".join(r.events()[mark:]))
        r.key(ESC)
        stopped = r.wait(r"refresh stopped$", 30)
        time.sleep(4)
        r.shot(2)
        check("refresh: Esc keeps the page", ev is not None and ev.startswith("shown file:///C:/STAY.HTM ") and
              stopped is not None and not any(e.startswith("refresh ") for e in r.events()[r.seen:]) and
              bar(r) == "Staying on this page.", str(r.events()[-10:]))
        # while the address field has the keyboard it waits (what is typed
        # there would go); Tab gives the keyboard back, and it goes on
        r.key(L, (CTRL,))
        r.type("file:///C:/REFRESH.HTM")
        r.key(RETURN)
        ev = r.wait(r"shown ", 300)
        r.key(L, (CTRL,))
        time.sleep(max(2 * span, 4))
        held = not any(e.startswith("refresh ") for e in r.events()[r.seen:])
        r.shot(4)
        r.key(TAB)
        went = r.wait(r"refresh ", 120)
        after = r.wait(r"shown ", 300)
        check("refresh: it waits while the address field has the keyboard (%.1f s)" % span,
              ev is not None and ev.startswith("shown file:///C:/REFRESH.HTM ") and held and
              went == "refresh 20 file:///C:/TEXT.HTM" and after is not None and
              after.startswith("shown file:///C:/TEXT.HTM "), str(r.events()))
        # itself at once: each time once its picture is in (read again,
        # the same: not decoded again), stopped after five, and said so
        # on the status line once its picture is in the last time
        r.key(L, (CTRL,))
        r.type("file:///C:/LOOP.HTM")
        r.key(RETURN)
        note = r.wait(r"note ", 600)
        pics = r.wait(r"pictures file:///C:/LOOP\.HTM ", 300)
        time.sleep(1)
        r.shot(3)
        evs = r.events()
        start = max(i for i, e in enumerate(evs) if e.startswith("shown file:///C:/TEXT.HTM "))
        shown = [e for e in evs[start:] if e.startswith("shown file:///C:/LOOP.HTM ")]
        went = [e for e in evs[start:] if e.startswith("refresh 0 file:///C:/LOOP.HTM")]
        first = [e.split()[0] for e in evs[start:] if e.startswith(("pictures file:///C:/LOOP.HTM ", "refresh 0 "))]
        prog = [e.split()[2] for e in evs[start:] if e.startswith("picture file:///C:/PROG.JPG ")]
        check("refresh: a page that refreshes itself at once stops after 5", len(shown) == 6 and len(went) == 5 and
              note == "note " + LOOP_NOTE and pics is not None and bar(r) == LOOP_NOTE, "\n".join(evs[start:]))
        check("refresh: itself again once its picture is in, read again (not decoded again)",
              first[:2] == ["pictures", "refresh"] and prog.count("unchanged") == 5 and
              prog.count("decoded") + prog.count("from") == 1, "\n".join(evs[start:]))
        # two that send each other on at once: stopped after five, and the
        # status line says so after the pictures of the one it stops on
        r.key(L, (CTRL,))
        r.type("file:///C:/ONE.HTM")
        r.key(RETURN)
        note = r.wait(r"note ", 600)
        mark = r.seen
        pics = r.wait(r"pictures file:///C:/TWO\.HTM ", 300)
        time.sleep(2)
        r.shot(6)
        evs = r.events()
        start = max(i for i, e in enumerate(evs) if e.startswith("shown file:///C:/LOOP.HTM "))
        went = [e for e in evs[start:] if e.startswith("refresh 0 ")]
        check("refresh: two that send each other on stop after 5, said once the pictures are in",
              len(went) == 5 and note == "note " + LOOP_NOTE and pics is not None and
              any(e.startswith("status Pictures: ") for e in evs[mark:]) and bar(r) == LOOP_NOTE,
              "\n".join(evs[start:]))
        r.key(Q, (CTRL,))
        check("refresh: ^Q quits", r.wait(r"quit$", 60) is not None, str(r.events()))
    finally:
        r.end()


def details():
    """a details' summary clicked: it opens where it is (the page laid out
    again, taller, the window's place kept), and closes again"""
    xvfb = machines.xvfb(DISPLAY)
    page = os.path.join(ROOT, "tests/layout/details.html")
    try:
        for name, spec, prg in (("details", "Falcon:16", "EWEB.PRG"), ("detailsst", "ST:mono", "EWEBST.PRG")):
            hd = hd_for(name, r"C:\DETAILS.HTM")
            shutil.copy(page, os.path.join(hd, "DETAILS.HTM"))
            r = Run(name, spec, hd, windowed=True, prg=prg)
            try:
                ev = r.wait(r"shown ", 300)
                check("details: %s shows the page" % name,
                      ev is not None and ev.startswith("shown file:///C:/DETAILS.HTM "), str(r.events()))
                if ev is None:
                    continue
                time.sleep(2)
                r.shot(0)
                m = re.search(r"height (\d+) .*area (\d+) (\d+) (\d+) (\d+) top (\d+)", ev)
                h0, area, top = int(m.group(1)), tuple(int(m.group(i)) for i in range(2, 6)), int(m.group(6))
                pt = text_point(page, area, top, "Closed: only")
                if not check("details: %s, the summary found" % name, pt is not None):
                    continue
                r.mouse.click(*pt)
                ev = r.wait(r"details ", 120)
                m = re.match(r"details (\w+) height (\d+) top (\d+) ms (\d+)", ev or "")
                check("details: %s, a summary clicked opens it (%s ms)" % (name, m.group(4) if m else "?"),
                      m is not None and m.group(1) == "opened" and int(m.group(2)) > h0 and int(m.group(3)) == top,
                      str(r.events()[-5:]))
                time.sleep(2)
                r.shot(1)
                r.mouse.click(*pt)
                ev = r.wait(r"details ", 120)
                m = re.match(r"details (\w+) height (\d+) top (\d+) ms (\d+)", ev or "")
                check("details: %s, clicked again it closes (%s ms)" % (name, m.group(4) if m else "?"),
                      m is not None and m.group(1) == "closed" and int(m.group(2)) == h0, str(r.events()[-5:]))
                time.sleep(2)
                r.shot(2)
                # an address whose #fragment is in a closed details: it
                # opens, and the window is there
                r.key(L, (CTRL,))
                r.type("c:/details.htm#nosump")
                r.key(RETURN)
                ev = r.wait(r"shown ", 120)
                m = re.search(r"height (\d+) .*top (\d+)", ev or "")
                check("details: %s, a #fragment in a closed details: opened, the window there" % name,
                      ev is not None and re.match(r"shown file:///c:/details\.htm#nosump ", ev, re.I) and
                      m is not None and int(m.group(1)) > h0 and int(m.group(2)) > 0, str(r.events()[-5:]))
                if ev is None or m is None:
                    continue
                time.sleep(2)
                r.shot(3)
                # a summary further down clicked: the window stays where
                # it was (not at the page's top)
                h1, top = int(m.group(1)), int(m.group(2))
                pt = text_point(page + "#nosump", area, top, "A summary that isn")
                if not check("details: %s, a summary further down found in the window" % name,
                             pt is not None and area[1] < pt[1] < area[1] + area[3], str(pt)):
                    continue
                r.mouse.click(*pt)
                ev = r.wait(r"details ", 120)
                m = re.match(r"details (\w+) height (\d+) top (\d+) ms (\d+)", ev or "")
                check("details: %s, scrolled down, a summary clicked opens it where the window was" % name,
                      m is not None and m.group(1) == "opened" and int(m.group(2)) > h1 and int(m.group(3)) == top,
                      str(r.events()[-5:]))
                time.sleep(2)
                r.shot(4)
                # a place on the same page in another closed details: it
                # opens, the page laid out again, the window there
                r.key(L, (CTRL,))
                r.type("c:/details.htm#c1p")
                r.key(RETURN)
                ev = r.wait(r"same ", 120)
                m = re.search(r"top (\d+) opened height (\d+)", ev or "")
                check("details: %s, a #fragment on the page in a closed details: opened, the window there" % name,
                      m is not None and 0 < int(m.group(1)) < top, str(r.events()[-5:]))
                time.sleep(2)
                r.shot(5)
                r.key(Q, (CTRL,))
                check("details: %s quits" % name, r.wait(r"quit$", 120) is not None, str(r.events()[-5:]))
            finally:
                r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def translate():
    """View > Translate on, Direct (src/browse/xlate.c): EWEB.PRG on the
    Falcon in 256 colours shows a page from its disk as it is, then has it
    translated by a stand-in for the Gateway's translategate
    (tests/browse/fakexl.py): the screen's text in the first piece, every
    piece back, the page laid out again, and it quits"""
    work = os.path.join(OUT, "xlate")
    os.makedirs(work, exist_ok=True)
    log = os.path.join(work, "requests")
    if os.path.exists(log):
        os.remove(log)
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/browse/fakexl.py"), str(XLATE), log],
                           stdout=subprocess.PIPE, text=True)
    if srv.stdout.readline().strip() != "ready":
        return check("translate: the stand-in translategate", False)
    name = "translate"
    try:
        inf = "TRANSLATE=1\r\nGATE=127.0.0.1\r\nTRANSLATEPORT=%d\r\n" % XLATE
        hd = hd_for(name, r"C:\XLATE.HTM", inf)
        shutil.copy(os.path.join(ROOT, "tests/browse/xlate.html"), os.path.join(hd, "XLATE.HTM"))
        r = Run(name, "Falcon:256", hd, network=True)
        try:
            start = r.wait(r"translate start ", 300)
            done = r.wait(r"translated \d+ of ", 600)
            time.sleep(2)
            r.shot(0)
            reqs = open(log).read().splitlines() if os.path.exists(log) else []
            evs = r.events()
            relaid = [e for e in evs if e.startswith("translated relaid ")]
            m = re.match(r"translated (\d+) of (\d+) from (\S+)", done or "")
            check("translate: the page translated, the screen's text first, laid out again",
                  start == "translate start 1" and m is not None and m.group(1) == m.group(2) and
                  m.group(3) == "de" and len(reqs) >= 2 and reqs[0].split(" ", 2)[2] == "The test page" and
                  len(relaid) >= 2 and not os.path.exists(os.path.join(hd, "crash.log")),
                  "\n".join(evs[-25:]) + "\n" + "\n".join(reqs))
            r.key(Q, (CTRL,))
            quit = r.wait(r"quit$", 300)
            inf = os.path.join(hd, "eweb.inf")
            inf = open(inf, errors="replace").read() if os.path.exists(inf) else ""
            check("translate: quits, TRANSLATE=1 kept", quit is not None and
                  re.search(r"^TRANSLATE=1\r?$", inf, re.M) is not None, "\n".join(r.events()[-10:]))
        finally:
            r.end()
        translate_settings(log)
        translate_words(log)
        translate_gateway()
    finally:
        srv.terminate()
        srv.wait(10)



def translate_words(log):
    """Translate... on the words chosen (ui/xlwords.c; the owner, 13 Dec
    2026, as EMail's): with View > Translate off, the page's text chosen
    (^A), the page's right-click menu has Translate... at its end; it sends
    the words to the stand-in translategate as one request and shows its
    answer in a box (Return closes it), the page as it was"""
    if not (shutil.which("Xvfb") and shutil.which("xdotool")):
        return skip("translate: words need Xvfb and xdotool")
    xvfb = machines.xvfb(DISPLAY)
    name = "translatewords"
    inf = "TRANSLATE=0\r\nGATE=127.0.0.1\r\nTRANSLATEPORT=%d\r\nTRANSLATETO=de\r\n" % XLATE
    hd = hd_for(name, r"C:\XLATE.HTM", inf)
    shutil.copy(os.path.join(ROOT, "tests/browse/xlate.html"), os.path.join(hd, "XLATE.HTM"))
    r = Run(name, "Falcon:256", hd, windowed=True, network=True)
    try:
        r.wait(r"shown ", 300)
        time.sleep(3)
        if os.path.exists(log):
            os.remove(log)
        r.key(A, (CTRL,))
        time.sleep(1)
        r.mouse.click(320, 300, button="3")
        time.sleep(1)
        r.shot(0)
        r.key(UP)	# (the menu's last item)
        r.key(RETURN)
        asked = r.wait(r"translate words asked", 30)
        done = r.wait(r"translated words ", 120)
        time.sleep(2)
        r.shot(1)
        # (the log's line a request, its first paragraph's own lines after)
        reqs = re.findall(r"^\d+ \d+ .*", open(log).read(), re.M) if os.path.exists(log) else []
        r.key(RETURN)
        time.sleep(2)
        r.shot(2)
        check("translate: Translate... on the words chosen, Translate off: its pieces sent, the answer in a box",
              asked is not None and done == "translated words 1" and 1 <= len(reqs) <= 3 and
              sum(int(q.split(" ", 1)[0]) for q in reqs) <= 4096 and
              "First heading" in reqs[0] and
              not any(e.startswith("translate start") for e in r.events()),
              "%s %s\n%s\n%s" % (asked, done, "\n".join(reqs), "\n".join(r.events()[-12:])))
        r.key(Q, (CTRL,))
        check("translate: words: quits", r.wait(r"quit$", 300) is not None, "\n".join(r.events()[-6:]))
    finally:
        r.end()
        xvfb.terminate()

def translate_settings(log):
    """Settings > Translate (EWEB.PRG, in a window on TOS 4.04): the page,
    Translate into asking the Gateway's installed languages (the stand-in's)
    and Hebrew chosen from its popup, Languages... opened (common's dialog,
    the stand-in's list) and cancelled with Esc: nothing sent; OK keeps
    TRANSLATETO=he"""
    if not (shutil.which("Xvfb") and shutil.which("xdotool")):
        return skip("translate: Settings needs Xvfb and xdotool")
    xvfb = machines.xvfb(DISPLAY)
    name = "translateset"
    try:
        hd = hd_for(name, r"C:\TEXT.HTM", "GATE=127.0.0.1\r\nTRANSLATEPORT=%d\r\n" % XLATE)
        r = Run(name, "Falcon:16", hd, windowed=True, network=True)
        try:
            r.wait(r"shown ", 300)
            time.sleep(3)
            if os.path.exists(log):
                os.remove(log)
            r.key(COMMA, (CTRL,))
            at = r.wait(r"dialog at ", 120)
            dx, dy = (int(v) for v in at.split()[2:4])
            time.sleep(2)
            # the fifth page's name in the list, after General, Look,
            # Gateway and Scripts (8x16 characters: column 3, line 10, four
            # gaps of 8 above it)
            r.mouse.click(dx + 4 * 8, dy + 10 * 16 + 4 * 8 + 8)
            time.sleep(2)
            r.shot(0)
            # Translate into: the button at column 31, the page's third row
            # (line 4: a page starts at row 2, no heading since 3 Dec 2026;
            # two gaps of 6 and 2)
            r.mouse.click(dx + 34 * 8, dy + 4 * 16 + 14 + 8)
            time.sleep(4)
            r.shot(1)
            # the pop-up over it (5.7), the chosen row on the button (none
            # chosen: the first, English); its second row, Hebrew, a row of
            # 18 pixels lower
            r.mouse.click(dx + 34 * 8, dy + 4 * 16 + 14 + 18 + 8)
            chosen = r.wait(r"translate into ", 60)
            time.sleep(2)
            # Languages...: two rows down; Esc closes it, nothing sent
            r.mouse.click(dx + 34 * 8, dy + 6 * 16 + 14 + 12 + 8)
            time.sleep(5)
            r.shot(2)
            r.key(ESC)
            langs = r.wait(r"languages ", 60)
            time.sleep(2)
            r.key(RETURN)
            ok = r.wait(r"settings ", 60)
            time.sleep(2)
            reqs = open(log).read().splitlines() if os.path.exists(log) else []
            r.key(Q, (CTRL,))
            r.wait(r"quit$", 120)
            inf = os.path.join(hd, "eweb.inf")
            inf = open(inf, errors="replace").read() if os.path.exists(inf) else ""
            check("translate: Settings > Translate into asks the Gateway's languages, Hebrew chosen",
                  chosen == "translate into he" and "GET /languages" in reqs, "\n".join(r.events()[-12:]) +
                  "\n" + "\n".join(reqs))
            check("translate: Languages... opened with the Gateway's list, Esc sends nothing",
                  langs == "languages 0 job 0" and "GET /languages?all=1" in reqs and
                  not any(q.startswith("POST") for q in reqs), "\n".join(r.events()[-12:]) + "\n" + "\n".join(reqs))
            check("translate: OK keeps TRANSLATETO=he", ok == "settings changed" and
                  re.search(r"^TRANSLATETO=he\r?$", inf, re.M) is not None, repr(inf[-400:]))
        finally:
            r.end()
    finally:
        if xvfb is not None:
            xvfb.terminate()


def translate_gateway():
    """Translate on through the Gateway (FALCON=0): webgate from EWeb's
    gateway/ copy asked with X-Gateway-Translate (it says it takes it),
    translating with the stand-in on translategate's local socket: the
    page comes translated, nothing more is asked Direct"""
    webgate = os.environ.get("WEBGATE") or os.path.join(ROOT, "gateway", "webgate.py")
    if "X-Gateway-Translate" not in open(webgate).read():
        return skip("translate: %s has no X-Gateway-Translate" % webgate)
    work = os.path.join(OUT, "xlgate")
    site = os.path.join(work, "site")
    os.makedirs(site, exist_ok=True)
    shutil.copy(os.path.join(ROOT, "tests/browse/xlate.html"), os.path.join(site, "x.html"))
    log, sock = os.path.join(work, "requests"), os.path.join(work, "xl.sock")
    for f in (log, sock):
        if os.path.exists(f):
            os.remove(f)
    xsrv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/browse/fakexl.py"), sock, log],
                            stdout=subprocess.PIPE, text=True)
    xsrv.stdout.readline()
    hsrv = subprocess.Popen([sys.executable, "-m", "http.server", str(HTTP), "--bind", "127.0.0.1",
                             "--directory", site], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    env = {k: v for k, v in os.environ.items() if k.lower() not in ("https_proxy", "http_proxy")}
    gate = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests/browse/xlgate.py"), sock, webgate,
                             "--port", str(GATE), "--bind", "127.0.0.1", "--allow-local"], env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    name = "translategw"
    try:
        time.sleep(2)
        inf = "TRANSLATE=1\r\nFALCON=0\r\nGATE=127.0.0.1\r\nGATEPORT=%d\r\nTRANSLATEPORT=%d\r\n" % (GATE, XLATE)
        hd = hd_for(name, "http://127.0.0.1:%d/x.html" % HTTP, inf)
        r = Run(name, "Falcon:256", hd, network=True)
        try:
            ev = r.wait(r"translated on the Gateway ", 600)
            time.sleep(3)
            r.shot(0)
            reqs = open(log).read().splitlines() if os.path.exists(log) else []
            evs = r.events()
            check("translate: through the Gateway, webgate translates the page, nothing asked Direct",
                  ev == "translated on the Gateway 1" and reqs and reqs[0].split(" ", 2)[2] == "The test page" and
                  not any(e.startswith("translate start") for e in evs) and
                  not os.path.exists(os.path.join(hd, "crash.log")), "\n".join(evs[-15:]) + "\n" + "\n".join(reqs))
            r.key(Q, (CTRL,))
            check("translate: through the Gateway, quits", r.wait(r"quit$", 300) is not None, str(r.events()[-4:]))
        finally:
            r.end()
    finally:
        for p in (gate, hsrv, xsrv):
            p.terminate()
            p.wait(10)


os.makedirs(OUT, exist_ok=True)
if not os.path.exists(os.path.join(ROOT, "binary/EWEB.PRG")):
    sys.exit("gui_test: make binary/EWEB.PRG binary/EWEB.FNT build/host/ewrender first")
def library():
    """Save to Library (EWEBLIB.OVL; common's libsave): with the Gateway's
    Library (eftpgate --library, the gateway/ copy) on the Falcon, File >
    Save page as: the drive pop-up has the Library, Save stores the page in
    it byte for byte, cache\\SAVE.TMP is gone, and a second dialog finds the
    Library again (the overlay given back each time); with the Gateway gone
    the dialog still opens and the page saves to the disk as before"""
    if not os.path.exists(os.path.join(ROOT, "gateway", "eftpgate.py")):
        return skip("library: no gateway/ copy")
    libroot = os.path.join(OUT, "libroot")
    shutil.rmtree(libroot, ignore_errors=True)
    os.makedirs(os.path.join(libroot, "Docs"))
    os.makedirs(os.path.join(OUT, "gwstate"), exist_ok=True)
    gwdir = os.path.join(ROOT, "gateway")
    gw = subprocess.Popen([sys.executable, os.path.join(gwdir, "eftpgate.py"), "--library", libroot, "--state",
                           os.path.join(OUT, "gwstate"), "--port", "2121", "--bind", "127.0.0.1", "-v"], cwd=gwdir,
                          stdout=open(os.path.join(OUT, "library-gateway.log"), "w"), stderr=subprocess.STDOUT)
    xvfb = machines.xvfb(DISPLAY)
    DRIVE, LIBRARY, SAVE, CANCEL, REPLACE = (190, 108), (212, 145), (440, 401), (344, 401), (278, 272)
    try:
        hd = hd_for("library", r"C:\TEXT.HTM", "GATE=127.0.0.1\r\nNATFEATS=1\r\n")
        src = [os.path.join(hd, f) for f in os.listdir(hd) if f.lower() == "text.htm"]
        r = Run("library", "Falcon:256", hd, windowed=True, network=True)
        try:
            if not check("library: the page shown", r.wait(r"shown ", 400) is not None, str(r.events()[-3:])):
                return
            time.sleep(10)
            r.key(S, (CTRL,))
            time.sleep(12)
            r.mouse.click(*DRIVE)
            time.sleep(3)
            r.mouse.click(*LIBRARY)
            time.sleep(8)
            r.shot(1)
            r.mouse.click(*SAVE)
            ev = r.wait(r"saved ", 60)
            time.sleep(3)
            got = os.path.join(libroot, "TEXT.HTM")
            check("library: Save stores the page in the Library, byte for byte",
                  ev is not None and os.path.isfile(got) and bool(src) and open(got, "rb").read() == open(src[0], "rb").read(),
                  str(r.events()[-4:]))
            left = [f for d, _, fs in os.walk(hd) for f in fs if f.lower() == "save.tmp"]
            check("library: cache\\SAVE.TMP is gone", not left, str(left))
            # again: the overlay was given back, the dialog opens in the Library again, the name is
            # there: Replace stores a new version
            with open(src[0], "ab") as f:		# (the same name, other bytes: a new version)
                f.write(b"<p>Edited once more</p>\r\n")
            r.key(R, (CTRL,))
            r.wait(r"shown ", 120)
            time.sleep(3)
            r.key(S, (CTRL,))
            time.sleep(12)
            r.mouse.click(*DRIVE)		# (the dialog opens on the disk: the overlay was given back)
            time.sleep(3)
            r.mouse.click(*LIBRARY)
            time.sleep(8)
            r.shot(2)
            r.mouse.click(*SAVE)
            time.sleep(8)
            r.shot(3)
            before = [os.path.join(d, f) for d, _, fs in os.walk(os.path.join(libroot, ".aera", "trash")) for f in fs]
            r.mouse.click(*REPLACE)
            ev = r.wait(r"saved ", 60)
            time.sleep(3)
            check("library: a second dialog finds it again, and Replace stores it", ev is not None and os.path.isfile(got) and
                  open(got, "rb").read() == open(src[0], "rb").read() and
                  len([1 for d, _, fs in os.walk(os.path.join(libroot, ".aera", "trash")) for f in fs]) > len(before),
                  str(r.events()[-4:]))
            # the Gateway gone: the dialog opens and the page saves to the disk
            gw.terminate()
            gw.wait()
            r.key(S, (CTRL,))
            time.sleep(12)
            r.shot(4)
            r.mouse.click(*DRIVE)
            time.sleep(3)
            r.shot(5)
            r.key(ESC)
            time.sleep(2)
            r.mouse.click(*CANCEL)
            time.sleep(3)
            ev = r.events()
            check("library: with the Gateway gone EWeb goes on", not any("crash" in e.lower() for e in ev), str(ev[-3:]))
            check("library: no CRASH.LOG", not any(f.lower() == "crash.log" for f in os.listdir(hd)))
        finally:
            r.end()
    finally:
        gw.terminate()
        if xvfb is not None:
            xvfb.terminate()


if "browse" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        browse()
    else:
        skip("browse: needs Xvfb and xdotool")
if "scripts" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        scripts()
    else:
        skip("scripts: needs Xvfb and xdotool")
if "screens" in WHICH:
    screens()
if "st" in WHICH:
    st_cpu()
    st()
if "firebee" in WHICH:
    if os.path.exists(os.path.join(ROOT, "binary", "EWEBFB.PRG")):
        fb_cpu("ST:mono")
        fb_cpu("Falcon:16")
    else:
        skip("firebee: no binary/EWEBFB.PRG (make binary/EWEBFB.PRG)")
    fb_cpu("FireBee:16", "EWEB.PRG", "says to install the FireBee's package")
    if os.path.exists(os.path.join(ROOT, "binary", "EWEB60.PRG")):
        fb_cpu("FireBee:16", "EWEB60.PRG", "says to install the FireBee's package")
if "gateway" in WHICH:
    gateway()
if "live" in WHICH:
    live()
if "falcon" in WHICH:
    falcon()
if "falcon4" in WHICH:
    falcon4()
    falcon4_secure()
if "deep" in WHICH:
    deep()
if "refresh" in WHICH:
    refresh()
if "details" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        details()
    else:
        skip("details: needs Xvfb and xdotool")
if "playtos" in WHICH:
    playtos()
if "press" in WHICH:
    press()
if "bmdrag" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        bmdrag()
    else:
        skip("bmdrag: needs Xvfb and xdotool")
if "wide" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        wide()
    else:
        skip("wide: needs Xvfb and xdotool")
if "boxes" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        boxes()
    else:
        skip("boxes: needs Xvfb and xdotool")
if "translate" in WHICH:
    translate()
if "library" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        library()
    else:
        skip("library: needs Xvfb and xdotool")
if "dialogs" in WHICH:
    if shutil.which("Xvfb") and shutil.which("xdotool"):
        dialogs()
    else:
        skip("dialogs: needs Xvfb and xdotool")
if __name__ == "__main__":	# (tools/screenshot.py imports it for its Hatari)
    print("gui_test: %s" % ("%d failed" % fails if fails else "passed, %d skipped" % skipped if skipped else "all passed"))
    sys.exit(1 if fails else 0)
