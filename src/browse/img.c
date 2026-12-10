/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * img.c - the pictures pages show (img.h).
 *
 * Each address is kept once, however many pages and places show it,
 * with the file as it came and each size it is decoded at (a page shows
 * most pictures at one size; another window width or page size adds
 * another). The memory they take is counted: past img_max the oldest
 * that no page shows go, then the decoded pixels of pictures only kept
 * pages show (their files stay: decoding again is quicker than fetching).
 *
 * A picture decoded is kept in the disk cache too (dcache.h, as EWeb's
 * own data), as the screen draws it: its pens for the screen's palette
 * (and which pixels are solid), or in true colour its pixels. Its key is
 * made from the file's contents, the size and the palette, so it is never
 * out of date: the next time a page shows that file at that size, on
 * that screen, it is read, not decoded and dithered again (seconds on a
 * 68030 for a photo).
 *
 * Its file isn't kept beside it (Erez's choice, 3 Nov 2026: a page of
 * photos wrote the files and their pixels, 2.5 MB, to his SD card): once
 * decoded and kept, the answer in the disk cache is its record in place
 * of its bytes (dc_stub: "EWFS", its kind, size and the file's sums and
 * length), with the answer's address, dates and validators as they were.
 * From the cache a picture is its record (img_set_file), and each size is
 * found by it; a size or a palette not kept asks for the file again
 * (img_refetch, the file fetched whole: br_pictures_step).
 *
 * Through the Gateway a picture may come as pens (aerapens, the
 * very code EWeb runs, on the Gateway): "EWPN", the screen's pens packed at
 * its depth for one size and one palette, and a mask where it has
 * transparency. They are only unpacked here; another size or palette
 * is asked for again (img_refetch).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dcache.h"
#include "img.h"
#include "codepad.h"
#include "util.h"

typedef struct var var;
struct var {
	var *next;
	int32_t w, h;
	PIC *pic;			/* NULL: it couldn't be decoded */
	uint8_t *pens;			/* for img_pal, made when first drawn */
	long serial;			/* img_pal's when the pens were made */
#ifndef EW_ST
	uint8_t *spens;			/* those pens with the page's own colours where the
					   picture has them (img_page_colours), NULL: none */
	long sserial;			/* page_serial's when spens was made (0: not yet) */
#endif
	unsigned long used;
};

struct ew_img {
	ew_img *next;
	char *url;
	int state;
	char *data;			/* the file */
	long len;
	int32_t iw, ih;			/* its size, CSS px (0: not known) */
	int ratio;			/* an SVG of proportions alone (svg_size's 2): iw x ih
					   where a size of its own is wanted */
	int why;			/* PIC_* of the last decode that failed */
	int kind;			/* PIC_*: what the file is */
	var *vars;
	int refs;			/* pages showing it */
	int cur;			/* the page shown shows it */
	unsigned long used;		/* when last drawn or decoded */
	unsigned long sum[2];		/* the file's contents, for the disk cache's key */
	long flen;			/* and its length */
	int record;			/* only its record came (the disk cache's): no file */
	int cached;			/* its last decode came from the disk cache */
	int refetched;			/* asked for again for pens of another size or screen */
	int stale;			/* to be asked for again (img_recheck) */
};

/* a file of pens (aerapens): "EWPN", 1, the bits a pen, flags (1: a
   mask), pens - 1; width, height, the picture's own width and height (2
   bytes each, big-endian); the colours' CRC-32; the pens a row at a
   time, high bits first, each row whole bytes; then the mask the same
   way, a bit a pixel (1: shown) */
#define IMG_PENS 0x50
#define PENS_HEAD 20
enum { PENS_REFETCH = 0x51 };		/* im->why: to be asked for again */

static ew_img *all;
static unsigned long tick;
static long pal_serial = 1;

PIC_PAL *img_pal;
long img_max = 8L << 20;
int (*img_size_shown)(const ew_img *im, int32_t w, int32_t h);
long img_used;
/* a file of more pixels than this isn't decoded (four bytes a pixel for
   a GIF or an interlaced PNG while it is; a JPEG streams, and may have
   twelve times as many) */
long img_max_px = 4L << 20;
int (*img_svg_size)(const char *data, long len, long *w, long *h);
int (*img_svg_late)(const char *data, long len);
PIC *(*img_svg_decode)(const char *data, long len, int w, int h, int *why);
/* a WebP of more pixels than this isn't decoded either: about 40 s on a
   DFB1 (Erez, 24 Oct 2026: bigger ones through the Gateway, which makes them
   JPEGs) */
#define WEBP_MAX_PX (1L << 20)

static long var_bytes(const var *v)
{
	long n = (long) sizeof *v;
	if (v->pic != NULL)
		n += (long) v->pic->w * v->pic->h * ((v->pic->px != NULL ? 2 : 0) + (v->pic->alpha != NULL ? 1 : 0));
	if (v->pens != NULL)
		n += (long) v->pic->w * v->pic->h;
#ifndef EW_ST
	if (v->spens != NULL)
		n += (long) v->pic->w * v->pic->h;
#endif
	return n;
}

/* ---------------------------------------------------------------- the disk cache */

