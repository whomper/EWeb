# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Where a GEM action's time goes, by function: an app in Hatari's CPU
profiler, from the key (or click) to its next event call.

An app's own rig (EPDF's tests/hatari/gemprof.py) uses it so:

    import gemprof                      (sys.path: common/tests/speed)
    p = gemprof.Profiler(WORK, "ST:mono", ELF)
    r = p.rig                           # the family's speed.Rig
    ... put the program (gemprof.with_symbols(ELF, PRG, OUT)), its files ...
    r.start("C:\\\\APP.PRG")
    p.begin()                           # once the app is at rest
    print(p.action("a line scrolled", lambda: r.key("Down")))

Each action: a breakpoint on the app's evnt_multi_ (its AES binding's
event call: common/atari/gem.c) set just before the key, so the profile
runs until the app asks for the next event; with after_event (the first
function the app calls when an event comes, EPDF's bg_tick), from there
on, so TOS's share is the stretch's alone; Hatari's
'profile cycles' gives every address's cycles, added up here by the
ELF's functions (shifted to where TOS loaded the text: the break's own
PC is evnt_multi_). TOS's ROM is one line, less the AES's idle 'stop'.
The milliseconds are at the machine's clock (8 MHz on an ST, 16 on a
Falcon or TT's 32), wait states included.

Hatari's command FIFO (--cmd-fifo) passes the debugger commands, and its
debugger reads what to do at the break from its stdin (a pipe here).
Each debugger command from the FIFO starts the profile again, hence the
breakpoint just before the action. GEMPROF_DEBUG adds debugger commands
at each break ("profile callers": who called the busiest functions).
(EPDF, 1 Nov 2026: what found scr_rows' and box_op's per-row overhead.)

