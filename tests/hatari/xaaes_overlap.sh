#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
#
# Another program's window over EWeb's under FreeMiNT + XaAES (the hub's
# overlap fault, 13 Dec 2026): common's WINBOX.PRG opens a green window over
# EWeb's page, and a page comes in behind it (A.HTM's refresh to B.HTM#end,
# a jump to its end). The green window must stay in front and whole (EWeb's
# menu bar is not put up again while another program's window is in front:
# under XaAES that brought EWeb in front; its page jumped to with nothing
# drawn over it), and EWeb's page around it drawn whole (pic_put's clip:
# EmuTOS's VDI clips the copies, and only the first of the window's
# rectangles came). Then EWeb's title bar clicked: the page the same.
# AERA-Atari's common/tests/xaaes (make base and build/WINBOX.PRG there
# first) and EmuTOS 1.4.
#   tests/hatari/xaaes_overlap.sh XAAES_DIR EMUTOS.IMG [WORK]
# PRG=another EWEB.PRG (the last release's, which fails it).
set -e
X=${1:?AERA-Atari\'s common/tests/xaaes}
TOS=${2:?EmuTOS 1.4 (etos512us.img)}
W=${3:-build/xaaes_overlap}
P=${PRG:-binary/EWEB.PRG}
[ -n "$PRG" ] || make binary/EWEB.PRG
make binary/EWEB.FNT
[ -f "$X/build/WINBOX.PRG" ] || make -C "$X" build/WINBOX.PRG
mkdir -p "$W.files"
cp binary/EWEB.FNT "$W.files/EWEB.FNT"
printf 'HOME=file:///C:/A.HTM\r\nNATFEATS=1\r\n' > "$W.files/EWEB.INF"
printf '<html><head><meta http-equiv="refresh" content="45;url=B.HTM#end"></head><body><p>A page that goes on to B.</body></html>' > "$W.files/A.HTM"
python3 -c "
import sys
s = '<html><body>' + ''.join('<p>Line %d of a long page, which goes on and on.</p>' % i for i in range(200))
open(sys.argv[1], 'w').write(s + '<h1 id=end>The end</h1><p>last</p></body></html>')" "$W.files/B.HTM"
# (WINBOX: 30 s after it starts, over the page: after EWeb's window)
printf '30 200 150 240 200 0 0 8 0' > "$W.files/WINBOX.TXT"
rm -rf "$W"
python3 "$X/run.py" "$W" "$TOS" "$P" --copy "$W.files/EWEB.FNT" "$W.files/EWEB.INF" \
	"$W.files/A.HTM" "$W.files/B.HTM" "$W.files/WINBOX.TXT" "$X/build/WINBOX.PRG" --cnf 'run c:\WINBOX.PRG' \
	--steps "until shown 300;until WINBOX opened 200;move 630 300;until shown file:///C:/B.HTM 120;wait 4;shot;click 320 29;wait 4;shot"
python3 - "$W/shots" <<'PY'
import sys
from PIL import Image
d = sys.argv[1]
a = Image.open(d + "/grab0001.png").convert("RGB")
b = Image.open(d + "/grab0002.png").convert("RGB")
# the green window's work area (200 150 240 200, less its frame and title)
bad = sum(1 for y in range(175, 345) for x in range(205, 435) if a.getpixel((x, y)) != (0, 255, 0))
print("xaaes_overlap: %d pixels of the green window not its own" % bad)
# EWeb's page around it, behind and then in front (the window's frame left out)
diff = sum(1 for y in range(77, 434) for x in range(8, 617)
           if not (198 <= x <= 442 and 148 <= y <= 352) and a.getpixel((x, y)) != b.getpixel((x, y)))
print("xaaes_overlap: %d pixels of EWeb's page not drawn behind it" % diff)
sys.exit(0 if bad == 0 and diff == 0 else 1)
PY