/* pictures smaller than this are decoded each time (quicker than a look
   in the cache, and many small entries would crowd its index); and so is
   one the page carries (data:): EWeb's home page has four, which would
   open the cache at every start and write it at every quit */
#define PIX_MIN (64L * 64)
#define PIX_KEPT(im, w, h) ((long) (w) * (h) >= PIX_MIN && strncmp((im)->url, "data:", 5) != 0)

/* "EWPX", 1, flags (PX_*), the width and height as two bytes each, then
   the pixels (2 bytes each, the machine's order), the alpha (a byte
   each), the pens (a byte each) */
enum { PX_PIXELS = 1, PX_ALPHA = 2, PX_PENS = 4 };
#define PIX_HEAD 10

static void sums(const char *d, long n, unsigned long *s)
{
	unsigned long a = 2166136261UL, b = 5381;
	long i;
	for (i = 0; i < n; i++) {
		unsigned char c = (unsigned char) d[i];
		a = ((a ^ c) * 16777619UL) & 0xFFFFFFFFUL;
		b = (b * 33 + c) & 0xFFFFFFFFUL;
	}
	s[0] = a;
	s[1] = b;
}

/* the key: the file (its two sums and length), the size, and the screen:
   true colour, or its palette (each pen's colour summed) */
static void pix_key(const ew_img *im, int32_t w, int32_t h, char *out, int size)
{
	unsigned long p[2] = { 0, 0 };
	if (img_pal != NULL)
		sums((const char *) img_pal->rgb, (long) img_pal->n * 3, p);
	snprintf(out, (size_t) size, "pix:%08lx%08lx:%ld:%ldx%ld:%s%08lx", im->sum[0], im->sum[1], im->flen, (long) w,
		 (long) h, img_pal != NULL ? "p" : "tc", p[0] ^ p[1]);
}

/* is v (w x h) in the disk cache */
static int pix_has(const ew_img *im, int32_t w, int32_t h)
{
	char key[120];
	pix_key(im, w, h, key, sizeof key);
	return dc_has(key);
}

/* the record of a picture's file kept in the disk cache in place of its
   bytes: "EWFS", 1, its kind, its ratio (img.h), 0, its width and height
   (2 bytes each), the file's two sums and its length (4 each), big-endian */
#define REC_LEN 24

static void put32b(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char) (v >> 24);
	p[1] = (unsigned char) (v >> 16);
	p[2] = (unsigned char) (v >> 8);
	p[3] = (unsigned char) v;
}

static unsigned long get32b(const unsigned char *p)
{
	return (unsigned long) p[0] << 24 | (unsigned long) p[1] << 16 | (unsigned long) p[2] << 8 | p[3];
}

int img_is_record(const char *data, long len)
{
	return len == REC_LEN && memcmp(data, "EWFS\1", 5) == 0;
}

/* the answer the file came in, in the disk cache: its record from now on
   (its address without a fragment is its key there, as fetch keeps it) */
static void record_save(const ew_img *im)
{
	unsigned char r[REC_LEN];
	char key[4096];
	if (im->record || im->data == NULL || strlen(im->url) >= sizeof key)
		return;
	memcpy(r, "EWFS\1", 5);
	r[5] = (unsigned char) im->kind;
	r[6] = (unsigned char) im->ratio;
	r[7] = 0;
	r[8] = (unsigned char) (im->iw >> 8);
	r[9] = (unsigned char) im->iw;
	r[10] = (unsigned char) (im->ih >> 8);
	r[11] = (unsigned char) im->ih;
	put32b(r + 12, im->sum[0]);
	put32b(r + 16, im->sum[1]);
	put32b(r + 20, (unsigned long) im->flen);
	strcpy(key, im->url);
	key[strcspn(key, "#")] = 0;
	dc_stub(key, (const char *) r, REC_LEN);
}

/* v (w x h) from the disk cache: 1 when it was there and whole */
static int pix_load(ew_img *im, var *v)
{
	char key[120];
	DC_GOT g;
	const unsigned char *d;
	long n = (long) v->w * v->h, want;
	int fl, ok = 0;
	PIC *pic;
	pix_key(im, v->w, v->h, key, sizeof key);
	if (!dc_get(key, &g))
		return 0;
	d = (const unsigned char *) g.data;
	fl = g.len >= PIX_HEAD ? d[5] : 0;
	want = PIX_HEAD + (fl & PX_PIXELS ? 2 * n : 0) + (fl & PX_ALPHA ? n : 0) + (fl & PX_PENS ? n : 0);
	if (g.len == want && memcmp(d, "EWPX\1", 5) == 0 && (d[6] << 8 | d[7]) == v->w && (d[8] << 8 | d[9]) == v->h &&
	    ((fl & PX_PIXELS) || ((fl & PX_PENS) && img_pal != NULL)) && (pic = calloc(1, sizeof *pic)) != NULL) {
		const unsigned char *s = d + PIX_HEAD;
		pic->w = (int) v->w;
		pic->h = (int) v->h;
		pic->how = im->kind;
		ok = 1;
		if (fl & PX_PIXELS) {
			if ((pic->px = malloc((size_t) n * 2)) == NULL)
				ok = 0;
			else
				memcpy(pic->px, s, (size_t) n * 2);
			s += 2 * n;
		}
		if (ok && (fl & PX_ALPHA)) {
			if ((pic->alpha = malloc((size_t) n)) == NULL)
				ok = 0;
			else
				memcpy(pic->alpha, s, (size_t) n);
			s += n;
		}
		if (ok && (fl & PX_PENS) && img_pal != NULL) {
			if ((v->pens = malloc((size_t) n)) == NULL)
				ok = 0;
			else {
				memcpy(v->pens, s, (size_t) n);
				v->serial = pal_serial;
			}
		}
		if (ok)
			v->pic = pic;
		else {
			pic_free(pic);
			free(v->pens);
			v->pens = NULL;
		}
	}
	free(g.data);
	return ok;
}