A stretch inside the program's start can't be caught that way (there is no
event call to end it, and the action's break comes after the start), so
Profiler(whole=True) runs the profiler from the boot to the program's Pterm
(GEMDOS 0x4c, saved by the debugger itself) and whole_run() gives every
function's instructions and cycles over the whole session, by the ELF's
functions as for an action:

    p = gemprof.Profiler(WORK, "Falcon-4:16", ELF, whole=True)
    ... put the program ...
    p.rig.start("C:\\APP.PRG", ready="APP shown ", boot=300)
    p.rig.still()
    p.rig.key("ctrl+q")                 # whatever ends the program
    for ins, cyc, name in p.whole_run(): print(ins, cyc, name)
(EWeb, Dec 2026: the stretch inside the start that a PNG decoder's change
was blamed for, instructions and cycles of both builds side by side.)
"""
import bisect
import collections
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import speed  # noqa: E402

# the debugger reads its commands after a break from Hatari's stdin: the
# Rig starts Hatari without one, so its Popen is given a pipe
_Popen = subprocess.Popen


class _PipedHatari(_Popen):
    def __init__(self, *a, **k):
        if a and a[0] and "hatari" in a[0]:
            k["stdin"] = subprocess.PIPE
        _Popen.__init__(self, *a, **k)


speed.subprocess.Popen = _PipedHatari


def with_symbols(elf, prg, out):
    """the program with its ELF's symbols put in (common/tools' prgsyms.py
    where the app has one, else as it is: the profile is named from the
    ELF either way)"""
    tools = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "prgsyms.py")
    if os.path.exists(tools):
        subprocess.run([sys.executable, tools, elf, prg, out], check=True, stdout=subprocess.DEVNULL)
    else:
        import shutil
        shutil.copy(prg, out)


def _symbols(elf):
    nm = subprocess.run(["m68k-linux-gnu-nm", "-n", "--defined-only", elf], capture_output=True, text=True).stdout
    syms = [(int(l.split()[0], 16), l.split()[2]) for l in nm.splitlines()
            if len(l.split()) == 3 and l.split()[1] in "tTwW"]
    return syms, [a for a, _ in syms], dict((n, a) for a, n in syms)


class Profiler:
    def __init__(self, work, machine, elf, display=None, break_at="evnt_multi_", after_event=None, top=15,
                 whole=False):
        self.work = os.path.abspath(work)
        self.fifo = self.work.rstrip("/") + ".fifo"
        if os.path.exists(self.fifo):
            os.remove(self.fifo)
        extra = ["--cmd-fifo", self.fifo]
        self.raw = None
        if whole:
            # the profiler on from the boot, saved at the program's Pterm
            # (GEMDOS 0x4c) by the debugger: its own files, in the work folder
            os.makedirs(self.work, exist_ok=True)
            self.raw = os.path.join(self.work, "whole.raw")
            if os.path.exists(self.raw):
                os.remove(self.raw)
            save = os.path.join(self.work, "whole-save.ini")
            ini = os.path.join(self.work, "whole.ini")
            with open(save, "w") as f:
                f.write("profile save %s\n" % self.raw)
            with open(ini, "w") as f:
                f.write("profile on\nb GemdosOpcode = 0x4C :once :file %s\n" % save)
            extra += ["--parse", ini]
        self.rig = speed.Rig(os.path.join(self.work, machine.replace(":", "_")), machine,
                             display=display or os.environ.get("XDISPLAY", ":93"), extra=extra)
        self.mhz = 8 if machine.startswith("ST") else 32 if machine.startswith("TT") else 16
        self.syms, self.addrs, self.by_name = _symbols(elf)
        self.break_at = break_at
        self.after_event = after_event      # the first function the app calls after its event call
        self.top = top
        self.base = None

    def debug(self, cmd):
        with open(self.fifo, "w") as f:
            f.write("hatari-debug " + cmd + "\n")

    def begin(self):
        """the program's symbols loaded and the profiler on (once, the app
        at rest)"""
        self.debug("symbols prg")
        time.sleep(1)
        self.debug("profile on")
        time.sleep(1)

    def action(self, what, do, settle=8, turn=1):
        """do() profiled until the app's next event call: a summary. With
        after_event, turn N profiles the Nth turn from the action instead
        of its first (what a timer turn after the key does: EPDF's line
        scrolled was 50 ms, the turn after it 80 on TOS 1.04)"""
        r = self.rig
        mark = len(r.console())
        extra = os.environ.get("GEMPROF_DEBUG", "")
        # with after_event, a first break there (the event's handling begins)
        # starts the profile again: it is then the stretch alone, TOS's share
        # in it too, not the second of idle and interrupts before the key.
        # The break at the event call is set at that first break, so it ends
        # the turn the profile began in (the Nth: after_event's Nth hit)
        if self.after_event:
            r.hatari.stdin.write(("b pc = %s :once\nc\n" % self.break_at +
                                  "profile cycles 100000\n%sc\n" % (extra + "\n" if extra else "")).encode())
        else:
            r.hatari.stdin.write(("profile cycles 100000\n%sc\n" % (extra + "\n" if extra else "")).encode())
        r.hatari.stdin.flush()
        if self.after_event:
            self.debug("b pc = %s %s:once" % (self.after_event, ":%d " % turn if turn > 1 else ""))
        else:
            self.debug("b pc = %s :once" % self.break_at)
        time.sleep(1)
        r.in_act = True
        do()
        time.sleep(settle)
        r.in_act = False
        r.release()
        r.still()
        got = r.console()[mark:]
        if self.base is None:
            # the first break's PC: after_event's when there is one
            m = re.search(r"CPU=\$([0-9a-f]+)", got)
            if m:
                self.base = int(m.group(1), 16) - self.by_name[self.after_event or self.break_at]
        gap = re.findall(r"AESGAP (\d+) ms", got)
        return "%s: the longest stretch %s ms\n%s" % (what, max(map(int, gap)) if gap else "<20", self.summary(got))

    def summary(self, text):
        agg = collections.Counter()
        rom = idle = 0
        base = self.base or 0
        for l in text.splitlines():
            m = re.match(r"0x([0-9a-f]+)\s+([\d.]+)%\s+(\d+)", l)
            if not m:
                continue
            a, c = int(m.group(1), 16), int(m.group(3))
            if a >= 0xE00000:
                if "stop " in l:
                    idle += c
                else:
                    rom += c
                continue
            i = bisect.bisect_right(self.addrs, a - base) - 1
            agg[self.syms[i][1] if i >= 0 else "?"] += c
        mine = sum(agg.values())
        ms = lambda c: c / (self.mhz * 1000.0)
        out = ["  the app %.1f ms, TOS %.1f ms (idle %.1f ms left out)%s" % (ms(mine), ms(rom), ms(idle),
               "" if self.after_event else ": TOS's from before the key on")]
        for k, v in agg.most_common(self.top):
            out.append("    %-30s %7.1f ms" % (k, ms(v)))
        return "\n".join(out)

    def whole_run(self, wait=120):
        """after the program has ended (Profiler(whole=True)): [(instructions,
        cycles, function)] of the whole session, the most cycles first; TOS's
        ROM as "(TOS)", what is in neither as "(outside)" """
        t = time.time() + wait
        while time.time() < t and not os.path.exists(self.raw):
            time.sleep(2)
        time.sleep(3)
        if not os.path.exists(self.raw):
            raise RuntimeError("no profile saved at the program's end (%s)" % self.raw)
        return raw_by_function(open(self.raw, errors="replace").read(), self.syms, self.addrs)

    def stop(self):
        self.rig.stop()


def raw_by_function(raw, syms, addrs):
    """Hatari's 'profile save' text by the ELF's functions: [(instructions,
    cycles, name)], the most cycles first. The program's text is where the
    file's PROGRAM_TEXT line says (the ELF's is at 0, elf2tos.py's PRG),
    TOS's ROM ($e00000 up) one "(TOS)" line"""
    base = None
    ins, cyc = {}, {}
    for line in raw.splitlines():
        if base is None:
            m = re.match(r"PROGRAM_TEXT:\s+0x([0-9a-f]+)-0x([0-9a-f]+)", line)
            if m:
                base = int(m.group(1), 16)
            continue
        m = re.match(r"([0-9a-f]{8}) .*% \((\d+), (\d+),", line)
        if not m:
            continue
        a, n, c = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
        off = a - base
        if a >= 0xe00000:
            name = "(TOS)"
        elif syms and syms[0][0] <= off < syms[-1][0] + 0x10000:
            name = syms[bisect.bisect_right(addrs, off) - 1][1]
        else:
            name = "(outside)"
        ins[name] = ins.get(name, 0) + n
        cyc[name] = cyc.get(name, 0) + c
    return [(ins[k], cyc[k], k) for k in sorted(cyc, key=lambda k: -cyc[k])]


