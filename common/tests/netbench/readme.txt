NETTEST 2: the NetUSBee measured without STinG, with TCP
========================================================

What it tells: how fast the NetUSBee (or an EtherNEC) can move data
between the Atari and the Pi with a small network stack of its own in
place of STinG: the card alone, the Internet checksum in C and in 68030
assembly, UDP both ways (every packet's checksum checked, as a stack
would), and real TCP both ways. The TCP figures are the ceiling a faster
driver or network layer could reach on this card.

On the Pi
  Copy netbench.py to the Pi (or download nettest.zip there with curl
  and unzip it) and run it in a terminal:
      python3 netbench.py
  It needs nothing installed and no root. It listens on port 8799, UDP
  and TCP, until you press Ctrl+C, and prints what it sees. NETTEST 2
  needs this netbench.py (version 2), not NETTEST 1's.

On the Atari
  1. Boot without STinG: hold Control while booting, or move STING.PRG out
     of AUTO. (NETTEST refuses to run while STinG is loaded: both would
     drive the card.)
  2. Copy nettest.tos anywhere and run it from the desktop.
  3. Type this Atari's address and the Pi's address (Return keeps the one
     shown). They are kept in NETTEST.INF beside the program.
  It takes about two minutes. Press a key at the end.

Send back
  NETTEST.LOG, which it leaves beside the program.