/* v into the disk cache, as the screen draws it */
static void pix_save(ew_img *im, const var *v)
{
	char key[120];
	long n = (long) v->w * v->h, len;
	int fl;
	unsigned char *b, *s;
	if (img_pal != NULL && v->pens != NULL)
		fl = PX_PENS | (v->pic->alpha != NULL ? PX_ALPHA : 0);
	else if (v->pic->px != NULL)
		fl = PX_PIXELS | (v->pic->alpha != NULL ? PX_ALPHA : 0);
	else
		return;
	len = PIX_HEAD + (fl & PX_PIXELS ? 2 * n : 0) + (fl & PX_ALPHA ? n : 0) + (fl & PX_PENS ? n : 0);
	if (len > dc_own_max() || (b = malloc((size_t) len)) == NULL)	/* too big to keep: none made */
		return;
	memcpy(b, "EWPX\1", 5);
	b[5] = (unsigned char) fl;
	b[6] = (unsigned char) (v->w >> 8);
	b[7] = (unsigned char) v->w;
	b[8] = (unsigned char) (v->h >> 8);
	b[9] = (unsigned char) v->h;
	s = b + PIX_HEAD;
	if (fl & PX_PIXELS) {
		memcpy(s, v->pic->px, (size_t) n * 2);
		s += 2 * n;
	}
	if (fl & PX_ALPHA) {
		memcpy(s, v->pic->alpha, (size_t) n);
		s += n;
	}
	if (fl & PX_PENS)
		memcpy(s, v->pens, (size_t) n);
	pix_key(im, v->w, v->h, key, sizeof key);
	dc_put_own(key, im->url, (const char *) b, len);
	free(b);
	/* kept as the screen draws it: the file needn't be (its record) */
	if (dc_has(key))
		record_save(im);
}

/* a decode or a dither under way: a turn in it may draw the window, whose
   pictures still without pens wait for the next draw (a dither inside it
   would share the DSP's job, which is one at a time) */
static int dithering;
/* and the picture it is for: kept whole meanwhile. The DSP writes a
   decode's pixels and a dither's pens in supervisor mode, so a size freed
   in a turn of it (img_trim, img_clear: memory made in the turn) would be
   written after it was given back, past any bomb (Erez's crash scrolling
   an atariage.com topic, 7 Nov 2026: the vectors and TOS's own variables
   overwritten) */
static const ew_img *busy_im;

static var *find(const ew_img *im, int32_t w, int32_t h);

static void var_free(ew_img *im, var *v)
{
	var **pp;
	for (pp = &im->vars; *pp != NULL; pp = &(*pp)->next)
		if (*pp == v) {
			*pp = v->next;
			break;
		}
	img_used -= var_bytes(v);
	pic_free(v->pic);
	free(v->pens);
#ifndef EW_ST
	free(v->spens);
#endif
	free(v);
}

ew_img *img_get(const char *url)
{
	ew_img *im;
	for (im = all; im != NULL; im = im->next)
		if (strcmp(im->url, url) == 0)
			return im;
	im = calloc(1, sizeof *im);
	if (im == NULL)
		return NULL;
	im->url = str_ndup(url, (long) strlen(url));
	if (im->url == NULL) {
		free(im);
		return NULL;
	}
	im->next = all;
	all = im;
	img_used += (long) sizeof *im + (long) strlen(url);
	return im;
}

const char *img_url(const ew_img *im)
{
	return im->url;
}

int img_state(const ew_img *im)
{
	return im->state;
}

void img_size(const ew_img *im, int32_t *w, int32_t *h)
{
	*w = im->state == IMG_HERE ? im->iw : 0;
	*h = im->state == IMG_HERE ? im->ih : 0;
}

int img_ratio(const ew_img *im)
{
	return im->state == IMG_HERE && im->ratio;
}

void img_ref(ew_img *im, int d)
{
	im->refs += d;
	if (im->refs < 0)
		im->refs = 0;
}

/* the size a picture made smaller by the Gateway had: webgate puts
   "webgate natural WxH" in a JPEG's comment, or "natural WxH" under the
   keyword "webgate" in a PNG's tEXt chunk, before its pixels. 1 and *w,
   *h, or 0 */
