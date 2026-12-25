#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""EWeb's speed rig (the guidelines' Speed: the stock machines set it;
Erez, 26 Oct 2026), on the family's rig (common/tests/speed/speed.py):
EWEB.PRG on the stock Falcon (Falcon-4:16) and EWEBST.PRG on the 8 MHz ST
(ST:mono), both built with -DAES_PROFILE=20 (make build/prof/EWEB.PRG
build/prof/EWEBST.PRG), on Erez's TOS when it is here. For each of the
user's actions, the longest stretch between EWeb's event calls against
the guidelines' time:

- the start: AESSTART and the stretches until EWeb's window is drawn
  (its toolbar, its bars and the page's white: "EWEB window drawn"),
  the guidelines' "its window drawn"; then EWeb's own home page, made
  and shown as any page is, a load (each stretch Esc's 100 ms);
- a page from the disk loaded and laid out: the sample page
  (tests/bench/sample.html), the news page (tests/bench/mkpage.py) and
  the page of pictures (tests/net/server.py's); a load is a long job, so
  its time is Esc's, 100 ms;
- on the news page: a line scrolled (Down), a page scrolled (Shift-Down);
- a letter typed into the address field (^L);
- Settings (^,) opened, and closed by its Cancel (what it uncovers drawn);
- the About box opened from the Desk menu (the guidelines' Speed: 200 ms
  on an 8 MHz ST in low or medium, else a dialog's 150; Erez, 2 Nov
  2026), and closed by Esc (what it uncovers drawn).

    tests/hatari/speed.py OUT [MACHINE...] [--nvdi] [--prg DIR] [--profile] [--news-first]

MACHINE is Falcon-4:16, ST:mono or ST:med (the first two when none is
named), or Falcon-14:16 (Falcon-4 with 14 MB of ST RAM, as Erez runs his
with its DFB1X and TT-RAM off); --nvdi runs each under Erez's NVDI with its GDOS font (machines.py,
AERA_NVDI; on the ST too, Erez, 2 Nov 2026); --prg the folder
the programs are taken from (build/prof; another for a build before a
change, to time both; its EWEB.FNT too where it has one, else
binary/'s); --profile has Hatari's profiler count the whole
session's cycles, written at the quit as OUT/MACHINE-profile/profile.txt by
function (the speed build logs where its log_event is). Each machine's
table is printed; 1 when any action is over its time. --news-first loads
the news page as the first page after the start (the sample page left
out): the phase target of 1.17 (Erez, 16 Nov 2026), the news page whole
there on every machine, Falcon-4:256 under NVDI too, and its peak and
the memory left printed.
"""
import bisect
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "common", "tests", "speed"))
sys.path.insert(0, os.path.join(ROOT, "tests", "net"))
import speed  # noqa: E402

LOAD = 100      # a long job answers Esc within 100 ms


def gaps_since(r, start):
    with open(r.log, errors="replace") as f:
        f.seek(start)
        return [int(g) for g in re.findall(r"AESGAP (\d+) ms", f.read())]


def settled(r, what):
    """the screen still (common's still(), 30 s at most): False, said, if
    it never was, and the row is then no time"""
    if r.still():
        return True
    print("FAIL  %s: the screen not still in 30 s" % what, flush=True)
    return False


def load(r, what, url, most=900, back=False):
    """the address typed after ^L and Return (back: ^Z, Back to url): the
    stretches until EWeb says it showed the page and its pictures, and the
    screen is still"""
    typed = []
    if not back:
        r.key("ctrl+l")
        time.sleep(1)
        start = os.path.getsize(r.log)
        r.type(url)
        time.sleep(0.5)
        typed = gaps_since(r, start)
    start = os.path.getsize(r.log)
    n = r.console().count("EWEB shown ")
    r.key("ctrl+z" if back else "Return")
    t_end = time.time() + most
    while time.time() < t_end and r.console().count("EWEB shown ") == n:
        time.sleep(2)
    shown = r.console().count("EWEB shown ") > n
    if not shown:
        print("FAIL  %s: not shown in %d s" % (what, most), flush=True)
    else:
        # (and it is the page typed: EWeb's log names what it showed)
        got = re.findall(r"EWEB shown (\S+)", r.console())[n]
        if got.lower() != url.lower():
            print("FAIL  %s: %s shown, not %s" % (what, got, url), flush=True)
            shown = False
        # (and whole: a page that didn't fit, or a face of EWEB.FNT short
        # of memory at its peak, draws less, and its rows are no measure:
        # 1.14's news page on Falcon-4:256 under NVDI had no text, 15 Nov 2026)
        line = re.findall(r"EWEB shown .*", r.console())[n]
        r.shown_line = line
        if "title EWeb can't show this page" in line:
            print("FAIL  %s: EWeb couldn't show it (%s)" % (what, line[:160]), flush=True)
            shown = False
        if "EWEB fonts short" in r.console():
            print("FAIL  %s: %s" % (what, re.findall(r"EWEB (fonts short .*)", r.console())[-1]), flush=True)
            shown = False
    still = False
    while time.time() < t_end and not still:
        still = r.still()
    if shown and not still:
        print("FAIL  %s: the screen not still in %d s" % (what, most), flush=True)
    g = gaps_since(r, start)
    r.n += 1
    r.shot("%02d-%s" % (r.n, re.sub(r"[^a-z0-9]+", "-", what.lower()).strip("-")))
    # (a wait that timed out is no time: the row is "?", the run fails;
    # 1.6's ST:med pictures' page once said 120 ms, never shown)
    r.results.append((what, (max(g) if g else 0) if shown and still else None, LOAD))
    return typed


# The news page (tests/bench/mkpage.py) whole, at the 640-wide screen's
# window (its area 609 wide), as ewrender and every machine where it fits
# lay it out: its height. Where it doesn't fit whole with its sheet (the
# stock 4 MB Falcon under NVDI at 256 colours: 1.16, 15 Nov 2026) EWeb
# shows it with its sheet short or none, and says so: its rows are marked
# not measurable there, and fail anywhere else. When the page or the
# layout changes on purpose, its height here changes with it.
NEWS_HEIGHT = 9829
NEWS_NOT_WHOLE = {("Falcon-4:256", True)}
NOT_MEASURABLE = " (not measurable)"
# rows the owner accepted as slower than the release before (the hub, 25 Dec 2026,
# 1.49: the 68060 launcher's call in app_main, cause not found): (machine, nvdi) ->
# (row, ms in 1.48, ms in 1.49). Only these; any other row over a tick is fixed first.
ACCEPTED = {("Falcon-4:256", True): (("Back to the page before", 560, 595),
                                     ("finished picture ... Back to the page before", 545, 575))}
SHORT_NOTE = "EWEB note Not enough memory for all of this page's styles."


NEWS_FIRST = False


def news_check(r, machine, nvdi, start):
    """the news page as it should be: 1, else 0 (a NOTE where it isn't
    expected to fit whole, a FAIL anywhere else)"""
    line = getattr(r, "shown_line", "")
    with open(r.log, errors="replace") as f:
        f.seek(start)
        since = f.read()
    m = re.search(r" height (\d+) .* area \d+ \d+ (\d+) ", line)
    why = []
    if not line:
        why.append("not shown")
    if SHORT_NOTE in since:
        why.append("shown with its sheet short")
    if m and int(m.group(2)) == 609 and int(m.group(1)) != NEWS_HEIGHT:
        why.append("%s high, not %d" % (m.group(1), NEWS_HEIGHT))
    if not why:
        return 1
    if (machine, nvdi) in NEWS_NOT_WHOLE and not NEWS_FIRST:
        print("NOTE  the news page doesn't fit whole on %s%s (%s): its rows not measurable"
              % (machine, " under NVDI" if nvdi else "", ", ".join(why)), flush=True)
    else:
        print("FAIL  the news page: %s" % ", ".join(why), flush=True)
    return 0


def scrolls_since(r, start):
    """the scrolls whose window came whole since start: (ms from their
    event, the page's top), from the speed build's AESSCROLL lines"""
    with open(r.log, errors="replace") as f:
        f.seek(start)
        return [(int(a), int(b)) for a, b in re.findall(r"AESSCROLL (\d+) ms top (-?\d+)", f.read())]


def wholes_since(r, start):
    """the page's draws finished since start, each its ms from when its
    rows were first due (the speed build's AESWHOLE lines): drawn whole or
    in pieces, the time to the finished picture"""
    with open(r.log, errors="replace") as f:
        f.seek(start)
        return [int(a) for a in re.findall(r"AESWHOLE (\d+) ms", f.read())]


def held(r, key, what, secs=3):
    """a key held down for secs: how far the page went a second, how many
    times the window came whole, the longest wait for it, the longest
    stretch between event calls"""
    start = os.path.getsize(r.log)
    con = r.console()
    tops = re.findall(r"AESSCROLL \d+ ms top (-?\d+)", con)
    top0 = int(tops[-1]) if tops else 0
    r.xdo("keydown", key)
    time.sleep(secs)
    r.xdo("keyup", key)
    time.sleep(1)
    ok = settled(r, what)
    s = scrolls_since(r, start)
    gaps = gaps_since(r, start)
    r.n += 1
    r.shot("%02d-%s" % (r.n, re.sub(r"[^a-z0-9]+", "-", what.lower()).strip("-")))
    if not s or not ok:
        return (what, None, "no scroll came whole" if ok else "the screen not still")
    rows = abs(s[-1][1] - top0)
    return (what, max(ms for ms, _ in s),
            "%d rows a second, whole %d times, longest stretch %d ms" % (rows // secs, len(s), max(gaps) if gaps else 0))


def pages_fresh(r, n=3):
    """pages the kept page hasn't made yet, as Erez's Page Downs on a
    stock Falcon (4 Nov 2026): the page's end (Shift-ClrHome), then n
    pages up a third of a second apart; each one's window whole, from its
    key"""
    out = []
    start = os.path.getsize(r.log)
    r.key("shift+Home")
    time.sleep(1)
    ok = settled(r, "the page's end")
    s = scrolls_since(r, start)
    out.append(("the page's end (nothing kept there)", s[-1][0] if s and ok else None, ""))
    start = os.path.getsize(r.log)
    for _ in range(n):
        r.key("shift+Up")
        time.sleep(0.33)
    time.sleep(1)
    ok = settled(r, "pages up")
    s = scrolls_since(r, start)
    gaps = gaps_since(r, start)
    r.n += 1
    r.shot("%02d-pages-up" % r.n)
    out.append(("%d pages up, one after another" % n, max(ms for ms, _ in s) if s and ok else None,
                "whole %d times, longest stretch %d ms" % (len(s), max(gaps) if gaps else 0)))
    return out


def pages_read(r, n=4, rest=10):
    """the page's top read for rest seconds (EWeb draws on down the page
    meanwhile), then n pages down a third of a second apart: each one's
    window whole, from its key (Erez, 4 Nov 2026)"""
    r.key("Home")
    time.sleep(1)
    ok = settled(r, "the page's top")
    time.sleep(rest)
    start = os.path.getsize(r.log)
    for _ in range(n):
        r.key("shift+Down")
        time.sleep(0.33)
    time.sleep(1)
    ok = settled(r, "pages down") and ok
    s = scrolls_since(r, start)
    gaps = gaps_since(r, start)
    r.n += 1
    r.shot("%02d-pages-read" % r.n)
    return ("%d pages down after %d s at the top" % (n, rest), max(ms for ms, _ in s) if s and ok else None,
            "whole %d times, longest stretch %d ms" % (len(s), max(gaps) if gaps else 0))


def eater(kb):
    """C:\\AUTO\\EAT.PRG's code: kb KB kept resident (Ptermres), as NVDI
    holds about 340 KB of a stock Falcon's ST RAM (the hub's NVDI run and
    a plain one, 4 Nov 2026), for a run where there is no NVDI:
      move.w #0,-(sp); move.l #N,-(sp); move.w #$31,-(sp); trap #1"""
    return bytes.fromhex("3F3C0000" "2F3C%08X" % (kb * 1024) + "3F3C0031" "4E41")


def name_profile(raw, log, elf, out):
    """Hatari's profile, the program's addresses as its functions: the
    cycles of each, most first"""
    at = re.search(r"EWEB log_event at ([0-9a-f]+)", open(log, errors="replace").read())
    syms = []
    for line in subprocess.run(["m68k-linux-gnu-nm", "-n", elf], capture_output=True, text=True).stdout.splitlines():
        f = line.split()
        if len(f) == 3 and f[1] in "tTwW":
            syms.append((int(f[0], 16), f[2]))
    if not at or not syms or not os.path.exists(raw):
        print("NOTE  no profile (%s)" % ("no address logged" if not at else raw), flush=True)
        return
    shift = int(at.group(1), 16) - dict((n, a) for a, n in syms)["log_event"]
    lo_text, hi_text = syms[0][0], syms[-1][0] + 0x10000
    cycles, total = {}, 0
    for line in open(raw, errors="replace"):
        m = re.match(r"([0-9a-f]{8}) .*% \((\d+), (\d+),", line)
        if not m:
            continue
        addr, cyc = int(m.group(1), 16), int(m.group(3))
        total += cyc
        off = addr - shift
        name = "(TOS, at $%06x)" % (addr & ~0xff) if addr >= 0xe00000 else "(outside the program)"
        if lo_text <= off < hi_text:
            i = bisect.bisect_right([a for a, _ in syms], off) - 1
            name = syms[i][1]
        cycles[name] = cycles.get(name, 0) + cyc
    with open(out, "w") as f:
        f.write("%d cycles in all\n" % total)
        for name, cyc in sorted(cycles.items(), key=lambda x: -x[1]):
            f.write("%12d %5.1f%%  %s\n" % (cyc, 100.0 * cyc / max(total, 1), name))
    print("profile: %s" % out, flush=True)


def run(out, machine, nvdi, prgdir, eat=0, whole=None, profile=False):
    st = machine.startswith("ST")
    prg = "EWEBST.PRG" if st else "EWEB.PRG"
    # Falcon-14: a stock Falcon (16 MHz, no FPU, no TT-RAM) with 14 MB of
    # ST RAM, Erez's own with its DFB1X and TT-RAM off (4 Nov 2026):
    # Falcon-4's settings and Hatari's --memsize 14 after them
    base, extra = machine, ()
    if machine.startswith("Falcon-14"):
        base, extra = "Falcon-4" + machine[len("Falcon-14"):], ("--memsize", "14")
    work = os.path.abspath(os.path.join(out, re.sub(r"[^a-z0-9]+", "-", machine.lower()) + ("-nvdi" if nvdi else "")))
    # (beside the rig's folder, which the rig empties as it starts)
    pdir = work + "-profile"
    raw = os.path.join(pdir, "profile.raw")
    if profile:
        # the profiler on from the boot, saved at EWeb's Pterm (^Q)
        shutil.rmtree(pdir, ignore_errors=True)
        os.makedirs(pdir)
        with open(os.path.join(pdir, "save.ini"), "w") as f:
            f.write("profile save %s\n" % raw)
        with open(os.path.join(pdir, "prof.ini"), "w") as f:
            f.write("profile on\nb GemdosOpcode = 0x4C :once :file %s\n" % os.path.join(pdir, "save.ini"))
        extra = tuple(extra) + ("--parse", os.path.join(pdir, "prof.ini"))
    r = speed.Rig(work, base, nvdi=nvdi, display=":93" if st else ":92", extra=extra)
    if extra:
        print("NOTE  %s: %s with %s" % (machine, base, " ".join(extra)), flush=True)
    for row, was, now in ACCEPTED.get((machine, nvdi), ()):
        print("NOTE  %s: \"%s\" %d -> %d ms is the owner's accepted row (25 Dec 2026)" % (machine, row, was, now), flush=True)
    if eat:
        speed.machines.write_prg(os.path.join(r.hd, "AUTO", "EAT.PRG"), eater(eat))
        print("NOTE  %s: %d KB kept resident at boot (--eat)" % (machine, eat), flush=True)
    try:
        r.put(os.path.join(prgdir, prg), "EWEB")
        # the program's own font where its folder has one (--prg DIR for
        # the last release: 1.42's EWEB.FNT, 165 KB of Font Awesome more,
        # beside 1.41 made its pictures' page 15 ms slower to draw and
        # short of fonts for want of memory under NVDI), else this tree's
        fnt = os.path.join(prgdir, "EWEB.FNT")
        if not os.path.exists(fnt):
            fnt = os.path.join(ROOT, "binary", "EWEB.FNT")
        r.put(fnt, "EWEB")
        if not st:
            r.put(os.path.join(ROOT, "binary", "EWEBJS.OVL"), "EWEB")
            r.put(os.path.join(ROOT, "binary", "TLS.OVL"), "EWEB")
        r.put(os.path.join(ROOT, "tests", "bench", "sample.html"))
        os.rename(os.path.join(r.hd, "SAMPLE.HTML"), os.path.join(r.hd, "SAMPLE.HTM"))
        r.put(os.path.join(ROOT, "build", "news", "NEWS.HTM"))
        r.put(os.path.join(ROOT, "build", "news", "NEWS.CSS"))
        import server
        with open(os.path.join(r.hd, "PICS.HTM"), "wb") as f:
            f.write(server.PICS_PAGE)
        for k, (data, _) in server.PICS.items():
            p = os.path.join(r.hd, k.upper())
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as f:
                f.write(data)
        # (EWEB.PRG draws whole, the ST edition in pieces: Erez, 4 and 7
        # Nov 2026; --whole and --pieces make every machine draw one way,
        # the speed build's DRAWWHOLE=1 and DRAWPIECES=1, to compare them)
        # (NATFEATS=1: EWeb's events through NatFeats, never on a real Atari)
        r.write(os.path.join("EWEB", "eweb.inf"), "HOME=\nNATFEATS=1\n" +
                ("DRAWWHOLE=1\n" if whole is True else "DRAWPIECES=1\n" if whole is False else ""))
        if whole is None:
            whole = not st
        if not whole:
            print("NOTE  %s: a draw over 300 ms in pieces" % machine, flush=True)
        r.start("C:\\EWEB\\" + prg, ready="EWEB shown ", boot=600 if st else 300)
        # (the start ends where the window is drawn; the home page after
        # it is a load)
        con = r.console()
        drawn = con.find("EWEB window drawn")
        if drawn >= 0:
            r.start_end = drawn
        else:
            print("NOTE  no 'EWEB window drawn': the start counts until the home page", flush=True)
        g = gaps_since(r, drawn if drawn >= 0 else 0)
        # (common's start() waits without failing: the home page must have
        # been shown, EWeb's own page, for its row to be a time)
        home = "EWEB shown about:start " in con
        if not home:
            print("FAIL  the home page shown: no 'EWEB shown about:start' in the log", flush=True)
        r.results.append(("the home page shown", (max(g) if g else 0) if home else None, LOAD))
        r.shot("00-home")
        fin = []
        w = re.findall(r"AESWHOLE (\d+) ms", con[drawn if drawn >= 0 else 0:])
        fin.append(("the home page shown", max(int(x) for x in w) if w else None))
        if not NEWS_FIRST:
            start = os.path.getsize(r.log)
            load(r, "the sample page loaded", "file:///C:/SAMPLE.HTM")
            w = wholes_since(r, start)
            fin.append(("the sample page loaded", max(w) if w else None))
        start = os.path.getsize(r.log)
        r.shown_line = ""
        typed = load(r, "the news page loaded", "file:///C:/NEWS.HTM")
        news_whole = news_check(r, machine, nvdi, start)
        if NEWS_FIRST:
            m = re.search(r"heap (\d+) peak (\d+) free (\d+)", r.shown_line or "")
            print("NEWS  the news page first on %s%s: %s, heap %s, peak %s, free %s" % (
                machine, " under NVDI" if nvdi else "", "whole" if news_whole else "not whole",
                *(m.groups() if m else ("?", "?", "?"))), flush=True)
        w = wholes_since(r, start)
        fin.append(("the news page loaded", max(w) if w else None))
        r.results.append(("the address typed (each letter)", max(typed) if typed else 0, speed.KEY))
        seen = []
        start = os.path.getsize(r.log)
        r.act("a line scrolled", speed.LINE, lambda: r.key("Down"))
        w = wholes_since(r, start)
        fin.append(("a line scrolled", max(w) if w else None))
        s = scrolls_since(r, start)
        seen.append(("a line scrolled", max(ms for ms, _ in s) if s else None, ""))
        start = os.path.getsize(r.log)
        r.act("a page scrolled", speed.PAGE, lambda: r.key("shift+Down"))
        w = wholes_since(r, start)
        fin.append(("a page scrolled", max(w) if w else None))
        s = scrolls_since(r, start)
        seen.append(("a page scrolled", max(ms for ms, _ in s) if s else None, ""))
        seen.append(held(r, "Down", "an arrow held 3 s, down"))
        seen.append(held(r, "Up", "an arrow held 3 s, up"))
        seen.extend(pages_fresh(r))
        seen.append(pages_read(r))
        r.act("Settings opened", speed.DIALOG, lambda: r.key("ctrl+comma"))
        # (closed by its Cancel: Esc empties its text size field, the
        # guidelines' 3.5 of 27 Oct 2026; EWeb logs where the dialog is,
        # Cancel at its 38th column (in the old dialog and the family's), 18th row, 8x16 characters)
        at = re.findall(r"EWEB dialog at (\d+) (\d+)(?: size \d+ (\d+))?", r.console())
        dx, dy = (int(v) for v in at[-1][:2]) if at else (0, 0)
        # (in medium resolution the characters are 8 rows high, and Hatari
        # shows each row twice: 640 x 400)
        ch, ys = (8, 2) if r.m.screen == "med" else (16, 1)
        # (the buttons' row: the dialog's last but two, H - 2, where EWeb
        # says how high it is (1.18: two rows more for a tick); row 18 of
        # the 20 before)
        cy = dy + int(at[-1][2]) - 2 * ch if at and at[-1][2] else dy + 18 * ch
        r.act("Settings closed (what it uncovers)", speed.WINDOW,
              lambda: r.click(dx + 38 * 8, (cy + ch // 2) * ys))
        # (the Desk menu's first entry: its title at the bar's left, the
        # entry the first row under the bar, 8x16 characters)
        r.act("the About box opened", r.about, lambda: r.menu(20, 28))
        r.act("the About box closed (what it uncovers)", speed.WINDOW, lambda: r.key("Escape"))
        if not news_whole:
            # (the rows on the news page: measured on a page that isn't it)
            # (and what the dialogs uncover: the news page drawn again; marked
            # once they are measured: 1.16 marked before them, and their
            # rows compared one release's page with another's)
            on_news = ("the news page loaded", "a line scrolled", "a page scrolled",
                       "Settings closed (what it uncovers)", "the About box closed (what it uncovers)")
            r.results = [(w + NOT_MEASURABLE if w in on_news else w, v, b) for w, v, b in r.results]
            seen = [(w + NOT_MEASURABLE, v, m) for w, v, m in seen]
            fin = [(w + NOT_MEASURABLE if w in on_news else w, v) for w, v in fin]
        # Back to the page before the news page (the hub, 16 Nov 2026: where
        # there is no TT RAM the kept page goes before a big page is built,
        # and Back's cost is on record)
        start = os.path.getsize(r.log)
        before = "about:start" if NEWS_FIRST else "file:///C:/SAMPLE.HTM"
        load(r, "Back to the page before", before, back=True)
        w = wholes_since(r, start)
        fin.append(("Back to the page before", max(w) if w else None))
        start = os.path.getsize(r.log)
        load(r, "the pictures' page loaded", "file:///C:/PICS.HTM", most=1800)
        w = wholes_since(r, start)
        fin.append(("the pictures' page loaded", max(w) if w else None))
        r.key("ctrl+q")
        time.sleep(3)
        if profile:
            for _ in range(120):
                if os.path.exists(raw) and os.path.getsize(raw) > 0:
                    break
                time.sleep(1)
            time.sleep(2)
            name_profile(raw, r.log, os.path.join(prgdir, "ewebst.elf" if st else "eweb.elf"),
                         os.path.join(pdir, "profile.txt"))
        bad = r.report()
        # what the user sees (Erez, 4 Nov 2026: the user's experience
        # first), recorded, not held to a time: the window whole after
        # the key, from EWeb's AESSCROLL lines
        print("seen on %s (the window whole, ms from the key)" % r.describe())
        for what, ms, more in seen:
            print("  %-40s %8s  %s" % (what, "?" if ms is None else ms, more), flush=True)
        # the time to the finished picture, the longest of the action's
        # draws (the guidelines' Speed: whole against pieces, --whole)
        print("finished picture on %s%s (ms from its rows due to its last drawn)"
              % (r.describe(), "" if whole else ", in pieces"))
        for what, ms in fin:
            print("  %-40s %8s" % (what, "?" if ms is None else ms), flush=True)
        return bad
    finally:
        r.stop()


def main():
    a = sys.argv[1:]
    if not a:
        sys.exit(__doc__)
    nvdi = "--nvdi" in a
    whole = True if "--whole" in a else False if "--pieces" in a else None
    profile = "--profile" in a
    global NEWS_FIRST
    NEWS_FIRST = "--news-first" in a
    a = [x for x in a if x not in ("--nvdi", "--whole", "--pieces", "--profile", "--news-first")]
    eat = 0
    if "--eat" in a:
        i = a.index("--eat")
        eat = int(a[i + 1])
        del a[i:i + 2]
    prgdir = os.path.join(ROOT, "build", "prof")
    if "--prg" in a:
        i = a.index("--prg")
        prgdir = os.path.abspath(a[i + 1])
        del a[i:i + 2]
    out, machines = a[0], a[1:] or ["Falcon-4:16", "ST:mono"]
    bad = 0
    for m in machines:
        bad |= run(out, m, nvdi, prgdir, eat, whole, profile)
    sys.exit(bad)


if __name__ == "__main__":
    main()
