# EWeb

<img src="docs/icon.png" width="96" align="right" alt="EWeb's icon: a globe, Europe, Africa and Arabia in green on a blue sea with a grid of lines, drawn pixel by pixel">

The modern web on your Atari: today's sites as they are meant to look, with their pictures,
secure logins, YouTube and Bandcamp, in a GEM window that feels like the rest of your desktop.
Made for the Falcon and TT, with editions for the FireBee and for the ST and STE.

**Highlights**

- **Today's sites, laid out properly:** flexbox, grid, tables and frames, by EWeb's own engines written for the 68030 (pages parsed about three times as fast as NetSurf's parser does).
- **Secure sites straight from the Atari:** HTTPS from your Falcon or TT with no PC in between, the Falcon's DSP doing the heavy arithmetic.
- **YouTube, Google Drive, Dropbox, iCloud and Box:** links whose pages need huge scripts open as clean pages of EWeb's own: the video's page, or the shared folder's files with their sizes, dates and Download.
- **Pictures in colour, quickly:** JPEG, PNG, GIF, WebP and SVG; on a Falcon the DSP decodes JPEGs about eight times as fast as the 68030, dithered to any screen.
- **Music from the web to EPlay:** a Bandcamp album, or the tracks on any page, played in EPlay with one click.
- **Any page in your language:** Translate shows a page in English, Hebrew or any language the AERA Gateway has installed.
- **Stay signed in:** forms, cookies and JavaScript for the sites you choose, and your logins brought over from Safari on a Mac.
- **Over any program:** `EWEB.ACC` in the Desk menu; a link in EMail opens in EWeb while EMail stays where it was.
- **Every Atari:** ST, STE, TT and Falcon, and the accelerated ones: the FireBee, a CT60 or CT63, the V4SA; monochrome to true colour; Hebrew right to left.
- **And the rest a browser needs:** downloads of any size, a disk cache, bookmarks as a grid of tiles, history, find in page, more windows.

![EWeb on a Falcon with TT RAM in 256 colours, under TOS 4.04 and NVDI (emulated in Hatari), showing yaary.music](docs/screenshot.png)

## Getting started

Download the latest `eweb-x.y.zip` from **[Releases](../../releases/latest)** and unpack it into a
folder of its own (`eweb-x.y-firebee.zip` on a FireBee). Every file is listed in
[`docs/FEATURES.md`](docs/FEATURES.md).

1. With STinG or MiNTnet running, double-click `EWEB.PRG` (`EWEB60.PRG` with a 68060, `EWEB.PRG` with a Vampire's 68080, `EWEBST.PRG` on an ST).
2. Type an address and press Return, or pick a site from the home page.
3. Press **Help** for the guide.

**Needs:** a Falcon or TT with about 3.5 MB free and a screen 640 pixels wide, under TOS, EmuTOS,
MagiC or FreeMiNT; scripts need an FPU. The ST edition needs 4 MB and the AERA Gateway for secure sites.

**Under TOS, put Atari's `FOLDR100.PRG` first in `AUTO`**, and **with STinG, set the Delay in
`STING.CPX`** to 10 on a Falcon or TT.

**Your logins from a Mac:** open
**[safari-cookies.html](https://github.com/whomper/EWeb/raw/main/tools/safari-cookies.html)** on the Mac, save
`safari-cookies.txt`, then File > Import cookies... in EWeb.

## The Gateway

`EWEB.PRG` reaches every site itself. **[The AERA Gateway](https://github.com/whomper/AERA-Gateway)**, a
small service on your network, adds what an Atari can't do alone: secure sites for the ST edition,
translation, and its own browser for pages made by scripts. On a Falcon or TT it is optional; see
[`docs/GATEWAY.md`](docs/GATEWAY.md).

## Building

```sh
sudo apt install gcc-m68k-linux-gnu python3 perl gperf fonts-dejavu-core fonts-dejavu-extra fonts-font-awesome
pip install -r tools/requirements.txt
make            # binary/: EWEB.PRG, EWEBST.PRG, EWEB.FNT and the rest
make test       # the tests, with AddressSanitizer and UBSan
make dist       # dist/eweb-x.y.zip, as on the Releases page
```

## Source

`ui/` is the GEM side, `src/` the browser (loading, HTML, CSS, layout, pictures, SVG, JavaScript,
network), `tests/` the tests and measuring tools, and `common/` the family's shared code from
AERA-Atari. The full list is [`docs/SOURCE.md`](docs/SOURCE.md); the design, [`docs/DESIGN.md`](docs/DESIGN.md).

## Tests

EWeb is tested on a real Falcon and in daily use there, and on the family's emulated machines. `make test`
runs the tests on this computer; every other check is in [`docs/TESTS.md`](docs/TESTS.md).

## Licence

EWeb is free software under the GNU General Public License, version 2 or (at your option) any
later version; see [`COPYING`](COPYING). Copyright (C) 2026 AERA | Erez Yaary.

`EWEB.FNT` is drawn from the DejaVu fonts (Bitstream Vera's licence) and Font Awesome 4.7's icons
(SIL Open Font Licence 1.1). NetSurf's libraries,
QuickJS, musl's maths and BearSSL are under the MIT licence; libjpeg-turbo under the IJG's and
BSD licences; TJpgDec under ChaN's licence; `CACERT.PEM` is Mozilla's (MPL 2.0).

---

Part of **AERA** for Atari: [ECal](https://github.com/whomper/ECal) · [EContact](https://github.com/whomper/EContact) · [EMail](https://github.com/whomper/EMail) · [EFTP](https://github.com/whomper/EFTP) · [EHypView](https://github.com/whomper/EHypView) · [ClaudeST](https://github.com/whomper/ClaudeST) · [EWeb](https://github.com/whomper/EWeb) · [EUpdate](https://github.com/whomper/EUpdate) · [EPDF](https://github.com/whomper/EPDF) · [EBackup](https://github.com/whomper/EBackup) · [EPlay](https://github.com/whomper/EPlay) · [EVideo](https://github.com/whomper/EVideo) · 8-bit: [EDOS](https://github.com/whomper/EDOS) · [EFTP_XL](https://github.com/whomper/EFTP_XL) · Gateway: [AERA-Gateway](https://github.com/whomper/AERA-Gateway)
