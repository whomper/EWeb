/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * img.h - the pictures pages show (img.c): each address once, its file
 * as it came (kept in memory, to decode it again at another size; in the
 * disk cache only its record once it is decoded and kept), and the
 * picture decoded at each size a page shows it (common/src/pic.c), with
 * its pens for the screen's colours. browse.c fetches the files after a
 * page is shown; the canvas draws what is decoded.
 */
#ifndef EW_IMG_H
#define EW_IMG_H

#include <stdint.h>

#include "pic.h"

typedef struct ew_img ew_img;

enum { IMG_WAITING, IMG_HERE, IMG_FAILED };

/* the picture at that address, made (waiting) the first time; NULL when
   out of memory */
ew_img *img_get(const char *url);
const char *img_url(const ew_img *im);
int img_state(const ew_img *im);
/* its size in CSS px, from its file's header; 0 x 0 until it has come */
void img_size(const ew_img *im, int32_t *w, int32_t *h);
/* an SVG of proportions alone (no width or height of its own: img_size
   gives them on 300 wide) */
int img_ratio(const ew_img *im);
/* a page shows it (+1), or no longer (-1) */
void img_ref(ew_img *im, int d);

/* its file came (data is taken, malloc'ed): 1, or 0 when it isn't a
   picture EWeb shows (it is failed then, why says what it is). The
   file may be pens made on the Gateway (webgate, AERA-Atari's
   aerapens: "EWPN", the screen's pens at one size, for one palette).
   Asked for again (img_recheck): 2 when it came the same, its decoded
   sizes kept; changed, they go (decoded again) */
int img_set_file(ew_img *im, char *data, long len);
/* a page fetched anew for its refresh shows it: its file is to be asked
   for again, as its HTTP freshness says (the disk cache's, or the
   server's), and meanwhile it is shown as it is. Only one that is here,
   and not a data: address */
void img_recheck(ew_img *im);
/* it is to be asked for again (img_recheck) */
int img_stale(const ew_img *im);
/* it didn't come again (the server couldn't be reached): kept as it is */
void img_kept(ew_img *im);
/* its file is pens from the Gateway that can't be shown at w x h on this
   screen (another size, another palette), or only its record came and
   that size isn't kept: it is to be asked for again, at that size (img_
   decode gives 0 meanwhile, and tries nothing) */
int img_refetch(const ew_img *im, int32_t w, int32_t h);
/* only the disk cache's record of its file came (no file: each size
   kept is found by it; img_refetch says when the file is to be asked
   for whole) */
int img_has_record(const ew_img *im);
/* is data a picture's record (what the disk cache keeps of a picture's
   answer once it is decoded and kept: img.c) */
int img_is_record(const char *data, long len);
/* how many times it was asked for again so (each time one more) */
int img_refetched(ew_img *im);
/* its file is pens from the Gateway (img_decode only unpacks them) */
int img_is_pens(const ew_img *im);
/* the share of each pixel's error the pictures' dither passes on, in
   sixteenths, for n pens (common's pic_pal_soft): softer colours, less
   grain where the screen has no near colour (decided 22 Nov 2026; EContact's
   shares, 12 on 16 pens or fewer, 8 on more); 0, Floyd-Steinberg whole,
   in the ST edition, which is frozen */
#ifdef EW_ST
#define IMG_SOFT(n) 0
#else
#define IMG_SOFT(n) ((n) <= 16 ? 12 : 8)
#endif
/* the CRC-32 of the screen's colours (img_pal's), as the Gateway keeps them */
unsigned long img_pal_crc(void);
/* it didn't come: shown by its alt text from now on */
void img_failed(ew_img *im);
/* it was stopped while it came: waiting again */
void img_waiting(ew_img *im);

/* decoded at w x h (device px): 1 if it is (now or before), 0 if it
   can't be (out of memory, damaged: tried once a size) */
int img_decode(ew_img *im, int32_t w, int32_t h);
/* tried at that size already (decoded or not) */
int img_tried(const ew_img *im, int32_t w, int32_t h);
/* for drawing: 1 and the picture at w x h if it is decoded, with its
   pens for img_pal (made now if they aren't) */
int img_picture(ew_img *im, int32_t w, int32_t h, const PIC **pic, const uint8_t **pens);
/* what there is of it decoded at w by h, without making anything (NULL:
   nothing yet): ui/win.c's relayout tells a picture come by it */
const void *img_have(ew_img *im, int32_t w, int32_t h);
/* its pens for the screen made now, at w by h (img_picture made them as it
   drew, without a turn: 0.27 s of a stock Falcon for a photo): 1 made or
   none to make, 0 stopped (pic_poll) or no memory; img_dithered: none
   left to make */
int img_dither(ew_img *im, int32_t w, int32_t h);
int img_dithered(const ew_img *im, int32_t w, int32_t h);
/* what went wrong last, for the log */
const char *img_why(const ew_img *im);
/* its last decode was read from the disk cache, not decoded */
int img_from_cache(const ew_img *im);

/* SVG pictures (src/svg's svg_size, svg_late and svg_decode, set by
   browse.c; NULL: an SVG file isn't shown) */
extern int (*img_svg_size)(const char *data, long len, long *w, long *h);
extern int (*img_svg_late)(const char *data, long len);
extern PIC *(*img_svg_decode)(const char *data, long len, int w, int h, int *why);

/* the screen's pens (the front end's, before drawing); NULL: true colour */
extern PIC_PAL *img_pal;
/* the screen's colours changed: every picture's pens made again */
void img_pal_changed(void);
/* the page's own colours (pagecol.h: n of them, from pen first; n 0
   none), which a picture's pixels near them take when it is drawn
   (img_picture) */
#ifndef EW_ST
void img_page_colours(const uint8_t (*rgb)[3], int n, int first);
#endif

/* the memory pictures may take (their files and their decoded pixels),
   roughly; past it, those no page shows go first, then the decoded
   pixels of those only pages kept for Back show (decoded again when
   they are shown) */
extern long img_max;
extern long img_used;
/* a file of more pixels than this is not decoded (a JPEG may have 12 times as many) */
extern long img_max_px;
void img_trim(void);
/* does a page shown show im at w x h (the browser's: its decoded pixels
   at that size are never trimmed); NULL: not known */
extern int (*img_size_shown)(const ew_img *im, int32_t w, int32_t h);
/* the page shown shows this picture (NULL: none, before they are named) */
void img_current(ew_img *im);
/* everything no page shows */
void img_clear(void);

#endif