def _selftest():
    """raw_by_function on a saved profile's text (no Hatari)"""
    syms = [(0, "_start"), (0x40, "main"), (0x100, "draw")]
    raw = "\n".join([
        "Hatari CPU profile (Hatari v2.4.1)",
        "ST_RAM:\t\t0x000000-0x400000",
        "PROGRAM_TEXT:\t0x025db4-0x025eb4",
        "00025db4 4e71                     nop                                0.00% (1, 4, 1, 0)",
        "00025df4 4e71                     nop                                0.00% (3, 12, 0, 0)",
        "00025df6 4e71                     nop                                0.00% (2, 8, 0, 0)",
        "00025eb4 4e75                     rts                                0.00% (5, 70, 2, 0)",
        "00e00100 4e71                     nop                                0.00% (7, 30, 0, 0)",
        "[...]",
    ])
    got = raw_by_function(raw, syms, [a for a, _ in syms])
    want = [(5, 70, "draw"), (7, 30, "(TOS)"), (5, 20, "main"), (1, 4, "_start")]
    ok = got == want
    # a profile with no PROGRAM_TEXT line has no text to place: nothing
    ok = ok and raw_by_function("00000000 x 0.00% (1, 2, 3, 4)", syms, [0, 0x40, 0x100]) == []
    print("gemprof selftest: %s" % ("ok" if ok else "FAILED %r" % (got,)))
    sys.exit(0 if ok else 1)


if __name__ == "__main__" and sys.argv[1:] == ["--selftest"]:
    _selftest()