static int natural(const unsigned char *d, long n, int kind, long *w, long *h)
{
	const unsigned char *t = NULL;
	long i, tl = 0;
	char s[32], *x;
	if (kind == PIC_JPEG) {
		for (i = 2; i + 4 <= n && d[i] == 0xFF;) {
			long sl = (long) d[i + 2] << 8 | d[i + 3];
			if (d[i + 1] == 0xDA || sl < 2)
				break;
			if (d[i + 1] == 0xFE && sl - 2 > 16 && !memcmp(d + i + 4, "webgate natural ", 16)) {
				t = d + i + 4 + 16;
				tl = sl - 2 - 16;
				break;
			}
			i += 2 + sl;
		}
	} else if (kind == PIC_PNG) {
		for (i = 8; i + 12 <= n;) {
			long cl = (long) d[i] << 24 | (long) d[i + 1] << 16 | (long) d[i + 2] << 8 | d[i + 3];
			if (cl < 0 || cl > n || !memcmp(d + i + 4, "IDAT", 4))
				break;
			if (!memcmp(d + i + 4, "tEXt", 4) && cl > 16 && !memcmp(d + i + 8, "webgate\0natural ", 16)) {
				t = d + i + 8 + 16;
				tl = cl - 16;
				break;
			}
			i += 12 + cl;
		}
	}
	if (t == NULL || tl <= 0 || tl >= (long) sizeof s || t + tl > d + n)
		return 0;
	memcpy(s, t, (size_t) tl);
	s[tl] = 0;
	*w = strtol(s, &x, 10);
	if (*x != 'x')
		return 0;
	*h = strtol(x + 1, NULL, 10);
	return *w > 0 && *h > 0 && *w <= 0x7fff && *h <= 0x7fff;
}

static long be16(const unsigned char *d)
{
	return (long) d[0] << 8 | d[1];
}

/* the pens' head, checked against their length: 1 and its fields */
static int pens_head(const unsigned char *d, long n, int *depth, int *mask, long *w, long *h)
{
	long row;
	if (n < PENS_HEAD || memcmp(d, "EWPN\1", 5) != 0)
		return 0;
	*depth = d[5];
	*mask = d[6] & 1;
	*w = be16(d + 8);
	*h = be16(d + 10);
	if ((*depth != 1 && *depth != 2 && *depth != 4 && *depth != 8) || *w < 1 || *h < 1 || *w > 4096 || *h > 4096 ||
	    be16(d + 12) < 1 || be16(d + 14) < 1)
		return 0;
	row = (*w * *depth + 7) / 8 + (*mask ? (*w + 7) / 8 : 0);
	return n == PENS_HEAD + *h * row;
}

unsigned long img_pal_crc(void)
{
	static long serial;
	static unsigned long crc;
	long i;
	int k;
	if (img_pal == NULL)
		return 0;
	if (serial != pal_serial) {
		unsigned long c = 0xFFFFFFFFUL;
		for (i = 0; i < (long) img_pal->n * 3; i++) {
			c ^= ((const unsigned char *) img_pal->rgb)[i];
			for (k = 0; k < 8; k++)
				c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
		}
		crc = c ^ 0xFFFFFFFFUL;
		serial = pal_serial;
	}
	return crc;
}

int img_refetched(ew_img *im)
{
	return im->refetched++;
}

int img_has_record(const ew_img *im)
{
	return im->state == IMG_HERE && im->record;
}

int img_is_pens(const ew_img *im)
{
	return im->state == IMG_HERE && im->kind == IMG_PENS;
}

int img_refetch(const ew_img *im, int32_t w, int32_t h)
{
	const unsigned char *d = (const unsigned char *) im->data;
	unsigned long crc;
	if (im->state == IMG_HERE && im->record)
		return find(im, w, h) == NULL && !(PIX_KEPT(im, w, h) && pix_has(im, w, h));
	if (!img_is_pens(im) || find(im, w, h) != NULL)
		return 0;
	crc = (unsigned long) d[16] << 24 | (unsigned long) d[17] << 16 | (unsigned long) d[18] << 8 | d[19];
	return img_pal == NULL || crc != img_pal_crc() || d[7] + 1 != img_pal->n || be16(d + 8) != w ||
	       be16(d + 10) != h;
}

void img_recheck(ew_img *im)
{
	if (im->state == IMG_HERE && strncmp(im->url, "data:", 5) != 0)
		im->stale = 1;
}

int img_stale(const ew_img *im)
{
	return im->stale;
}

void img_kept(ew_img *im)
{
	im->stale = 0;
}

