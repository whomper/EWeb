# Notes for working on EWeb

EWeb is the AERA family's web browser for the Atari Falcon, tuned for a DFB1 (68030 at 50 MHz, FPU,
128 MB of TT-RAM): `EWEB.PRG`, a browser of the document web (text and pictures; forms come next), with the design
(`docs/DESIGN.md`) and the first milestone's measuring tools. The other AERA apps (ECal, EContact,
EMail, EFTP, EHypView, ClaudeST) are meant to look and behave as one family, and EWeb is one of them.

## For every AERA app

These come from AERA-Atari's repo template and are the same in every app's CLAUDE.md.

- **Follow the AERA Atari app guidelines** ([ATARI-APP-GUIDELINES.md](https://github.com/whomper/AERA-Atari/blob/main/standards/ATARI-APP-GUIDELINES.md)). Pay most
  attention to:
  - About box
  - family shortcuts
  - PRG/ACC rules
  - context menus
  - VA_START, help, alerts
  - INF location

  When a change touches one of these, do it the guideline's way, even if the old code here did it
  differently.
- **Speed is set by the stock machines** (decided 26 Oct 2026; the guidelines' "Speed"): an 8 MHz ST
  and a stock Falcon (`ST`, `ST-1`, `Falcon-4`), not the DFB1. Design and code for them: draw only
  what changed, keep the 68000's slow operations out of inner loops, do work once. A change to
  drawing, a loop over the data or the start gives its `AESGAP` stretches on `ST` and `Falcon-4`,
  before and after, in its commit message. A GEM release passes the speed rig within the
  guidelines' times.
- **Shared code lives in [AERA-Atari](https://github.com/whomper/AERA-Atari).** Files under `common/` come from it. Change them
  there, not here, and pull them in with `tools/sync-common.sh`. A fix made only in this repo will drift
  again.
- **Build and test before every push:** `make` with no warnings and `make test`, plus this repo's
  own checks (below): `make itest` when network code changed, the Hatari rigs in `tests/hatari/` when
  the GEM side changed.
- **Versions and releases:** `VERSION` changes only in a release commit. A release: `tools/bump.py`,
  commit, push, then run the Release workflow on `main` with the notes (or push a tag `vX.Y` made with
  `git tag -a`); it tests, builds, tags vX.Y and publishes each file and the zip as a GitHub Release.
  A build must leave every tracked file unchanged and shows the version in `VERSION` as it is (there is
  no `-dev` label). Don't
  commit built programs, help files or certificates (`binary/`, `dist/`). Never reuse a number.
- **Only formal releases leave the build machine.** The owner gets vX.Y releases made by the Release workflow from
  `main`, nothing else: no test builds, no CI artifacts, no builds from a branch.
  Work lands on `main`; to try a fix on real hardware, release it. If a release doesn't work, fix
  forward: a new release with the next number, before any other work; never a rollback (decided 7 Nov 2026).
- **Fewer releases, each carrying more** (decided 26 Nov 2026; guidelines 1.2): no release for every single
  fix or feature. Changes gather on `main` and go out together when a body of work is complete, as one
  candidate through the gate and the AERA Orchestrator's family check. Only a data-loss, security or crash fault goes
  out on its own at once, with only that fix. No splitting a body of work across releases to send part
  of it sooner (the owner, 6 Dec 2026, after 1.37 went out without the bookmarks' grid: "combine all code
  moving forward and prioritize complete single releases"): a feature ships whole, with the fixes made
  meanwhile, in one release.
- **Releases go out without asking the owner** (his decision, 23 Oct 2026; guidelines 1.2), through the
  regression gate (decided 17 Nov 2026: EWeb has users, so every configuration is tested and no
  speed is lost; guidelines 1.2, AERA-Atari's standards/TEST-MATRIX.md gate table). Every code
  candidate, in this order:
  1. this repo's checks pass, and the help file is up to date with the candidate (decided 12 Dec 2026;
     AERA-Atari f2caf18, the guidelines' 1.2): `docs/GUIDE.md` and `docs/front.json` checked against what
     the candidate does, and the candidate message says so with the commit;
  2. the rigs this file asks for pass on the gate's core six (decided 30 Nov 2026: AERA-Atari's
     standards/TEST-MATRIX.md, "The regression gate's six"), on the reference TOS images and NVDI
     (EmuTOS is no evidence for a release), each named in the report with `describe()`: the reference
     configuration (Falcon-4:256, TOS 4.04, NVDI), Falcon-4:16 without NVDI, ST:mono with TOS 1.04
     (`EWEBST.PRG`), TT:ttmed, MiNT + XaAES (common's `tests/xaaes --machine tt`), and the accessory's
     first and second boot (`tests/hatari/acc.py`), one boot with NatFeats off folded into one of them.
     The other rows run when the change touches what they test, the report naming the trigger: the
     FireBee stand-in when the ColdFire build changes; the network paths (Direct, the Gateway,
     MiNTnet) when network code, the gateway service or `TLS.OVL` changes; ST:med, ST:low, STE and
     ST-1 when drawing on a 68000, memory or the start changes; Falcon:65536, TT:ttlow and TT with
     NVDI when drawing, colors or the palette change; the 68060 and ext2 when 68030-specific code,
     the overlays, file names or file access change. Where in doubt, the row runs; a sync of `common/`
     alone triggers no row beyond the six. How deep each runs (decided 30 Nov 2026: TEST-MATRIX's
     "How deep each rig runs"): one boot per rig per configuration, a second only to confirm a
     failure; the long checks (`make sites`, `make fuzz`, a whole-corpus or long network run) once,
     and only when their code changed; nothing run again for a commit of docs or rigs alone. This
     repo's own checks (`make itest`, `hatarigui` and the others this file names) stay as they are;
  3. the paired speed run against the last release (one interleaved pair per row, more only for a row
     the first flags: TEST-MATRIX, 30 Nov 2026), at the shipped
     layout (`build/prof`, common's `profpad.py`), on the reference configuration (Falcon-4:256, TOS 4.04, NVDI), `Falcon-4:16` and
     `ST:mono`: no row slower beyond a tick; fix it first, and only the owner accepts one;
  4. the candidate commit and the results sent to the AERA Orchestrator, whose family check (the real programs
     together) answers go or the faults it found;
  5. only then the release. Then give the owner the link in one line, with anything he has to do, and
     send the AERA Orchestrator the link.

  A fault a user reports becomes a case in the rigs, in the release that fixes it (as
  `tests/aranym/mintnet.py` for 1.20's).
- **Who decides what** (decided 31 Oct 2026; the guidelines' "Who decides what"). The owner's part, put
  to him before the work as a decision with a short context:
  - new programs and ideas, their core capabilities, and how they work with the other programs;
  - the user experience: the look, the layout, the way through a task, the words, the icons, the
    defaults;
  - phases: work stays inside the phase he approved; at its end, one phase report (what it set out
    to do, what was done with the release links, what is left, the next phase as a proposal), and
    the next phase starts when he says so;
  - priorities and conflicts between programs or sessions (through the AERA Orchestrator, with its options and
    recommendation);
  - packages on the Pi and ports.

  How it is made is the team's, without asking: code, structure, shared code, tests, measurements,
  fixes, docs and releases inside an approved phase.
- **No app tests itself with another AERA program or accessory** (decided 8 Nov 2026; the guidelines'
  1.2): its tests and rigs run it alone, with nothing else of the family loaded beside it, started by
  it or fetched for it. Shared code taken as source (`common/`, `gateway/`) is the app's own. The
  AERA Orchestrator's family checks run the programs together.
- **Every new source file starts with the SPDX line and copyright** (see any `.c` file); a generator
  writes them into the files it makes.
- **The name** reads "AERA | Erez Yaary" wherever it is given: copyright lines
  (`Copyright (C) 2026 AERA | Erez Yaary`), the About box, the help file's `@author`, the docs, and as
  the author of every commit: `git commit --author="AERA | Erez Yaary <yaary@me.com>"`, with Claude as
  the signing committer, so GitHub shows the commits as Verified (AERA-Atari,
  `standards/GITHUB-IDENTITY.md`).
- **Never commit:**
  - real addresses from the owner's network: use `192.168.1.x`, `PI_IP`, `ATARI_IP`
  - passwords, session keys, `.KEY` / `.INF` files from a test run
  - photos that still carry EXIF/GPS data
- **README:** a front page, not the manual (the guidelines' 1.4, decided 9 Nov 2026): about 600 words and
  100 lines, in the template's order (the sentence, up to ten one-line Highlights, the screenshot,
  Getting started, The Gateway in one paragraph, Building, Source in a few lines, Tests in one line,
  License, the family footer). The rest goes in `docs/` (FEATURES.md, GATEWAY.md, SOURCE.md, TESTS.md,
  GUIDE.md, DESIGN.md), linked. Use US English (the guidelines' 1.8, decided 25 Dec 2026).

## Talking with the owner

His rule for the whole family (from the AERA Orchestrator, "the hub" until 1 Dec 2026; 18 Oct 2026): no progress or in-between messages; write
to him only when he has to decide something, with a short context and the decision. Analysis and
findings: the information, your assessment, and what he should do, nothing more. Messages to the
AERA Orchestrator stay complete, with the evidence.

- **Messages to the owner** (decided 12 Dec 2026; the guidelines' "Messages to the owner"): only when a
  milestone is reached (a release out, a phase done, a body of work finished), an analysis has reached its
  conclusion, or the owner has a decision to make. No intermediate steps or progress logs; work between
  milestones goes to the hub. A turn that reaches none of these (a rig ended, a message read) ends with no
  text at all: no "still running" or "nothing needs your decision" line, never the same status twice.

## EWeb

- **The design is `docs/DESIGN.md`:** the owner's decisions, what was measured, and the plan. Keep it
  true: when a measurement or a decision changes, change it there in the same commit.
- **Better than every other Atari browser, and the fastest code** (the owner's rule, 19 Oct 2026):
  each part is measured (68030 instructions on the page set, then the emulated Falcon and his DFB1)
  and made as fast as the machine allows. The DSP takes any work it does faster than the 68030, and
  the code is tuned for the 68030; so there are two releases, `EWEB.PRG` (68030) and the ST edition
  `EWEBST.PRG` (68000). DESIGN.md, Decisions.
- **NetSurf's code or fresh code** (the owner's rule): each part uses NetSurf's version unless fresh
  code written for a fast 68030 is faster on the page set and at least as standards-compliant. Port
  NetSurf's part first, measure it, and only then write a replacement.
- **`third_party/netsurf/`** holds five NetSurf libraries (MIT) at the commits its README lists. Don't
  edit them on their own: a change also goes in `third_party/netsurf/patches/` as a patch against
  upstream (git am applies it; the owner takes no part in NetSurf's development, so nothing is sent
  to NetSurf) and in its README with the reason, so an update can carry it.
  Their generated sources are made in `build/gen` (perl, gperf), never committed. NetSurf's own core
  is GPL-2.0-only: taking any of it is the owner's call (DESIGN.md, Open questions).
- **The Atari build is freestanding**, on `common/`'s runtime; `atari/include/` and
  `atari/libc_extra.c` add only what NetSurf's libraries need beyond it. Every build (Linux too) leaves
  out iconv, so the code measured is the code the Falcon runs.
- **Measuring** (tests/bench): `tests/bench/pages.sh` fetches the page set into `build/pages`;
  `make bench68k` and `tools/count68k.sh` (QEMU with plugins, from `tools/build-qemu.sh`) count
  68030 instructions, `tools/prof68k.py` shows where they go function by function, and
  `build/m68k/docparse` is the HTML parse as `EWEB.PRG` does it (on the Atari's heap); `tests/bench/measure.py` does the whole set; `drawbench -m` prints the heap (the Atari's allocator) after parsing, styling and layout, and its peak; `tests/bench/hatari.py` times
  `NSBENCH.TTP` on an emulated 32 MHz Falcon; `tests/bench/picbench.py` times a picture decoded
  and dithered as EWeb does it: `PICBENCH.TTP` (as `EWEB.PRG`, on the 68030 and with the DSP) on
  the Falcon, `PICBST.TTP` (as `EWEBST.PRG`) on the cycle-exact 8 MHz ST; `tests/bench/pagest.py` times
  `PAGEST.TTP` (`tests/bench/pagebench.c`: a page parsed, styled, laid out and drawn on the monochrome
  screen as `EWEBST.PRG` does it; the news page by default) there too, `--profile OUT` naming where its
  cycles go and `--draw` from the drawing's start only.
  **The stock machines' speed** (the bullet above): `make hatarispeed` (`tests/hatari/speed.py` on
  common's `tests/speed`) does the user's actions on the stock Falcon (`Falcon-4:16`, `--nvdi` under
  the reference NVDI) and the 8 MHz ST (`ST:mono`) and prints each one's longest stretch between event
  calls against the guidelines' time, from `build/prof`'s `EWEB.PRG` and `EWEBST.PRG` (common's
  `gem.c` with `AES_PROFILE=20`, linked at the shipped programs' places modulo 256 by `common/tools/profpad.py`,
  which fails the build where it can't; `--prg DIR` times another build, the one before a change). Its
  `AESGAP` lines in the Hatari log name each stretch (`gap_event`, `gap_tag`, `gap_stage` in `ui/`).
  The rigs read EWeb's events through NatFeats, which EWEB.PRG probes only where `EWEB.INF` has
  `NATFEATS=1` (decided 15 Nov 2026: common's `nf.S`): every rig that reads them writes that line;
  the measuring tools (`tests/bench/plat_tos.c`, `tests/net/main_tos.c`) and the speed build have
  `nf_on` 1.
- **Before pushing:** `make` and `make test` (AddressSanitizer and UBSan on the sample and news pages, the
  Hebrew pages in every Hebrew encoding, `tests/hebrew`, and the input stream, `tests/input`); after a
  change to the parser or its build, `tests/html5lib/fetch.sh` and `make h5test` (EWeb's parser and
  Hubbub against the Web Platform Tests' tree-construction tests, here and as 68030 code: EWeb's
  must keep all but the six scripted ones), and after one to libparserutils' input, `make hebtest68k`
  too.
- **Every page the owner sends to be fixed becomes a test** (decided 21 Nov 2026: each such
  page is kept in a test that shows the layout isn't broken again), in the same commit as the fix: a small fresh page that shows the fault, in `tests/layout`
  (or the test of the part it is in), and the site itself, a line in `tests/sites/sites.txt` recorded
  with `tests/sites/run.py ... --record NAME` (`tests/sites/replay.py`: every answer kept, replayed
  with nothing fetched) into the private EWeb-sites repository (`SITES=`, `../eweb-sites/sites`;
  the pages are their authors', never in this repo), its display list kept with it. `make sites`
  lays out each one from its recording, holds it to its list and draws it under AddressSanitizer:
  run it after any change to the parser, the CSS, the document, the layout or the drawing, and
  for every release (the gate's first step); a list changed on purpose is looked at, then kept with
  `--update` and committed in EWeb-sites.
- **EWeb's network code** is `src/net/` (URL parser, HTTP client, gzip) on `common/`'s connections and TLS,
  with `src/plat.h` (`atari/plat_tos.c`, `tests/host/plat_posix.c`); `tests/net/ewget.c` is `EWGET.TTP`.
  After changing it: `make test` (nettest, the fuzz seeds and finds), `make itest`, `make urltest`
  (`tests/url/fetch.sh` first) after a change to `url.c`, and `make hatarinet` for the Atari side
  (`tests/aranym/mintnet.py` too after a change to common's MiNTnet side, `net_tos.c`); run
  `make fuzz` for a while after a change to a parser, and keep what it finds in `tests/fuzz/found`.
  On the Atari the TLS code (common's `tls.c`, BearSSL, the DSP's RSA and elliptic curves, the
  68030 assembly) is the family's `TLS.OVL` (`common/tlsovl`, copied to `binary/` and shipped beside
  `EWEB.PRG`), loaded at the first Direct secure connection by `common/atari/tls_ovl.c` with
  `common/ui/dsp_ovl.c` (EWGET.TTP's too): change it in AERA-Atari and test it there
  (`common/tests/ec`, `common/tests/tls030`, `common/tests/tlsovl`); `make hatarinet` runs it here
  (the DSP, ECDSA, the gateway, and "on a TT" without a DSP). The host builds keep `tls.c` and
  BearSSL linked in.
  The Pi gateway (Settings > Gateway: `FALCON=0`, `GATE=`, `GATEPORT=`; EWGET `-g`, ewrender `-W`) is AERA-Gateway's `webgate.py`, whose
  protocol EWeb's session owns (AERA-Gateway's owner session commits it): `make itest` and `make
  hatarinet` run it from EWeb's read-only `gateway/` copy (`tools/sync-gateway.sh`; `WEBGATE=` for another).
  Its `--browser` (snapshots: View > Through the Pi's browser, `SNAPSHOT=`, ewrender `-R`; live view:
  `http://webgate/live`) is tested by `make itest` with a stand-in for webgate-ext. A press in a
  snapshot (DESIGN.md, Presses in a snapshot: `br_press`, `src/browse/press.c`, `page_press` in
  `ui/main.c`) is done in the Pi's browser and only what changed comes back: after changing it,
  `make test` (`presstest`, `tests/browse/press.py`: ewrender `-R -K ID` through a stand-in webgate)
  and `make hatarigui`.
  Every Hatari rig boots the family's machines (`common/tools/machines.py`): the reference TOS 4.04 from
  `~/.aera/tos` when it is there (never in git, never sent anywhere), else EmuTOS 1.4, which is no
  evidence for a release: the regression gate (above) runs them on his TOS images and NVDI.
- **The browser** is `EWEB.PRG`: `ui/` (its GEM side, after EFTP's: the window and toolbar in
  `win.c` with the throbber (`ui/throbber.h` from `tools/mkthrobber.py`) and the icons (`ui/tbicons.h`
  from `tools/mktbicons.py`: each as it is, grayed and lit under the mouse), the page on the screen in every mode through ST RAM in `screen.c`, `main.c`'s menus, keys,
  `EWEB.INF` next to the program and the idle loop that lets Esc stop a load), on `src/browse`
  (addresses, loading, history, EWeb's own pages), `src/doc` (EWeb's HTML parser `html.c`, the
  document's memory, the UA sheet, HTML's hints), `src/layout` (fresh: boxes, lines, floats, tables, flexbox, grid, a display list) and `src/gfx` (`EWEB.FNT`,
  drawing into memory). **The accessory** `EWEB.ACC` is the same file (decided 26 Nov 2026; DESIGN.md, The accessory: EWEB.ACC),
  told apart by crt0's `_is_acc`, only where there is TT RAM (decided 27 Nov 2026; elsewhere common's
  `acc_tt_alert` on AC_OPEN, nothing taken): its heap from TT RAM before the first event call (`acc_boot`
  in `ui/main.c`, common's `accmem.c`; all but `TTLEAVE=`), its ST RAM a pool of its own (`ui/stpool.c`:
  `st_alloc` in `screen.c`, `pf_st_alloc` in `atari/plat_tos.c`), a session from AC_OPEN or VA_START
  (`acc_wait`) to the last window closed or AC_CLOSE (`win_handles_gone`, `quit_box_off`), no file open
  across an event call (`dc_keep_shut`, `br_save_shut`), the toolbar's menu for the menu bar (`acc_menu`,
  win.c's `win_menu_button`; titles, then items: decided 27 Nov 2026), `EWEB.INF` in the boot drive's root
  with `FOLDER=` (the guidelines' 6.1, the program's too), `twin.c` beside EWEB.PRG. After changing it:
  `tests/hatari/acc.py` (the Falcon with TT RAM: the Desk entry, ^U, the toolbar's menu, VA_START from
  `VASEND.PRG` and AC_CLOSE; the stock Falcon's alert; its `settings` group: the memory shares and the
  one `EWEB.INF`, read again at each opening and merged at each save, `settings_reload`, `settings_merge`). `tests/host/ewrender.c` draws a page or
  URL as EWeb would (a PNG, or `-d` the display list). After changing the layout or the document:
  `make test` (`tests/layout`: when a list changes on purpose, look at the pages with ewrender, then
  `tests/layout/run.py EWRENDER FNT --update`); after the GEM side, `make hatarigui` (Hatari, Xvfb,
  xdotool), and look at its screenshots in `build/gui`; after anything that reads or writes files,
  `make hatarifiles` (each case's opens and lookups against its budget: the guidelines' 6.5), and
  after changing where EWeb finds its own files (`work_dir`, common's `app_dir`),
  `tests/hatari/appdir.py` (EWeb started by another program: common's test launcher, as a
  program that opens a link starts it). EWeb's tests run EWeb alone, with no other AERA program or
  accessory loaded, started or fetched (decided 8 Nov 2026, the guidelines' 1.2): the AERA Orchestrator's family
  checks run them together.
  **Screens deeper than the Falcon's** (a card's 15, 24 or 32 bits under NVDI or fVDI; DESIGN.md):
  the page drawn in 5-6-5 and each row widened to the screen's form (common's `ui/tcpix.c`, `make` in
  `ui/screen.c`), or on 8 bits a color (24 or 32) drawn at 32 bits (`bpp` 32 in
  `src/gfx/canvas.c`, `DEEP(c)`, none in `EWEBST.PRG`; `tc_row32`), the form seen by drawing
  pure colors and reading them back (`seen_form`): after changing them, `make test`
  (common's `tests/tcpix`, built as `tctest`; `tests/layout/deep32.py`: ewrender `--deep`) and `tests/aranym/deep.py`
  (ARAnyM with fVDI at 32, 24 and 16 bits under FreeMiNT and XaAES; `apt install aranym`).
  **Dialogs** have the AES's 3D look where it has one (the guidelines' 5.6: common's `dlg_3d`,
  called by `db_end` in common's `dlgbuild.c`; Settings is the family's, common's `settings.c`, its pages
  `page_*` in `ui/dialogs.c`; no setting for it, 27 Oct 2026; Esc empties a field,
  Undo cancels: 3.5): after changing them, `make hatarigui` (its `dialogs` group: TOS 4.04 and
  EmuTOS in 3D, the ST's TOS 1.04 flat). Where the AES runs several programs at once (MiNT, MagiC) alerts
  are the AES's and dialogs its windows (the guidelines' 3.5: `dlg_band`, `dlg_open`, `dlg_close`,
  `dlg_draw` in `ui/dialogs.c`; `dlg_redraw_hook` in `main.c`): after changing a dialog, run it
  under FreeMiNT + XaAES too (AERA-Atari's `common/tests/xaaes`, `run.py`): open it, move it by
  its title bar, close it with its closer and with Esc. After changing how EWeb draws while another program's window lies over its own
  (the rectangle list, the page kept off the screen, the menu bar: `ui/front.c`),
  `tests/hatari/xaaes_overlap.sh` (common's `WINBOX.PRG` over the page under XaAES). **A box's scroll bars** (overflow auto or scroll) are the AES's
  (the guidelines' 5.1: common's `panebar`, as wide and high as `pb_width`/`pb_height`,
  `LAYOUT_OPT.sbar`; drawn by `draw_box_bars` in `ui/win.c` over the page's copy, pressed through
  `pb_click`; ewrender `-a W,H`): after changing them, `make test` and `make hatarigui` (its
  `boxes` group).
- **Forms** are `src/doc/form.c` (each control's state, kept with the document; what a form sends,
  after the HTML Standard), drawn from that state by `src/gfx/canvas.c` (DL_CTL items, Hebrew right
  to left), sent by `br_submit` (`src/browse`), edited in `ui/win.c`. After changing them: `make test`
  (`tests/forms/cases.txt`, worked out from the standard; `tests/layout/tick.py`: a checked box's tick
  drawn as big as the box, `tick` in `canvas.c`, the owner's photo of 10 Dec 2026), `make itest`
  (`/site/form.html`), `make hatarigui`.
- **Cookies** are `src/net/cookie.c` (RFC 6265bis; hooked into `http.c` by `src/browse`), kept in
  `COOKIES.TXT` next to `EWEB.PRG`, values encrypted with `EWEB.KEY` (common's `secret.c`), each kept sealed as its bytes and decrypted
  only when first sent (`plain`: 3,000 decrypted at a start were 114 M 68030 instructions), the store held
  to the cookie jar's size (`ck_max_bytes`, Settings > General, `COOKIEKB=`, 192 KB; decided 28 Nov 2026;
  not in the ST edition), the least used first, in one sort (`trim`, `by_use`): read
  once when needed, written once at quit (6.5). EWEB.PRG's log has no query, cookie or field (7.3). A Mac's Safari cookies come in by
  File > Import cookies... (decided 27 Nov 2026): `tools/safari-cookies.html` on the Mac (a page in any
  browser, nothing sent anywhere: Safari's `Cookies.binarycookies` read in it, the sites checked, Select all
  and Unselect, saved as Netscape's `safari-cookies.txt`; the owner's choices of 27 Nov 2026) or
  `tools/safari-cookies.py` in the Terminal (Python's standard library, the sites named only, never
  `cookies.txt`), `ck_import` in `cookie.c` (each line as its site's Set-Cookie; `ck_import_start` for a
  file in pieces; `ck_import_end` keeps it or, stopped, puts the store back as it was: its cookies `pending`,
  the older ones it replaced or squeezed out kept `aside`), `ui/ckimport.c` (the family's file dialog, EWeb's own
  store refused, the file read in 32 KB pieces, its lines in turns of the event loop, `busy_turn` in `ui/main.c`,
  "Importing cookies... N%" and the bar in the status line, Esc, Undo or Stop stopping it; the owner, 28 Nov
  2026; then the offer to delete the file). After changing them: `make test` (`tests/net/cookies.txt`,
  `tests/cookies/safari.py`, `tests/cookies/page.py`: the page in Chromium), `make hatarigui` (browse: the
  import stopped with Esc, then whole), `make fuzz` for a while
  (`fuzz_cookie`, which imports its input too), `make itest` (`/site/cookie/`), `make hatarifiles`.
- **Saved passwords** (decided 10 Dec 2026; DESIGN.md, Saved passwords) are `src/browse/passwd.c`
  (`passwords.dat` next to `EWEB.PRG`: each login's origin in the clear, its user name and password
  sealed with common's `tlscrypto`, `tlsc_aead`, under a key made from the master password by
  `tlsc_pbkdf2_*`, as many iterations as 1.5 s does where it is made; the CSV import `pw_import_csv`),
  `src/browse/pwpage.c` (`about:passwords`, its Delete and Remove only from itself) and `ui/pwui.c`
  (`pw_submit` before a form is sent, `pw_loaded` after the page: the offer, then the fill; the master
  password by common's `askpass_said`, once a session; File > Import passwords..., `passwords_import`;
  a snapshot's form too, and after a press, `pw_changed`; a field's Fill saved login..., `pw_popup`, kept out of win.c for its speed:
  the owner, 12 Dec 2026); not in the ST edition. After changing them: `make test` (`tests/browse/pwtest.c`),
  `make hatarigui` (browse: `/site/login.html`), `make hatarifiles`.
- **Bookmarks** are `src/browse/bookmark.c` (`BOOKMARK.HTM` next to `EWEB.PRG`, Netscape's bookmark
  file; read once a start for the Bookmarks menu, one safe save at each change), listed on
  `about:bookmarks` (`src/browse`). The menu lists as many as fit in the AES's buffer for what is
  under a drop-down, a quarter of the screen (`bm_items` in `ui/main.c`; a bigger one bombed, a
  user's Safari bookmarks, 4 Dec 2026). After changing them: `make test` (`tests/browse/bmtest.c`),
  `make hatarigui`, `make hatarifiles`, and `tests/hatari/bmmenu.py` after changing the menu.
  `about:bookmarks` is a grid (decided 5 Dec 2026; DESIGN.md, A grid of tiles): `bmg_page` in
  `src/browse/bmgrid.c`, a section a folder (`bm_folders`), each site's icon from `src/browse/bmicon.c`
  (`BMICONS\` next to `EWEB.PRG`, its list `icons.txt`) fetched at rest by `br_icons_step`, driven by
  `icons_step` in `ui/main.c` (`bgicons`: no throbber, the user's events stop it; the accessory
  shows those `EWEB.PRG` fetched and looks for more only while its window showing them is in front,
  `acc_icons_ok`: the owner, 10 Dec 2026; `tests/hatari/acc.py`'s `icons` group); not in the ST
  edition, whose `about:bookmarks` is `browse.c`'s list. On the Atari both are
  `EWEBBM.OVL` (1.38: `atari/bm_ovl.c`, common's `tools/mkovl.py --tag EWBI --list bm_imports`;
  `EWEBBMFB.OVL` the FireBee's), loaded at the grid's first use; without it the list. A tile is moved
  by dragging it onto another or a folder's section (the owner, 5 Dec 2026: `tile_drag`, `grid_id` in
  `ui/win.c`; `about:bookmarks?move=I-MARK&to=J-MARK` or `&to=fK`, `bm_move`, `bm_mark`). In Edit,
  a trash can and a pen under each tile (the owner, 10 Dec 2026): `?edit&remove=I-MARK`, and
  `?edit&rename=I-MARK`, whose name `rename_asked` in `ui/main.c` asks for (`rename_dialog`) and
  gives as `&name=` (`bm_rename`); the tile's menu has both. A pen by each folder's name too (the
  owner, 12 Dec 2026): `?edit&rename=fK-MARK` (`bm_fmark`, `bm_rename_folder`; not another folder's
  name). These changes are made only from
  `about:bookmarks` itself (or as the first page), never from a link on a site's page. After
  changing them: `make test` (`bmtest`, `tests/browse/grid.py`), ewrender `--icons DIR
  --fetch-icons`, `make hatarigui`, `make hatarifiles`.
  **The history** is `src/browse/history.c` (`HISTORY.TXT` next to `EWEB.PRG`: read at start for the home page's list, else when a page's links are first
  marked; written once at quit; the newest
  1000), listed on `about:history`; **visited links** are `src/browse/visited.c` (each link joined
  by `url_join_quick` where it can, else parsed; colors only, `src/css`; none on a page whose
  scripts run). After changing them: `make test` (`tests/browse/hgtest.c`, `tests/layout/visited.py`,
  the CSS cases), `make fuzz` for a while (`fuzz_history`, and `fuzz_url`, which checks the quick
  join against the parse), `make hatarigui`, `make hatarifiles`. **Find in page** is
  `src/layout/find.c` (the page's runs as one folded string, a place a run and a byte), marked by
  the canvas (`canvas.mark`) and driven by `ui/win.c` (`win_find`, `win_mark`): after changing it,
  `make test` (`tests/layout/find.py`, ewrender `-G`/`-U`) and `make hatarigui`. **Selecting and
  copying** are `find.c` too (`page_pos_at`, `page_range`, `page_copy_text`; a selection kept by
  `page_text_index` through a relayout), dragged in `ui/win.c` (`select_text`; Find's words are the
  selection; the right-click's Translate... over it is `ui/xlwords.c`, `xl_popup`: the owner, 13 Dec 2026,
  `make hatarigui`'s translate group): after changing them, `make test` (`tests/layout/select.py`, ewrender `-x`/`-j`) and
  `make hatarigui`. **Esc while a page is made**: the parser, the CSS engine and the layout ask
  `doc_poll` / `ec_poll` now and then, set by `src/browse`'s `build` to GEM's turn and Esc; after
  changing them, `make test` (`tests/layout/stop.py`, ewrender `-I STAGE:N`) and `make hatarigui`
  (its deep group). **Line breaks inside words** (UAX #14's, for what pages have: `lb_inword`,
  `word_pieces` in `src/layout/layout.c`, kept out of the plain words' loop, which `drawbench`
  counts): after changing them, `make test` (`tests/layout/breaks.html`). **Hebrew mixed with numbers
  and Latin**: `bidi_levels` (UAX #9 with a paragraph's words for its characters, its embeddings:
  `bidi_mark` controls from `unicode-bidi` and the text) and `visual_order` (a line by those
  levels), `word_pieces` cutting words where directions meet, `mirrored` in `src/gfx/canvas.c`,
  `dir=auto` in `src/doc/doc.c` (`auto_rtl`): after changing them, `make test`
  (`tests/layout/bidi.html`, `tests/layout/embed.py`, the Hebrew pages). **The page kept off the screen** (every Falcon and TT where there is room: `pic` in
  `ui/win.c`, made at rest by `win_draw_ahead`, `scr_store` in `ui/screen.c`; a scroll is a copy
  from it, a due part shown whole): after changing it, `make hatarigui` and Page Down, quick and
  slow, in Hatari's `Falcon:256`, `Falcon-4:16` and `TT:ttmed` against the last release's pictures,
  and `tests/hatari/speed.py` on Falcon-4:16 (its memory there is the page's). **A page drawn while it loads**: a preview, once a load, of its start with the
  sheets EWeb has (`preview`, `br_preview_step` in `src/browse`; `shown()` in `ui/win.c`): after
  changing it, `make test` and `make hatarigui` (browse: `/site/slow.html`). **The home page** is `src/browse/home.html` (AERA's look; `tools/mkhome.py`
  puts its pictures in and makes `build/gen/home.h`, and writes the page filled in for ewrender
  and drawbench; the wordmark and the AERA logo in `src/browse/home/` are made once from AERA's
  brand files with `--assets`), filled in by `home_page` in `src/browse/browse.c`: after changing
  it, look at it with ewrender in 256 and 16 colors and 320 wide, and `make hatarigui` (browse:
  home). **Saving** (File > Save page as, a link's file streamed to
  the disk, a download: a file a link opens streamed too, `browser.stream_files`, in the download
  box `dl_box` of `ui/dialogs.c`) is `src/browse` with `ui/main.c`: `make itest` (`/site/files.html`,
  ewrender `-stream`) and `make hatarigui` after changing it, and XaAES for the box.
- **The TT RAM** (decided 4 Nov 2026): all but `TTLEAVE=` percent (Settings > General, 50) keeps
  pages and pictures (`mem_limits` in `ui/main.c`: `br_keep_max`, `img_max`; DESIGN.md, The TT
  RAM left for others): after changing it, `make hatarigui` (its `falcon` group) and `make
  hatarifiles`.
- **The disk cache** is `src/browse/dcache.c` (RFC 9111's freshness and validation, stale pages
  when cut off, a POST forgetting; pictures kept decoded for the screen by `img.c`; in `cache\` next to `EWEB.PRG` a ring of
  pieces `ewebnn.pak` of 4 MB at most, each with its list `ewebnn.lst`, and the index `eweb.idx`
  of 12 bytes an answer, read when first needed and written at quit with the lists that changed,
  a job's answers added in one write, each answer tagged),
  used by `fetch()` in `src/browse`. The index, `COOKIES.TXT` and `HISTORY.TXT` are each two
  slots written over in place (`src/net/slots.c`, its tests in `dctest.c`; the rigs read them
  with `tests/net/slots.py`): a new file each quit cost the reference SD card seconds a file. After changing it: `make test` (`tests/browse/dctest.c`),
  `make itest` (`/site/cache/`), `make hatarifiles`.
- **Pictures** are `src/browse/img.c` (each address once, its file kept, decoded at each size a
  page shows it, fetched after the page by `br_pictures_step`; which one an `<img>` shows, from
  `srcset`, `sizes` and `<picture>`, and background pictures as tiled items, are `src/layout`'s,
  drawn by `src/gfx/canvas.c`; `tests/layout/pictures.html`) on AERA-Atari's `common/src/pic.c`
  (JPEG with libjpeg-turbo, `-DPIC_LIBJPEG`; PNG; GIF with libnsgif; WebP with libwebp,
  `-DPIC_LIBWEBP`, `EWEB.PRG` only, up to `WEBP_MAX_PX` in `img.c`): change the decoders there
  and run its `common/tests/pic` (`fetch.sh`, `make test`, `make test68k`). On a Falcon a baseline
  JPEG is the DSP's, Huffman codes to pixels, and a progressive one's from libjpeg's coefficients
  (`common/dsp/jpeg.a56`, `common/atari/dspjpeg.c`;
  `PICDSP=`), a truecolor PNG's rows unfiltered and scaled (`common/dsp/png.a56`, `pic_dsp_png`; its
  data unpacked in pieces, `PNG_PIECE`, by `inflate_fast.S`, `INFLATE_ASM`: the hub, 12 Dec 2026; off in EWeb, `pic_dsp_png = 0` in `pictures_dsp_init`, until common's floor or fix: its host-port traffic cost the stock Falcon's speed session far more than it saved; `PNG_PIECE` and `INFLATE_ASM` off too since 1.43: 1.42 drew PNGs skewed on the owner's Falcon, the owner 12 Dec 2026), and so is the dither to 3 pens or more (`common/dsp/dither.a56`, the very pens of
  the 68030's: `make testdsp` there compares them), made fast for the stock Falcon (the owner's
  rule, 20 Oct 2026); softer (`IMG_SOFT`, `pictures_soft`: the DSP and the fast CPUs, the owner 22 Nov
  2026; DESIGN.md, Softer picture colors): after changing them,
  `make testdsp` there too (Hatari's DSP core), and `PICBENCH.TTP` on the emulated stock Falcon
  (`tests/bench/picbench.py --machine Falcon-4:256`, `--profile` for where its time goes). `make test` has `tests/browse/trim.py` (a picture at two sizes
  in little memory, ewrender `-D`); `make itest` loads
  `/site/pics.html` and `/site/bg.html`; `make hatarigui` shows it over the network and from the disk in every mode.
  Through the Pi a picture may come as the screen's pens (DESIGN.md, Pens from the Pi): webgate runs
  AERA-Atari's `common/tools/pens` (`aerapens`, pic.c itself; its parity test `common/tests/pic/pens.py`,
  `make pens` there), EWeb asks in `fetch_picture` and unpacks in `img.c` (`tests/browse/pentest.c`);
  `make itest` checks them against pictures decoded here (ewrender `-E` sums each picture's pens, `-Q`
  asks for pens or not) when its webgate has them. **Pictures fetched at once** (DESIGN.md): through the
  Pi, `prefetch` in `src/browse` names a page's pictures to webgate (`POST http://webgate/prefetch`,
  `pic_ask` for each one's `X-Gateway-Picture`), which makes them four at a time; after changing it,
  `make itest` (`/site/lazy.html`) with `WEBGATE=` a webgate that has `/prefetch`, and without.
- **Frames and iframes** (DESIGN.md, Frames and iframes): each frame a document of its own on the
  page's (`br_frames` on `doc.frames` in `src/browse`: `frame_cb`, `frame_page_cb`, `frame_load`,
  fetched by `br_pictures_step`; `frame_target`, `frame_go`, the history's `BR_ENTRY.frames`), its
  page spliced into the page's by the layout (`LAYOUT_OPT.frame`, `frame_page`; `frame_box`,
  `splice`, `frameset_layout` in `src/layout/layout.c`; `page.kids`, `page.lfr`). After changing
  them: `make test` (`tests/layout/frameset.html`, `frames.html`, `tests/layout/frames.py`, ewrender
  `-M X,Y` clicks and `-M back`), `make itest` (`/site/fs.html`), `make hatarigui` (browse).
- **More windows** (DESIGN.md, More windows): each a browser of its own with win.c's state
  (`ewin` in `ui/ui.h`; `cur` the window worked on, `br` its browser; `wins`, `win_new`,
  `win_free`, `win_front`, messages to the window they name in `win_message`), made by `main.c`'s
  `new_window` (^N, `to_window` for `BR_WINDOW`: a link's or a form's target `_blank` or a name no
  frame has, `frame_target`), as many as `win_max`; `src/browse` keeps every browser's pictures
  (`br_register`, `shown_imgs`) and shares the kept pages. After changing them: `make test`
  (`tests/layout/frames.py`: `frames/targets.html`), `make hatarigui` (browse: ^N, ^W, ^U, the
  Window menu's list, `win_items` in `ui/main.c`, `/site/blank.html`).
- **SVG** is `src/svg` (fresh, in whole numbers; DESIGN.md, SVG): `svgread.c` reads an `<svg>` from
  EWeb's document (a file parsed by EWeb's HTML parser), `raster.c` fills and strokes its paths,
  anti-aliased, `fixmath.c` the 16.16 math, `svg.c` sizes a file, draws it as a `PIC` and writes a
  page's inline `<svg>` out as a file (`svg_markup`) for `img.c`, which keeps it as a picture
  (`svg_cb` in `src/browse`, `LAYOUT_OPT.svg`). NetSurf's libsvgtiny is the yardstick only
  (`tests/svg/tiny.c`, `svgrender -T`). A page's rules for fill and stroke reach an inline `<svg>` through `ec_svg_decls`
  (`src/css`) into `svg_markup`'s style, and its width and height are CSS's (`svg_hints` in
  `src/doc/doc.c`). After changing it: `make test` (`tests/layout/svgcss.py`; `tests/svg/run.py`: each
  case in `tests/svg/cases` against librsvg's, kept in `tests/svg/expect.txt`; a new case's with
  `--update`, rsvg-convert and Pillow; `tests/layout/svg.html`), `make fuzz` for a while
  (`fuzz_svg`; keep what it finds in `tests/fuzz/found/svg`), and count it
  (`build/m68k/svgrender -n`, `tools/count68k.sh`, soft float as `EWEB.PRG`) when the change is
  meant for speed.
- **A Bandcamp album** (decided 27 Nov 2026: "Album to EPlay") is EWeb's own page: `src/browse/bandcamp.c`
  (`bc_page`, `bc_read` from the page's `data-tralbum`, `bc_html`, `bc_m3u`; the albums last shown kept for
  their Play), its Play `about:play?a=ID&from=N` to `ui/play.c` (the family's web-audio playlist, `bc_m3u`: `#EXTIMG:` the cover, `#EXTINF:` seconds and Artist - Title, the address; decided 29 Nov 2026, EPlay 1.64) (`play_tracks`: `eweb.m3u` in EWeb's folder,
  VA_START to "EPLAY   " or "EPLAYST ", else `EPLAY.PRG` started, found by common's
  `shel_find`: beside EWeb under MiNT or MagiC, in its place on plain TOS, `quit_for_other` in `ui/main.c`,
  the owner 7 Dec 2026, with `--back=` and back by `--resume` to the page, `RESUME=`; the accessory there asks for EPlay first); not in the ST edition. **A page's audio** (1.30; the owner, 28 Nov 2026: "something that is
  generic") is `au_find` there too (Bandcamp's, a schema.org MusicAlbum, MusicPlaylist or MusicRecording in the
  JSON-LD, og:audio, `<audio>`/`<source>`, links to audio files; MP3, WAV, AIFF and .m3u taken, the others
  counted; `au_maybe`'s memchr pass first, every page being looked at): an album the own page, else `au_bar`'s
  line after `<body>` (the page's source kept as it came), and Play in EPlay in a link's context menu
  (`au_playable`, `au_one`; ui/win.c). A page on the disk too (`au_join` joins its links, `bc_m3u` writes
  their paths). After changing it: `make test` (`tests/browse/bctest.c`), `make
  sites` (bandcamp-album, bandcamp-artist), and `make hatarigui`'s `playtos` group after changing
  `ui/play.c` (EPlay's stand-in `tests/hatari/backtrip/eplay.c` started in EWeb's place). A YouTube
  page's **Play in EVideo** (the owner, 10 Dec 2026: `yt_page`'s `about:evideo?v=ID`, `play_video` in
  `ui/play.c`: VA_START to "EVIDEO  ", else `EVIDEO.PRG` started with `--back=` first, then the page's
  address, EVideo 0.10) the same way: `playtos` too (EVideo's stand-in `backtrip/evideo.c`).
- **View > Desktop width** (decided 27 Nov 2026): the sites in `WIDE=` (`ui/wide.c`) laid out 1024 CSS
  pixels wide, the window scrolling sideways (`layout_w`, `win_fit_width` in `ui/win.c`, called as a page
  is shown); not in the ST edition. After changing it: `make hatarigui` (browse).
- **`EWEB.FNT`** is made by `tools/mkfont.py` from DejaVu (and Font Awesome 4.7's icons, its last block:
  `fonts-font-awesome`; 12 Dec 2026) with the Pillow in `tools/requirements.txt`
  (pinned: its FreeType draws the glyphs, and `tests/layout`'s lists depend on them): Sans, Serif,
  Sans Mono and Sans Condensed, the last for pages that ask for Arial's kind (decided 13 Nov 2026:
  `family_of` in `src/layout/layout.c`; EWeb's own pages name DejaVu Sans), unless `NARROW=0`
  (Settings > General, EWEB.PRG; decided 16 Nov 2026: `LAYOUT_OPT.wide_sans`, ewrender `--wide-sans`;
  after changing it, `make test`'s `tests/layout/narrow.py`).
- **The help file** is `docs/GUIDE.md` (`tools/mkhelp.py`, EFTP's) with the family's front page
  (`docs/front.json`, `common/tools/helpfront.py`); `make help HCP=...`. Its window picture
  `docs/help/WINDOW.IMG` is a Hatari capture of the start page in 16 colors (`helpfront.py
  thumb`): take it again when the window changes. **The README's picture** `docs/screenshot.png`
  (and every picture of EWeb on GitHub) is from the 256-color Falcon showing a site of the modern
  web, not EWeb's own page (decided 25 Oct 2026): `tools/screenshot.py URL` (Hatari, a webgate here;
  yaary.music now), kept as a palette PNG of the screen's exact colors.
- **The ST edition** is frozen after 1.0 (decided 4 Nov 2026; DESIGN.md, Decisions): bug fixes only,
  no new features; its rigs run for a release, not for each change, and a new feature stays out of
  it (`EW_ST`). Its speed was worked on (decided 13 Nov 2026; released in 1.7; DESIGN.md, The ST
  edition's speed), then the performance work stopped (decided 13 Nov 2026): a speed change ships only
  if no row is slower beyond one tick; for one, `PAGEST.TTP` and `speed.py ST:mono` before and after, and the monochrome
  screen drawn straight into its plane (`canvas.bpp` 1, `cv_page_planes`; after changing it, `make
  test`'s `tests/layout/planes.py`). It is `EWEBST.PRG` (`make binary/EWEBST.PRG`): the same sources as 68000 code
  (`-Os -fno-store-merging -fdisable-tree-bswap`, `-DEW_ST`), `tls_none.c`, no DSP, TJpgDec in place
  of libjpeg-turbo, `atari/ll68000.c`'s 64-bit arithmetic (libgcc's is 68020 code); check a build
  with `m68k-linux-gnu-objdump -d -m m68k:68000` for `.short` in code. `make test` runs common's
  `oddaccess.py` over the 68000 builds (a word or long at an odd stack offset is an address error
  there; an initialized `char` array on the stack gets `__attribute__((aligned(4)))` or a `strcpy`). It ran on a 1 MB ST up
  to 0.27; the owner dropped that target on 23 Oct 2026 (DESIGN.md, Decisions): its floor is the 4 MB
  1040 ST, on its own (decided 4 Nov 2026: the family's accessories are no longer run beside a
  program on a 4 MB machine; the AERA Orchestrator's `acc_all.py` runs on `Falcon` only). `EW_ST`
  keeps the arenas' pieces small, and a page that doesn't fit gives back the kept pages and the
  fonts and is tried once more. `make hatarigui`'s `st` group runs it on the 1040 ST (TOS 1.04) and
  through the gateway, and starts `EWEB.PRG` there to see common's `cpucheck.c` (`EWEB.PRG`'s
  `main()`, 68000 code; `app_main` is EWeb's) say it needs a Falcon or a TT.
- **File names are lowercase** (the guidelines' 6.6, DESIGN.md's Decisions): every file EWeb opens or makes by
  a name of its own, and every file of a release (`make dist`); the rigs put EWeb's files on Hatari's drive
  under those names and read what it writes in lowercase (common's `ci_path` where the case may vary).
- **The FireBee edition** is `EWEBFB.PRG` (`make binary/EWEBFB.PRG`: `tools/mkfirebee.py` runs
  `EWEB.PRG`'s own rules again as ColdFire code, `-mcpu=5475`, into `build/cf/`), with `tlsfb.ovl`
  (`make binary/TLSFB.OVL`: common's tlsovl, `CPU=5475`); its first code is common's
  `cpucheck_cf.S` (`ui/main.c`'s `cpu_alert` under `__mcoldfire__`); its scripts are
  `EWEBJSFB.OVL` (`EWEBJS.OVL`'s rules again, made by `mkfirebee.py`), with `atari/cfmath.c` in
  `EWEBFB.PRG` for what the overlay takes beyond `ll64.c`. After changing common's
  assembly, run common's `tests/coldfire` (`make test`, `make same`); after anything the FireBee
  build takes, `make binary/EWEBFB.PRG` and `make hatarigui`'s `firebee` group, and after the
  scripts' math or cfmath.c, `make cftest` (`tests/coldfire/run.sh`, `qemu-m68k -cpu cfv4e`, and the 68030's
  overlay's numbers, at double precision, under `-cpu m68030`: `atari/js_fpu.h`).
  DESIGN.md, The FireBee edition.
- **A release** carries what EWeb needs and nothing else (decided 24 Oct 2026), as two zips and no
  loose files (the guidelines' 7.4; decided 22 Nov 2026), from `make dist`: `eweb-x.y.zip` with
  `EWEB.PRG`, `EWEB60.PRG`, `EWEBJS.OVL`, `EWEBJS60.OVL`, `EWEBTW.OVL`, `EWEBBM.OVL`, `TLS.OVL`, `TLS060.OVL` (TLS.OVL's
  68060 build, in this zip only: the guidelines' 7.4, 8 Dec 2026), `EWEBST.PRG`, `EWEB.FNT`,
  `EWEB.HYP`, `CACERT.PEM`, `ROOTS.DAT` and the icon (`icons/`: `make icons`, from the family's
  drawing `common/icons/EWEB.txt`), and `eweb-x.y-firebee.zip` with the same names, its `EWEB.PRG`,
  `EWEBJS.OVL`, `EWEBTW.OVL`, `EWEBBM.OVL` and `TLS.OVL` the ColdFire builds (`EWEBFB.PRG`, `EWEBJSFB.OVL`, `EWEBTWFB.OVL`,
  `EWEBBMFB.OVL`, `TLSFB.OVL`); no other file: one asset that isn't a zip turns off every EUpdate's unpacking (update.c's
  `inst.unzip`), so the Mac's `safari-cookies.html` is linked from the README in the repository, not attached
  (28 Nov 2026). The measuring tools (`NSBENCH.TTP`, `PICBENCH.TTP`, `EWGET.TTP`) and their pages are made
  by `make` for the tests and DESIGN.md's figures, not shipped (when the owner is to run one on his
  Atari, it goes in that release, and its notes say so). The zip's `firebee/` folder of them (1.0 to 1.5, for a FireBee tester) is
  gone: it confused testers (decided 12 Nov 2026). Their first log lines are still common's machine
  block (`common/atari/machine.c`, `guard.S`: each read guarded, each line written before the next). `tests/bench/mkpage.py` makes the
  news page and `tests/bench/mkphoto.py` the photo, the same bytes every time; when they change,
  measure them again and change their figures in DESIGN.md.
- **EWeb's HTML parser** is `src/doc/html.c` (fresh, after the HTML Standard's 13.2; DESIGN.md): it
  replaced Hubbub on speed and standards, and Hubbub stays only in nsbench and `make h5test` as the
  yardstick. Its named character references are `src/doc/entities.txt` (`tools/mkentities.py`
  makes `build/gen/entities.h`). After changing it: `make test`, `make h5test`, `make fuzz` for a
  while (`fuzz_html`; keep what it finds in `tests/fuzz/found/html`), and count it
  (`tools/count68k.sh build/m68k/docparse`, `tools/prof68k.py`) when the change is meant for speed.
  `ewh5test -f PAGE` prints a page's tree in the tests' format.
- `tests/html5lib/h5test.c` is Hubbub's test runner with a new `main()`, and stays MIT.
- **Scripts** are `src/js/js.c` (QuickJS from `third_party/quickjs`, kept as `third_party/netsurf`
  is: patches in its `patches/` with the README; a runtime per document, `doc.js`; the lean DOM on
  EWeb's own nodes; the budget), run by `src/browse` where Settings > Scripts says (`RUNSCRIPTS=`: on no
  site, the sites in `SCRIPTS=`, every site but those in `NOSCRIPTS=`; Options > Run this site's
  scripts; `br_scripts_site`, `tests/browse/sitetest.c`). A script of 4 KB or more is kept compiled
  (DESIGN.md, Scripts kept compiled: QuickJS's bytecode in the disk cache, `run_kept`; through the
  Pi compiled by webgate's aerajsc, `tools/jsc`, which AERA-Gateway builds from its `jsc/` copy):
  after changing that, or QuickJS, `make test` (`tests/js/kept.py`), `make bc68k` (the Pi's code
  the 68030's very bytes) and `make itest` (`/site/kept.html`, with `WEBGATE=` a webgate that has
  `--js-socket`, and without). On the Atari QuickJS and common's `third_party/libm` (musl's math) are built with
  `-m68881` and run only with an FPU (the `_FPU` cookie); with `js.c` they are `EWEBJS.OVL`, a file
  of their own that `EWEB.PRG` loads when a site's scripts first run (`atari/js_ovl.c`, made by
  `atari/ovl.ld` and common's `tools/mkovl.py` with `ovl_load_tail` and `ovl_imports`, the family's since 1 Dec 2026; DESIGN.md, One EWEB.PRG for every Falcon), so `EWEB.PRG`
  has no FPU instruction at all (`m68k-linux-gnu-objdump -d`); the ST edition has `js_none.c`. After changing them: `make test`
  (`tests/js/run.py`, ewrender `-J`, `-K ID` clicks, `-T MS` timers, `-u ID=TEXT` typed with its key events,
  `-K hover:ID`, `dbl:ID`, `down:ID`, `up:ID`, `drag:ID:DX,DY` (or `drag:ID:@TO`, an HTML drag when ID is `draggable`) the mouse, `tap:ID` a click as the hover), `make itest`
  (`/site/script.html`), `make hatarigui` (its `scripts` group, the Falcon with its 68882, with and without `EWEBJS.OVL`).
  `EWEB.PRG` runs on the stock 4 MB Falcon (decided 23 Oct 2026): `make hatarigui`'s `falcon4` group.
  On a 68060 EWeb loads `EWEBJS60.OVL` (the overlay as `-m68060` code, `build/t060/`; one
  `js_imports` for both, common's `tools/mkovl.py`), `EWEBJS.OVL` where it isn't there; the scripts' heap
  is `js_max_memory` (`mem_limits`). The 68060 has its own program, `EWEB60.PRG` (`make
  binary/EWEB60.PRG`: `tools/mkfirebee.py --68060`, `EWEB.PRG`'s objects as `-m68060` code with
  `ll64.c`; it stops on any 64-bit `mulu.l`/`divu.l`), so that `EWEB.PRG` stays the stock
  Falcon's 68030 code; after changing the build, `make hatarigui`'s `scripts` group (its 68060
  case). DESIGN.md, Scripts on the 68060 and the FireBee.
- **EWeb's CSS engine** is `src/css/` (`docs/CSS.md`): it replaced LibCSS on speed and standards
  (DESIGN.md). A big sheet is read as it comes (`ec_sheet_feed`, from `sheet_stream` in
  `src/browse`), and a page whose scripts don't run leaves out rules for names it hasn't
  (`ec_prune`; DESIGN.md, A big site's stylesheet); a style computed is kept once (`uniq_style`). After changing it, `make test` (its cases,
  `tests/css/cases.txt`, worked out from the specifications, whole, `ectest -s` a few bytes at a
  time and `ectest -p` pruned; `make itest`'s `/site/big.html`) and `make csscmp` (against LibCSS on the page set: no difference may be left
  without a reason); after a change meant for speed, count it (`tools/count68k.sh`,
  `tests/bench/measure.py -E ewcss`) and change DESIGN.md's figures. `EC_COMPAT_*` options exist
  only for csscmp.
- **Tailwind's utilities** (a page that loads Tailwind's in-browser compiler, which EWeb doesn't run)
  are made by `src/browse/tw.c` from the page's classes, on Tailwind 3's data in `src/css/tw.txt`
  (`tools/mktw.py`; DESIGN.md, Tailwind's utilities made by EWeb). On the Atari they are `EWEBTW.OVL`,
  a file of their own loaded the first time a page needs them (decided 27 Nov 2026: `atari/tw_ovl.c`,
  `atari/tw_ovl.h`, common's `tools/mkovl.py --tag EWTI --list tw_imports`; 68020 to 68060 code for `EWEB.PRG` and `EWEB60.PRG`,
  `EWEBTWFB.OVL` the FireBee's; none in the ST edition). After changing them: `make test`
  (`twtest`, `tests/layout/tailwind.html`), `make sites` (atariuptodate) and `tests/hatari/twovl.py`;
  after taking Tailwind's data again, `tools/mktw.py --cases` too.
