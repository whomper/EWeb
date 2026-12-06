#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""netbench.py: the Pi's side of NETTEST (the NetUSBee measured without
STinG). Standard Python 3, nothing installed, no root. Run it on the Pi
while NETTEST runs on the Atari:

    python3 netbench.py

It listens on port 8799, UDP and TCP, until Ctrl+C and answers the
Atari's commands, printing what each test saw:
    UDP HELLO              -> HELLO netbench 2
    UDP SINK / SINKEND     count the Atari's 'D' datagrams -> SINKSTAT bytes datagrams ms
    UDP SOURCE kbs ms size send 'D' datagrams at kbs KB/s for ms -> SOURCEEND sent ms
    UDP ECHO / ECHOEND     send each 'E' datagram back
    UDP TCPSTAT            -> TCPSTAT bytes ms, the last TCP SINK's count
    TCP "SINK\n"           count the bytes after the line until the Atari closes
    TCP "SOURCE ms\n"      send ms of bytes (each its offset's low 8 bits), then close
"""
import socket
import sys
import threading
import time

PORT = 8799
VERSION = 2


class Bench:
    def __init__(self, send, log=print):
        self.send = send          # send(bytes, addr)
        self.log = log
        self.sink = None          # [bytes, datagrams, first, last]
        self.echo = False
        self.tcp_last = (0, 1)    # the last TCP SINK: bytes, ms

    def handle(self, data, addr):
        """one datagram from the Atari; a SOURCE runs to its end here"""
        if data[:1] == b"D" and self.sink is not None:
            now = time.monotonic()
            s = self.sink
            if not s[1]:
                s[2] = now
            s[0] += len(data)
            s[1] += 1
            s[3] = now
            return
        if data[:1] == b"E" and self.echo:
            self.send(data, addr)
            return
        cmd = data.decode("ascii", "replace").split()
        if not cmd:
            return
        if cmd[0] == "HELLO":
            self.send(b"HELLO netbench %d" % VERSION, addr)
            self.log("HELLO from %s" % addr[0])
        elif cmd[0] == "SINK":
            if self.sink is None or self.sink[1]:
                self.sink = [0, 0, 0.0, 0.0]
            self.send(b"SINKING", addr)
        elif cmd[0] == "SINKEND":
            s = self.sink or [0, 0, 0.0, 0.0]
            ms = max(1, int((s[3] - s[2]) * 1000))
            self.send(b"SINKSTAT %d %d %d" % (s[0], s[1], ms), addr)
            if self.sink is not None:
                self.log("received %d datagrams, %d bytes in %d ms: %.1f KB/s"
                         % (s[1], s[0], ms, s[0] / 1024 / (ms / 1000)))
            self.sink = None
        elif cmd[0] == "SOURCE" and len(cmd) == 4:
            self.source(addr, int(cmd[1]), int(cmd[2]), int(cmd[3]))
        elif cmd[0] == "ECHO":
            self.echo = True
            self.send(b"ECHOING", addr)
        elif cmd[0] == "ECHOEND":
            self.echo = False
            self.send(b"ECHOSTOP", addr)
        elif cmd[0] == "TCPSTAT":
            self.send(b"TCPSTAT %d %d" % self.tcp_last, addr)

    def tcp(self, conn, addr):
        """one TCP connection from the Atari: SINK or SOURCE"""
        conn.settimeout(15)
        try:
            head = b""
            while b"\n" not in head and len(head) < 64:
                d = conn.recv(64 - len(head))
                if not d:
                    return
                head += d
            line, rest = head.split(b"\n", 1) if b"\n" in head else (head, b"")
            cmd = line.decode("ascii", "replace").split()
            if cmd[:1] == ["SINK"]:
                n, first, last = len(rest), (time.monotonic() if rest else 0.0), time.monotonic()
                while True:
                    d = conn.recv(65536)
                    if not d:
                        break
                    now = time.monotonic()
                    if not first:
                        first = now
                    n += len(d)
                    last = now
                ms = max(1, int((last - first) * 1000)) if first else 1
                self.tcp_last = (n, ms)
                self.log("TCP: received %d bytes in %d ms: %.1f KB/s" % (n, ms, n / 1024 / (ms / 1000)))
            elif cmd[:1] == ["SOURCE"] and len(cmd) == 2:
                ms = max(1, min(int(cmd[1]), 30000))
                # a small send buffer: what is still queued when the time is
                # up reaches the Atari soon after (Linux doubles it: 32 KB)
                conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 16384)
                buf = bytes(range(256)) * 256
                off, t0 = 0, time.monotonic()
                while time.monotonic() - t0 < ms / 1000.0:
                    off += conn.send(memoryview(buf)[off % len(buf):])
                conn.shutdown(socket.SHUT_WR)
                while conn.recv(4096):
                    pass
                self.log("TCP: sent %d bytes in %d ms" % (off, ms))
        except (OSError, ValueError) as e:
            self.log("TCP: %s" % e)
        finally:
            conn.close()

    def source(self, addr, kbs, ms, size):
        size = max(16, min(size, 1472))
        self.send(b"SOURCING", addr)
        time.sleep(0.05)
        body = bytearray(b"\x5a" * size)
        body[0:1] = b"D"
        rate = kbs * 1024.0
        t0 = time.monotonic()
        sent = 0
        while True:
            now = time.monotonic() - t0
            if now >= ms / 1000.0:
                break
            due = int(now * rate / size) + 1
            while sent < due:
                body[1:5] = sent.to_bytes(4, "big")
                self.send(bytes(body), addr)
                sent += 1
            time.sleep(0.0005)
        took = int((time.monotonic() - t0) * 1000)
        time.sleep(0.2)
        for _ in range(3):
            self.send(b"SOURCEEND %d %d" % (sent, took), addr)
            time.sleep(0.05)
        self.log("sent %d datagrams of %d bytes at %d KB/s asked" % (sent, size, kbs))


def serve(host="", port=PORT, log=print, ready=None):
    """UDP and TCP on port until the process ends"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 21)
    s.bind((host, port))
    ls = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ls.bind((host, port))
    ls.listen(4)
    b = Bench(lambda d, a: s.sendto(d, a), log=log)

    def accept():
        while True:
            conn, addr = ls.accept()
            threading.Thread(target=b.tcp, args=(conn, addr), daemon=True).start()
    threading.Thread(target=accept, daemon=True).start()
    if ready:
        ready()
    while True:
        data, addr = s.recvfrom(2048)
        b.handle(data, addr)


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else PORT
    try:
        serve(port=port, ready=lambda: print("netbench %d: listening on UDP and TCP port %d (Ctrl+C to stop)"
                                             % (VERSION, port), flush=True))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
