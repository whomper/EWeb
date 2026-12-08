/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * screen.c - the page on the screen. The display list is drawn into
 * memory (src/gfx/canvas.c), the whole of the part to draw at once where
 * there is the memory for the screen's height (else a band of rows at a
 * time), and copied to the screen in one go with vro_cpyfm, from ST RAM
 * (the VDI can't read TT RAM): nothing is seen half drawn.
 *
 * - 1 to 8 planes: the canvas holds a pixel value a byte, the screen's
 *   nearest colour to each of the page's; the bytes are made planes
 *   (standard format) and vr_trnfm makes them the screen's.
 * - The Falcon's true colour: the canvas is the screen's pixels already,
 *   RRRRRGGG GGGBBBBB (bytes swapped where NVDI says the card has them so).
 * - A card's true colour of another form (15, 24 or 32 bits: NVDI's,
 *   fVDI's): the canvas is 5-6-5 rows of their own (tc_buf), each widened
 *   to the screen's form (common's ui/tcpix.c) as it is copied; on a screen of 8
 *   bits a colour (24 or 32: a card's, the FireBee's) the page is drawn
 *   at 32 bits, a byte a colour, and only its pixels' bytes placed
 *   (DESIGN.md, Screens deeper than the Falcon's).
 *
 * The pens' colours are the screen's as they are, each pixel value's VDI
 * colour from vq_scrninfo where the VDI answers it, else TOS's standard
 * order (as EHypView's colour.c); in 256 colours EWeb sets its own first
 * (PALETTE=1, decided 23 Oct 2026: TOS's have no pale tints):
 * the pixel values TOS's sixteen pens don't draw with (16 to 254) get a
 * 6x6x5 cube, 23 greys and the progress bar's blues (pagecol.c), the
 * rest the page's own colours, and TOS's are given back at the end.
 */
#include <stdlib.h>
#include <string.h>

#include "ui.h"
#include "plat.h"
#include "canvas.h"
#include "img.h"
#include "pagecol.h"
#include "tcpix.h"
#include "c2p.h"
#include "codepad.h"
#ifndef EW_ST
#include "stpool.h"
#endif

#define BAND 32			/* rows drawn and copied at a time, short of memory */

static int truecolour, swapped;
static TC_FORM tc;			/* in true colour, the screen's pixels */
static int wide;			/* ... another form than the canvas's: widened from tc_buf */
static unsigned short *tc_buf;		/* the canvas's 5-6-5 rows where wide (else dev_buf) */
#ifndef EW_ST
static int deep;			/* ... at 32 bits: the screen has 8 bits a colour */
static int tc_bpp = 16;			/* what tc_buf holds for make(): 16, or the page's 32 */
#else
#define deep 0
#define tc_bpp 16
#endif
static short format;			/* the screen's: 0 interleaved planes (the Atari's own), 1 the
					   VDI's standard, 2 packed pixels; -1 not known (vr_trnfm) */
static short ncol;			/* 2, 4, 16, 256 */
static unsigned char pal[256][3];	/* each pixel value's colour */
static unsigned char nearest_of[4096];	/* 12-bit colour -> pixel value + 1, 0 not worked out */
static PIC_PAL pic_pal;			/* the same colours, for the pictures' pens */
static long band_w;			/* pixels, a multiple of 16 */
static short rows;			/* rows the buffers hold: the screen's, or BAND */
static unsigned char *chunky;		/* rows, a byte a pixel (planar modes) */
/* (EWEB.PRG: chunky starts a 68030 cache line, 16 bytes, where to_planes
   reads each 16 pixels in one line's fill, its block's address kept just
   before it; malloc's place had the lines split as the heap's blocks fell:
   1.37's news page on a stock Falcon, the same pixels 1.18 M cycles
   slower, its data cache hits 166,000 fewer, 5 Dec 2026) */
static unsigned short *std_buf, *dev_buf;	/* ST RAM */
static short scr_info[272], scr_have;	/* vq_scrninfo's answer */
static short saved[256][3];		/* in 256 colours, the pens EWeb set, as they were */
static unsigned char set_pen[256];	/* which ones */
static int own;				/* EWeb's colours are on the screen */
static int lent;			/* ... given back: another program's window on top (scr_top) */
static short mine[256][3];		/* while lent, EWeb's colours to set again */
static short page_vdi[EW_PAGE];		/* the VDI's pen for the page's colour k (pixel EW_PIC_PENS + k) */
static uint32_t page_rgb[EW_PAGE];	/* what is on them, 0xRRGGBB */
static int page_n;			/* how many are the page's */

static unsigned char from1000(short v)
{
	return (unsigned char) (v < 0 ? 0 : v > 1000 ? 255 : (v * 255L + 500) / 1000);
}

/* the pixel value VDI colour i draws with, in TOS's standard order */
static short std_pixel(short i)
{
	static const unsigned char order[16] = { 0, 15, 1, 2, 4, 6, 3, 5, 7, 8, 9, 10, 12, 14, 11, 13 };
	if (ncol == 2)
		return i & 1;
	if (ncol == 4)
		return i == 1 ? 3 : i == 2 ? 1 : i == 3 ? 2 : i & 3;
	if (i >= 16)
		return ncol == 256 && i == 255 ? 15 : i;
	return ncol == 256 && i == 1 ? 255 : order[i];
}

static void *st_alloc(long n)
{
	CODE_PAD(n == -12345, CP_SCREEN_ST_ALLOC);
	void *p;
#ifndef EW_ST
	if (st_pool_on())
		return st_pool_alloc(n);	/* the accessory's, taken at its start */
#endif
	p = Mxalloc(n, 0);
	if ((long) p == -32)		/* TOS 1.x: no Mxalloc, and no other RAM */
		p = Malloc(n);
	return (long) p > 0 ? p : NULL;
}

/* a block st_alloc gave back */
static void st_release(void *p)
{
	CODE_PAD((uintptr_t) p == 1, CP_SCREEN_ST_RELEASE);
#ifndef EW_ST
	if (st_pool_on()) {
		st_pool_free(p);
		return;
	}
#endif
	Mfree(p);
}

static int c2p_init(void);

static void free_bufs(void)
{
#ifndef EW_ST
	if (chunky != NULL)
		free(((void **) (void *) chunky)[-1]);
#else
	free(chunky);
#endif
	if (std_buf != NULL)
		st_release(std_buf);
	if (dev_buf != NULL)
		st_release(dev_buf);
	if (wide)
		free(tc_buf);
	chunky = NULL;
	std_buf = dev_buf = tc_buf = NULL;
}

/* a row of words * 16 pixels in the screen's own form, bytes */
static long dev_row(long words)
{
	return truecolour ? words * 16 * tc.bytes : words * 2 * planes;
}

/* the buffers for n rows: 1, or 0 (none taken) */
static int bufs(short n)
{
	CODE_PAD(n == -12345, CP_SCREEN_BUFS);
	/* the standard planes for vr_trnfm only where the screen has its own format */
	int std = !truecolour && format != 0 && !(format == 2 && planes == 8);
	long st = n > BAND ? (truecolour ? dev_row(band_w / 16) * n : (std ? 2 : 1) * (band_w / 8 * planes * n)) : 0;
#ifndef EW_ST
	if (st > 0 && st_pool_on()) {
		/* the accessory: its own ST RAM, the rest the system's */
		if (st_pool_largest() < st * (std ? 2 : 1) + 1024)
			return 0;
	} else
#endif
	if (st > 0) {
		/* ST RAM left for the rest of the system: 256 KB at least; and
		   2 MB for the pages (a 4 MB Falcon draws in bands: the screen's
		   height would take 460 KB of its 1.5 MB in 16 colours) */
		long free_st = (long) Mxalloc(-1, 0), free_tt = 0;
		if (free_st == -32)
			free_st = (long) Malloc(-1);
		else if ((free_tt = (long) Mxalloc(-1, 1)) < 0)
			free_tt = 0;
		if (free_st < st + 262144L ||
		    free_st + free_tt < st + (truecolour ? (wide ? band_w * (deep ? 4 : 2) * n : 0) : band_w * n) + (2L << 20))
			return 0;
	}
	rows = n;
	if (truecolour) {
		dev_buf = st_alloc(dev_row(band_w / 16) * n);
		tc_buf = wide ? malloc(band_w * (deep ? 4 : 2) * n) : dev_buf;
	} else {
#ifndef EW_ST
		void *mem = malloc(band_w * n + 15 + sizeof(void *));
		chunky = mem != NULL ? (unsigned char *) (((uintptr_t) mem + sizeof(void *) + 15) & ~(uintptr_t) 15) : NULL;
		if (chunky != NULL)
			((void **) (void *) chunky)[-1] = mem;
#else
		chunky = malloc(band_w * n);
#endif
		std_buf = std ? st_alloc(band_w / 8 * planes * n) : NULL;
		dev_buf = st_alloc(band_w / 8 * planes * n);
	}
	if (dev_buf != NULL && (truecolour ? tc_buf != NULL : chunky != NULL && (std_buf != NULL || !std)))
		return 1;
	free_bufs();
	return 0;
}

/* EWeb's colour for its pen k of 239 (0..1000 a part, the VDI's):
   pagecol.c's (its cube, its greys; the page's colours black until a
   page sets them) */
static void own_colour(int k, short rgb[3])
{
	uint8_t q[3];
	ew_own_colour(k, q);
	rgb[0] = (short) ((q[0] * 1000L + 127) / 255);
	rgb[1] = (short) ((q[1] * 1000L + 127) / 255);
	rgb[2] = (short) ((q[2] * 1000L + 127) / 255);
}

/* EWeb's colours on the pens that draw pixel values 16 to 254, or TOS's
   given back */
static void own_pens(int on)
{
	short i, rgb[3];
	if (on == own || ncol != 256)
		return;
	CODE_PAD(on < -30000, CP_SCREEN_OWN_PENS);	/* (after the test GCC inlines in its callers) */
	for (i = 16; i < 256; i++) {
		short px = scr_have ? (short) (scr_info[16 + i] & 255) : std_pixel(i);
		if (px < 16 || px > 254)
			continue;
		if (on) {
			vq_color(vdi_h, i, saved[i]);
			set_pen[i] = 1;
			own_colour(px - 16, rgb);
			vs_color(vdi_h, i, rgb);
			if (px >= EW_PIC_PENS)
				page_vdi[px - EW_PIC_PENS] = i;
		} else if (set_pen[i]) {
			vs_color(vdi_h, i, saved[i]);
			set_pen[i] = 0;
		}
	}
	own = on;
	lent = 0;
	page_n = 0;
	memset(page_rgb, 0, sizeof page_rgb);
#ifndef EW_ST
	img_page_colours(NULL, 0, 0);	/* (none until a page sets them) */
#endif
}

/* each pixel value's colour, and the pictures' pens from them */
static void read_pens(void)
{
	CODE_PAD(ncol < -30000, CP_SCREEN_READ_PENS);
	short rgb[3], i;
	for (i = 0; i < ncol; i++)
		pal[i][0] = pal[i][1] = pal[i][2] = 0;
	/* each pixel value's colour: the VDI colour that draws with it */
	for (i = (ncol == 256 ? 256 : 16); i-- > 0;) {
		short px = scr_have ? (short) (scr_info[16 + i] & (ncol - 1)) : std_pixel(i);
		if (i >= ncol && ncol < 16)
			continue;
		vq_color(vdi_h, i, rgb);
		pal[px][0] = from1000(rgb[0]);
		pal[px][1] = from1000(rgb[1]);
		pal[px][2] = from1000(rgb[2]);
	}
	memset(nearest_of, 0, sizeof nearest_of);
	/* the pictures are made of these pens (img.c, Floyd-Steinberg); with
	   EWeb's colours the fixed ones alone, so that a picture's pens stay
	   when the page's colours change (pagecol.h) */
	pic_pal_init(&pic_pal, own ? EW_PIC_PENS : ncol, (const unsigned char (*)[3]) pal);
	pic_pal_soft(&pic_pal, pictures_soft ? IMG_SOFT(pic_pal.n) : 0);	/* (pictures_dsp_init) */
}

int scr_page_colours(const struct page *p)
{
	uint32_t want[EW_PAGE];
	short rgb[3];
	int n, k;
#ifdef EW_ST
	(void) want, (void) rgb, (void) n, (void) k;
	return 0;	/* (the ST edition: no 256 colours) */
#else
	if (!own || ncol != 256 || truecolour || p == NULL)
		return 0;
	n = page_colours(p, (const uint8_t (*)[3]) pal, EW_PIC_PENS, want, EW_PAGE);
	for (k = n; k < EW_PAGE; k++)
		want[k] = 0;	/* (the rest black: a colour of the fixed ones too) */
	if (n == page_n && !memcmp(want, page_rgb, sizeof want))
		return 0;
	for (k = 0; k < EW_PAGE; k++) {
		if (want[k] == page_rgb[k])
			continue;
		rgb[0] = (short) (((want[k] >> 16 & 255) * 1000L + 127) / 255);
		rgb[1] = (short) (((want[k] >> 8 & 255) * 1000L + 127) / 255);
		rgb[2] = (short) (((want[k] & 255) * 1000L + 127) / 255);
		if (lent)
			memcpy(mine[page_vdi[k]], rgb, sizeof rgb);	/* (set when EWeb is on top again) */
		else
			vs_color(vdi_h, page_vdi[k], rgb);
		pal[EW_PIC_PENS + k][0] = (unsigned char) (want[k] >> 16);
		pal[EW_PIC_PENS + k][1] = (unsigned char) (want[k] >> 8);
		pal[EW_PIC_PENS + k][2] = (unsigned char) want[k];
	}
	memcpy(page_rgb, want, sizeof want);
	page_n = n;
	memset(nearest_of, 0, sizeof nearest_of);	/* (pen(): the new colours) */
	/* and the pictures' pixels near them in them (img.c) */
	img_page_colours((const uint8_t (*)[3]) &pal[EW_PIC_PENS], n, EW_PIC_PENS);
	return 1;
#endif
}

/* another program's window on top (ours 0) or one of EWeb's (1), with
   EWeb's colours on: the pens EWeb set given back while another's window
   is on top, and set again when one of EWeb's is (the guidelines' 5.2;
   decided 24 Nov 2026). The colours on them meanwhile are the other
   program's: kept as the ones to give back the next time. The pictures
   and the page stay made of EWeb's (nothing decoded again): its window
   shows them in the other's colours until it is on top */
void scr_top(int ours)
{
	short i;
	unsigned long t;
	if (!own || ncol != 256 || truecolour || ours == !lent)
		return;
	t = pf_ms();
	for (i = 16; i < 256; i++) {
		if (!set_pen[i])
			continue;
		if (ours) {
			vq_color(vdi_h, i, saved[i]);
			vs_color(vdi_h, i, mine[i]);
		} else {
			vq_color(vdi_h, i, mine[i]);
			vs_color(vdi_h, i, saved[i]);
		}
	}
	lent = !ours;
	log_event("colours %s (%lu ms)", ours ? "on top: EWeb's again" : "lent: another's window on top", pf_ms() - t);
}

int scr_lending(void)
{
	CODE_PAD(ncol < -30000, CP_SCREEN_SCR_LENDING);
	return own && ncol == 256 && !truecolour;
}

void scr_palette(void)
{
	CODE_PAD(ncol < -30000, CP_SCREEN_SCR_PALETTE);
	if (ncol != 256 || truecolour || opt.palette == own)
		return;
	own_pens(opt.palette);
	read_pens();
	img_pal = &pic_pal;
	img_pal_changed();
}

int scr_exit(void)
{
	int was = own;
	own_pens(0);
	return was;
}

/* the screen's format when the VDI doesn't say (vq_scrninfo is NVDI's
   and EdDI's; TOS's VDI hasn't it): two words of standard planes put
   through vr_trnfm; if they come back interleaved, as the Atari's own
   screens have them, the planes are made that way here and vr_trnfm,
   slow (most of a page's drawing on a stock Falcon), isn't needed */
static short own_format(void)
{
	unsigned short std[16], dev[16];
	MFDB src, dst;
	short k, g;
	if (planes > 8)
		return -1;
	memset(&src, 0, sizeof src);
	for (k = 0; k < planes; k++)
		for (g = 0; g < 2; g++)
			std[k * 2 + g] = (unsigned short) (0x1357 * (k + 1) + 0x0f0f * g + 1);
	memset(dev, 0, sizeof dev);
	src.fd_addr = std;
	src.fd_w = 32;
	src.fd_h = 1;
	src.fd_wdwidth = 2;
	src.fd_stand = 1;
	src.fd_nplanes = planes;
	dst = src;
	dst.fd_addr = dev;
	dst.fd_stand = 0;
	vr_trnfm(vdi_h, &src, &dst);
	for (k = 0; k < planes; k++)
		for (g = 0; g < 2; g++)
			if (dev[g * planes + k] != std[k * 2 + g])
				return -1;
	return 0;
}


int scr_init(void)
{
	short *info = scr_info, have;

	band_w = (scr_w + 15) & ~15L;
	have = scr_have = vq_scrninfo(vdi_h, info);
	format = have ? info[0] : own_format();
#ifdef EW_ST
	if (planes == 16) {		/* (the ST edition is frozen: the Falcon's form only) */
#else
	if (planes == 15 || planes == 16 || planes == 24 || planes == 32) {
#endif
		truecolour = 1;
		/* where each colour's bits go (vq_scrninfo's; without it the
		   Falcon's 5-6-5, or for a card's 15, 24 or 32 bits the
		   usual); on a card with the bytes the other way round (Intel)
		   work_out[14]'s bit 7 (EdDI 1.1) */
		tc_form(&tc, planes, have ? info : NULL);
		log_event("screen: %s%s", tc_name(&tc), have ? "" : " (no vq_scrninfo)");
#ifndef EW_ST
		if (!tc.same) {
			/* a card's: as the screen shows it (the Falcon's own 5-6-5
			   left as it is) */
			static short seen[272];
			memcpy(seen, info, sizeof seen);
			if (scr_seen_form(seen)) {
				tc_form(&tc, planes, seen);
				log_event("screen: seen as %s", tc_name(&tc));
			}
		}
#endif
		swapped = tc.intel;
		wide = !tc.same;
#ifndef EW_ST
		deep = wide && tc.deep;	/* (the page at 8 bits a colour: DESIGN.md) */
#endif
		/* the screen's height when there is the ST RAM, keeping some for others */
		return bufs((short) scr_h) || bufs(BAND);
	}
	if (planes != 1 && planes != 2 && planes != 4 && planes != 8)
		return 0;
	ncol = (short) (1 << planes);
	own_pens(ncol == 256 && opt.palette);
	read_pens();
	if (!c2p_init())
		return 0;
	img_pal = &pic_pal;
	img_pal_changed();
	return bufs((short) scr_h) || bufs(BAND);
}

int scr_planar(void)
{
	return !truecolour;
}

int scr_band_rows(void)
{
	return rows;
}

const char *scr_mode(void)
{
	if (truecolour) {
		if (wide)
			return planes == 32 ? "true colour (32 bits)" : planes == 24 ? "true colour (24 bits)" :
			       "true colour (15 bits)";
		return swapped ? "true colour (Intel order)" : "true colour";
	}
	switch (ncol) {
	case 2: return "monochrome";
	case 4: return "4 colours";
	case 16: return "16 colours";
	}
	return own ? "256 colours (EWeb's)" : "256 colours";
}

/* the screen's nearest colour to 0xRRGGBB, as a pixel value */
static uint8_t pen(void *ud, uint32_t rgb)
{
	unsigned key = (unsigned) ((rgb >> 12 & 0xf00) | (rgb >> 8 & 0xf0) | (rgb >> 4 & 0xf));
	long best = 0x7fffffffL;
	short i, pick = 0;
	int r, g, b;
	if (nearest_of[key])
		return (uint8_t) (nearest_of[key] - 1);
	r = (int) (rgb >> 16 & 255);
	g = (int) (rgb >> 8 & 255);
	b = (int) (rgb & 255);
	if (ncol == 2) {
		/* black or white by brightness: text stays readable on light grey */
		long y = 299L * r + 587L * g + 114L * b;
		long y0 = 299L * pal[0][0] + 587L * pal[0][1] + 114L * pal[0][2];
		long y1 = 299L * pal[1][0] + 587L * pal[1][1] + 114L * pal[1][2];
		long mid = (y0 + y1) / 2;
		pick = (y >= mid) == (y0 >= y1) ? 0 : 1;
	} else {
		for (i = 0; i < ncol; i++) {
			long dr = r - pal[i][0], dg = g - pal[i][1], db = b - pal[i][2];
			long d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
			if (d < best) {
				best = d;
				pick = i;
			}
		}
	}
	nearest_of[key] = (unsigned char) (pick + 1);
	return (uint8_t) pick;
}

/* a monochrome screen's fills: grey as a pattern of black and white by
   its brightness (pure white and black stay solid) */
static int shade(void *ud, uint32_t rgb, uint8_t *dark, uint8_t *light)
{
	/* (each item's colour asks: the last few colours' levels kept, and
	   which pen is white while the two pens are as they were; nine long
	   multiplies and a divide each time were libgcc's calls on the ST,
	   a tenth of its drawing of a page) */
	static uint32_t key[8] = { 0xffffffffUL, 0xffffffffUL, 0xffffffffUL, 0xffffffffUL,
				   0xffffffffUL, 0xffffffffUL, 0xffffffffUL, 0xffffffffUL };
	static int8_t lev[8];
	static uint8_t was[2][3];
	static int white = -1;
	unsigned k;
	if (ncol != 2)
		return -1;
	if (white < 0 || memcmp(was, pal, sizeof was) != 0) {
		long y0 = 299L * pal[0][0] + 587L * pal[0][1] + 114L * pal[0][2];
		long y1 = 299L * pal[1][0] + 587L * pal[1][1] + 114L * pal[1][2];
		memcpy(was, pal, sizeof was);
		white = y0 >= y1 ? 0 : 1;
	}
	*light = (uint8_t) white;
	*dark = (uint8_t) !white;
	rgb &= 0xffffff;
	k = (unsigned) (rgb ^ rgb >> 9 ^ rgb >> 17) & 7;
	if (key[k] != rgb) {
		long y = 299L * (rgb >> 16 & 255) + 587L * (rgb >> 8 & 255) + 114L * (rgb & 255);
		key[k] = rgb;
		lev[k] = (int8_t) ((y * 16 + 127500L) / 255000L);
	}
	return lev[k];
}

/* a picture as decoded at its size (img.c), and its pens in the modes
   with a palette */
static int picture(void *ud, void *img, int32_t w, int32_t h, const PIC **pic, const uint8_t **pens)
{
	(void) ud;
	return img_picture(img, w, h, pic, pens);
}

/* chunky to planes, 8 pixels at a time: for pixel i of 8 with value v,
   its bit in each plane's byte, planes 0-3 in lo (plane 0 the top byte)
   and 4-7 in hi; the 8 looked up and ORed */
static unsigned long c2p_lo[8][256], (*c2p_hi)[256];	/* hi: planes 4-7, made for 256 colours only */

static int c2p_init(void)
{
	int i, v, k;
#ifdef EW_ST
	/* (EWEB.PRG makes 2, 4 and 8 planes with ui/c2p.h: the tables for
	   one plane only, and none of the 8 KB for 256 colours) */
	if (planes > 4 && c2p_hi == NULL && (c2p_hi = malloc(8 * sizeof *c2p_hi)) == NULL)
		return 0;
#endif
	for (i = 0; i < 8; i++)
		for (v = 0; v < 256; v++) {
			unsigned long lo = 0, hi = 0;
			for (k = 0; k < 4; k++) {
				if (v >> k & 1)
					lo |= (unsigned long) (0x80 >> i) << (8 * (3 - k));
				if (v >> (k + 4) & 1)
					hi |= (unsigned long) (0x80 >> i) << (8 * (3 - k));
			}
			c2p_lo[i][v] = lo;
			if (c2p_hi != NULL)
				c2p_hi[i][v] = hi;
		}
	return 1;
}

static inline __attribute__((always_inline)) unsigned long eight(const unsigned long t[8][256], const unsigned char *s)
{
	return t[0][s[0]] | t[1][s[1]] | t[2][s[2]] | t[3][s[3]] | t[4][s[4]] | t[5][s[5]] | t[6][s[6]] | t[7][s[7]];
}

/* 16 pixels of chunky's as np planes' words */
static inline __attribute__((always_inline)) void sixteen(const unsigned char *src, short np, unsigned short *to)
{
	unsigned long a, b;
	short k;
#if defined(EW_ST) && defined(__mc68000__)
	if (np == 1) {
		/* a monochrome screen's: each pixel's low bit shifted into the
		   word, about 20 cycles a pixel (the tables' look-ups, about 58) */
		const unsigned char *s = src;
		unsigned short w = 0;
		unsigned char t;
		__asm__(".rept 16\n\t"
			"move.b (%1)+,%2\n\t"
			"lsr.b #1,%2\n\t"
			"addx.w %0,%0\n\t"
			".endr"
			: "+d" (w), "+a" (s), "=&d" (t) : "m" (*(const unsigned char (*)[16]) src) : "cc");
		to[0] = w;
		return;
	}
#endif
	a = eight(c2p_lo, src);
	b = eight(c2p_lo, src + 8);
	for (k = 0; k < 4 && k < np; k++)
		to[k] = (unsigned short) ((a >> (8 * (3 - k)) & 0xff) << 8 | (b >> (8 * (3 - k)) & 0xff));
	if (np > 4) {
		unsigned long c = eight(c2p_hi, src), d = eight(c2p_hi, src + 8);
		for (; k < np; k++)
			to[k] = (unsigned short) ((c >> (8 * (7 - k)) & 0xff) << 8 | (d >> (8 * (7 - k)) & 0xff));
	}
}

/* chunky's h rows (words * 16 pixels each) as planes: the screen's own
   (interleaved) in dev_buf, or the standard ones in std_buf. Stores go
   through running pointers (an index times the planes was a multiply a
   word, most of the time on a stock Falcon), and a run of 16 pixels that
   is one long four times over (a colour, or a grey's pattern where the
   screen has few pens: most of a page is its background) takes its
   planes' words from the last such run's when it is the same long */
static void to_planes(short h, long words, int interleaved)
{
	const short np = planes;
#ifndef EW_ST
	if (np == 8 || np == 4 || np == 2) {
		/* the 68030's (ui/c2p.h): merges between registers, the words
		   made two a long and stored as they come; a window of the news
		   page's planes in 256 colours was 0.81 ms a row of a stock
		   Falcon's under NVDI (13,000 cycles), most of a scroll's time
		   where no kept page fits (15 Nov 2026) */
		long plane = words * h, r, g;
		const long nl = np / 2;
		uint32_t last = 0, fill[4], w[4];
		int have = 0;
		for (r = 0; r < h; r++) {
			const uint32_t *q = (const uint32_t *) (const void *) (chunky + r * words * 16);
			uint32_t *lo = interleaved ? (uint32_t *) (void *) (dev_buf + r * words * np) : NULL;
			unsigned short *out = interleaved ? NULL : std_buf + r * words;
			for (g = 0; g < words; g++, q += 4) {
				const uint32_t *from = w;
				uint32_t q0 = q[0];
				if (q0 == q[1] && q0 == q[2] && q0 == q[3]) {
					if (!have || q0 != last) {
						if (np == 8)
							c2p8(q, fill);
						else
							c2p4(q, fill);
						last = q0;
						have = 1;
					}
					from = fill;
				} else if (np == 8) {
					c2p8(q, w);
				} else {
					c2p4(q, w);
				}
				if (interleaved) {
					long k;
					for (k = 0; k < nl; k++)
						*lo++ = from[k];
				} else {
					unsigned short *o = out++;
					long k;
					for (k = 0; k < nl; k++, o += 2 * plane) {
						o[0] = (unsigned short) (from[k] >> 16);
						o[plane] = (unsigned short) from[k];
					}
				}
			}
		}
		return;
	}
#endif
	long plane = words * h, r, g;
	short k;
	unsigned long last = 0;
	int have = 0;
	unsigned short fill[8], w[8];
	for (r = 0; r < h; r++) {
		const unsigned char *src = chunky + r * words * 16;
		unsigned short *out = interleaved ? dev_buf + r * words * np : std_buf + r * words;
		for (g = 0; g < words; g++, src += 16) {
			const unsigned long *q = (const unsigned long *) (const void *) src;
			const unsigned short *from = w;
			unsigned long q0 = q[0];
			if (q0 == q[1] && q0 == q[2] && q0 == q[3]) {
				if (!have || q0 != last) {
					sixteen(src, np, fill);
					last = q0;
					have = 1;
				}
				from = fill;
			} else {
				sixteen(src, np, w);
			}
			if (interleaved) {
				for (k = 0; k < np; k++)
					*out++ = from[k];
			} else {
				unsigned short *o = out++;
				for (k = 0; k < np; k++, o += plane)
					*o = from[k];
			}
		}
	}
}

/* dev_buf's h rows of words * 16 pixels, from chunky in the modes with
   planes, made the screen's own */
static void make(short h, long words)
{
	MFDB src, dst;
	memset(&dst, 0, sizeof dst);
	dst.fd_addr = dev_buf;
	dst.fd_w = (short) (words * 16);
	dst.fd_h = h;
	dst.fd_wdwidth = (short) words;
	dst.fd_nplanes = planes;
	if (truecolour) {
		if (wide) {
			long r, row = dev_row(words);
			for (r = 0; r < h; r++)
#ifndef EW_ST
				if (tc_bpp == 32)
					tc_row32(&tc, (const uint8_t *) tc_buf + r * words * 64, (uint8_t *) dev_buf + r * row,
						 words * 16);
				else
#endif
					tc_row(&tc, tc_buf + r * words * 16, (uint8_t *) dev_buf + r * row, words * 16);
		} else if (swapped) {
			unsigned short *p = dev_buf;
			long n = words * 16 * h;
			while (n-- > 0) {
				*p = (unsigned short) (*p << 8 | *p >> 8);
				p++;
			}
		}
	} else if (format == 0) {
		to_planes(h, words, 1);	/* the screen's own planes: no transform */
	} else if (format == 2 && planes == 8) {
		memcpy(dev_buf, chunky, (size_t) (words * 16 * h));	/* a byte a pixel already */
	} else {
		to_planes(h, words, 0);
		src = dst;
		src.fd_addr = std_buf;
		src.fd_stand = 1;
		vr_trnfm(vdi_h, &src, &dst);
	}
}

/* h rows of words * 16 pixels in the screen's own form, at at, to the
   screen at x, y: w pixels of them, from column sx, in vro_cpyfm's mode
   (3 in their place, 4 the screen's cleared where theirs are set, 7 ORed) */
static void blit(void *at, short h, long words, short sx, short w, short x, short y, short mode)
{
	MFDB src, scr;
	short pxy[8];
	memset(&scr, 0, sizeof scr);
	memset(&src, 0, sizeof src);
	src.fd_addr = at;
	src.fd_w = (short) (words * 16);
	src.fd_h = h;
	src.fd_wdwidth = (short) words;
	src.fd_nplanes = planes;
	pxy[0] = sx;
	pxy[1] = 0;
	pxy[2] = sx + w - 1;
	pxy[3] = h - 1;
	pxy[4] = x;
	pxy[5] = y;
	pxy[6] = x + w - 1;
	pxy[7] = y + h - 1;
	vro_cpyfm(vdi_h, mode, pxy, &src, &scr);
}

/* dev_buf's h rows, made from chunky, to the screen */
static void put(short h, long words, short sx, short w, short x, short y)
{
	make(h, words);
	blit(dev_buf, h, words, sx, w, x, y, 3);
}

/* each colour's pixel value (or 5-6-5 pixel); with EWeb's colours on, of
   the pens that keep their colours (ui/fixpen.c) */
static void rgb_map(unsigned short *map, const unsigned long *col, short ncol)
{
	short i;
#if !defined EW_ST && defined RGB_MAP_PAD
	if (ncol < 0)	/* (never: bytes that keep screen.o's code after it at 1.22's places, the Makefile) */
		__asm__ __volatile__(".skip " RGB_MAP_PAD);
#endif
	for (i = 0; i < ncol; i++) {
		unsigned long c = col[i];
		map[i] = truecolour ? (unsigned short) ((c >> 8 & 0xf800) | (c >> 5 & 0x07e0) | (c >> 3 & 0x001f)) :
#ifndef EW_ST
			 own && ncol == 256 ? scr_fixed_pen((uint32_t) c, (const unsigned char (*)[3]) pal) :
#endif
			 pen(NULL, (uint32_t) c);
	}
}

/* n rows of pix (w wide), from row y, into chunky (or dev_buf) */
static void rgb_rows(const unsigned char *pix, const unsigned short *map, short w, long words, short y, short n)
{
	short r, x;
	for (r = 0; r < n; r++) {
		const unsigned char *s = pix + (long) (y + r) * w;
		if (truecolour) {
			unsigned short *d = tc_buf + r * words * 16;
			for (x = 0; x < w; x++)
				d[x] = map[s[x]];
		} else {
			unsigned char *d = chunky + r * words * 16;
			for (x = 0; x < w; x++)
				d[x] = (unsigned char) map[s[x]];
		}
	}
}

void scr_rgb(const unsigned char *pix, const unsigned long *col, short ncol, short w, short h, const GRECT *at,
	     const GRECT *part)
{
	unsigned short map[256];
	long words = (w + 15) / 16;
	short y0, sx = part->x - at->x, sy = part->y - at->y;
	if (part->w <= 0 || part->h <= 0 || words * 16 > band_w)
		return;
	rgb_map(map, col, ncol);
	for (y0 = 0; y0 < part->h; y0 += rows) {
		short n = part->h - y0 > rows ? rows : part->h - y0;
		rgb_rows(pix, map, w, words, sy + y0, n);
		put(n, words, sx, part->w, part->x, part->y + y0);
	}
}

long scr_dev_size(short w, short h)
{
	return dev_row((w + 15) / 16) * h;
}

void *scr_dev_alloc(long n)
{
	CODE_PAD(n == -12345, CP_SCREEN_SCR_DEV_ALLOC);
	return st_alloc(n);
}

void scr_dev_free(void *p)
{
	CODE_PAD((uintptr_t) p == 1, CP_SCREEN_SCR_DEV_FREE);
	if (p != NULL)
		st_release(p);
}

int scr_rgb_dev(const unsigned char *pix, const unsigned long *col, short ncol, short w, short h, void *dev)
{
	unsigned short map[256];
	long words = (w + 15) / 16, row = dev_row(words);
	short y0;
	if (words * 16 > band_w)
		return 0;
	rgb_map(map, col, ncol);
	for (y0 = 0; y0 < h; y0 += rows) {
		short n = h - y0 > rows ? rows : h - y0;
		rgb_rows(pix, map, w, words, y0, n);
		make(n, words);
		memcpy((char *) dev + y0 * row, dev_buf, (size_t) (n * row));
	}
	return 1;
}

void scr_blit_dev(void *dev, short w, short h, const GRECT *at, const GRECT *part)
{
	long words = (w + 15) / 16, row = dev_row(words);
	short sy = part->y - at->y;
	if (part->w > 0 && part->h > 0)
		blit((char *) dev + sy * row, part->h, words, part->x - at->x, part->w, part->x, part->y, 3);
}

/* a picture with holes (its colour 0: what is under it shows), as
   rgb_map: its pixel values (0 in a hole), or its mask (every bit of a
   pixel set, but in a hole). Drawn as the mask clearing the screen's
   pixels, then the picture ORed in: the same in every mode */
static void hole_map(unsigned short *map, const unsigned long *col, short n, int mask)
{
	short i;
	rgb_map(map, col, n);
	if (mask)
		for (i = 1; i < n; i++)
			map[i] = truecolour ? 0xffff : (unsigned short) (ncol - 1);
	map[0] = 0;
}

int scr_holes_dev(const unsigned char *pix, const unsigned long *col, short n, short w, short h, void *dev)
{
	unsigned short map[256];
	long words = (w + 15) / 16, row = dev_row(words);
	short y0, k;
	if (words * 16 > band_w)
		return 0;
	for (k = 0; k < 2; k++) {
		hole_map(map, col, n, k);
		for (y0 = 0; y0 < h; y0 += rows) {
			short m = h - y0 > rows ? rows : h - y0;
			rgb_rows(pix, map, w, words, y0, m);
			make(m, words);
			memcpy((char *) dev + (k * h + y0) * row, dev_buf, (size_t) (m * row));
		}
	}
	return 1;
}

void scr_blit_holes(void *dev, short w, short h, const GRECT *at, const GRECT *part)
{
	long words = (w + 15) / 16, row = dev_row(words);
	short sy = part->y - at->y, sx = part->x - at->x;
	if (part->w <= 0 || part->h <= 0)
		return;
	blit((char *) dev + (h + sy) * row, part->h, words, sx, part->w, part->x, part->y, 4);
	blit((char *) dev + sy * row, part->h, words, sx, part->w, part->x, part->y, 7);
}

void scr_holes(const unsigned char *pix, const unsigned long *col, short n, short w, short h, const GRECT *at,
	       const GRECT *part)
{
	unsigned short map[256];
	long words = (w + 15) / 16;
	short y0, k, sx = part->x - at->x, sy = part->y - at->y;
	(void) h;
	if (part->w <= 0 || part->h <= 0 || words * 16 > band_w)
		return;
	for (k = 1; k >= 0; k--) {		/* the mask, then the picture */
		hole_map(map, col, n, k);
		for (y0 = 0; y0 < part->h; y0 += rows) {
			short m = part->h - y0 > rows ? rows : part->h - y0;
			rgb_rows(pix, map, w, words, sy + y0, m);
			make(m, words);
			blit(dev_buf, m, words, sx, part->w, part->x, part->y + y0, k ? 4 : 7);
		}
	}
}

/* VDI colour i as the canvas has it: its pixel value, or in true colour
   its 5-6-5 pixel */
static unsigned short vdi_px(short i)
{
	if (truecolour) {
		short rgb[3];
		vq_color(vdi_h, i, rgb);
		return (unsigned short) ((from1000(rgb[0]) >> 3) << 11 | (from1000(rgb[1]) >> 2) << 5 |
					 from1000(rgb[2]) >> 3);
	}
	return (unsigned short) (scr_have ? scr_info[16 + i] & (ncol - 1) : std_pixel(i));
}

int scr_button_dev(short w, short h, short bg, const SCR_LINE *ln, short nl, const unsigned char *pix,
		   const unsigned long *col, short n, short pw, short ph, short ix, short iy, void *dev)
{
	unsigned short map[256], ground = vdi_px(bg), lc[8];
	long words = (w + 15) / 16, row = dev_row(words);
	short y0, r, x, k;
	if (words * 16 > band_w || nl > 8)
		return 0;
	rgb_map(map, col, n);
	for (k = 0; k < nl; k++)
		lc[k] = vdi_px(ln[k].col);
	for (y0 = 0; y0 < h; y0 += rows) {
		short m = h - y0 > rows ? rows : h - y0;
		for (r = 0; r < m; r++) {
			short y = y0 + r;
			unsigned short *d16 = tc_buf + r * words * 16;
			unsigned char *d8 = chunky + r * words * 16;
#define PUT(xx, v) (truecolour ? (void) (d16[xx] = (v)) : (void) (d8[xx] = (unsigned char) (v)))
			for (x = 0; x < words * 16; x++)
				PUT(x, ground);
			if (y >= iy && y < iy + ph) {
				const unsigned char *s = pix + (long) (y - iy) * pw;
				for (x = 0; x < pw; x++)
					if (s[x] && ix + x >= 0 && ix + x < w)
						PUT(ix + x, map[s[x]]);
			}
			for (k = 0; k < nl; k++) {
				const SCR_LINE *l = &ln[k];
				if (y >= l->y0 && y <= l->y1)
					for (x = l->x0; x <= l->x1; x++)
						if (x >= 0 && x < w)
							PUT(x, lc[k]);
			}
#undef PUT
		}
		make(m, words);
		memcpy((char *) dev + y0 * row, dev_buf, (size_t) (m * row));
	}
	return 1;
}

/* the page drawn into memory and put on the screen, ms each since the
   speed build last read them (main.c's AESPART lines) */
unsigned long scr_ms_canvas, scr_ms_put;

void scr_page(const page *p, const GRECT *area, int32_t px, int32_t py)
{
	short y0;
	canvas c;
	long words;
	unsigned long t0, t1;

	if (area->w <= 0 || area->h <= 0)
		return;
	memset(&c, 0, sizeof c);
	c.w = area->w > band_w ? (int32_t) band_w : area->w;
	words = (c.w + 15) / 16;	/* (only as wide as the area: a strip scrolled in is narrow) */
	c.ox = px;
	c.pen = pen;
	c.shade = shade;
	c.pal = (const uint8_t (*)[3]) pal;	/* (translucent items mixed through it) */
	c.picture = picture;
	c.marked = p != NULL && win_mark(&c.mark, &c.mark_rgb);	/* (the selection, Edit > Find's words) */
	c.pressed = (uint16_t) (p != NULL ? win_pressed() : 0);	/* (a link held down) */
	c.aes_bars = 1;		/* (the boxes' bars: win.c draws them over this, the AES's) */
	for (y0 = 0; y0 < area->h; y0 += rows) {
		short h = area->h - y0 > rows ? rows : area->h - y0;
		c.h = h;
		c.oy = py + y0;
		if (truecolour) {
			c.pix = (uint8_t *) tc_buf;
#ifdef EW_ST
			c.stride = words * 16 * 2;
			c.bpp = 16;
#else
			c.bpp = deep ? 32 : 16;
			c.stride = words * 16 * (c.bpp / 8);
#endif
		} else {
			c.pix = chunky;
			c.stride = words * 16;
			c.bpp = 8;
		}
		t0 = pf_ms();
#ifdef EW_ST
		if (p != NULL && planes == 1 && format == 0 && !truecolour) {
			/* the ST's monochrome screen: a band of fills, text and
			   pictures' pens drawn straight into the screen's plane
			   (canvas.c's one plane, the same bits), no byte a pixel
			   turned into it after (DESIGN.md, The ST edition's speed) */
			canvas b = c;
			b.pix = (uint8_t *) dev_buf;
			b.stride = words * 2;
			b.bpp = 1;
			b.bx = 0;
			if (cv_page_planes(&b, p)) {
				cv_page(&b, p);
				t1 = pf_ms();
				blit(dev_buf, h, words, 0, (short) c.w, area->x, area->y + y0, 3);
				scr_ms_canvas += t1 - t0;
				scr_ms_put += pf_ms() - t1;
				continue;
			}
		}
#endif
		if (p != NULL) {
			cv_page(&c, p);
		} else if (truecolour) {
#ifdef EW_ST
			memset(tc_buf, 0xff, words * 16 * 2 * h);
#else
			memset(tc_buf, 0xff, words * 16 * (c.bpp / 8) * h);
#endif
		} else {
			memset(chunky, pen(NULL, 0xffffff), words * 16 * h);
		}
		t1 = pf_ms();
#ifndef EW_ST
		tc_bpp = c.bpp;
#endif
		put(h, words, 0, (short) c.w, area->x, area->y + y0);
#ifndef EW_ST
		tc_bpp = 16;
#endif
		scr_ms_canvas += t1 - t0;
		scr_ms_put += pf_ms() - t1;
	}
}

#ifndef EW_ST
/* ---------------------------------------------------------------- the page kept off the screen

   On a machine with TT or Fast RAM, the page around the window's place
   (win.c's pic: the window's rows, a window above and one below) is kept
   in the screen's own form in ST RAM, rows of it drawn at rest; a scroll
   is then a copy from it to the screen, and rows not kept yet are made
   here and put on the screen at once, never seen a band at a time
   (the owner's clip, 2 Nov 2026). Only where a row of the screen's form is a
   row of memory: the Atari's interleaved planes, packed bytes, true
   colour (vr_trnfm's other forms aren't known to be) */
/* the kept rows in pieces, each piece_rows rows (a whole number of 16:
   a band of win.c's never crosses two): one piece where ST RAM is had in
   one block, else pieces of PIECE_ROWS from the heap where it has room
   already (a 4 MB Falcon with the news page: 484 KB free in the heap but
   none of it 331 KB in one, and the kept page was a window and 26 rows;
   a line scrolled was then whole 425 ms after the key, a page 2 s) */
#define PIECE_ROWS 64
#define PIECES_MAX 128
static unsigned char *piece[PIECES_MAX];
static unsigned char piece_st[PIECES_MAX];	/* a heap store's piece from the system's ST RAM (st_alloc) */
static short npieces, piece_rows;
static unsigned char *store;		/* (piece[0]: kept rows there are) */
static int store_heap;			/* from the heap (malloc): a machine with no TT RAM */
static long store_row;
static short store_rows, store_w, store_words;

/* the address of kept row r */
static unsigned char *store_at(long r)
{
	return piece[r / piece_rows] + (r % piece_rows) * store_row;
}

/* rows from r to the end of its piece */
static short piece_left(short r)
{
	return (short) (piece_rows - r % piece_rows);
}

static void store_free(void)
{
	CODE_PAD(store_rows < -30000, CP_SCREEN_STORE_FREE);
	short k;
	for (k = 0; k < npieces; k++) {
		if (store_heap && !piece_st[k])
			free(piece[k]);
		else
			st_release(piece[k]);
		piece[k] = NULL;
		piece_st[k] = 0;
	}
	npieces = 0;
	store = NULL;
	store_rows = 0;
}

int scr_store(short w, short n)
{
	long row, size, free_st;
	scr_store_part_drop();
	store_free();
	if (w <= 0 || n <= 0 || !(truecolour || format == 0 || (format == 2 && planes == 8)))
		return 0;
	store_words = (short) ((w + 15) / 16);
	if (store_words * 16L > band_w)
		return 0;
	row = format == 2 && !truecolour ? store_words * 16L : dev_row(store_words);
	size = row * n;
	free_st = (long) Mxalloc(-1, 0);
	store_row = row;
#ifndef EW_ST
	if (st_pool_on()) {
		/* the accessory: from its own ST RAM, where it has room */
		store_heap = 0;
		if (st_pool_largest() < size || (piece[0] = st_alloc(size)) == NULL) {
			log_event("kept page: no room for %ld KB, the accessory's ST RAM %ld KB", size >> 10,
				  st_pool_largest() >> 10);
			return 0;
		}
		npieces = 1;
		piece_rows = n;
	} else
#endif
	if ((long) Mxalloc(-1, 1) > 0) {
		/* TT or Fast RAM, where the heap is: ST RAM of its own, a
		   megabyte left for the rest at least */
		store_heap = 0;
		if (free_st < size + (1L << 20) || (piece[0] = st_alloc(size)) == NULL) {
			log_event("kept page: no room for %ld KB, ST RAM free %ld KB", size >> 10, free_st >> 10);
			return 0;
		}
		npieces = 1;
		piece_rows = n;
	} else if (free_st >= size + 256L * 1024 && (piece[0] = st_alloc(size)) != NULL) {
		/* none (a stock Falcon, a TT without it): from the system's ST
		   RAM where 256 KB stay free, given back to it while a page
		   loads (win_pic_busy) and when one doesn't fit (br_shed) */
		store_heap = 0;
		npieces = 1;
		piece_rows = n;
	} else {
		/* else from the heap (on a 4 MB Falcon nearly all the ST RAM: 110
		   KB left with the news page), but only from what it has free
		   already: the heap grown for it held memory the next page
		   needed, and the news page was made twice (14 s to 28) */
		short k, want = (short) ((n + PIECE_ROWS - 1) / PIECE_ROWS);
		store_heap = 1;
		piece_rows = PIECE_ROWS;
		if (want > PIECES_MAX) {
			log_event("kept page: no room for %ld KB, ST RAM free %ld KB", size >> 10, free_st >> 10);
			return 0;
		}
		short heap_out = 0;
		for (k = 0; k < want; k++) {
			piece[k] = heap_out ? NULL : malloc((size_t) (row * PIECE_ROWS));
			if (piece[k] != NULL && (long) Mxalloc(-1, 0) < free_st) {
				/* the heap grew for it: its own room is used up, so
				   the piece and the block it grew by go back at once
				   (heap_trim) and the rest come from the system's ST
				   RAM; kept, the next pieces came from that block as
				   the heap's own room and the system had none left for
				   the rest (1.33's candidates: 15 of 17 pieces, ST
				   RAM's largest 485 KB down to 101) */
				free(piece[k]);
				piece[k] = NULL;
				heap_trim();
				heap_out = 1;
			}
			/* (what the heap hasn't, from the system's ST RAM while 256
			   KB stay free there, as a whole store would: the news page's
			   331 KB on a stock Falcon fell to 221 KB, a page scrolled 50
			   ms to 70, for 4 KB less of the heap's free room, 1.29) */
			if (piece[k] == NULL && (long) Mxalloc(-1, 0) >= row * PIECE_ROWS + 256L * 1024 &&
			    (piece[k] = st_alloc(row * PIECE_ROWS)) != NULL) {
				piece_st[k] = 1;
				free_st = (long) Mxalloc(-1, 0);	/* (the heap's next pieces told against it) */
			}
			if (piece[k] == NULL)
				break;
			npieces = k + 1;
		}
		if (npieces < want) {
			short st_n = 0, j;
			for (j = 0; j < npieces; j++)
				st_n += piece_st[j];
			log_event("kept page: no room for %ld KB, ST RAM free %ld KB (%d of %d pieces: %d from the heap, "
				  "%d from ST RAM, its largest then %ld KB)", size >> 10, free_st >> 10, npieces, want,
				  npieces - st_n, st_n, (long) Mxalloc(-1, 0) >> 10);
			store_free();
			heap_trim();	/* (any block it grew by given back) */
			return 0;
		}
	}
	log_event("kept page %ld KB in %d, ST RAM free %ld KB", size >> 10, npieces, (long) Mxalloc(-1, 0) >> 10);
	store = piece[0];
	store_rows = n;
	store_w = w;
	return 1;
}

/* n rows w wide kept, as scr_store, but only where they leave the
   system's ST RAM half free and a megabyte more (more of the page than
   the window and one either side, drawn at rest: a stock Falcon draws a
   window of a page in about half a second, and the owner's 14 MB scrolled
   past three windows in a second or two, 4 Nov 2026); not from the heap */
int scr_store_ample(short w, short n)
{
	CODE_PAD(n == -12345, CP_SCREEN_SCR_STORE_AMPLE);
	long row, size, free_st;
	scr_store(0, 0);
	if (w <= 0 || n <= 0 || !(truecolour || format == 0 || (format == 2 && planes == 8)))
		return 0;
	row = format == 2 && !truecolour ? ((w + 15) / 16) * 16L : dev_row((w + 15) / 16);
	size = row * n;
	free_st = (long) Mxalloc(-1, 0);
#ifndef EW_ST
	if (st_pool_on())
		free_st = st_pool_largest() >= size ? -1 : 0;	/* (its own: no more than it has) */
	if (free_st != -1)
#endif
	if (free_st == -32 || free_st < 2 * size + (1L << 20))
		return 0;
	if (!scr_store(w, n))
		return 0;
	if (store_heap) {
		scr_store(0, 0);
		return 0;
	}
	return 1;
}

/* the kept rows the heap's (a 4 MB Falcon's: given back while pictures come) */
int scr_store_heap(void)
{
	return store != NULL && store_heap;
}

/* a band being drawn in parts (scr_store_draw_part): where it goes, and
   its pixels so far (in planar and packed modes a buffer of its own, not
   chunky, which anything drawn meanwhile writes over; in true colour the
   kept rows themselves) */
static struct {
	const page *p;
	int32_t px, py;
	short at, n;
	long pos;		/* (cv_page_part's place; 0: none) */
} part;
static unsigned char *part_buf;
static long part_size;

void scr_store_part_drop(void)
{
	part.pos = 0;
	part.p = NULL;
}

static void store_canvas(canvas *c, int32_t px)
{
	memset(c, 0, sizeof *c);
	c->w = store_w;
	c->ox = px;
	c->pen = pen;
	c->shade = shade;
	c->pal = (const uint8_t (*)[3]) pal;
	c->picture = picture;
	c->marked = win_mark(&c->mark, &c->mark_rgb);
	c->pressed = (uint16_t) win_pressed();
	c->aes_bars = 1;
}

int scr_store_draw_part(const page *p, int32_t px, int32_t py, short at, short n, int (*stop)(void *), void *ud)
{
	unsigned short *keep = dev_buf, *keep_tc = tc_buf;
	unsigned char *was = chunky;
	canvas c;
	long pos, need = store_words * 16L * n * (wide ? (deep ? 4 : 2) : 1);
	unsigned long t0, t1;
	if (store == NULL || p == NULL || at < 0 || at + n > store_rows)
		return 1;
	if (n > rows) {
		scr_store_draw(p, px, py, at, n);
		return 1;
	}
	if ((!truecolour || wide) && part_size < need) {
		free(part_buf);
		part_size = 0;
		part_buf = malloc((size_t) need);
		if (part_buf == NULL) {
			scr_store_draw(p, px, py, at, n);
			return 1;
		}
		part_size = need;
	}
	if (part.pos == 0 || part.p != p || part.px != px || part.py != py || part.at != at || part.n != n) {
		part.p = p;
		part.px = px;
		part.py = py;
		part.at = at;
		part.n = n;
		part.pos = 0;
	}
	store_canvas(&c, px);
	c.h = n;
	c.oy = py;
	if (piece_left(at) < n) {
		/* (across two pieces: not a band of win.c's) */
		scr_store_draw(p, px, py, at, n);
		return 1;
	}
	dev_buf = (unsigned short *) (void *) store_at(at);
	if (truecolour) {
		c.pix = wide ? part_buf : (uint8_t *) dev_buf;	/* (where wide, widened at the end) */
#ifdef EW_ST
		c.stride = store_words * 32L;
		c.bpp = 16;
#else
		c.bpp = deep ? 32 : 16;
		c.stride = store_words * 2L * c.bpp;
#endif
	} else {
		c.pix = part_buf;
		c.stride = store_words * 16L;
		c.bpp = 8;
	}
	t0 = pf_ms();
	pos = cv_page_part(&c, p, part.pos, stop, ud);
	t1 = pf_ms();
	scr_ms_canvas += t1 - t0;
	if (pos >= 0) {
		part.pos = pos;
		dev_buf = keep;
		return 0;
	}
	if (!truecolour)
		chunky = part_buf;	/* (made from the part's own pixels) */
	else if (wide)
		tc_buf = (unsigned short *) (void *) part_buf;
#ifndef EW_ST
	tc_bpp = c.bpp;
#endif
	make(n, store_words);	/* (in true colour its bytes turned, where the screen's are) */
#ifndef EW_ST
	tc_bpp = 16;
#endif
	chunky = was;
	tc_buf = keep_tc;
	dev_buf = keep;
	scr_ms_put += pf_ms() - t1;
	scr_store_part_drop();
	return 1;
}

void scr_store_draw(const page *p, int32_t px, int32_t py, short at, short n)
{
	unsigned short *keep = dev_buf;
	canvas c;
	short y0;
	unsigned long t0, t1;
	if (store == NULL || p == NULL || at < 0 || at + n > store_rows)
		return;
	if (part.pos != 0 && at < part.at + part.n && at + n > part.at)
		scr_store_part_drop();	/* (its rows drawn whole: in true colour over its pixels) */
	memset(&c, 0, sizeof c);
	c.w = store_w;
	c.ox = px;
	c.pen = pen;
	c.shade = shade;
	c.pal = (const uint8_t (*)[3]) pal;
	c.picture = picture;
	c.marked = win_mark(&c.mark, &c.mark_rgb);
	c.pressed = (uint16_t) win_pressed();
	c.aes_bars = 1;
	for (y0 = 0; y0 < n; y0 += c.h) {
		short h = n - y0 > rows ? rows : n - y0;
		if (h > piece_left(at + y0))
			h = piece_left(at + y0);	/* (to its piece's end) */
		c.h = h;
		c.oy = py + y0;
		dev_buf = (unsigned short *) (void *) store_at(at + y0);
		if (truecolour) {
			c.pix = (uint8_t *) (wide ? tc_buf : dev_buf);
#ifdef EW_ST
			c.stride = store_words * 32L;
			c.bpp = 16;
#else
			c.bpp = deep ? 32 : 16;
			c.stride = store_words * 2L * c.bpp;
#endif
		} else {
			c.pix = chunky;
			c.stride = store_words * 16L;
			c.bpp = 8;
		}
		t0 = pf_ms();
		cv_page(&c, p);
		t1 = pf_ms();
#ifndef EW_ST
		tc_bpp = c.bpp;
#endif
		make(h, store_words);	/* (into the kept rows: dev_buf points there) */
#ifndef EW_ST
		tc_bpp = 16;
#endif
		scr_ms_canvas += t1 - t0;
		scr_ms_put += pf_ms() - t1;
	}
	dev_buf = keep;
}

void scr_store_put(short at, short n, short sx, short w, short x, short y)
{
	MFDB src, scr;
	short pxy[8];
	if (store == NULL || n <= 0 || w <= 0)
		return;
	memset(&scr, 0, sizeof scr);
	memset(&src, 0, sizeof src);
	src.fd_w = (short) (store_words * 16);
	src.fd_h = piece_rows;
	src.fd_wdwidth = store_words;
	src.fd_nplanes = planes;
	while (n > 0) {
		/* a copy a piece (one where it is all one) */
		short r = at % piece_rows, k = piece_left(at) < n ? piece_left(at) : n;
		src.fd_addr = piece[at / piece_rows];
		pxy[0] = sx;
		pxy[1] = r;
		pxy[2] = sx + w - 1;
		pxy[3] = r + k - 1;
		pxy[4] = x;
		pxy[5] = y;
		pxy[6] = x + w - 1;
		pxy[7] = y + k - 1;
		vro_cpyfm(vdi_h, 3, pxy, &src, &scr);
		at += k;
		y += k;
		n -= k;
	}
}
#endif
