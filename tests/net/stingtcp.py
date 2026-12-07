#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""A stand-in for the Falcon's TCP (STinG's shape: MSS 1460, a window of
2920 bytes, no window scaling, SACK or timestamps, an answer at most once
a tick) on a tun device, 10.9.0.2, the kernel's TCP the sender at
10.9.0.1. It fetches a file as EWeb does (common's conn.c, EWeb's
save_sink): drained at once while data is there, else a turn of TURN ms
(dl_idle's evnt_multi), and every BUF bytes a disk write of DISK ms when
nothing is read; --update no for a TCP that sends no window update when
its window opens, --loss for frames lost at the Atari. It prints the time
and what the sender did (zero-window probes, stalls).

It needs /dev/net/tun and root (it makes tun9). tests/net/stingrun.py
runs it Direct and through webgate (the hub, 7 Dec 2026: a download
through the Gateway slower than Direct; at tick 20 ms it gives NETTEST
3's 142 KB/s, its window 2920 bytes).

    tests/net/stingtcp.py --port PORT [--proxy --hosthdr HOST:PORT] [...]"""
import argparse, fcntl, os, random, select, socket, struct, sys, time

ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, required=True)
ap.add_argument("--path", default="/file")
ap.add_argument("--host", default="10.9.0.1")
ap.add_argument("--hosthdr", default=None)
ap.add_argument("--proxy", action="store_true", help="absolute URL (through webgate)")
ap.add_argument("--win", type=int, default=2920)
ap.add_argument("--mss", type=int, default=1460)
ap.add_argument("--turn", type=float, default=20)
ap.add_argument("--buf", type=int, default=256 * 1024)
ap.add_argument("--disk", type=float, default=1000)
ap.add_argument("--update", choices=["yes", "no"], default="yes", help="window update when the app reads")
ap.add_argument("--tick", type=float, default=20, help="STinG answers at most once a tick (ms)")
ap.add_argument("--loss", type=float, default=0, help="share of data frames the Atari loses")
ap.add_argument("--limit", type=float, default=120)
a = ap.parse_args()

TUNSETIFF = 0x400454ca
fd = os.open("/dev/net/tun", os.O_RDWR)
fcntl.ioctl(fd, TUNSETIFF, struct.pack("16sH", b"tun9", 0x0001 | 0x1000))
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
def ifreq_addr(ip):
    return struct.pack("16sH2s4s8s", b"tun9", socket.AF_INET, b"\0\0", socket.inet_aton(ip), b"\0" * 8)
fcntl.ioctl(s, 0x8916, ifreq_addr("10.9.0.1"))        # SIOCSIFADDR
fcntl.ioctl(s, 0x891c, ifreq_addr("255.255.255.0"))   # SIOCSIFNETMASK
flags = struct.unpack("16sh", fcntl.ioctl(s, 0x8913, struct.pack("16sh", b"tun9", 0)))[1]
fcntl.ioctl(s, 0x8914, struct.pack("16sh", b"tun9", flags | 1 | 0x40))  # UP|RUNNING

ME, HIM = socket.inet_aton("10.9.0.2"), socket.inet_aton(a.host)
SPORT = random.randint(20000, 60000)

def csum(b):
    if len(b) % 2:
        b += b"\0"
    t = sum(struct.unpack("!%dH" % (len(b) // 2), b))
    while t >> 16:
        t = (t & 0xffff) + (t >> 16)
    return ~t & 0xffff

def send(seq, ack, flg, data=b"", win=None, opts=b""):
    w = (max(0, a.win - len(buf)) if "buf" in globals() else a.win) if win is None else win
    off = (20 + len(opts)) // 4
    tcp = struct.pack("!HHIIBBHHH", SPORT, a.port, seq & 0xffffffff, ack & 0xffffffff, off << 4, flg, w, 0, 0) + opts + data
    c = csum(ME + HIM + struct.pack("!BBH", 0, 6, len(tcp)) + tcp)
    tcp = tcp[:16] + struct.pack("!H", c) + tcp[18:]
    ip = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(tcp), 0, 0x4000, 64, 6, 0, ME, HIM)
    ip = ip[:10] + struct.pack("!H", csum(ip)) + ip[12:]
    os.write(fd, ip + tcp)

def recv(timeout):
    r, _, _ = select.select([fd], [], [], max(0, timeout))
    if not r:
        return None
    p = os.read(fd, 65536)
    if p[0] >> 4 != 4 or p[9] != 6:
        return "other"
    ihl = (p[0] & 15) * 4
    t = p[ihl:]
    sp, dp, seq, ack, off, flg, win = struct.unpack("!HHIIBBH", t[:16])
    if dp != SPORT:
        return "other"
    return seq, ack, flg, win, t[(off >> 4) * 4:]

FIN, SYN, RST, PSH, ACK = 1, 2, 4, 8, 16
iss = random.randint(0, 1 << 30)
t0 = time.monotonic()
send(iss, 0, SYN, opts=struct.pack("!BBH", 2, 4, a.mss))
while True:
    p = recv(3)
    if p is None:
        send(iss, 0, SYN, opts=struct.pack("!BBH", 2, 4, a.mss)); continue
    if p == "other": continue
    seq, ack, flg, win, data = p
    if flg & SYN and flg & ACK:
        break
rcv_nxt = seq + 1
snd_nxt = iss + 1
target = ("http://%s%s" % (a.hosthdr, a.path)) if a.proxy else a.path
req = ("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: EWeb\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n"
       % (target, a.hosthdr or a.host)).encode()
send(snd_nxt, rcv_nxt, ACK | PSH, req)
snd_nxt += len(req)

buf = bytearray()          # in STinG, unread
got = 0                    # read by the app
since_disk = 0
app_at = time.monotonic()  # when the app next looks
probes = 0; zero_at = None; stalls = []; ooo = 0; fin = False; hdr = None; clen = None
last_adv = a.win
need_ack = False; next_tick = 0.0
def room():
    return max(0, a.win - len(buf))
while True:
    now = time.monotonic()
    if now - t0 > a.limit:
        print("LIMIT"); break
    # the app's turn
    if now >= app_at:
        if buf:
            n = len(buf); got += n; since_disk += n; del buf[:n]
            if hdr is None:
                pass
            if a.update == "yes" and last_adv < a.mss and room() >= a.mss:
                need_ack = True
            if since_disk >= a.buf:
                since_disk -= a.buf
                app_at = now + a.disk / 1000.0
            else:
                app_at = now  # straight on while data comes
        else:
            if fin: break
            app_at = now + a.turn / 1000.0
    if need_ack and time.monotonic() >= next_tick:
        send(snd_nxt, rcv_nxt, ACK); last_adv = room(); need_ack = False
        next_tick = time.monotonic() + a.tick / 1000.0
    wait = app_at - time.monotonic() if not buf else 0.0005
    if need_ack:
        wait = min(wait, next_tick - time.monotonic())
    p = recv(wait)
    if p is None or p == "other":
        continue
    seq, ack, flg, win, data = p
    if flg & RST:
        print("RST"); break
    if data and a.loss and random.random() < a.loss:
        continue
    if data:
        if seq == rcv_nxt and len(data) <= room():
            buf += data; rcv_nxt += len(data)
            if zero_at is not None:
                stalls.append(time.monotonic() - zero_at); zero_at = None
        elif seq == rcv_nxt and room() == 0:
            probes += 1
        elif seq == rcv_nxt and len(data) > room():
            k = room(); buf += data[:k]; rcv_nxt += k
        elif (seq - rcv_nxt) & 0xffffffff > 0x7fffffff:
            if len(data) == 1: probes += 1   # (Linux's probe: an old byte)
        else:
            ooo += 1
        need_ack = True
        if room() == 0 and zero_at is None:
            zero_at = time.monotonic()
    elif not (flg & (FIN | SYN)) and seq == rcv_nxt - 1 or (seq - rcv_nxt) & 0xffffffff > 0x7fffffff:
        probes += 1; need_ack = True
    if flg & FIN and seq + len(data) == rcv_nxt and not fin:
        rcv_nxt += 1; fin = True; send(snd_nxt, rcv_nxt, ACK | FIN); snd_nxt += 1
T = time.monotonic() - t0
stalls.sort()
print("bytes %d time %.1f s rate %.1f KB/s probes %d zero-window stalls %d (median %.0f ms, longest %.0f ms, total %.1f s) out-of-order %d"
      % (got, T, got / 1024 / T, probes, len(stalls), 1000 * stalls[len(stalls)//2] if stalls else 0,
         1000 * stalls[-1] if stalls else 0, sum(stalls), ooo))