int img_set_file(ew_img *im, char *data, long len)
{
	long w, h;
	int depth, mask, sized, rec = img_is_record(data, len);
	if (im->stale) {
		/* asked for again: the same, as it was decoded; else each size
		   it was decoded at goes, to be decoded again from this one (a
		   record and a file the same when the record's sums are the
		   file's) */
		unsigned long s[2];
		long n = len;
		im->stale = 0;
		if (rec) {
			s[0] = get32b((const unsigned char *) data + 12);
			s[1] = get32b((const unsigned char *) data + 16);
			n = (long) get32b((const unsigned char *) data + 20);
		} else {
			sums(data, len, s);
		}
		if (im->state == IMG_HERE && im->kind != IMG_PENS && n == im->flen && s[0] == im->sum[0] &&
		    s[1] == im->sum[1]) {
			free(data);
			return 2;
		}
		if (im->state == IMG_HERE && im->kind == IMG_PENS && len == im->len &&
		    memcmp(data, im->data, (size_t) len) == 0) {
			free(data);
			return 2;
		}
		while (im->vars != NULL)
			var_free(im, im->vars);
	}
	free(im->data);
	img_used -= im->len;
	im->data = NULL;
	im->len = 0;
	im->record = 0;
	if (rec) {
		/* the disk cache's record of the file: each size it is kept
		   at is found by it, another is asked for whole (img_refetch) */
		const unsigned char *r = (const unsigned char *) data;
		im->kind = r[5];
		im->ratio = r[6];
		im->iw = (int32_t) be16(r + 8);
		im->ih = (int32_t) be16(r + 10);
		im->sum[0] = get32b(r + 12);
		im->sum[1] = get32b(r + 16);
		im->flen = (long) get32b(r + 20);
		im->record = 1;
		im->state = IMG_HERE;
		free(data);
		return 1;
	}
	if (len >= 4 && memcmp(data, "EWPN", 4) == 0) {
		/* pens from the Gateway */
		if (!pens_head((const unsigned char *) data, len, &depth, &mask, &w, &h)) {
			free(data);
			im->state = IMG_FAILED;
			im->why = PIC_DAMAGED;
			return 0;
		}
		im->kind = IMG_PENS;
		im->ratio = 0;
		im->data = data;
		im->len = len;
		im->iw = (int32_t) be16((const unsigned char *) data + 12);
		im->ih = (int32_t) be16((const unsigned char *) data + 14);
		im->state = IMG_HERE;
		img_used += len;
		return 1;
	}
	im->kind = pic_kind((const unsigned char *) data, len);
	if (im->kind == PIC_NONE && img_svg_late != NULL && img_svg_late((const char *) data, len))
		im->kind = PIC_SVG;
	sized = 0;
	if (im->kind == PIC_SVG && img_svg_size != NULL)
		sized = img_svg_size((const char *) data, len, &w, &h);
	else if (im->kind == PIC_JPEG || im->kind == PIC_PNG || im->kind == PIC_GIF || im->kind == PIC_WEBP)
		sized = pic_size((const unsigned char *) data, len, &w, &h);
	im->ratio = im->kind == PIC_SVG && sized == 2;
	if (!sized || w > 0x7fff || h > 0x7fff) {
		free(data);
		im->state = IMG_FAILED;
		im->why = im->kind == PIC_NONE ? PIC_DAMAGED : PIC_UNSUPPORTED;
		return 0;
	}
	im->data = data;
	im->len = len;
	im->flen = len;
	sums(data, len, im->sum);
	{
		long nw, nh;
		if (natural((const unsigned char *) data, len, im->kind, &nw, &nh)) {
			w = nw;		/* made smaller on the Gateway: the page sees its own size */
			h = nh;
		}
	}
	im->iw = (int32_t) w;
	im->ih = (int32_t) h;
	im->state = IMG_HERE;
	img_used += len;
	return 1;
}

void img_failed(ew_img *im)
{
	im->state = IMG_FAILED;
}

void img_waiting(ew_img *im)
{
	if (im->state != IMG_HERE)
		im->state = IMG_WAITING;
}

static var *find(const ew_img *im, int32_t w, int32_t h)
{
	var *v;
	for (v = im->vars; v != NULL; v = v->next)
		if (v->w == w && v->h == h)
			return v;
	return NULL;
}

int img_tried(const ew_img *im, int32_t w, int32_t h)
{
	return im->state == IMG_FAILED || find(im, w, h) != NULL;
}

/* v from the pens the Gateway made: 1 when they are for v's size and this
   screen (else im->why PENS_REFETCH: to be asked for again) */
static int pens_var(ew_img *im, var *v)
{
	const unsigned char *d = (const unsigned char *) im->data, *s;
	long w, h, x, y, row;
	int depth, mask;
	PIC *pic;
	if (img_refetch(im, v->w, v->h) || !pens_head(d, im->len, &depth, &mask, &w, &h)) {
		im->why = PENS_REFETCH;
		return 0;
	}
	pic = calloc(1, sizeof *pic);
	v->pens = malloc((size_t) (w * h));
	if (pic == NULL || v->pens == NULL || (mask && (pic->alpha = malloc((size_t) (w * h))) == NULL)) {
		free(pic);
		free(v->pens);
		v->pens = NULL;
		im->why = PIC_MEMORY;
		return 0;
	}
	pic->w = (int) w;
	pic->h = (int) h;
	pic->how = IMG_PENS;
	row = (w * depth + 7) / 8;
	s = d + PENS_HEAD;
	for (y = 0; y < h; y++, s += row) {
		uint8_t *o = v->pens + y * w;
		if (depth == 8) {
			memcpy(o, s, (size_t) w);
		} else {
			int m = (1 << depth) - 1;
			for (x = 0; x < w; x++) {
				long bit = x * depth;
				o[x] = (uint8_t) ((s[bit >> 3] >> (8 - depth - (bit & 7))) & m);
			}
		}
	}
	if (mask)
		for (y = 0; y < h; y++, s += (w + 7) / 8)
			for (x = 0; x < w; x++)
				pic->alpha[y * w + x] = s[x >> 3] & (0x80 >> (x & 7)) ? 255 : 0;
	v->pic = pic;
	v->serial = pal_serial;
	return 1;
}

