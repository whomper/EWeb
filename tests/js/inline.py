#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""A page's own scripts over the script budget by themselves (js_page in
src/js/js.c; iamexpat.nl's article, 3 Dec 2026: 2.4 MB of Next.js's data in
252 scripts, over the budget only after 90 s of fetching and running): over it
before any is run, so the page shown without them and no script of it seen to
run; JSON in <script type=application/ld+json> not counted; a page under the
budget runs. The pages are made here, a megabyte each.
   tests/js/inline.py EWRENDER EWEB.FNT"""
import os
import subprocess
import sys
import tempfile

NOTE = "note: Its scripts were too much for EWeb: shown without them."


def page(path, scripts):
    with open(path, "w") as f:
        f.write("<!DOCTYPE html><html><head><title>inline</title></head><body>\n"
                "<noscript><p>without its scripts</p></noscript>\n"
                "<script>console.log('first script run'); document.body.appendChild(document.createTextNode('a script ran'))</script>\n")
        for kind, n in scripts:
            if kind == "js":
                f.write("<script>var s%d = \"%s\";</script>\n" % (n, "a" * n))
            else:
                f.write("<script type=\"application/ld+json\">{\"s\": \"%s\"}</script>\n" % ("j" * n))
        f.write("</body></html>\n")


def main():
    ew, fnt = sys.argv[1], sys.argv[2]
    cases = [
        # 1.2 MB in two scripts: over before any runs
        ("over", [("js", 600000), ("js", 600000)], [NOTE, '"without its scripts"'], ['"a script ran"', "console: first script run"]),
        # 0.9 MB of script and 0.6 MB of JSON: under, so they run
        ("under", [("js", 900000), ("json", 600000)], ['"a script ran"', "console: first script run"], [NOTE, '"without its scripts"']),
    ]
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name, scripts, want, absent in cases:
            path = os.path.join(tmp, name + ".html")
            page(path, scripts)
            r = subprocess.run([ew, "-J", "-d", "-f", fnt, path], capture_output=True, text=True, timeout=300)
            out = r.stdout + r.stderr
            for w in want:
                if w not in out:
                    print("inline: %s: missing %s" % (name, w))
                    bad += 1
            for a in absent:
                if a in out:
                    print("inline: %s: there: %s" % (name, a))
                    bad += 1
            if r.returncode != 0 or "AddressSanitizer" in out or "runtime error:" in out:
                print("inline: %s: exit %d" % (name, r.returncode))
                bad += 1
    print("inline: %d cases, %d failed" % (len(cases), bad))
    sys.exit(1 if bad else 0)


main()
