/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * font.h - EWeb's own bitmap fonts (EWEB.FNT, made by tools/mkfont.py
 * from DejaVu): Sans, Serif and Mono, regular, bold, italic and bold
 * italic, at a set of pixel sizes, for Latin, Hebrew, Greek, Cyrillic
 * and the common signs. A face is read from the file the first time it is
 * wanted, its blocks of characters past the first when a page shows one.
 */
#ifndef EW_FONT_H
#define EW_FONT_H

#include <stddef.h>
#include <stdint.h>

enum { FF_SANS, FF_SERIF, FF_MONO, FF_COND };	/* (FF_COND: DejaVu Sans Condensed, Arial's widths) */
#define FS_BOLD   1
#define FS_ITALIC 2

typedef struct {
	uint8_t adv;			/* how far the pen moves */
	int8_t x, y;			/* the bitmap's top left, from the pen on the baseline */
	uint8_t w, h;
	const uint8_t *bits;		/* h rows of (w + 7) / 8 bytes, left pixel in bit 7; NULL: blank */
} GLYPH;

#define FONT_BLOCKS	8	/* blocks of characters a face may have (bad and shortb: a bit each) */

typedef struct ew_font {
	uint8_t family, style, px;
	uint8_t ascent, descent;	/* above and below the baseline */
	uint8_t bad;			/* its blocks that can't be read, a bit each */
	uint8_t *data;			/* the face's first block of characters, read on first use */
	uint8_t *more[FONT_BLOCKS - 1];	/* its other blocks, each read when a page first needs one
					   of their characters (Greek, Cyrillic...) */
	uint8_t *wt;			/* font_widths' table, made when first asked for */
	GLYPH *asc;			/* font_ascii's, made when first asked for */
	int failed;			/* 1 can't be read, 2 not for want of memory (font_retry) */
	uint8_t shortb;			/* its blocks not read for want of memory (font_retry) */
} ew_font;

/* reads the file's table of faces: 0 if it can't */
int font_init(const char *path);
/* 1 (the accessory): EWEB.FNT never left open, opened for each read */
#ifndef EW_ST
extern int font_keep_shut;
#else
#define font_keep_shut 0	/* (no accessory in the frozen ST edition) */
#endif
void font_free(void);
void font_drop(void);		/* the glyphs given back, read again when used */
/* called between the pieces of a face as it is unpacked (a turn for GEM
   while a page is made: src/browse sets it); NULL: unpacked in one go */
extern int (*font_poll)(void);
/* called when a face or a block of it can't be read for want of memory:
   room made (pages kept for Back, pictures not in use; never what is
   being laid out or drawn) and 1 when some was, to try once more; NULL:
   none. A face still short is tried again at the next page's layout
   (font_retry), not left without glyphs for good */
extern int (*font_room)(void);
void font_retry(void);
/* the faces and blocks left without their glyphs for want of memory since
   the start (EWEB.PRG's log says so after a page: the speed rig fails a
   run that has any, its rows measured on text not drawn) */
extern long font_short_n;

/* the face nearest to px of that family and style; never NULL once
   font_init succeeded (a face that can't be read draws nothing) */
ew_font *font_get(int family, int style, int px);

/* a character's glyph ('?' for one the fonts don't have) */
void font_glyph(ew_font *f, uint32_t cp, GLYPH *g);
int  font_advance(ew_font *f, uint32_t cp);
/* the width of UTF-8 text */
long font_width(ew_font *f, const char *s, size_t n);
/* whether the fonts have a glyph for cp (Font Awesome's icons: layout.c) */
int  font_has(uint32_t cp);
/* the advance of each byte below 0x80 as a character, by the byte (256
   entries, 0 from 0x80 on): a word of them measured as it is read (the
   layout's words). NULL when the face can't be read */
const uint8_t *font_widths(ew_font *f);
/* the glyphs of ' ' to 0x7F, as font_glyph gives them, by the character
   less 0x20 (96): a page's letters drawn without a look-up each. NULL
   when the face can't be read */
const GLYPH *font_ascii(ew_font *f);

/* the next character of UTF-8 text at *p (before end); bad bytes come
   out as U+FFFD, one at a time */
uint32_t utf8_next(const char **p, const char *end);

#endif