int img_decode(ew_img *im, int32_t w, int32_t h)
{
	CODE_PAD((uintptr_t) im == 1, CP_IMG_IMG_DECODE);
	var *v = find(im, w, h);
	long max;
	if (v != NULL)
		return v->pic != NULL;
	if (im->state != IMG_HERE || w <= 0 || h <= 0)
		return 0;
	v = calloc(1, sizeof *v);
	if (v == NULL)
		return 0;
	v->w = w;
	v->h = h;
	if (w > 4096 || h > 4096) {
		/* too big to make: kept as tried, so it isn't asked for again
		   (themarker.com, 2 Dec 2026: a picture laid out 7719 x 5937
		   was refused here and decoded again at every step, for ever) */
		im->why = PIC_TOO_BIG;
		v->used = im->used = ++tick;
		v->next = im->vars;
		im->vars = v;
		img_used += var_bytes(v);
		return 0;
	}
	im->cached = 0;
	if (im->kind == IMG_PENS) {
		if (!pens_var(im, v)) {
			free(v);
			return 0;
		}
		v->used = im->used = ++tick;
		v->next = im->vars;
		im->vars = v;
		img_used += var_bytes(v);
		return 1;
	}
	if (PIX_KEPT(im, w, h) && pix_load(im, v)) {
		im->cached = 1;
		v->used = im->used = ++tick;
		v->next = im->vars;
		im->vars = v;
		img_used += var_bytes(v);
		return 1;
	}
	if (im->record) {
		/* its record only, and this size not kept: none (it is asked
		   for whole first, img_refetch; tried so as it couldn't be) */
		im->why = PIC_DAMAGED;
		v->used = im->used = ++tick;
		v->next = im->vars;
		im->vars = v;
		img_used += var_bytes(v);
		return 0;
	}
	max = im->kind == PIC_JPEG ? img_max_px * 12 : im->kind == PIC_WEBP ? WEBP_MAX_PX : img_max_px;
	if (im->kind == PIC_SVG) {
		/* drawn at the size shown: its memory that size's (a canvas of
		   four bytes a pixel while it is drawn) */
		if ((long) w * h > img_max_px) {
			v->pic = NULL;
			im->why = PIC_TOO_BIG;
		} else {
			v->pic = img_svg_decode(im->data, im->len, (int) w, (int) h, &im->why);
		}
	} else {
		const ew_img *was = busy_im;
		dithering++;	/* (a decode on the DSP has turns too) */
		busy_im = im;
		v->pic = pic_decode((const unsigned char *) im->data, im->len, (int) w, (int) h, max, &im->why);
		busy_im = was;
		dithering--;
	}
	if (v->pic == NULL && im->why == PIC_STOPPED) {
		free(v);	/* stopped: tried again later */
		return 0;
	}
	if (v->pic != NULL && img_pal != NULL) {
		/* the screen's pens now, so that drawing has nothing to work out */
		v->pens = malloc((size_t) w * h);
		if (v->pens != NULL) {
			int done;
			const ew_img *was = busy_im;
			dithering++;
			busy_im = im;
			done = pic_dither(v->pic, img_pal, v->pens);
			busy_im = was;
			dithering--;
			if (done) {
				v->serial = pal_serial;
			} else {
				/* stopped at a turn (Esc): the pens made when drawn */
				free(v->pens);
				v->pens = NULL;
			}
		}
	}
	v->used = im->used = ++tick;
	v->next = im->vars;
	im->vars = v;
	img_used += var_bytes(v);
	if (v->pic != NULL && PIX_KEPT(im, w, h))
		pix_save(im, v);
	return v->pic != NULL;
}

int img_from_cache(const ew_img *im)
{
	return im->cached;
}

/* v's pens for the screen's palette made; 0 when pic_poll stopped it (then
   left to be made again) or there isn't the memory */
static int var_dither(ew_img *im, var *v)
{
	int done;
	if (v->pens == NULL) {
		v->pens = malloc((size_t) v->w * v->h);
		if (v->pens == NULL)
			return 0;
		img_used += (long) v->w * v->h;
	}
	{
		const ew_img *was = busy_im;
		dithering++;
		busy_im = im;
		done = pic_dither(v->pic, img_pal, v->pens);
		busy_im = was;
		dithering--;
	}
	if (done)
		v->serial = pal_serial;
	return done;
}

/* the picture at w by h as the screen's pens already, or none to make */
int img_dithered(const ew_img *im, int32_t w, int32_t h)
{
	const var *v = find(im, w, h);
	return img_pal == NULL || v == NULL || v->pic == NULL || v->pic->px == NULL ||
	       (v->pens != NULL && v->serial == pal_serial);
}

int img_dither(ew_img *im, int32_t w, int32_t h)
{
	var *v = find(im, w, h);
	if (img_dithered(im, w, h))
		return 1;
	return var_dither(im, v);
}

