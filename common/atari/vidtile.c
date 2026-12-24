/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * vidtile.c - vid_frame_tb (vidcopy.h): EVideo's tiles' frame (T) onto the screen, in C with byte stores: the
 * same code on every CPU (the 68060 has no MOVEP; the ColdFire has none either; vid_frame_t's MOVEP code in
 * vidcopy.S is for the 68000 to the 68040). The frame, decided 24 Dec 2026:
 *   u16 n, then n new tiles (u16 book number, 8 rows of one byte a plane), put in the book;
 *   then for each column of tiles, left to right, and in it for each chunk of 32 tile rows: a u32 mask (the top
 *   bit the chunk's first row; set: unchanged) and a u16 book number for each clear bit, in row order.
 * A tile row's bytes go one to each plane's word of the screen's group: byte x & 1 of word 2 * plane.
 */
#include "vidcopy.h"

typedef unsigned short u16;
typedef unsigned long u32;

/* a book number's place (the tile's 32, 48 or 64 bytes) without a multiply: the 68000 has none */
static u32 toff(u32 i, long planes)
{
	return planes == 4 ? i << 5 : planes == 8 ? i << 6 : (i << 5) + (i << 4);
}

const unsigned char *vid_frame_tb(const unsigned char *src, unsigned char *row, long stride, long tx, long ty,
                                  long planes, unsigned char *book)
{
	u32 n = *(const u16 *)src;
	long tb = planes * 8, gout = planes > 4 ? 16 : 8, x, y0, step = stride * 8;
	src += 2;
	while (n--) {
		unsigned char *b = book + toff(*(const u16 *)src, planes);
		const u16 *s = (const u16 *)(src + 2);
		u16 *d = (u16 *)b;
		long k;
		for (k = 0; k < tb / 2; k++)
			d[k] = s[k];
		src += 2 + tb;
	}
	for (x = 0; x < tx; x++) {
		unsigned char *col = row + (x >> 1) * gout + (x & 1), *cb = col;
		for (y0 = 0; y0 < ty; y0 += 32) {
			u32 m = (u32)((const u16 *)src)[0] << 16 | ((const u16 *)src)[1];
			long r, rows = ty - y0 < 32 ? ty - y0 : 32;
			unsigned char *d0 = cb;
			src += 4;
			for (r = 0; r < rows; r++, d0 += step) {
				const unsigned char *t;
				unsigned char *d = d0;
				long k, q;
				if (m & (0x80000000UL >> r))
					continue;
				t = book + toff(*(const u16 *)src, planes);
				src += 2;
				for (k = 0; k < 8; k++, d += stride, t += planes) {
					for (q = 0; q < planes; q++)
						d[q * 2] = t[q];
					if (planes == 6)
						d[12] = d[14] = 0xff;	/* (planes 6 and 7: pens 192-255) */
				}
			}
			cb += step * 32;
		}
	}
	return src;
}
