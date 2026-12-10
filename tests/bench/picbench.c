/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * picbench.c - a picture decoded as EWeb decodes it (common/src/pic.c),
 * each step timed: PICBENCH.TTP (EWEB.PRG's way: libjpeg-turbo, the DSP)
 * and PICBST.TTP (EWEBST.PRG's: TJpgDec, jpegdc) on the Atari
 * (plat_tos.c, the 200 Hz clock); tests/bench/picbench.py runs them in
 * Hatari.
 *
 *     PICBENCH.TTP [FILE WIDTH HEIGHT [COLOURS [TIMES [WHICH [SOFT]]]]]
 *
 * decodes FILE at WIDTH x HEIGHT (0 0: its own size), then dithers it to
 * COLOURS pens (2: black and white, 4: the Falcon's four, 16: the ST's
 * system colours, 256: a 6 x 6 x 6 cube, greys and the 16; 0: none),
 * TIMES times, and prints each step's time. PICBENCH decodes and dithers
 * on the 68030 and then, on a Falcon, with the DSP (after its checks,
 * which aren't timed; WHICH 1: the 68030's alone, 2: the DSP's alone, for
 * a profiler). The dither is EWeb's (IMG_SOFT: softer in PICBENCH, whole
 * in PICBST); SOFT gives its share in sixteenths (16: whole). In PICBST, a JPEG that TJpgDec can't read (progressive)
 * is read by jpegdc: its open and read are timed too. Without arguments
 * it takes PHOTO.JPG (tests/bench/mkphoto.py) at its size dithered to 16
 * colours and at 192 x 128 to 256, as a release has it.
 *
 * A FILE ending in .Z is a picture's pens as the Gateway would make
 * them (raw deflate, a byte a pixel): it is inflated TIMES times into
 * WIDTH x HEIGHT bytes, each timed (what the Atari would do in place of
 * decoding and dithering).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "pic.h"
#include "img.h"	/* IMG_SOFT: the dither EWeb asks for */
#include "inflate.h"
#ifdef PIC_LIBJPEG
#include "dspjpeg.h"
#else
#include "jpegdc.h"
#endif

static unsigned long ms(unsigned long t)
{
	return t * 1000UL / TICKS_PER_SEC;
}

static int which;		/* 0 both ways, 1 the 68030's, 2 the DSP's */
static int soft = -1;		/* the dither's share, sixteenths; -1: EWeb's (IMG_SOFT) */

/* pens made on the Gateway: inflated, timed */
static int inflate_bench(const char *file, int w, int h, int times)
{
	size_t len;
	char *data = load(file, &len);
	int k;
	if (data == NULL) {
		out("%s: can't read\n", file);
		return 1;
	}
	for (k = 0; k < times; k++) {
		SBUF b;
		unsigned long t0;
		int r;
		sb_init(&b);
		if (!sb_reserve(&b, (long) w * h + 1)) {
			out("out of memory\n");
			free(data);
			return 1;
		}
		t0 = ticks();
		r = inflate_raw((const unsigned char *) data, (long) len, &b, (long) w * h + 1);
		out("inflate %lu ms (%lu bytes to %ld, %dx%d)%s\n", ms(ticks() - t0), (unsigned long) len, (long) b.len,
		    w, h, r == 1 && b.len == (long) w * h ? "" : " WRONG");
		sb_free(&b);
	}
	free(data);
	return 0;
}

static int bench(const char *file, int w, int h, int colours, int times)
{
	static const unsigned char st16[16][3] = {
		{ 255, 255, 255 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 }, { 0, 0, 255 }, { 255, 0, 255 },
		{ 0, 255, 255 }, { 170, 170, 170 }, { 85, 85, 85 }, { 170, 0, 0 }, { 0, 170, 0 }, { 170, 170, 0 },
		{ 0, 0, 170 }, { 170, 0, 170 }, { 0, 170, 170 }, { 0, 0, 0 }
	};
	static const unsigned char mono[2][3] = { { 255, 255, 255 }, { 0, 0, 0 } };
	static const unsigned char four[4][3] = { { 255, 255, 255 }, { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 0 } };
	static unsigned char c256[256][3];
	static PIC_PAL pal;
	char *data;
	size_t len;
	int k, why;

	data = load(file, &len);
	if (data == NULL) {
		out("%s: can't read\n", file);
		return 1;
	}
	if (colours == 2)
		pic_pal_init(&pal, 2, mono);
	else if (colours == 4)
		pic_pal_init(&pal, 4, four);
	else if (colours == 16)
		pic_pal_init(&pal, 16, st16);
	else if (colours == 256) {
		memcpy(c256, st16, sizeof st16);
		for (k = 0; k < 216; k++) {
			c256[16 + k][0] = (unsigned char) (k / 36 * 51);
			c256[16 + k][1] = (unsigned char) (k / 6 % 6 * 51);
			c256[16 + k][2] = (unsigned char) (k % 6 * 51);
		}
		for (k = 232; k < 256; k++)
			c256[k][0] = c256[k][1] = c256[k][2] = (unsigned char) ((k - 232) * 11);
		pic_pal_init(&pal, 256, (const unsigned char (*)[3]) c256);
	} else
		colours = 0;
	if (colours)
		pic_pal_soft(&pal, soft >= 0 ? soft : IMG_SOFT(colours));	/* (as EWeb's screen: ui/screen.c) */
	out("%s: %lu bytes, %s, at %dx%d, %d colours, soft %d\n", file, (unsigned long) len,
	    pic_kind_name(pic_kind((const unsigned char *) data, (long) len)), w, h, colours, pal.soft ? pal.soft : 16);
#ifdef PIC_LIBJPEG
	static int checked;
	if (!checked && dspjpeg_present()) {
		/* the DSP's check, on its first JPEG */
		PIC *p;
		checked = 1;
		pic_dsp = &dspjpeg_port;
		p = pic_decode((const unsigned char *) data, (long) len, w, h, 4L << 20, &why);
		if (p != NULL && colours > 2) {
			/* and the dither's check, on the first one dithered */
			unsigned char *pens = malloc((size_t) p->w * p->h);
			if (pens != NULL)
				pic_dither(p, &pal, pens);
			free(pens);
		}
		pic_free(p);
		/* "-": not checked (no JPEG); EWeb keeps the DSP for whichever part passed its check */
		out("the DSP: %s\n", !strcmp(pic_dsp_state(), "DSP") ? "checked" :
		    !strcmp(pic_dsp_state(), "-") ? "not checked (not a JPEG)" : "failed its check");
		if (colours > 2)
			out("its dither: %s\n", strcmp(pic_dither_state(), "DSP") ? "failed its check" : "checked");
		if (strcmp(pic_dsp_state(), "DSP") && (colours <= 2 || strcmp(pic_dither_state(), "DSP")))
			pic_dsp = NULL;
	}
	times *= pic_dsp != NULL ? 2 : 1;
#endif
	for (k = 0; k < times; k++) {
		unsigned long t0, t1, t2, t3;
		PIC *p;
#ifdef PIC_LIBJPEG
		const PIC_DSP *dsp = pic_dsp;
		if (dsp != NULL && which == (k & 1 ? 1 : 2))
			continue;
		if (k & 1)
			out("with the DSP: ");
		else if (dsp != NULL)
			out("on the 68030: ");
		pic_dsp = k & 1 ? dsp : NULL;
#endif
		t0 = ticks();
		p = pic_decode((const unsigned char *) data, (long) len, w, h, 4L << 20, &why);
		t1 = ticks();
#ifdef PIC_LIBJPEG
		pic_dsp = dsp;
#endif
		if (p == NULL) {
			out("not decoded: %s\n", pic_why_text(why));
			free(data);
			return 1;
		}
		t2 = t3 = t1;
		if (colours) {
			unsigned char *pens = malloc((size_t) p->w * p->h);
			unsigned long td = ticks();
#ifdef PIC_LIBJPEG
			pic_dsp_dither = k & 1;
#endif
			if (pens != NULL) {
				pic_dither(p, &pal, pens);
				free(pens);
			}
#ifdef PIC_LIBJPEG
			pic_dsp_dither = 1;
#endif
			t2 = ticks() - (td - t1);
		}
#ifdef PIC_LIBJPEG
		/* libjpeg's scale: n/8 */
		out("decode %lu ms (%dx%d, %s, %d/8), dither %lu ms\n", ms(t1 - t0), p->w, p->h, pic_kind_name(p->how),
		    p->scale, ms(t2 - t1));
#else
		out("decode %lu ms (%dx%d, %s, 1/%d), dither %lu ms\n", ms(t1 - t0), p->w, p->h,
		    p->how == PIC_JPEG_AVG ? "block averages" : pic_kind_name(p->how), 1 << p->scale,
		    ms(t2 - t1));
#endif
#ifndef PIC_LIBJPEG
		if (p->how == PIC_JPEG_AVG) {
			/* jpegdc's steps on their own */
			int jw, jh;
			int jwhy;
			JDC *c;
			t3 = ticks();
			c = jdc_open((const unsigned char *) data, (long) len, &jw, &jh, &jwhy);
			t1 = ticks();
			if (c != NULL) {
				jdc_read(c);
				t2 = ticks();
				jdc_free(c);
				out("  jpegdc: open %lu ms, read %lu ms\n", ms(t1 - t3), ms(t2 - t1));
			}
		}
#else
		(void) t3;
#endif
		pic_free(p);
	}
	free(data);
	return 0;
}

int picbench(int argc, char **argv)
{
	int r;
	which = argc > 6 ? atoi(argv[6]) : 0;
	soft = argc > 7 ? atoi(argv[7]) : -1;
	if (argc >= 4 && strlen(argv[1]) > 2 && !strcmp(argv[1] + strlen(argv[1]) - 2, ".Z"))
		return inflate_bench(argv[1], atoi(argv[2]), atoi(argv[3]), argc > 5 ? atoi(argv[5]) : 1);
	if (argc >= 4)
		return bench(argv[1], atoi(argv[2]), atoi(argv[3]), argc > 4 ? atoi(argv[4]) : 0,
			     argc > 5 ? atoi(argv[5]) : 1);
	/* no arguments: PHOTO.JPG at its size (16 colours), and at 192 x
	   128 (256) */
	r = bench("PHOTO.JPG", 0, 0, 16, 1);
	if (r == 0)
		r = bench("PHOTO.JPG", 192, 128, 256, 1);
	if (r != 0)
		out("usage: picbench FILE WIDTH HEIGHT [COLOURS [TIMES]] (none: PHOTO.JPG)\n");
	return r;
}