const void *img_have(ew_img *im, int32_t w, int32_t h)
{
	var *v = im != NULL ? find(im, w, h) : NULL;
	return v != NULL ? (const void *) v->pic : NULL;
}

#ifndef EW_ST	/* (256 colours with EWeb's own: EWEB.PRG's) */
/* ---------------------------------------------------------------- the page's own colours */

/* Pictures are dithered to the fixed pens alone, so that their pens stay
   whatever page is in front; the page's own colours (pagecol.h, 256
   colours with EWeb's) are others. A picture's pixel within SNAP of one
   of them, in each part, takes it (Erez, 16 Nov 2026: pouet.net's
   background, a tile of nearly the page's blue, dithered to a cloud of
   dots beside the page's own blue drawn solid). Its own pens are kept as
   they were (the disk cache keeps them, every page shares them): the
   page's are a copy, spens, made when the picture is drawn for a page,
   from its pixels where they are kept, else from its pens in blocks of
   2 x 2 (their mean: a flat colour's dither averages to it; the disk
   cache's and the Gateway's pictures are pens alone) */
#define SNAP 8
#define SNAP_PENS 12	/* (a 2 x 2 block's mean of a flat colour's dither: within 10 of it) */
static uint8_t page_rgb[64][3];
static int page_n, page_first;
static long page_serial = 1;
static uint8_t snap_cell[4096];	/* a colour's 4-4-4 cell: 1 + a page colour near it, 0 none */

void img_page_colours(const uint8_t (*rgb)[3], int n, int first)
{
	int k, dr, dg, db;
	if (n > 64)
		n = 64;
	if (n == page_n && first == page_first && (n == 0 || !memcmp(page_rgb, rgb, (size_t) n * 3)))
		return;
	if (n > 0)
		memcpy(page_rgb, rgb, (size_t) n * 3);
	page_n = n;
	page_first = first;
	page_serial++;
	memset(snap_cell, 0, sizeof snap_cell);
	/* each page colour in the cells SNAP round it reaches (the last
	   chosen, the least wanted, first: the most wanted wins a cell) */
	for (k = n; k-- > 0;)
		for (dr = -SNAP_PENS; dr <= SNAP_PENS; dr += SNAP_PENS)
			for (dg = -SNAP_PENS; dg <= SNAP_PENS; dg += SNAP_PENS)
				for (db = -SNAP_PENS; db <= SNAP_PENS; db += SNAP_PENS) {
					int r = rgb[k][0] + dr, g = rgb[k][1] + dg, b = rgb[k][2] + db;
					if (r < 0 || g < 0 || b < 0 || r > 255 || g > 255 || b > 255)
						continue;
					snap_cell[(r >> 4) << 8 | (g >> 4) << 4 | (b >> 4)] = (uint8_t) (k + 1);
				}
}

/* the page pen within d of r, g, b, or -1 (the cells reach SNAP_PENS:
   each within 16 of a corner of the cube round its colour) */
static int snap_to(int r, int g, int b, int d)
{
	int k = snap_cell[(r >> 4) << 8 | (g >> 4) << 4 | (b >> 4)] - 1;
	if (k < 0)
		return -1;
	if (r - page_rgb[k][0] > d || page_rgb[k][0] - r > d || g - page_rgb[k][1] > d ||
	    page_rgb[k][1] - g > d || b - page_rgb[k][2] > d || page_rgb[k][2] - b > d)
		return -1;
	return page_first + k;
}

static void var_snap(var *v)
{
	long w = v->pic->w, h = v->pic->h, n = w * h, i, got = 0;
	const unsigned char *al = v->pic->alpha;
	uint8_t *s = v->spens;
	v->sserial = page_serial;
	if (s == NULL) {
		if ((s = malloc((size_t) n)) == NULL)
			return;
	}
	memcpy(s, v->pens, (size_t) n);
	if (v->pic->px != NULL) {
		const unsigned short *px = v->pic->px;
		unsigned short last = 0;
		int lastk = -1, lastset = 0;
		for (i = 0; i < n; i++) {
			unsigned c = px[i];
			int k;
			if (al != NULL && al[i] < 128)
				continue;
			if (lastset && c == last) {
				k = lastk;	/* (a flat area: the same as the pixel before) */
			} else {
				k = snap_to((int) (((c >> 11) & 31) << 3 | ((c >> 11) & 31) >> 2),
					    (int) (((c >> 5) & 63) << 2 | ((c >> 5) & 63) >> 4),
					    (int) ((c & 31) << 3 | (c & 31) >> 2), SNAP);
				last = (unsigned short) c;
				lastk = k;
				lastset = 1;
			}
			if (k >= 0) {
				s[i] = (uint8_t) k;
				got++;
			}
		}
	} else {
		/* pens alone: each 2 x 2 block by its pens' mean (a block on an
		   edge, or partly clear, left as it is) */
		const uint8_t (*pal)[3] = (const uint8_t (*)[3]) img_pal->rgb;
		long x, y;
		for (y = 0; y + 1 < h; y += 2)
			for (x = 0; x + 1 < w; x += 2) {
				long a = y * w + x, b = a + 1, c = a + w, d = c + 1;
				int k;
				if (al != NULL && (al[a] < 128 || al[b] < 128 || al[c] < 128 || al[d] < 128))
					continue;
				k = snap_to((pal[v->pens[a]][0] + pal[v->pens[b]][0] + pal[v->pens[c]][0] + pal[v->pens[d]][0] + 2) >> 2,
					    (pal[v->pens[a]][1] + pal[v->pens[b]][1] + pal[v->pens[c]][1] + pal[v->pens[d]][1] + 2) >> 2,
					    (pal[v->pens[a]][2] + pal[v->pens[b]][2] + pal[v->pens[c]][2] + pal[v->pens[d]][2] + 2) >> 2,
					    SNAP_PENS);
				if (k >= 0) {
					s[a] = s[b] = s[c] = s[d] = (uint8_t) k;
					got++;
				}
			}
	}
	if (got == 0) {
		/* none of the page's colours: its own pens, no copy kept */
		if (v->spens != NULL)
			img_used -= n;
		free(s);
		v->spens = NULL;
		return;
	}
	if (v->spens == NULL)
		img_used += n;
	v->spens = s;
}

