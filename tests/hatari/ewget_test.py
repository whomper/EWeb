#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""EWGET.TTP on an emulated Falcon, the family's (common/tools/machines.py:
Erez's TOS 4.04 when ~/.aera/tos has it, else EmuTOS; a 68030 at 32 MHz
with TT-RAM and the DSP emulated), against tests/net/server.py on this
computer. Hatari has no network card, so FAKESTNG.PRG in C:\\AUTO carries
the Atari's TCP connections over the emulated serial port to
serial_bridge.py (the family's, common/tools/fakesting, set up by
machines.py: what comes to the Atari is paced by what it has room for).
Each run fetches over TLS and plain HTTP: the page must arrive whole, the
handshake must be TLS 1.2 with the server's certificate checked against the
test authority, and the second fetch must use the kept connection.

    tests/hatari/ewget_test.py [WORK]"""
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "net"))
sys.path.insert(0, os.path.join(ROOT, "common", "tools"))
import machines  # noqa: E402
import server  # noqa: E402

HTTP, HTTPS, EC, GATE = 18180, 18543, 18545, 18288
BOTH = 18546	# a server with an RSA certificate and an ECDSA one
SILENT = 18547	# ECDSA only, an RSA-only hello reset with no alert (www.atari.org.pl)
DNS = 18553	# the test DNS: FAKESTNG's NAMESERVER, through the bridge (FAKESTING_DNS)
# AERA-Gateway's webgate (EWeb's copy, gateway/, or WEBGATE=path/webgate.py)
WEBGATE = os.environ.get("WEBGATE") or os.path.join(ROOT, "gateway", "webgate.py")
RUNS = [
    # names looked up over STinG's UDP, the program going on meanwhile
    # (common's net_tos.c, 7 Nov 2026: STinG's own resolve() held EWeb's
    # window 11 s looking up cdnjs.cloudflare.com): a CDN's name, a CNAME
    # to the address; a question lost and asked again; no such name
    ("by name", "-l DNS.LOG -o DNS.HTM http://cdn.test:%d/page" % HTTP),
    ("a question lost", "-l DNS2.LOG -o DNS2.HTM http://lost.test:%d/page" % HTTP),
    ("no such name", "-l DNS3.LOG http://none.test:%d/page" % HTTP),
    # no answer at all to any try: STinG's own resolve() then (the hub's
    # fallback, AERA-Atari 45f67146c), which FAKESTNG hasn't: can't find
    ("no answer", "-l DNS4.LOG http://quiet.test:%d/page" % HTTP),
    ("https", "-n 2 -o PAGE.HTM https://127.0.0.1:%d/page" % HTTPS),
    ("http to https", "-o MOVED.HTM http://127.0.0.1:%d/secure" % HTTP),
    # an ECDSA certificate (P-256, signed with P-384) and no RSA one: RSA
    # asked for first (common's conn.c: a stock Falcon's DSP took 5.5 s for
    # a P-256 signature), ECDSA on the retry, the elliptic curves on the DSP
    ("ECDSA", "-l EC.LOG -o EC.HTM https://127.0.0.1:%d/page" % EC),
    # again: the certificate's signature remembered in SIGS.DAT, so the
    # DSP does only the key exchange and its signature; and the host
    # remembered in tlshosts.dat beside it as one that wants ECDSA, so
    # ECDSA in one hello (common's conn.c, TLS.OVL 1.16)
    ("ECDSA again", "-l EC2.LOG https://127.0.0.1:%d/page" % EC),
    # ECDSA only, and the server hangs up on an RSA-only hello with no
    # alert (www.atari.org.pl, 7 Nov 2026: "the connection was lost during
    # the TLS handshake"): ChaCha20 and RSA, every cipher and RSA, both
    # reset; ECDSA on the third try (common's tls.c, TLS.OVL 1.13). Its
    # signatures checked anew (SIGS.DAT removed first, and tlshosts.dat,
    # where 127.0.0.1 is remembered as an ECDSA host), on the DSP
    ("ECDSA, no answer to RSA", "-l SIL.LOG -o SIL.HTM https://127.0.0.1:%d/page" % SILENT),
    # both kinds: the RSA one taken, in one try (tlshosts.dat removed
    # first, where the last case left 127.0.0.1 as an ECDSA host)
    ("RSA and ECDSA", "-l BOTH.LOG https://127.0.0.1:%d/page" % BOTH),
    # the release's certificates (Mozilla's list, and ROOTS.DAT made from
    # it on this computer): read from the cache, and the test authority
    # isn't among them
    ("Mozilla's list", "-l NET.LOG https://127.0.0.1:%d/page" % HTTPS),
    # again: ROOTS.DAT now has CACERT.PEM's date, so the 186 KB file
    # isn't read for its checksum
    ("Mozilla's list again", "-l NET2.LOG https://127.0.0.1:%d/page" % HTTPS),
    # through AERA-Gateway's webgate on "the Gateway" (this computer): no TLS on
    # the Atari, TLS 1.3 from the Gateway to the server
    ("through the gateway", "-n 2 -g 127.0.0.1:%d -o GW.HTM https://127.0.0.1:%d/page" % (GATE, HTTPS)),
    # a TT, no DSP: RSA's check on the 68030 in assembly (common's rsa030.c,
    # TLS.OVL 1.4's), the key exchange with BearSSL's i31 in it too
    ("on a TT", "-l TT.LOG -o TT.HTM https://127.0.0.1:%d/page" % HTTPS),
]


def run_atari(hd, cmdline, log, dropped=None, machine="Falcon:16"):
    """dropped: the line goes in that .CMD file, and EWGET.CMD names it, as
    the desktop does when the file is dropped on EWGET.TTP"""
    if dropped:
        with open(os.path.join(hd, dropped), "w") as f:
            f.write(cmdline + "\r\n")
        cmdline = "C:\\" + dropped
    with open(os.path.join(hd, "EWGET.CMD"), "w") as f:
        f.write(cmdline)
    m = machines.Machine(machine, hd)
    cmd = ["hatari"] + m.args() + m.network() + \
          ["--auto", "C:\\EWGET.TTP", "--fast-boot", "yes", "--natfeats", "yes", "--cpu-exact", "yes",
           "--fast-forward", "yes", "--statusbar", "no", "--log-level", "fatal"]
    h = subprocess.Popen(cmd, env=m.env(), stdout=open(log, "w"), stderr=subprocess.STDOUT)
    end = time.time() + 900
    try:
        while time.time() < end and h.poll() is None:
            time.sleep(1)
            if "done (" in open(log, errors="replace").read():
                break
    finally:
        if h.poll() is None:
            h.terminate()
            h.wait()
        m.stop()
    return open(log, errors="replace").read()


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "hatari-net"))
    shutil.rmtree(work, ignore_errors=True)
    hd = os.path.join(work, "hd")
    os.makedirs(os.path.join(hd, "AUTO"))
    srv_dir = os.path.join(work, "srv")
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests", "net", "server.py"), srv_dir,
                            "--http", str(HTTP), "--https", str(HTTPS), "--untrusted", str(HTTPS + 1),
                            "--ecdsa", str(EC), "--both", str(BOTH), "--silent", str(SILENT), "--dns", str(DNS)],
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    os.environ["FAKESTING_DNS"] = "127.0.0.1:%d" % DNS	# (serial_bridge.py's)
    if srv.stdout.readline().strip() != "ready":
        sys.exit("ewget_test: the servers didn't start")
    shutil.copy(os.path.join(ROOT, "binary", "EWGET.TTP"), hd)
    shutil.copy(os.path.join(ROOT, "binary", "TLS.OVL"), hd)	# the TLS code (EWEB.PRG's too)
    shutil.copy(os.path.join(srv_dir, "CACERT.PEM"), hd)	# the test authority
    print("---- " + machines.Machine("Falcon:16", hd).describe())
    gate = None
    if os.path.exists(WEBGATE):
        env = {k: v for k, v in os.environ.items() if k.lower() not in ("https_proxy", "http_proxy")}
        gate = subprocess.Popen([sys.executable, WEBGATE, "--port", str(GATE), "--bind", "127.0.0.1",
                                 "--allow-local", "--cafile", os.path.join(srv_dir, "CACERT.PEM")], env=env,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    fails = 0
    try:
        for name, cmdline in RUNS:
            if name == "through the gateway" and gate is None:
                print("---- %s: left out (no webgate at %s)" % (name, WEBGATE))
                continue
            if name == "Mozilla's list":
                for f in ("CACERT.PEM", "ROOTS.DAT"):
                    shutil.copy(os.path.join(ROOT, "binary", f), hd)
            if name in ("ECDSA, no answer to RSA", "RSA and ECDSA"):
                gone = ("sigs.dat", "tlshosts.dat") if name == "ECDSA, no answer to RSA" else ("tlshosts.dat",)
                for f in os.listdir(hd):
                    if f.lower() in gone:
                        os.remove(os.path.join(hd, f))
            if name == "on a TT":	# the test authority again
                shutil.copy(os.path.join(srv_dir, "CACERT.PEM"), hd)
                os.remove(os.path.join(hd, "ROOTS.DAT"))
            text = run_atari(hd, cmdline, os.path.join(work, "hatari-%s.log" % name.replace(" ", "-")),
                             "MOVED.CMD" if name == "http to https" else None,
                             "TT" if name == "on a TT" else "Falcon:16")
            print("---- %s: EWGET.TTP %s" % (name, cmdline))
            print("\n".join(l for l in text.splitlines() if l.strip()))
            ok = "done (0)" in text and "200 OK" in text
            # files to and from TT-RAM in 32 KB pieces: as they are where the
            # disk driver sets _FRB (EmuTOS does), else through EWGET's own
            # 32 KB in ST-RAM (DMA reaches ST-RAM only)
            files_ok = ("files: to and from TT-RAM as they are, 32 KB at a time (_FRB cookie set" in text or
                        "files: to and from TT-RAM through EWGET's 32 KB in ST-RAM (no _FRB cookie)" in text)
            if name.startswith("Mozilla's list"):
                net = open(os.path.join(hd, "NET.LOG" if name == "Mozilla's list" else "NET2.LOG"),
                           errors="replace").read()
                m = re.search(r"(\d+) root certificates read in (\d+) ms", net)
                roots = open(os.path.join(hd, "ROOTS.DAT"), "rb").read(22)
                ok = "done (1)" in text and "isn't signed by any authority" in text and m is not None \
                     and int(m.group(1)) > 100 and roots[:10] == b"MAILROOTS2" and roots[18:22] != bytes(4)
                if m:
                    print("---- %s root certificates read from ROOTS.DAT in %s ms" % m.groups())
            elif name == "ECDSA":
                net = open(os.path.join(hd, "EC.LOG"), errors="replace").read()
                ok = ok and "ECDHE-ECDSA" in text and "elliptic curves on the DSP" in text \
                     and " tries)" in text and "passed its elliptic-curve self-test" in net \
                     and "ECDSA P-384 on the DSP" in net and "ECDSA P-256 on the DSP" in net \
                     and "the server's first answer" in net and "the handshake: " in net \
                     and "0 of 1 ECDSA signatures checked before" in net \
                     and "the answer's first bytes came" in net and "bytes decrypted" in net \
                     and open(os.path.join(hd, "EC.HTM"), "rb").read() == server.PAGE
                for l in net.splitlines():
                    if "TLS --" in l or "TLS .." in l:
                        print("---- " + l.strip())
            elif name == "ECDSA again":
                net = open(os.path.join(hd, "EC2.LOG"), errors="replace").read()
                hosts = [f for f in os.listdir(hd) if f.lower() == "tlshosts.dat"]
                ok = ok and "1 of 1 ECDSA signatures checked before" in net and "ECDSA P-384" not in net \
                     and "ECDSA P-256 on the DSP" in net and " tries)" not in text and hosts != []
                for l in net.splitlines():
                    if "TLS --" in l:
                        print("---- " + l.strip())
            elif name in ("by name", "a question lost", "no such name", "no answer"):
                log = {"by name": "DNS.LOG", "a question lost": "DNS2.LOG", "no such name": "DNS3.LOG",
                       "no answer": "DNS4.LOG"}[name]
                net = open(os.path.join(hd, log), errors="replace").read()
                host = cmdline.split("//")[1].split(":")[0]
                m = re.search(r"%s found in (\d+) ms" % re.escape(host), net)
                if name == "no such name":
                    ok = "done (1)" in text and "can't find none.test" in text and m is None
                elif name == "no answer":
                    t = re.search(r"can't find quiet\.test \(after (\d+) ms\)", text)
                    # (common's net_tos.c from 0ebdf28: a first wait of 1.5 s, then
                    # 3 s, each unanswered try in the log)
                    ok = "done (1)" in text and t is not None and int(t.group(1)) >= 4400 and m is None and \
                         len(re.findall(r"quiet\.test: no answer from nameserver", net)) == 2
                else:
                    ok = ok and m is not None and \
                         open(os.path.join(hd, "DNS.HTM" if name == "by name" else "DNS2.HTM"), "rb").read() == server.PAGE
                    if name == "a question lost":
                        # (one wait of 1.5 s, logged, then the answer)
                        ok = ok and int(m.group(1)) >= 1400 and "lost.test: no answer from nameserver" in net
                for l in net.splitlines():
                    if "DNS" in l or "HTTP" in l:
                        print("---- " + l.strip())
            elif name == "ECDSA, no answer to RSA":
                net = open(os.path.join(hd, "SIL.LOG"), errors="replace").read()
                ok = ok and "ECDHE-ECDSA" in text and "(3 tries)" in text \
                     and "no ChaCha20 here: again with every cipher" in net \
                     and "the connection was lost during the TLS handshake" in net \
                     and "ECDSA P-256 on the DSP" in net and "0 of 1 ECDSA signatures checked before" in net \
                     and open(os.path.join(hd, "SIL.HTM"), "rb").read() == server.PAGE
                for l in net.splitlines():
                    if "TLS --" in l or "HTTP" in l:
                        print("---- " + l.strip())
            elif name == "RSA and ECDSA":
                net = open(os.path.join(hd, "BOTH.LOG"), errors="replace").read()
                ok = ok and "ECDHE-RSA" in text and " tries)" not in text and "the server's key: RSA" in net \
                     and "ECDSA P-256" not in net
                for l in net.splitlines():
                    if "TLS --" in l:
                        print("---- " + l.strip())
            elif name == "through the gateway":
                ok = ok and "TLS 1.3" in text and "through the Gateway" in text \
                     and "the connection was kept open" in text \
                     and open(os.path.join(hd, "GW.HTM"), "rb").read() == server.PAGE
            elif name == "on a TT":
                net = open(os.path.join(hd, "TT.LOG"), errors="replace").read()
                ok = ok and "TLS 1.2" in text and "RSA on the 68030" in text \
                     and re.search(r"the server's key: RSA 2048 bits, its signature \d+ ms on the 68030", net) \
                     and open(os.path.join(hd, "TT.HTM"), "rb").read() == server.PAGE
                for l in net.splitlines():
                    if "TLS --" in l:
                        print("---- " + l.strip())
            elif name == "https":
                ok = ok and "TLS 1.2" in text and "the connection was kept open" in text \
                     and "RSA on the DSP" in text and open(os.path.join(hd, "PAGE.HTM"), "rb").read() == server.PAGE
            else:
                ok = ok and "after 1 redirect: https://127.0.0.1:%d/page" % HTTPS in text \
                     and "command line from C:\\MOVED.CMD" in text \
                     and open(os.path.join(hd, "MOVED.HTM"), "rb").read() == server.PAGE
            ok = ok and files_ok
            print("---- %s: %s" % (name, "ok" if ok else "FAILED"))
            fails += not ok
    finally:
        if gate is not None:
            gate.terminate()
            gate.wait(timeout=10)
        srv.stdin.close()
        srv.wait(timeout=10)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