#endif

int img_picture(ew_img *im, int32_t w, int32_t h, const PIC **pic, const uint8_t **pens)
{
	var *v = find(im, w, h);
	*pic = NULL;
	*pens = NULL;
	if (v == NULL || v->pic == NULL)
		return 0;
	v->used = im->used = ++tick;
	if (img_pal != NULL && (v->pens == NULL || v->serial != pal_serial) && v->pic->px == NULL) {
		var_free(im, v);	/* from the disk cache for another palette: decoded again */
		return 0;
	}
	if (img_pal != NULL && (v->pens == NULL || v->serial != pal_serial)) {
		/* (made by img_dither as the page's pictures come; here only
		   when they weren't, the palette changed or a stop cut it
		   short) while the window is drawn: no turn taken, and none
		   stops it */
		int (*poll)(void) = pic_poll;
		if (dithering)
			return 0;	/* (drawn when that one is done) */
		pic_poll = NULL;
		var_dither(im, v);
		pic_poll = poll;
	}
	*pic = v->pic;
	*pens = v->pens;
#ifndef EW_ST
	if (img_pal != NULL && v->pens != NULL && page_n > 0) {
		if (v->sserial != page_serial)
			var_snap(v);
		if (v->spens != NULL)
			*pens = v->spens;
	}
#endif
	return 1;
}

const char *img_why(const ew_img *im)
{
	if (im->why == PENS_REFETCH)
		return "pens from the Gateway for another size or screen";
	if (im->state == IMG_FAILED && im->kind != PIC_NONE && im->why == PIC_UNSUPPORTED)
		return pic_kind_name(im->kind);
	if (im->state == IMG_FAILED && im->why == PIC_OK)
		return "it didn't come";
	return pic_why_text(im->why);
}

void img_pal_changed(void)
{
	pal_serial++;
#ifndef EW_ST
	page_serial++;	/* (the page's colours' snap made again on the new pens) */
#endif
}

static void img_free(ew_img *im)
{
	while (im->vars != NULL)
		var_free(im, im->vars);
	img_used -= im->len + (long) sizeof *im + (long) strlen(im->url);
	free(im->data);
	free(im->url);
	free(im);
}

void img_trim(void)
{
	/* first: the oldest no page shows, whole */
	while (img_used > img_max) {
		ew_img *im, *old = NULL, **pp;
		for (im = all; im != NULL; im = im->next)
			if (im->refs == 0 && im != busy_im && (old == NULL || im->used < old->used))
				old = im;
		if (old == NULL)
			break;
		for (pp = &all; *pp != old; pp = &(*pp)->next)
			;
		*pp = old->next;
		img_free(old);
	}
	/* then: decoded pixels of pictures the page shown doesn't show, or
	   at a size it doesn't, oldest first. A size a page shows now stays
	   (img_size_shown): a picture shown at two sizes that don't fit
	   together would else have each decoded again in turn, for ever */
	while (img_used > img_max) {
		ew_img *im, *oi = NULL;
		var *v, *ov = NULL;
		for (im = all; im != NULL; im = im->next)
			for (v = im != busy_im ? im->vars : NULL; v != NULL; v = v->next)
				if (v->pic != NULL && (!im->cur || (v->used < im->used &&
				    (img_size_shown == NULL || !img_size_shown(im, v->w, v->h)))) &&
				    (ov == NULL || v->used < ov->used)) {
					ov = v;
					oi = im;
				}
		if (ov == NULL)
			break;
		var_free(oi, ov);
	}
}

void img_current(ew_img *im)
{
	if (im == NULL) {
		for (im = all; im != NULL; im = im->next)
			im->cur = 0;
	} else {
		im->cur = 1;
	}
}

void img_clear(void)
{
	ew_img **pp = &all;
	while (*pp != NULL) {
		ew_img *im = *pp;
		if (im->refs == 0 && im != busy_im) {
			*pp = im->next;
			img_free(im);
		} else {
			pp = &im->next;
		}
	}
}
