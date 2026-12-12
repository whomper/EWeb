/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * layout.c - EWeb's layout. Three passes:
 *   build    the styled document becomes boxes: blocks, inline elements,
 *            text, line breaks, and "atoms" (form controls and images'
 *            alternative text, drawn as one piece);
 *   fix up   a block with both blocks and text in it gets anonymous
 *            blocks round the text; an inline element holding blocks
 *            becomes a block;
 *   lay out  blocks stack down the page with their margins collapsing;
 *            a row (a table row, a flex row) puts its children side by
 *            side; a block of text breaks into lines with EWeb's fonts.
 *            Fills (backgrounds, borders) and text runs go to the page's
 *            display list as they are placed.
 * Floats (left and right) go beside what follows them in their block
 * formatting context: lines are shortened next to them, clear moves below
 * them, and a block that starts a context of its own (a cell, a float,
 * overflow other than visible) holds its floats. Positioning is laid out
 * as ordinary blocks; tables as rows of cells side by side.
 */
#include <stdlib.h>
#include <string.h>

#include "layout.h"
#include "form.h"
#include "codepad.h"

#define AUTO INT32_MIN
#define MAXCOLS 64			/* a table's columns that line up; more go as they come */
#define NBD 6				/* a block's border items (top, bottom, left, right), its
					   clip (DL_CLIP) and its link's click area, for a row or a
					   flex line to stretch */

/* ---------------------------------------------------------------- memory */

struct achunk { struct achunk *next; size_t used, size; char mem[]; };
struct arena { struct achunk *head; };

/* what a box or a run needs: 4 on the 68030 (2 would do), 8 where
   pointers are 8 bytes (the build machine's checks) */
#define AALIGN (sizeof(void *) > 4 ? 8 : 4)
#ifdef EW_ST
#define ACHUNK 8192	/* the ST edition: smaller pieces, its pages' memory
			   being what Back and the pictures don't get */
#define DL_FIRST 128	/* the display list's first piece: 1024 items were 45 KB,
			   most of a small page's memory */
#define IT_FIRST 64	/* and the line items' (15 KB) */
#else
#define ACHUNK 16384
#define DL_FIRST 1024
#define IT_FIRST 256
#endif

static void *amalloc(struct arena *a, size_t n)
{
	struct achunk *c = a->head;
	void *p;
	n = (n + AALIGN - 1) & ~(size_t) (AALIGN - 1);
	if (c == NULL || c->used + n > c->size) {
		size_t size = n > ACHUNK ? n : ACHUNK;
		c = malloc(sizeof *c + size);
		while (c == NULL && size > 1024 && size / 2 >= n) {
			/* short of memory (a small machine's last free pieces, the
			   heap in pieces: the news page on a stock 4 MB Falcon
			   under NVDI, 1.17): a smaller piece rather than none, as
			   long as it holds n (as the CSS arenas and the document) */
			size /= 2;
			c = malloc(sizeof *c + size);
		}
		if (c == NULL)
			return NULL;
		c->used = 0;
		c->size = size;
		c->next = a->head;
		a->head = c;
	}
	p = c->mem + c->used;
	c->used += n;
	return p;
}

/* p, the last n bytes amalloc gave, given back */
static void aunalloc(struct arena *a, void *p, size_t n)
{
	struct achunk *c = a->head;
	n = (n + AALIGN - 1) & ~(size_t) (AALIGN - 1);
	if (c != NULL && c->used >= n && c->mem + c->used - n == (char *) p)
		c->used -= n;
}

static void afree(struct arena *a)
{
	struct achunk *c = a->head, *n;
	for (; c != NULL; c = n) {
		n = c->next;
		free(c);
	}
	a->head = NULL;
}

static char *astrdup(struct arena *a, const char *s, size_t n)
{
	char *d = amalloc(a, n + 1);
	if (d != NULL) {
		memcpy(d, s, n);
		d[n] = 0;
	}
	return d;
}

/* ---------------------------------------------------------------- boxes */

/* BX_MARK: a list item's marker inside it (list-style-position: inside),
   its text made when it is laid out (the item's number is known then) */
enum { BX_BLOCK, BX_INLINE, BX_TEXT, BX_BR, BX_ATOM, BX_MARK };
/* an atom: alt text; a picture; a form control (drawn from its state, form.h) */
enum { AT_LABEL, AT_IMAGE, AT_CONTROL };

typedef struct box box;
struct fcol;

struct box {
	/* (its flags in bits: a big page's 3,900 boxes 12 bytes each the
	   less, the layout's peak on a stock 4 MB Falcon under NVDI) */
	uint8_t kind;
	uint8_t atom;			/* AT_* */
	unsigned inl : 1;		/* a block whose children are inline: lines */
	unsigned row : 1;		/* a block whose children go side by side */
	unsigned wrap : 1;		/* a flex row that wraps (flex-wrap) */
	unsigned flex : 1;		/* a flex container: its children are flex items */
	unsigned grid : 1;		/* a grid container: its children are grid items */
	unsigned list : 2;		/* LB_*: a list item; a details' summary */
	unsigned anon : 1;		/* an anonymous block: no box of its own */
	unsigned tablerow : 1;
	unsigned table : 1;		/* a table: shrinks to fit, its rows share column widths */
	unsigned repl : 1;		/* a picture as a block (floated, display: block): its one child the atom */
	unsigned ib : 1;		/* an inline-level block (inline-block, -flex, -grid, -table):
					   an atom in its line, laid out as a block (ib_layout) */
	unsigned frame : 2;		/* AT_IMAGE: an iframe's or a frame's, its img its frame's
					   number (LAYOUT_OPT.frame); AT_CONTROL: one the page
					   styles (styled_ctl), in a block of its own: as wide as
					   that block's content; 2: given a ground, so that block
					   is its frame, none of its own; 3: given a border and no
					   ground: its own ground, no frame */
	unsigned ratio : 1;		/* AT_IMAGE: proportions alone (an SVG of a viewBox): iw x
					   ih where it has no place to be as wide as */
	unsigned doctext : 1;		/* BX_TEXT: its text a text node's own, in the document's
					   memory for as long as the document (text_items) */
	uint16_t link;			/* 1 + link index, or 0 */
	uint16_t ctl;			/* 1 + index into page.ctls, or 0 */
	dnode *n;			/* the element, or NULL */
	const ec_style *st;		/* its style (an anonymous box or text: the parent's) */
	box *parent, *first, *last, *next;
	const char *text;		/* text, or an atom's label */
	uint32_t len;
	struct bxt *x;			/* an atom's, a list item's, a marker's or a summary's
					   own (bxw makes it; BX reads it, or bxt0) */
	struct fcol *fc;		/* a flex column of no set height: its items (stretch_box) */
};

/* what few boxes have (the news page's 1,360 boxes 20 bytes each the
   less, the layout's peak on a stock 4 MB Falcon, 1.17) */
struct bxt {
	int32_t aw, ah;			/* an atom's size, device px (AUTO: from its label) */
	int32_t num;			/* a list item's number; a marker's counter
					   style when it has one of its own (KW_*) */
	void *img;			/* AT_IMAGE: the picture's handle; LB_SUM: the
					   details element (dnode *) */
	int32_t iw, ih;			/* and its size, CSS px (0: not known yet) */
};
static const struct bxt bxt0 = { AUTO, AUTO, 0, NULL, 0, 0 };
#define BX(b) ((b)->x != NULL ? (const struct bxt *) (b)->x : &bxt0)

/* box.list: a list item (display: list-item); the summary a click opens
   and closes a details by (the HTML Standard, 4.11), whatever its display */
#define LB_ITEM 1
#define LB_SUM 2

/* ---------------------------------------------------------------- the context */

/* IT_FLOAT: a float in the text (its box in atom), placed by the line
   it is met on; it takes no room on the line itself */
enum { IT_WORD, IT_SPACE, IT_BREAK, IT_ATOM, IT_GAP, IT_FLOAT };
/* bidi controls (an IT_GAP's dir): UAX #9's LRM, RLM, LRE, RLE, LRO, RLO, PDF,
   LRI, RLI, FSI and PDI */
enum { BD_NONE, BD_LRM, BD_RLM, BD_LRE, BD_RLE, BD_LRO, BD_RLO, BD_PDF, BD_LRI, BD_RLI, BD_FSI, BD_PDI };
#define IT_BD(it) ((it)->kind == IT_GAP ? (it)->dir : BD_NONE)

typedef struct {
	uint8_t kind;
	uint8_t flags;			/* DLF_* */
	uint8_t canbreak;		/* a space a line may end at; 2: a word of white-space
					   pre or nowrap, no line ending before it or in it; 3: a
					   word a line may end before (a place inside a word, UAX
					   #14: inword); 4: so, at a soft hyphen (a hyphen drawn
					   at the line's end) */
	uint8_t collapse;		/* a space dropped at the start or end of a line;
					   IT_FLOAT: placed */
	uint8_t hidden;			/* visibility: hidden */
	uint8_t dir;			/* bidi: 0 neutral, 1 left to right, 2 right to left, 3 a
					   number (word_dir); drawn right to left (its level odd):
					   DLF_RTL in flags (visual_order). IT_GAP: a bidi control
					   (BD_*, IT_BD), no width: an inline element's
					   unicode-bidi, or one in the text */
	uint16_t link;
	uint16_t ctl;			/* a label's text: its control */
	ew_font *font;
	uint32_t color, bg;		/* 0xAARRGGBB, as solid as drawn (its alpha, then the
					   opacity it is in); bg 0: none */
	uint8_t alpha;			/* the opacity it is in, 0..255 (CSS Color 4) */
	uint8_t ib;			/* IT_ATOM of an inline-level block: 1 to be laid out,
					   2 laid out (ib_layout), len its IBX's index + 1 */
	const char *text;
	uint32_t len;			/* IT_FLOAT: its width once measured (0: not yet) */
	int32_t w;
	int32_t asc, desc;		/* above and below the baseline, leading included */
	int32_t shift;			/* vertical-align: + down */
	box *atom;
	int32_t x;			/* where it went on its line */
	dnode *det;			/* in a summary laid out inline: its details (its
					   click areas are the line's, DL_SUM) */
#ifndef EW_ST
	dnode *node;			/* the element it is in (for scripts' events) */
#endif
} ITEM;

/* a border of a table's cell where borders collapse (CSS 2.1, 17.6.2):
   its width (0: none), colour and style (which of two wins) */
typedef struct {
	int32_t w;
	uint32_t c;
	int st;
} BEDGE;

/* an inline-block laid out at (0, 0) (ib_layout): its margin box's
   height, and the display items k0..k1 and blocks b0..b1 it made, moved
   to its place on its line (ib_place). Kept beside the items, not in
   them: every word is an item. */
typedef struct {
	int32_t h;
	long k0, k1, b0, b1;
	long f0, f1;			/* the boxes in it left for later (place_later) */
} IBX;

/* a float placed, in device px on the page */
typedef struct {
	int32_t x0, x1, y0, y1;
	uint8_t right;
} FLT;

typedef struct {
	page *p;
	struct arena *a;		/* what the page keeps: its text, links, tiles, gradients */
	struct arena ba;		/* the boxes, and a table's columns: let go once it is laid out */
	int32_t zoom;
	int32_t text;			/* LAYOUT_OPT.text */
	ITEM *it;
	long nit, itcap;
	dnode *bg_taken;		/* the element whose background colour the canvas took */
	dnode *canvas_bg;		/* the element whose background picture the canvas has */
	int fail;
	uint8_t noblocks;		/* page.blocks couldn't grow: not asked again (each ask a
					   GEMDOS call or more where memory is short) */
	unsigned long polls;		/* boxes made and laid out (doc_poll) */
	struct {
		const ec_family *f;
		int fam;
	} fams[8];			/* font_of's family for a list of names, as found */
	int nfams;
	const ec_family *icon_f;	/* the last family list looked at for an icon font (add_text_box) */
	uint8_t icon_k;
	int32_t cw;			/* the width lines are broken in (AUTO: measuring) */
	int minw;			/* measuring the narrowest a box goes (its longest word), not its widest */
	int squeezed;			/* a picture took none at its narrowest (compressible) */
	int squeezable;			/* a picture that would, measured at its widest */
	struct mcache {
		const box *b;
		int32_t min, max;
	} *mc;				/* a block of text's narrowest and widest, measured
					   together (inline_measure: a table asks for each in
					   turn), by its box; MC_N, NULL until needed */
	int lined;			/* the items have a picture placed by its line's top or bottom */
	int repl;			/* image_size for a picture's block of its own (repl_layout) */
	int line0;			/* the next text run starts a line box (DLF_LINE0) */
	uint8_t *lv;			/* each item's bidi level, its paragraph's right to left in
					   bit 7 (bidi_levels; NULL: all left to right). A byte
					   array of the block's, not in the items: a big page has
					   tens of thousands */
	int floats;			/* the items have a float in the text (IT_FLOAT) */
	int sums;			/* the items have an inline summary's (ITEM.det) */
	int ibs;			/* the items have an inline-block (ITEM.ib) */
	IBX *ibx;			/* their places, a stack: lines() lets go of its own */
	long nibx, ibxcap;
	/* the last block laid out: its background and border items (-1:
	   none), for a row to stretch its cells to the row's height */
	long last_bg, last_bd[NBD];
	/* the table being laid out: per column, the rows a cell from above
	   still takes, and for the cell's first column where it began */
	struct span {
		int rows;
		int head;		/* the cell's first column */
		int32_t top, h;		/* its row's top and its height */
		long bg, bd[NBD], k0, k1;	/* its background, borders and items */
		int va;			/* its vertical-align */
	} *spans;
	/* the table being laid out when its borders collapse (else NULL):
	   its own borders (top, right, bottom, left), the rows laid out, and
	   per column the bottom border of the cell last laid out there (the
	   cell below draws it, as its top) and the right one of the cell
	   ending there (the cell beside draws it, as its left) */
	struct coll {
		BEDGE t[4];
		long rows;
		int first, last;	/* the row being laid out is the table's first, last */
		BEDGE bot[MAXCOLS], right[MAXCOLS];
	} *coll;
	const BEDGE *cbd;		/* a cell's borders as they collapse, for its */
	const box *cbd_box;		/* layout_block (row_layout) */
	/* positioned boxes' containing block: the nearest positioned
	   ancestor's padding box (the page at first) */
	int32_t cbx, cby, cbw;
	int32_t cbh;			/* its height, when that is known (a set height; the
					   window's for the page): AUTO when not */
	/* the content height of the block whose children are being laid out,
	   when its height is set (not its content's): what their heights'
	   percentages are of (CSS 2.1, 10.5); AUTO when it isn't, and they
	   are auto (webdriveruniversity.com's double-click box, 86% of its
	   frame of 300px, was as tall as its words) */
	int32_t defh;
	/* a picture laid out as a block of its own (repl_layout): its
	   containing block's height, for its height's percentages, as defh
	   is for the others' (defh is its own by then); rhb_on while so */
	int32_t rhb;
	int rhb_on;
	/* the absolutely positioned box place_abs is laying out: what its
	   height's percentage is of (its containing block's height, AUTO),
	   and the height between its top and bottom (AUTO: none) */
	const box *abs_box;
	int32_t abs_base, abs_fill;
	FLT *fl;			/* the floats placed; those of the context being laid out */
	int nfl, flcap, fl0;		/* from fl0 on */
	int32_t fl_top;			/* no float of this context goes higher than the last */
	int32_t *cols;			/* the table being laid out: its column widths */
	int ncols;
	int32_t sp_h, sp_v;		/* and its border-spacing */
	/* a page in visual Hebrew (ISO-8859-8): its letters stored in the
	   order they are shown, so lines aren't reordered (visual_order) */
	int visual;
	unsigned alpha;			/* the opacity of the box being laid out, times its
					   ancestors', 0..255 */
	uint32_t clip;			/* a background it is in painted through its text
					   (background-clip: text): the colour that text is
					   drawn in when its own is transparent; 0: none */
	int32_t last_base;		/* the last line's baseline laid out (an inline-block's) */
	int32_t line_end, line_top;	/* the last line laid out: where its content ends, its top */
	const box *line_box;		/* and the block it is in (an inline-level absolute box's
					   static place: block_children) */
	long last_k;			/* its line's first item (moved with it: shift_range, cell_shift) */
	uint16_t ovf, cbovf;		/* the items' clip (dl_item.clip) now, and the
					   containing block's (cbx): a positioned box's */
	uint16_t ctl_in;		/* a label's control: its blocks' text's (a block or
					   inline-block label, or an inline-block in one) */
	/* boxes laid out at (0, 0) and then moved where they go (inline-
	   blocks, floats, absolutely positioned boxes): how many are being
	   laid out, and how many were when the containing block (cbx) was
	   set. An absolutely positioned box in them whose containing block is
	   outside is left until they are moved (place_abs, place_later). */
	int mov, cbmov;
	struct later {
		box *c;			/* NULL: placed */
		int32_t sx, sy;		/* where it would have been, before the move */
		unsigned alpha;		/* the opacity, the text's paint and the label it is in */
		uint32_t clip;
		uint16_t ctl;
	} *later;
	long nlater, latercap;
	/* absolutely positioned boxes placed by bottom (top auto) or by a
	   top that is a share of the height: laid out, their x placed, their
	   y once their containing block's height is known (bottom_place, as
	   it ends); a stack, each its containing block's depth (cbdepth: the
	   positioned boxes open round it) */
	struct bot {
		long k0, k1, b0, b1;	/* its items and blocks */
		const ec_style *st;	/* top, else bottom, from it */
		int32_t h;		/* its margin box's height */
		dnode *n;
		int depth, by_top;	/* by_top 2: by top, as tall as top and bottom leave */
		long bg, bd[NBD];	/* (by_top 2: its background and borders, to stretch) */
		/* by_top 2: the entries below it that are its own (what is in it
		   placed by bottom or by a share of its height, nested), placed
		   when it is stretched, against its padding box then: cy down,
		   ch high as laid out (a carousel's arrows, top 50% in a control
		   of top 0 and bottom 0) */
		int nested;
		int32_t cy, ch;
	} *bots;
	int nbots, botcap, cbdepth;
	/* place_abs's box that will be stretched (by_top 2): its layout_block
	   leaves its own entries for it (defer_n of them, its padding box
	   defer_cy down and defer_ch high) */
	const box *defer_box;
	int defer_n;
	int32_t defer_cy, defer_ch;
	/* the positioned boxes laid out, in the document's order: each its
	   items (k0 to k1) and z-index, for the order they are drawn in
	   (draw_order) */
	struct lay {
		long k0, k1;
		int32_t z;		/* LAY_AUTO: auto */
	} *lay;
	long nlay, laycap;
} L;

#define LAY_AUTO INT32_MIN

#ifdef EW_ST
/* a * b, each less than 65536: the 68000's mulu.w (GCC 13 at -Os called
   libgcc's 32-bit multiply for it, 268 cycles; dev's 41,464 a news page
   on the ST, 1.4 s) */
static inline uint32_t mulu16(uint32_t a, uint32_t b)
{
#if defined(__mc68000__) && !defined(__mc68020__)
	__asm__ ("mulu.w %1,%0" : "+d" (a) : "d" (b));
	return a;
#else
	return a * b;
#endif
}

/* a * b, each from -32768 to 32767: muls.w */
static inline int32_t muls16(int32_t a, int32_t b)
{
#if defined(__mc68000__) && !defined(__mc68020__)
	__asm__ ("muls.w %1,%0" : "+d" (a) : "d" (b));
	return a;
#else
	return a * b;
#endif
}
#endif

static int32_t dev(L *l, ec_fx v)
{
#ifdef EW_ST
	/* the 68000 has no 32 x 32 multiply: GCC's 64-bit one (libgcc's
	   __muldi3, ll68000.c) took 5,500 cycles, 16 s of the news page's
	   layout on an 8 MHz ST (27 Oct 2026). The zoom is less than 65536,
	   so two 16 x 16 ones (mulu.w) make the same product, and the same
	   rounding (a negative one down: floor((r - 2^19) / 2^20)) */
	if (l->zoom < 65536) {
		uint32_t a = v < 0 ? 0u - (uint32_t) v : (uint32_t) v, z = (uint16_t) l->zoom;
		uint32_t hi = mulu16(a >> 16, z), lo = mulu16(a & 0xffff, z);
		uint32_t c = v < 0 ? (1u << 19) + (1u << 20) - 1 : 1u << 19;
		uint32_t t = ((hi & 15) << 12) + (lo >> 4) + (((lo & 15) + c) >> 4);
		uint32_t r = (hi >> 4) + (t >> 16);
		return v == 0 ? 0 : v < 0 ? -(int32_t) r : (int32_t) r;
	}
#endif
	{
		int64_t r = (int64_t) v * l->zoom;
		return (int32_t) ((r + (r >= 0 ? (1 << 19) : -(1 << 19))) >> 20);
	}
}

/* (always inlined, as 1.28 had them: a call here is on the layout's every box) */
static inline __attribute__((always_inline)) int kw(const ec_style *s, int p)
{
	uint8_t k;
	const ec_v *v = ec_vk(s, p, &k);
	return k == EK_KW ? v->i : 0;
}

/* a length in device px: base is what a percentage is of (AUTO: none,
   so a percentage is auto too); AUTO for auto, none, normal */
/* (calc(): apart, so a plain length doesn't save the registers it takes) */
static __attribute__((noinline)) int32_t len_calc(L *l, const ec_calc *c, int32_t base, int p)
{
	int32_t r = 0, v;
	int i;
	if (base == AUTO && ((p >= EP_WIDTH && p <= EP_MAX_HEIGHT) || p == EP_FLEX_BASIS))
		for (i = 0; i < c->n; i++)
			if (c->a[i].pct != 0)
				/* a size with a percentage of a size not known yet
				   (a box measured for shrink-to-fit, an auto height)
				   is auto, as a plain percentage is (CSS Values 4,
				   10.1; CSS Sizing 3, 5.2.1): calc(100% - 2rem) was
				   -32 px, and a positioned box around it 1 px wide,
				   every word in it cut into letters (the news page:
				   3,710 cuts, 5.9 s of its layout on the ST) */
				return AUTO;
	for (i = 0; i < c->n; i++) {
		v = dev(l, c->a[i].px);
		if (c->a[i].pct != 0 && base != AUTO)
			v += (int32_t) ((int64_t) base * c->a[i].pct / (100 * 1024));
		if (c->op == EC_CALC_SUM || i == 0)
			r = c->op == EC_CALC_SUM ? r + v : v;
		else if (c->op == EC_CALC_MIN)
			r = v < r ? v : r;
		else if (c->op == EC_CALC_MAX)
			r = v > r ? v : r;
		else if (i == 1)	/* clamp(min, val, max) */
			r = v > r ? v : r;
		else
			r = v < r ? v : r;
	}
	return r;
}

/* (a percentage of base: apart too, its division 64-bit) */
static __attribute__((noinline)) int32_t len_pct(int32_t base, int32_t pct)
{
	return (int32_t) ((int64_t) base * pct / (100 * 1024));
}

static __attribute__((noinline)) int32_t len_kv(L *l, int k, const ec_v *v, int32_t base, int p)
{
	switch (k) {
	case EK_PX:
		return v->i != 0 ? dev(l, v->i) : 0;	/* (most margins and padding) */
	case EK_PCT:
		return base == AUTO ? AUTO : len_pct(base, v->i);
	case EK_CALC:
		return len_calc(l, v->p, base, p);
	default:
		return AUTO;
	}
}

/* (inline: most callers name p, and its value's place is then known
   when compiled, not looked up) */
static inline __attribute__((always_inline)) int32_t len(L *l, const ec_style *s, int p, int32_t base)
{
	uint8_t k;
	const ec_v *v = ec_vk(s, p, &k);
	return len_kv(l, k, v, base, p);
}

static int32_t len0(L *l, const ec_style *s, int p, int32_t base)
{
	int32_t v = len(l, s, p, base);
	return v == AUTO ? 0 : v;
}

static uint32_t color(const ec_style *s, int p)
{
	uint8_t k;
	const ec_v *v = ec_vk(s, p, &k);
	if (k == EK_COLOR)
		return (uint32_t) v->i;
	if (k == EK_CURCOLOR)
		return (uint32_t) EC_V(s, EP_COLOR).i;
	return 0;
}

/* opacity (CSS Color 4, Transparency: the opacity property), 0..255:
   not inherited, but it applies to the element and all that is in it as
   a group. EWeb takes it into each item the group draws (their alphas
   multiplied), which is the group's look wherever its items don't lie
   over one another; opacity 0 draws nothing, and the element still takes
   its room and its clicks */
static unsigned opacity(const ec_style *s)
{
	int32_t v = EC_K(s, EP_OPACITY) == EK_NUM ? EC_V(s, EP_OPACITY).i : 1024;
	return v >= 1024 ? 255 : v <= 0 ? 0 : (unsigned) ((v * 255 + 512) >> 10);
}

static int is_data(const char *u)
{
	return strncmp(u, "data:", 5) == 0;
}

/* the opacity EWeb draws an element at: its own, but whole where the
   page has something lift it that EWeb doesn't run or draw:
   - an animation (EWeb runs none): the element as its animation leaves
     it, which EWeb takes to be in full (a fade-in, what an element of
     opacity 0 with an animation nearly always has; CSS Animations 1's
     fill-mode keeps its last keyframe);
   - an <img> whose picture EWeb took from data-src and the like (as the
     page's lazy loader would, which also lifts its opacity: lazysizes'
     .lazyload);
   - AOS's (data-aos) and Webflow's (data-w-id) elements, which their
     scripts fade in as the page is scrolled to them;
   - a checkbox or radio button of next to no opacity: a page's own
     control drawn in its place from generated content, which EWeb
     doesn't draw (Bootstrap 4's custom controls), would leave none */
static unsigned own_opacity(const ec_style *s, const dnode *n)
{
	unsigned a = opacity(s);
	if (a == 255 || EC_K(s, EP_ANIMATION_NAME) != EK_KW)
		return 255;
	if (n == NULL || n->type != DN_ELEMENT || n->ns != DN_NS_HTML)
		return a;
	if (dn_attr(n, "data-aos") != NULL || dn_attr(n, "data-w-id") != NULL)
		return 255;
	if (n->tag == T_IMG) {
		static const char *const lazy[] = { "data-src", "data-srcset", "data-lazy-src", "data-original" };
		const char *src = dn_attr(n, "src"), *v;
		size_t i;
		if (src == NULL || *src == 0 || is_data(src))
			for (i = 0; i < sizeof lazy / sizeof lazy[0]; i++)
				if ((v = dn_attr(n, lazy[i])) != NULL && *v != 0 && !is_data(v))
					return 255;
	}
	if (n->tag == T_INPUT && n->ctl != NULL && (n->ctl->kind == FC_CHECKBOX || n->ctl->kind == FC_RADIO) &&
	    a < 16)
		return 255;
	return a;
}

/* text whose own colour is transparent that the page shows another way,
   which EWeb doesn't draw: a background painted through it
   (background-clip: text, clip), its outline (-webkit-text-stroke) or
   its shadow (text-shadow); the colour of the first of these it has (of
   alpha 0: not drawn). The glyphs show the background painted through them,
   else their outline; a shadow is only under them, offset, blurred and
   often faint (and inherited: a page's soft shadow on all its text would
   otherwise be what its gradient headings are drawn in) */
static uint32_t text_paint(const ec_style *s, uint32_t clip)
{
	uint32_t c;
	if (clip != 0)
		return clip;
	if (EC_K(s, EP_TEXT_STROKE_WIDTH) == EK_PX && EC_V(s, EP_TEXT_STROKE_WIDTH).i > 0 &&
	    ((c = color(s, EP_TEXT_STROKE_COLOR)) >> 24) != 0)
		return c;
	return color(s, EP_TEXT_SHADOW);
}

/* a gradient's first colour that shows (its alpha not 0), 0: none */
static uint32_t grad_first(const ec_grad *g, uint32_t cur)
{
	int i;
	for (i = 0; i < g->n; i++) {
		uint32_t c = g->s[i].flags & EC_GS_CUR ? cur : g->s[i].argb;
		if (!(g->s[i].flags & EC_GS_HINT) && (c >> 24) != 0)
			return c;
	}
	return 0;
}

uint32_t grad_average(const ec_grad *g, uint32_t cur)
{
	uint32_t a = 0, r = 0, gr = 0, b = 0, n = 0;
	int i;
	for (i = 0; i < g->n; i++) {
		uint32_t c = g->s[i].flags & EC_GS_CUR ? cur : g->s[i].argb, ca = c >> 24;
		if (g->s[i].flags & EC_GS_HINT)
			continue;
		a += ca;
		r += (c >> 16 & 255) * ca;
		gr += (c >> 8 & 255) * ca;
		b += (c & 255) * ca;
		n++;
	}
	if (a == 0)
		return 0;
	return (a + n / 2) / n << 24 | (r + a / 2) / a << 16 | (gr + a / 2) / a << 8 | (b + a / 2) / a;
}

/* background-clip: text: the colour its text is drawn in, in place of
   the background: the gradient's first colour that shows (the glyphs
   aren't drawn through the gradient, and its first colour reads where
   an average with a transparent stop would be faint), else the
   background colour, else (a picture, a gradient of no colour, or none:
   most often a gradient EWeb couldn't compute, as Tailwind 4's, made
   of custom properties only @property starts) the text's own colour,
   solid; pages don't hide text this way. 0: not background-clip: text */
static uint32_t clip_paint(const ec_style *s)
{
	uint32_t c;
	if (kw(s, EP_BACKGROUND_CLIP) != KW_TEXT)
		return 0;
	if (EC_K(s, EP_BACKGROUND_IMAGE) == EK_IMAGE &&
	    (c = grad_first(EC_V(s, EP_BACKGROUND_IMAGE).p, color(s, EP_COLOR))) != 0)
		return c;
	if (((c = color(s, EP_BACKGROUND_COLOR)) >> 24) != 0)
		return c;
	return 0xff000000 | color(s, EP_COLOR);
}

/* pointer-events: none (CSS UI 4): its items aren't what a click is on */
static int no_hit(const ec_style *s)
{
	return kw(s, EP_POINTER_EVENTS) == KW_NONE;
}

/* two alphas together (0..255 each): a times b */
static unsigned alpha_mul(unsigned a, unsigned b)
{
	return b == 255 ? a : a == 255 ? b : (a * b + 127) / 255;
}

/* a colour (0xAARRGGBB) in a group of opacity a */
static uint32_t fade(uint32_t argb, unsigned a)
{
	return a == 255 ? argb : (uint32_t) alpha_mul(argb >> 24, a) << 24 | (argb & 0xffffff);
}

/* colour s laid over colour b, both 0xAARRGGBB: the one colour they
   make (source-over, Compositing and Blending 1), for a translucent
   background on one beneath it */
static uint32_t over(uint32_t s, uint32_t b)
{
	unsigned as = s >> 24, ab = b >> 24, ao, k;
	uint32_t r = 0;
	if (as == 255 || ab == 0)
		return s;
	ab = (ab * (255 - as) + 127) / 255;
	ao = as + ab;
	if (ao == 0)
		return 0;
	for (k = 0; k < 24; k += 8)
		r |= (((s >> k & 255) * as + (b >> k & 255) * ab + ao / 2) / ao) << k;
	return (uint32_t) ao << 24 | r;
}

static int contains_ci(const char *s, size_t n, const char *w)
{
	size_t wl = strlen(w), i, j;
	for (i = 0; i + wl <= n; i++) {
		for (j = 0; j < wl; j++) {
			char c = s[i + j];
			if (c >= 'A' && c <= 'Z')
				c += 32;
			if (c != w[j])
				break;
		}
		if (j == wl)
			return 1;
	}
	return 0;
}

/* text's size in device px: the page's, times the text size the reader
   chose (only text grows or shrinks with it) */
static int32_t text_px(L *l, int32_t px)
{
	return l->text == 1024 ? px : (int32_t) (((int64_t) px * l->text + 512) >> 10);
}

static int32_t font_px(L *l, const ec_style *s)
{
	int32_t px = text_px(l, EC_K(s, EP_FONT_SIZE) == EK_PX ? dev(l, EC_V(s, EP_FONT_SIZE).i) : dev(l, 16 << 10));
	return px < 6 ? 6 : px;
}

/* the face's family for a list of names: the first EWeb knows the kind
   of, else the generic family. Sans faces as wide as Arial and the generic
   sans-serif (Arial or Helvetica where most pages are made) are DejaVu
   Sans Condensed, of Arial's widths; DejaVu Sans itself, and Verdana's
   kind as wide as it, DejaVu Sans (the owner's choice C, 13 Nov 2026: pages made
   for Arial lay out as made; EWeb's own pages name DejaVu Sans). DejaVu
   Sans for them too with wide (LAYOUT_OPT.wide_sans: EWEB.INF's NARROW=0,
   Settings > General; decided 16 Nov 2026) */
#ifdef EW_ST
#define FAM_ARIAL(wide) FF_COND	/* (frozen: 1.17's, Arial's kind narrow) */
static int family_of(const ec_family *f)
#else
#define FAM_ARIAL(wide) ((wide) ? FF_SANS : FF_COND)
static int family_of(const ec_family *f, int wide)
#endif
{
	int fam = -1, i;

	if (f != NULL) {
		for (i = 0; i < f->n && fam < 0; i++) {
			const char *nm = f->name[i]->s;
			size_t n = f->name[i]->len;
			if (contains_ci(nm, n, "mono") || contains_ci(nm, n, "courier") ||
			    contains_ci(nm, n, "consol") || contains_ci(nm, n, "menlo") ||
			    contains_ci(nm, n, "code") || contains_ci(nm, n, "typewriter"))
				fam = FF_MONO;
			else if (contains_ci(nm, n, "dejavu") || contains_ci(nm, n, "vera") ||
				 contains_ci(nm, n, "verdana") || contains_ci(nm, n, "tahoma") ||
				 contains_ci(nm, n, "geneva"))
				fam = contains_ci(nm, n, "serif") && !contains_ci(nm, n, "sans") ? FF_SERIF : FF_SANS;
			else if (contains_ci(nm, n, "sans") || contains_ci(nm, n, "arial") ||
				 contains_ci(nm, n, "helvetica") || contains_ci(nm, n, "roboto") ||
				 contains_ci(nm, n, "segoe") || contains_ci(nm, n, "system") ||
				 contains_ci(nm, n, "open") || contains_ci(nm, n, "lato") ||
				 contains_ci(nm, n, "inter") || contains_ci(nm, n, "noto"))
				fam = FAM_ARIAL(wide);
			else if (contains_ci(nm, n, "serif") || contains_ci(nm, n, "times") ||
				 contains_ci(nm, n, "georgia") || contains_ci(nm, n, "garamond") ||
				 contains_ci(nm, n, "palatino") || contains_ci(nm, n, "book") ||
				 contains_ci(nm, n, "cambria") || contains_ci(nm, n, "charter"))
				fam = FF_SERIF;
		}
		if (fam < 0) {
			if (f->generic == KW_MONOSPACE || f->generic == KW_UI_MONOSPACE)
				fam = FF_MONO;
			else if (f->generic == KW_SERIF || f->generic == KW_UI_SERIF)
				fam = FF_SERIF;
			else if (f->generic == KW_SANS_SERIF || f->generic == KW_UI_SANS_SERIF ||
				 f->generic == KW_SYSTEM_UI)
				fam = FAM_ARIAL(wide);
		}
	}
	if (fam < 0)
		fam = f == NULL ? FF_SERIF : FF_SANS;
	return fam;
}

static ew_font *font_of(L *l, const ec_style *s)
{
	int fam, sty = 0, i;
	const ec_family *f = EC_K(s, EP_FONT_FAMILY) == EK_PTR ? EC_V(s, EP_FONT_FAMILY).p : NULL;

	/* (a page has a few lists of names, each asked for at every run of
	   text: each looked through once a layout) */
	for (i = 0; i < l->nfams && i < 8 && l->fams[i].f != f; i++)
		;
	if (i < l->nfams && i < 8) {
		fam = l->fams[i].fam;
	} else {
#ifdef EW_ST
		fam = family_of(f);
#else
		fam = family_of(f, l->p->opt.wide_sans);
#endif
		l->fams[l->nfams % 8].f = f;
		l->fams[l->nfams % 8].fam = fam;
		l->nfams++;
	}
	if (EC_K(s, EP_FONT_WEIGHT) == EK_INT && EC_V(s, EP_FONT_WEIGHT).i >= 600)
		sty |= FS_BOLD;
	if (kw(s, EP_FONT_STYLE) == KW_ITALIC || kw(s, EP_FONT_STYLE) == KW_OBLIQUE)
		sty |= FS_ITALIC;
	return font_get(fam, sty, font_px(l, s));
}

/* the line's height for a font in this style */
static int32_t line_height(L *l, const ec_style *s, ew_font *f)
{
	int32_t px = font_px(l, s);
	switch (EC_K(s, EP_LINE_HEIGHT)) {
	case EK_NUM:
#ifdef EW_ST
		/* (one muls.w, not libgcc's 64-bit multiply, as in dev) */
		if ((uint32_t) px < 32768 && (uint32_t) EC_V(s, EP_LINE_HEIGHT).i < 32768)
			return (muls16(px, EC_V(s, EP_LINE_HEIGHT).i) + 512) >> 10;
#endif
		return (int32_t) (((int64_t) px * EC_V(s, EP_LINE_HEIGHT).i + 512) >> 10);
	case EK_PX:
		return text_px(l, dev(l, EC_V(s, EP_LINE_HEIGHT).i));
	case EK_PCT:
#ifdef EW_ST
		if ((uint32_t) px < 32768 && (uint32_t) EC_V(s, EP_LINE_HEIGHT).i < 32768)
			return muls16(px, EC_V(s, EP_LINE_HEIGHT).i) / (100 * 1024);
#endif
		return (int32_t) ((int64_t) px * EC_V(s, EP_LINE_HEIGHT).i / (100 * 1024));
	default: {
		int32_t h = (px * 6 + 4) / 5;		/* normal: 1.2 */
		(void) f;
		return h < px + 2 ? px + 2 : h;
	}
	}
}

/* ---------------------------------------------------------------- the display list */

static dl_item *dl_add(L *l)
{
	page *p = l->p;
	if (p->nitems == p->cap) {
		/* (half again, not twice: a big page's list has less room
		   left over, and the stock 4 MB Falcon has none to waste) */
#ifdef EW_ST
		long cap = p->cap ? p->cap + p->cap / 2 : DL_FIRST;
#else
		/* (a quarter in EWEB.PRG: the copy as a big page's list grew
		   was at the layout's peak; the ST edition, frozen, keeps
		   half, its list starting at 128 and the 68000 copying more
		   slowly) */
		long cap = p->cap ? p->cap + p->cap / 4 : DL_FIRST;
#endif
		dl_item *n = realloc(p->items, cap * sizeof *n);
		if (n == NULL) {
			l->fail = 1;
			return NULL;
		}
		p->items = n;
		p->cap = cap;
	}
	memset(&p->items[p->nitems], 0, sizeof p->items[0]);
	p->items[p->nitems].clip = l->ovf;
	return &p->items[p->nitems++];
}

/* a box that hides what overflows it: a DL_CLIP item for its padding
   box (placed by clip_set once its size is known), and the items made
   in it from now on drawn and clicked within it (l->ovf). -1 when there
   are as many as can be (65535: the rest not clipped) */
static long clip_open(L *l)
{
	page *p = l->p;
	dl_item *d;
	if (p->nclips >= 65535)
		return -1;
	if (p->nclips == p->clipcap) {
		long cap = p->clipcap ? p->clipcap * 2 : 32;
		long *n = realloc(p->clips, cap * sizeof *n);
		if (n == NULL) {
			l->fail = 1;
			return -1;
		}
		p->clips = n;
		p->clipcap = cap;
	}
	d = dl_add(l);
	if (d == NULL)
		return -1;
	d->type = DL_CLIP;
	d->flags = DLF_NOHIT;
	p->clips[p->nclips++] = p->nitems - 1;
	l->ovf = (uint16_t) p->nclips;
	return p->nitems - 1;
}

/* a positioned box (position not static) about to be laid out: its
   items from now on (k0; k1 set when it is done) and its z-index, for
   draw_order. -1 when there is no room (it is drawn where it is) */
static long lay_open(L *l, const ec_style *s)
{
	struct lay *y;
	if (l->nlay == l->laycap) {
		long cap = l->laycap ? l->laycap * 2 : 16;
		struct lay *n = realloc(l->lay, cap * sizeof *n);
		if (n == NULL)
			return -1;
		l->lay = n;
		l->laycap = cap;
	}
	y = &l->lay[l->nlay];
	y->k0 = l->p->nitems;
	y->k1 = -1;
	y->z = EC_K(s, EP_Z_INDEX) == EK_INT ? EC_V(s, EP_Z_INDEX).i : LAY_AUTO;
	return l->nlay++;
}

#define CLIP_FAR (1L << 28)	/* an axis not clipped: as far as can be */

/* its place: the padding box (x, y, w, h) on the axes it clips */
static void clip_set(L *l, long k, int cx, int cy, int32_t x, int32_t y, int32_t w, int32_t h)
{
	dl_item *d = &l->p->items[k];
	d->x = cx ? x : -CLIP_FAR;
	d->w = cx ? (w > 0 ? w : 0) : 2 * CLIP_FAR;
	d->y = cy ? y : -CLIP_FAR;
	d->h = cy ? (h > 0 ? h : 0) : 2 * CLIP_FAR;
}

int page_clip(const page *p, unsigned clip, int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1)
{
	unsigned k = clip;
	int n = 0;
	while (k != 0 && k <= (unsigned long) p->nclips && n++ < 256) {
		const dl_item *c = &p->items[p->clips[k - 1]];
		if (c->x > *x0)
			*x0 = c->x;
		if (c->y > *y0)
			*y0 = c->y;
		if (c->x + c->w < *x1)
			*x1 = c->x + c->w;
		if (c->y + c->h < *y1)
			*y1 = c->y + c->h;
		k = c->clip;
	}
	return *x0 < *x1 && *y0 < *y1;
}

/* is (x, y) within the boxes hiding what overflows them that d is in */
static int in_clips(const page *p, const dl_item *d, int32_t x, int32_t y)
{
	int32_t x0 = x, y0 = y, x1 = x + 1, y1 = y + 1;
	return d->clip == 0 || page_clip(p, d->clip, &x0, &y0, &x1, &y1);
}

/* ---------------------------------------------------------------- boxes that scroll */

static int scrolls(int o)
{
	return o == KW_AUTO || o == KW_SCROLL;
}

/* how far right and down what is in a box goes (INT32_MIN: nothing): the
   items with its clip (n) in their chain, each cut to the boxes on the
   way that hide what overflows them */
static void extent(L *l, long ck, uint16_t n, int32_t *x1, int32_t *y1)
{
	const page *p = l->p;
	long k;
	*x1 = *y1 = INT32_MIN;
	for (k = ck + 1; k < p->nitems; k++) {
		const dl_item *d = &p->items[k];
		unsigned c = d->clip;
		int32_t a0, b0, a1, b1;
		int depth = 0;
		if (c == 0 || d->type == DL_CLIP || d->w <= 0 || d->h <= 0)
			continue;
		a0 = d->x;
		b0 = d->y;
		a1 = d->x + d->w;
		b1 = d->y + d->h;
		while (c != n && c != 0 && c <= (unsigned long) p->nclips && depth++ < 256) {
			const dl_item *cc = &p->items[p->clips[c - 1]];
			a0 = cc->x > a0 ? cc->x : a0;
			b0 = cc->y > b0 ? cc->y : b0;
			a1 = cc->x + cc->w < a1 ? cc->x + cc->w : a1;
			b1 = cc->y + cc->h < b1 ? cc->y + cc->h : b1;
			c = cc->clip;
		}
		if (c != n || a0 >= a1 || b0 >= b1)
			continue;
		*x1 = a1 > *x1 ? a1 : *x1;
		*y1 = b1 > *y1 ? b1 : *y1;
	}
}

/* a box with overflow auto or scroll (on x, y), its clip ck placed: when
   what is in it goes further right than its padding box (x1, its padding
   added) or down (y1), it scrolls: page.scr, with a bar for each such axis,
   placed when the page is done (scrollers_place: a row or a flex line may
   stretch the box yet). Not a hidden box (nothing of it to scroll by) */
static void scroller(L *l, box *b, long ck, int x, int y, int32_t x1, int32_t y1)
{
	page *p = l->p;
	const dl_item *c = &p->items[ck];
	int32_t ex = x && x1 != INT32_MIN ? x1 - c->x : 0, ey = y && y1 != INT32_MIN ? y1 - c->y : 0;
	struct pg_scroll *sc;
	int axis;
	if (ex - c->w <= 2 && ey - c->h <= 2)
		return;	/* (a pixel or two, a glyph's box below its line: not) */
	if (p->nscr == p->scrcap) {
		int cap = p->scrcap ? p->scrcap * 2 : 8;
		struct pg_scroll *n = realloc(p->scr, (size_t) cap * sizeof *n);
		if (n == NULL) {
			l->fail = 1;
			return;
		}
		p->scr = n;
		p->scrcap = cap;
	}
	sc = &p->scr[p->nscr++];
	sc->clip = ck;
	sc->ex = ex;
	sc->ey = ey;
	sc->mx = sc->my = sc->sx = sc->sy = 0;
	sc->n = b->n;
	sc->bar[0] = sc->bar[1] = -1;
	for (axis = 0; axis < 2; axis++) {
		dl_item *d;
		if (axis ? ex == 0 : ey == 0)
			continue;
		d = dl_add(l);
		if (d == NULL)
			return;
		d->type = DL_SBAR;
		d->rgb = fade(0xff000000, l->alpha);
		d->base = (int16_t) axis;
		d->len = (uint32_t) p->nscr;
		sc->bar[axis] = p->nitems - 1;
	}
}

/* how far one way scrolls: what is in it (e) past len, else 0 */
static int32_t reach(int32_t e, int32_t len)
{
	return e != 0 && e - len > 2 ? e - len : 0;
}

/* the boxes that scroll, the page done: how far each scrolls (a bar takes
   its room from the other way), and its bars over its padding box's right
   edge and foot (one it doesn't need: nothing, no bar) */
static void scrollers_place(page *p)
{
	int k, i, axis;
	for (k = 0; k < p->nscr; k++) {
		struct pg_scroll *sc = &p->scr[k];
		const dl_item *c = &p->items[sc->clip];
		int32_t mx = 0, my = 0;
		for (i = 0; i < 2; i++) {
			mx = reach(sc->ex, c->w - (my ? PAGE_SBAR(p) : 0));
			my = reach(sc->ey, c->h - (mx ? PAGE_SBAR_H(p) : 0));
		}
		sc->mx = mx;
		sc->my = my;
		for (axis = 0; axis < 2; axis++) {
			dl_item *d;
			if (sc->bar[axis] < 0)
				continue;
			d = &p->items[sc->bar[axis]];
			if (axis ? mx == 0 : my == 0) {
				d->rgb = 0;	/* (not needed: not drawn, nor clicked) */
				d->w = d->h = 0;
				sc->bar[axis] = -1;
			} else if (axis == 0) {
				d->x = c->x + c->w - PAGE_SBAR(p);
				d->y = c->y;
				d->w = PAGE_SBAR(p);
				d->h = c->h - (mx ? PAGE_SBAR_H(p) : 0);
			} else {
				d->x = c->x;
				d->y = c->y + c->h - PAGE_SBAR_H(p);
				d->w = c->w - (my ? PAGE_SBAR(p) : 0);
				d->h = PAGE_SBAR_H(p);
			}
		}
	}
}

/* is clip number n in the chain of clip k */
static int in_chain(const page *p, unsigned k, unsigned n)
{
	int depth = 0;
	while (k != 0 && k <= (unsigned long) p->nclips && depth++ < 256) {
		if (k == n)
			return 1;
		k = p->items[p->clips[k - 1]].clip;
	}
	return 0;
}

static void index_items(page *p, int wide, long cbg);

int page_scroll(page *p, int k, int32_t sx, int32_t sy, int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
	struct pg_scroll *sc;
	const dl_item *c;
	unsigned n;
	int32_t dx, dy;
	long i;
	if (p == NULL || k < 0 || k >= p->nscr)
		return 0;
	sc = &p->scr[k];
	sx = sx < 0 ? 0 : sx > sc->mx ? sc->mx : sx;
	sy = sy < 0 ? 0 : sy > sc->my ? sc->my : sy;
	dx = sx - sc->sx;
	dy = sy - sc->sy;
	c = &p->items[sc->clip];
	*x = c->x;
	*y = c->y;
	*w = c->w;
	*h = c->h;
	if (dx == 0 && dy == 0)
		return 0;
	sc->sx = sx;
	sc->sy = sy;
	/* what is in it: its clip's number among the clips in their chain */
	for (n = 1; n <= (unsigned long) p->nclips && p->clips[n - 1] != sc->clip; n++)
		;
	for (i = sc->clip + 1; i < p->nitems; i++) {
		dl_item *d = &p->items[i];
		if (d->clip != 0 && in_chain(p, d->clip, n)) {
			d->x -= dx;
			d->y -= dy;
		}
	}
#ifndef EW_ST
	for (i = 0; i < p->nblocks; i++)	/* (the elements' places, for scripts and clicks) */
		if (p->blocks[i].clip != 0 && in_chain(p, p->blocks[i].clip, n)) {
			p->blocks[i].x -= dx;
			p->blocks[i].y -= dy;
		}
#endif
	free(p->strip);
	free(p->sidx);
	p->strip = p->sidx = NULL;
	index_items(p, p->wide, p->cbg);
	return 1;
}

int page_reveal(page *p, const dnode *n, int32_t y, int32_t h, int top)
{
	int k[16], m = 0, i, moved = 0;
	const dnode *a;
	if (p == NULL || n == NULL || p->nscr == 0)
		return 0;
	/* its boxes that scroll, innermost first */
	for (a = n->parent; a != NULL && m < 16; a = a->parent)
		for (i = p->nscr - 1; i >= 0; i--)
			if (p->scr[i].n == a && m < 16) {
				k[m++] = i;
				break;
			}
	while (m-- > 0) {
		struct pg_scroll *sc = &p->scr[k[m]];
		const dl_item *c = &p->items[sc->clip];
		int32_t to = sc->sy, was = sc->sy, x0, y0, w0, h0;
		if (top || y < c->y)
			to = sc->sy + (y - c->y);
		else if (y + h > c->y + c->h)
			to = sc->sy + (y + h - (c->y + c->h));
		if (page_scroll(p, k[m], sc->sx, to, &x0, &y0, &w0, &h0)) {
			y -= sc->sy - was;
			moved = 1;
		}
	}
	return moved;
}

const dl_item *page_bar_at(const page *p, int32_t x, int32_t y)
{
	int k, a;
	if (p == NULL)
		return NULL;
	for (k = p->nscr - 1; k >= 0; k--)
		for (a = 0; a < 2; a++) {
			const dl_item *d;
			if (p->scr[k].bar[a] < 0)
				continue;
			d = &p->items[p->scr[k].bar[a]];
			if ((d->rgb >> 24) != 0 && x >= d->x && x < d->x + d->w && y >= d->y && y < d->y + d->h &&
			    in_clips(p, d, x, y))
				return d;
		}
	return NULL;
}

void page_bar_thumb(const page *p, const dl_item *bar, int32_t *t0, int32_t *t1)
{
	const struct pg_scroll *sc = &p->scr[bar->len - 1];
	int32_t len = bar->base ? bar->w : bar->h, seen = bar->base ? p->items[sc->clip].w : p->items[sc->clip].h;
	int32_t reach = bar->base ? sc->mx : sc->my, at = bar->base ? sc->sx : sc->sy, t;
	t = seen + reach > 0 ? (int32_t) ((int64_t) len * seen / (seen + reach)) : len;
	if (t < PAGE_SBAR(p))
		t = PAGE_SBAR(p) < len ? PAGE_SBAR(p) : len;
	*t0 = reach > 0 ? (int32_t) ((int64_t) (len - t) * at / reach) : 0;
	*t1 = *t0 + t;
}

#ifndef EW_ST
/* a block's border box, for scripts (a click's element, the element's
   place) */
static void block_rect(L *l, dnode *n, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sh)
{
	page *p = l->p;
	if (p->nblocks == p->blockcap) {
		long cap = p->blockcap ? p->blockcap + p->blockcap / 2 : 256;
		struct pg_block *nb = l->noblocks ? NULL : realloc(p->blocks, cap * sizeof *nb);
		if (nb == NULL) {
			l->noblocks = 1;
			return;
		}
		p->blocks = nb;
		p->blockcap = cap;
	}
	p->blocks[p->nblocks].n = n;
	p->blocks[p->nblocks].x = x;
	p->blocks[p->nblocks].y = y;
	p->blocks[p->nblocks].w = w;
	p->blocks[p->nblocks].h = h;
	p->blocks[p->nblocks].sh = sh;
	p->blocks[p->nblocks].clip = l->ovf;
	p->nblocks++;
}
#endif

static long fill(L *l, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t argb)
{
	dl_item *d;
	if ((argb >> 24) == 0 || w <= 0 || h <= 0)
		return -1;
	d = dl_add(l);
	if (d == NULL)
		return -1;
	d->type = DL_FILL;
	d->x = x;
	d->y = y;
	d->w = w;
	d->h = h;
	d->rgb = argb;
	return l->p->nitems - 1;
}

#ifndef EW_ST	/* (the ST edition, frozen) */
/* a box's borders where each side meets the next on the diagonal of
   their corner (CSS Backgrounds 3, 4.4), for a box with no room inside
   them (width or height 0; bx, by, bw, bh its border box) whose sides aren't all one colour: the CSS triangle, a wide side
   between two transparent ones (Bandcamp's play button, 27 Nov 2026).
   Each side a run of 1-pixel strips, those of one length as one fill;
   c the sides' colours (top, right, bottom, left). 1 if drawn so, 0
   to be drawn as four rectangles. (Not stretched with the box: none
   is, having no room for its content) */
static int mitred(L *l, int32_t bx, int32_t by, int32_t bw, int32_t bh, const int32_t *bd, const uint32_t *c)
{
	int s, i;
	for (s = 0; s < 4; s++)
		if (bd[s] > 0 && bd[(s + 1) & 3] > 0 && c[s] != c[(s + 1) & 3])
			break;
	if (s == 4)
		return 0;
	for (s = 0; s < 4; s++) {
		/* strip i of side s (from its outer edge in) runs between
		   the diagonals of its corners: a and b its neighbours */
		int32_t t = bd[s], a = bd[(s + 3) & 3], b = bd[(s + 1) & 3], len = s & 1 ? bh : bw;
		int32_t p0 = -1, p1 = -1, run = 0;
		if (t <= 0 || (c[s] >> 24) == 0)
			continue;
		for (i = 0; i <= t; i++) {
			int32_t q0 = 0, q1 = 0;
			if (i < t) {
				q0 = (int32_t) ((int64_t) a * (2 * i + 1) / (2 * t));
				q1 = len - (int32_t) ((int64_t) b * (2 * i + 1) / (2 * t));
			}
			if (i < t && q0 == p0 && q1 == p1) {
				run++;
				continue;
			}
			if (run > 0 && p1 > p0) {
				/* strips i - run .. i - 1: across from p0 to p1 */
				int32_t o = i - run;
				switch (s) {
				case 0: fill(l, bx + p0, by + o, p1 - p0, run, c[s]); break;
				case 1: fill(l, bx + bw - i, by + p0, run, p1 - p0, c[s]); break;
				case 2: fill(l, bx + bw - p1, by + bh - i, p1 - p0, run, c[s]); break;
				default: fill(l, bx + o, by + bh - p1, run, p1 - p0, c[s]); break;
				}
			}
			p0 = q0;
			p1 = q1;
			run = 1;
		}
	}
	return 1;
}
#endif

/* a link laid out as a block (a card, a menu's button: display block,
   inline-block, flex...): its border box, where a click anywhere is one
   on the link, as in a browser, not only on its words and pictures; an
   item not drawn (rgb's AA 0) */
static long link_area(L *l, const box *b, int32_t x, int32_t y, int32_t w, int32_t h)
{
	dl_item *d;
	if (w <= 0 || h <= 0 || (d = dl_add(l)) == NULL)
		return -1;
	d->type = DL_FILL;
	d->x = x;
	d->y = y;
	d->w = w;
	d->h = h;
	d->link = b->link;
#ifndef EW_ST
	d->node = b->n;
#endif
	return (long) (d - l->p->items);
}

/* where a click opens and closes the details det: its summary's box,
   or a part of a line of a summary laid out inline */
static void sum_rect(L *l, dnode *det, int32_t x, int32_t y, int32_t w, int32_t h)
{
	dl_item *d;
	if (w <= 0 || h <= 0 || (d = dl_add(l)) == NULL)
		return;
	d->type = DL_SUM;
	d->x = x;
	d->y = y;
	d->w = w;
	d->h = h;
	d->rgb = 0;		/* (not drawn) */
	d->det = det;
}

/* a details' summary's box (not one a click goes through, pointer-events:
   none, nor a hidden one) */
static void sum_item(L *l, const box *b, int32_t x, int32_t y, int32_t w, int32_t h)
{
	if (!no_hit(b->st) && kw(b->st, EP_VISIBILITY) != KW_HIDDEN)
		sum_rect(l, BX(b)->img, x, y, w, h);
}

static void text(L *l, int32_t x, int32_t base, ITEM *it, const char *s, uint32_t n, int32_t w)
{
	dl_item *d = dl_add(l);
	if (d == NULL)
		return;
	d->type = DL_TEXT;
	d->x = x;
	d->y = base - it->font->ascent;
	d->w = w;
	d->h = it->font->ascent + it->font->descent;
	d->base = it->font->ascent;
	d->rgb = it->color;		/* (alpha 0: kept for its link and clicks, not drawn) */
	d->flags = it->flags;
	if (l->line0) {
		d->flags |= DLF_LINE0;
		l->line0 = 0;
	}
	d->link = it->link;
	d->ctl = it->ctl;
	d->font = it->font;
	d->text = s;
	d->len = n;
#ifndef EW_ST
	d->node = it->node;
#endif
}

/* a link: its href, and after its NUL its download attribute (1 and the
   value, else 0: page_link_download), then its target ("" none) */
static uint16_t add_link(L *l, const char *href, const char *download, const char *target)
{
	page *p = l->p;
	size_t hn = strlen(href), dn = download != NULL ? strlen(download) : 0;
	size_t tn = target != NULL ? strlen(target) : 0;
	char *s;
	if (p->nlinks == p->linkcap) {
		int cap = p->linkcap ? p->linkcap * 2 : 64;
		char **n = realloc(p->links, cap * sizeof *n);
		if (n == NULL)
			return 0;
		p->links = n;
		p->linkcap = cap;
		if (p->lfr != NULL) {
			uint16_t *f = realloc(p->lfr, cap * sizeof *f);
			if (f == NULL)
				return 0;
			p->lfr = f;
		}
	}
	if (p->nlinks >= 65534)
		return 0;
	s = amalloc(l->a, hn + dn + tn + 4);
	if (s == NULL)
		return 0;
	memcpy(s, href, hn);
	s[hn] = 0;
	s[hn + 1] = download != NULL;
	memcpy(s + hn + 2, download != NULL ? download : "", dn + 1);
	memcpy(s + hn + dn + 3, target != NULL ? target : "", tn + 1);
	p->links[p->nlinks] = s;
	if (p->lfr != NULL)
		p->lfr[p->nlinks] = 0;
	return (uint16_t) (++p->nlinks);
}

/* an <a>'s href, download and target attributes, found in one pass (a
   look for each went through its attributes again) */
/* bytes that never run (cond is never true), n of them: a function made
   the size that keeps the code after it at the last release's places
   modulo 256, so that the speed pairs time a change, not where it moved
   the code (the Makefile sets each for EWEB.PRG; "0" elsewhere) */
#if defined EW_TOS && !defined EW_ST
#define NEVER_PAD(cond, n) do { if (__builtin_expect(cond, 0)) __asm__ __volatile__(".skip " n); } while (0)
#else
#define NEVER_PAD(cond, n) do { } while (0)
#endif
#ifndef PAD_IMAGE_ITEM
#define PAD_IMAGE_ITEM "0"
#endif
#ifndef PAD_FIT_LIST
#define PAD_FIT_LIST "0"
#endif
#ifndef PAD_CTL_AT
#define PAD_CTL_AT "0"
#endif
#ifndef PAD_MAP_ITEMS
#define PAD_MAP_ITEMS "0"
#endif
#ifndef PAD_MAP_NAMED
#define PAD_MAP_NAMED "0"
#endif
#ifndef PAD_AREA_COORDS
#define PAD_AREA_COORDS "0"
#endif
#ifndef PAD_BUILD_EL
#define PAD_BUILD_EL "0"
#endif
#ifndef PAD_LINK_ATTRS
#define PAD_LINK_ATTRS "0"
#endif
#ifndef PAD_NAMED
#define PAD_NAMED "0"
#endif

static const char *link_attrs(const dnode *n, const char **download, const char **target)
{
	const char *href = NULL;
	uint16_t i;
	NEVER_PAD(n == (const dnode *) 1, PAD_LINK_ATTRS);
	*download = *target = NULL;
	for (i = 0; i < n->nattr; i++) {
		size_t al;
		const char *an = ec_atom_text(n->attrs[i].name, &al);
		if (al == 4 && href == NULL && memcmp(an, "href", 4) == 0)
			href = n->attrs[i].val;
		else if (al == 8 && *download == NULL && memcmp(an, "download", 8) == 0)
			*download = n->attrs[i].val;
		else if (al == 6 && *target == NULL && memcmp(an, "target", 6) == 0)
			*target = n->attrs[i].val;
	}
	return href;
}

static uint16_t add_ctl(L *l, fctl *c)
{
	page *p = l->p;
	if (p->nctls == p->ctlcap) {
		int cap = p->ctlcap ? p->ctlcap * 2 : 16;
		fctl **n = realloc(p->ctls, cap * sizeof *n);
		if (n == NULL)
			return 0;
		p->ctls = n;
		p->ctlcap = cap;
	}
	if (p->nctls >= 65534)
		return 0;
	p->ctls[p->nctls] = c;
	return (uint16_t) (++p->nctls);
}

/* ---------------------------------------------------------------- building */

/* doc_poll asked at each box made, measured or laid out (16 boxes left
   4.6 s between turns on an 8 MHz ST in the news page's grids and
   flexboxes, 27 Oct 2026; 4 left the stock Falcon's turns 145 ms apart,
   31 Oct; it is a clock read, the turn itself every br_poll_ms):
   stopped, the layout fails as when out of memory */
static int stopped(L *l)
{
	l->polls++;
	if (doc_poll != NULL && !doc_poll(DOC_POLL_LAYOUT))
		l->fail = 1;
	return l->fail;
}

/* b's own (struct bxt), made the first time one of its fields is set (in
   the boxes' arena, given back with them); out of memory, a place to
   write that nothing reads, and the layout fails */
static inline __attribute__((always_inline)) struct bxt *bxw(L *l, box *b)
{
	static struct bxt lost;
	if (b->x == NULL) {
		struct bxt *x = amalloc(&l->ba, sizeof *x);
		if (x == NULL) {
			l->fail = 1;
			return &lost;
		}
		*x = bxt0;
		b->x = x;
	}
	return b->x;
}

static box *new_box(L *l, int kind, dnode *n, const ec_style *st, box *parent)
{
	box *b;
	if (stopped(l))
		return NULL;
	b = amalloc(&l->ba, sizeof *b);
	if (b == NULL) {
		l->fail = 1;
		return NULL;
	}
	memset(b, 0, sizeof *b);
	b->kind = (uint8_t) kind;
	b->n = n;
	b->st = st;
	if (parent != NULL) {
		b->parent = parent;
		b->link = parent->link;
		b->ctl = parent->ctl;	/* (a button's content: the button's) */
		if (parent->last != NULL)
			parent->last->next = b;
		else
			parent->first = b;
		parent->last = b;
	}
	return b;
}

static int block_level(int d)
{
	switch (d) {
	case KW_BLOCK: case KW_LIST_ITEM: case KW_TABLE: case KW_TABLE_ROW_GROUP:
	case KW_TABLE_HEADER_GROUP: case KW_TABLE_FOOTER_GROUP: case KW_TABLE_ROW:
	case KW_TABLE_CELL: case KW_TABLE_CAPTION: case KW_FLEX: case KW_GRID:
	case KW_FLOW_ROOT: case KW_RUN_IN:
		return 1;
	default:
		return 0;
	}
}

/* icon fonts: a web font of pictures at private-use code points (Bootstrap
   3's Glyphicons, Font Awesome), which EWeb doesn't fetch (DESIGN.md: no
   web fonts). Font Awesome's are EWEB.FNT's own (4.7's, its last block:
   phpBB's buttons and menus, the owner's Atari-Forum, 12 Dec 2026; not in
   the ST edition); Glyphicons' commonest are drawn as the characters
   EWEB.FNT has for them; the others are left out, not drawn as '?' */
enum { ICON_NONE, ICON_GLYPH, ICON_FA };
typedef struct {
	uint16_t pua, cp;
} ICONMAP;
static const ICONMAP glyph_icons[] = {	/* (sorted) */
	{ 0xe005, 0x2665 }, { 0xe006, 0x2605 }, { 0xe007, 0x2606 }, { 0xe013, 0x2713 }, { 0xe014, 0x2715 },
	{ 0xe021, 0x2302 }, { 0xe072, 0x25b6 }, { 0xe079, 0x2039 }, { 0xe080, 0x203a }, { 0xe081, '+' },
	{ 0xe082, 0x2212 }, { 0xe083, 0x2715 }, { 0xe084, 0x2713 }, { 0xe086, 0x2139 }, { 0xe089, 0x2713 },
	{ 0xe091, 0x2190 }, { 0xe092, 0x2192 }, { 0xe093, 0x2191 }, { 0xe094, 0x2193 }, { 0xe101, '!' },
	{ 0xe107, 0x26a0 }, { 0xe113, 0x25b4 }, { 0xe114, 0x25be }, { 0xe236, 0x2630 }, { 0xe250, 0x25b6 },
	{ 0xe251, 0x25c0 }, { 0xe252, 0x25bc }, { 0xe253, 0x25b2 }, { 0xe257, 0x25c0 }, { 0xe258, 0x25b6 },
	{ 0xe259, 0x25bc }, { 0xe260, 0x25b2 }
};
static const ICONMAP fa_icons[] = {	/* (sorted) */
	{ 0xf004, 0x2665 }, { 0xf005, 0x2605 }, { 0xf006, 0x2606 }, { 0xf009, 0x25a0 }, { 0xf00b, 0x2261 },
	{ 0xf00c, 0x2713 }, { 0xf00d, 0x2715 }, { 0xf015, 0x2302 }, { 0xf039, 0x2261 }, { 0xf053, 0x2039 },
	{ 0xf054, 0x203a }, { 0xf055, '+' }, { 0xf056, 0x2212 }, { 0xf057, 0x2715 }, { 0xf058, 0x2713 },
	{ 0xf05a, 0x2139 }, { 0xf060, 0x2190 }, { 0xf061, 0x2192 }, { 0xf062, 0x2191 }, { 0xf063, 0x2193 },
	{ 0xf067, '+' }, { 0xf068, 0x2212 }, { 0xf071, 0x26a0 }, { 0xf077, 0x25b4 }, { 0xf078, 0x25be },
	{ 0xf095, 0x260e }, { 0xf0c9, 0x2630 }, { 0xf0d7, 0x25bc }, { 0xf0d8, 0x25b2 }, { 0xf0d9, 0x25c0 },
	{ 0xf0da, 0x25b6 }, { 0xf0e0, 0x2709 }, { 0xf104, 0x2039 }, { 0xf105, 0x203a }, { 0xf106, 0x25b4 },
	{ 0xf107, 0x25be }, { 0xf10c, 0x25cb }, { 0xf111, 0x25cf }, { 0xf112, 0x21a9 }, { 0xf128, '?' },
	{ 0xf129, 0x2139 }, { 0xf12a, '!' }
};

static int icon_kind(const ec_family *f)
{
	if (f != NULL && f->n > 0) {
		const char *nm = f->name[0]->s;
		size_t n = f->name[0]->len;
		if (contains_ci(nm, n, "glyphicons"))
			return ICON_GLYPH;
		if (contains_ci(nm, n, "awesome"))
			return ICON_FA;
	}
	return ICON_NONE;
}

/* s with its private-use characters (U+E000 to U+F8FF) as the icon
   font's table has them, or left out; s itself when it has none */
static const char *icon_text(L *l, const char *s, uint32_t *n, int kind)
{
	const ICONMAP *map = kind == ICON_GLYPH ? glyph_icons : fa_icons;
	int nmap = kind == ICON_GLYPH ? (int) (sizeof glyph_icons / sizeof glyph_icons[0]) :
					 (int) (sizeof fa_icons / sizeof fa_icons[0]);
	char *o, *out;
	uint32_t i;
	for (i = 0; i < *n && (uint8_t) s[i] != 0xee && (uint8_t) s[i] != 0xef; i++)
		;
	if (i == *n || (out = astrdup(l->a, s, *n)) == NULL)
		return s;	/* (written over in place: never longer) */
	o = out + i;
	while (i < *n) {
		uint8_t c = (uint8_t) s[i];
		uint32_t cp;
		if ((c == 0xee || c == 0xef) && i + 2 < *n &&
		    ((cp = (uint32_t) (c & 0x0f) << 12 | (uint32_t) (s[i + 1] & 0x3f) << 6 | (s[i + 2] & 0x3f)) <= 0xf8ff)) {
			int lo = 0, hi = nmap - 1;
#ifndef EW_ST
			if (kind == ICON_FA && font_has(cp)) {	/* (its own picture) */
				*o++ = s[i];
				*o++ = s[i + 1];
				*o++ = s[i + 2];
				i += 3;
				continue;
			}
#endif
			i += 3;
			while (lo <= hi) {
				int m = (lo + hi) / 2;
				if (map[m].pua == cp) {
					uint32_t u = map[m].cp;
					if (u < 0x80) {
						*o++ = (char) u;
					} else {	/* (all of them below U+2800: three bytes or two) */
						if (u >= 0x800) {
							*o++ = (char) (0xe0 | u >> 12);
							*o++ = (char) (0x80 | (u >> 6 & 0x3f));
						} else {
							*o++ = (char) (0xc0 | u >> 6);
						}
						*o++ = (char) (0x80 | (u & 0x3f));
					}
					break;
				}
				if (map[m].pua < cp)
					lo = m + 1;
				else
					hi = m - 1;
			}
			continue;
		}
		*o++ = (char) c;
		i++;
	}
	*o = 0;
	*n = (uint32_t) (o - out);
	return out;
}

static box *add_text_box(L *l, box *parent, const ec_style *st, const char *s, uint32_t n)
{
	box *t;
	const ec_family *f = EC_K(st, EP_FONT_FAMILY) == EK_PTR ? EC_V(st, EP_FONT_FAMILY).p : NULL;
	/* text of font-size 0 takes no room and shows nothing (font_px's
	   floor is for the smallest size read, not for none: AtariAge's
	   forum list hides "By name," so, its ::after shown instead) */
	if (EC_K(st, EP_FONT_SIZE) == EK_PX && EC_V(st, EP_FONT_SIZE).i <= 0)
		return NULL;
	if (f != NULL) {
		if (f != l->icon_f) {	/* (a family list looked at once in a row) */
			l->icon_f = f;
			l->icon_k = (uint8_t) icon_kind(f);
		}
		if (l->icon_k != ICON_NONE && (s = icon_text(l, s, &n, l->icon_k)) != NULL && n == 0)
			return NULL;
	}
	t = new_box(l, BX_TEXT, NULL, st, parent);
	if (t != NULL) {
		t->text = s;
		t->len = n;
	}
	return t;
}

static void atom(L *l, box *parent, dnode *n, const ec_style *st, int kind, const char *label, int32_t w, int32_t h)
{
	box *b = new_box(l, BX_ATOM, n, st, parent);
	if (b == NULL)
		return;
	b->atom = (uint8_t) kind;
	b->text = label ? label : "";
	b->len = (uint32_t) strlen(b->text);
	bxw(l, b)->aw = w;
	bxw(l, b)->ah = h;
}

static int32_t char_w(L *l, const ec_style *st)
{
	return font_advance(font_of(l, st), '0');
}

/* a control the page styles (EWeb's sheet gives controls none of
   these: ua.c): 2 given a ground or a border, so that its own look
   goes (as in browsers: CSS UI 4, 7.1), 1 only padding or a size of
   its own, 0 neither. A box or a button to tick keeps its own look */
/* the UA sheet's ground for a control (src/doc/ua.c): EWeb's own ground
   where it draws one; a page's colour, transparent among them, is the
   page's */
#define UA_CTL_BG 0xfee0e0e0u

static int styled_ctl(const ec_style *st, const fctl *c)
{
	uint32_t bg = color(st, EP_BACKGROUND_COLOR);
	if (c->kind == FC_CHECKBOX || c->kind == FC_RADIO || c->kind == FC_IMAGE)
		return 0;
	if (((bg >> 24) != 0 && bg != UA_CTL_BG) || EC_K(st, EP_BACKGROUND_IMAGE) == EK_IMAGE ||
	    EC_K(st, EP_BACKGROUND_IMAGE) == EK_PTR)
		return 2;
	if (kw(st, EP_BORDER_TOP_STYLE) > KW_HIDDEN || kw(st, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN ||
	    kw(st, EP_BORDER_BOTTOM_STYLE) > KW_HIDDEN || kw(st, EP_BORDER_LEFT_STYLE) > KW_HIDDEN)
		return 3;
	if (bg == 0 && c->kind != FC_SELECT)
		return 1;	/* made transparent by the page: its frame, no ground */
	return EC_K(st, EP_PADDING_TOP) != EK_PX || EC_V(st, EP_PADDING_TOP).i != 0 ||
	       EC_K(st, EP_PADDING_LEFT) != EK_PX || EC_V(st, EP_PADDING_LEFT).i != 0 ||
	       EC_K(st, EP_WIDTH) != EK_KW || EC_K(st, EP_HEIGHT) != EK_KW;
}

/* a form control: an atom of its size, drawn from its state (form.h),
   so that typing in it draws it again without laying the page out; a
   floated one (and an image button as a block) in a block of its own
   round it, as an <img>. One the page styles: in a block of its own
   with the control's style, which draws its ground, border and padding
   and takes its size and its display (an inline-block on its line, or a
   block), the control drawn in its content box (box.frame) */
static void build(L *l, box *parent, dnode *n);

static void pseudo(L *l, box *parent, dnode *n, const ec_style *ps);

/* 1: a ::before or ::after style that makes a box */
static int pseudo_shown(const ec_style *ps)
{
	return ps != NULL && EC_K(ps, EP_CONTENT) == EK_PTR && kw(ps, EP_DISPLAY) != KW_NONE;
}

/* 1: n has an element among its children (not text alone) */
static int has_elements(const dnode *n)
{
	const dnode *k;
	for (k = n->first; k != NULL; k = k->next)
		if (k->type == DN_ELEMENT)
			return 1;
	return 0;
}

static void control(L *l, box *parent, dnode *n, const ec_style *st)
{
	fctl *c = n->ctl;
	ew_font *f = font_of(l, st);
	char lab[256];
	int32_t w, h = AUTO;
	box *b;

	int styled;

	if (c == NULL || c->kind == FC_HIDDEN)
		return;
	styled = styled_ctl(st, c);
	if (styled) {
		int d = kw(st, EP_DISPLAY), ib = !block_level(d) && kw(st, EP_FLOAT) == KW_NONE &&
						 kw(st, EP_POSITION) != KW_ABSOLUTE && kw(st, EP_POSITION) != KW_FIXED;
		box *w0 = new_box(l, BX_BLOCK, n, st, parent);
		if (w0 == NULL)
			return;
		w0->ib = (uint8_t) ib;
		parent = w0;
	} else if (kw(st, EP_FLOAT) != KW_NONE && block_level(kw(st, EP_DISPLAY))) {
		parent = new_box(l, BX_BLOCK, n, st, parent);
		if (parent == NULL)
			return;
	}
	if (styled && n->tag == T_BUTTON &&
	    (has_elements(n) || pseudo_shown(st->before) || pseudo_shown(st->after) ||
	     (kw(st, EP_TEXT_ALIGN) != KW_CENTER && kw(st, EP_TEXT_ALIGN) != KW_WEBKIT_CENTER))) {
		/* a <button> the page styles with elements in it (Bootstrap's
		   three bars, a <b> in it), with a ::before or an ::after, or
		   its words not centred (webdriveruniversity.com's accordion:
		   the title on the left, a '+' floated right): its own content
		   in its box, as browsers lay it out (HTML 15.5.3); anywhere in
		   it is the button, the items under it carrying its control
		   (new_box) */
		parent->ctl = add_ctl(l, c);
		pseudo(l, parent, n, st->before);
		build(l, parent, n);
		pseudo(l, parent, n, st->after);
		return;
	}
	switch (c->kind) {
	case FC_TEXT:
	case FC_PASSWORD: {
		int size = dn_attr(n, "size") ? atoi(dn_attr(n, "size")) : 20;
		if (size < 1 || size > 200)
			size = 20;
		w = size * char_w(l, st) + 6;
		break;
	}
	case FC_FILE:
		/* as wide as a field of 20, whatever file is chosen (its name
		   cut at the end), so that choosing one moves nothing */
		w = 20 * char_w(l, st) + 6;
		break;
	case FC_TEXTAREA: {
		int cols = dn_attr(n, "cols") ? atoi(dn_attr(n, "cols")) : 20;
		int rows = dn_attr(n, "rows") ? atoi(dn_attr(n, "rows")) : 2;
		if (cols < 1 || cols > 200)
			cols = 20;
		if (rows < 1 || rows > 50)
			rows = 2;
		w = cols * char_w(l, st) + 6;
		h = rows * line_height(l, st, f) + 6;
		break;
	}
	case FC_CHECKBOX:
	case FC_RADIO:
		/* 13 CSS px whatever the font's size, as browsers draw them
		   (webdriveruniversity.com's checkboxes in a label of 18px
		   were a line high and more): the font's height for 13 of its
		   CSS px, square, never under 7 device px */
		{
			int32_t css = EC_K(st, EP_FONT_SIZE) == EK_PX ? EC_V(st, EP_FONT_SIZE).i >> 10 : 16;
			w = (f->ascent + f->descent) * 13 / (css < 8 ? 8 : css) + 2;
			if (w < 7)
				w = 7;
			h = w;
		}
		break;
	case FC_SELECT: {
		/* as wide as its widest option, so that choosing one moves nothing */
		int i;
		w = 0;
		for (i = 0; i < c->nopt; i++) {
			int32_t ow;
			form_option_text(c->opt[i], lab, sizeof lab);
			ow = (int32_t) font_width(f, lab, (uint32_t) strlen(lab));
			if (ow > w)
				w = ow;
		}
		w += (int32_t) font_width(f, " \xe2\x96\xbc", 4) + 8;
		break;
	}
	case FC_IMAGE: {
		const char *src = dn_attr(n, "src");
		int32_t iw = 0, ih = 0;
		int ratio;
		void *im = NULL;
		if (src != NULL && *src && l->p->opt.image != NULL)
			im = l->p->opt.image(l->p->opt.ud, src, 0, &iw, &ih);
		ratio = iw < 0 && ih < 0;
		if (ratio)
			iw = -iw, ih = -ih;
		if (im != NULL) {
			if (parent->n == n) {
				parent->repl = 1;	/* the picture is the block */
			} else if (block_level(kw(st, EP_DISPLAY))) {
				parent = new_box(l, BX_BLOCK, n, st, parent);
				if (parent == NULL)
					return;
				parent->repl = 1;
			}
			form_label(c, lab, sizeof lab);
			atom(l, parent, n, st, AT_IMAGE, astrdup(l->a, lab, strlen(lab)), AUTO, AUTO);
			if (parent->last != NULL && parent->last->n == n) {
				bxw(l, parent->last)->img = im;
				bxw(l, parent->last)->iw = iw;
				bxw(l, parent->last)->ih = ih;
				parent->last->ratio = (uint8_t) ratio;
				parent->last->ctl = add_ctl(l, c);
			}
			return;
		}
		/* no picture: a button with its alt text */
		form_label(c, lab, sizeof lab);
		w = (int32_t) font_width(f, lab, (uint32_t) strlen(lab)) + 12;
		break;
	}
	default:
		form_label(c, lab, sizeof lab);
		/* (a styled one has the page's padding in place of its own) */
		w = (int32_t) font_width(f, lab, (uint32_t) strlen(lab)) + (styled ? 2 : 12);
		if (w < 16)
			w = 16;
	}
	if (styled && h == AUTO)
		h = f->ascent + f->descent + 2;
	atom(l, parent, n, st, AT_CONTROL, "", w, h);
	b = parent->last;
	if (b != NULL && b->n == n) {
		b->ctl = add_ctl(l, c);
		b->frame = (uint8_t) styled;
	}
}


/* ---------------------------------------------------------------- which picture */

/* a srcset's candidate: its address, and its density (x 1024) or width */
typedef struct {
	const char *u;
	uint32_t n;
	int32_t x, w;
} CAND;

#define MAXCAND 16

static int is_ws(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

/* a srcset's candidates, after the HTML Standard's parsing of one */
static int srcset(const char *s, CAND *c, int max)
{
	int n = 0;
	while (*s && n < max) {
		const char *u, *ue, *d, *de;
		int bad = 0, depth = 0, hasx = 0, hasw = 0;
		int32_t x = 0, w = 0;
		while (is_ws(*s) || *s == ',')
			s++;
		if (*s == 0)
			break;
		u = s;
		while (*s && !is_ws(*s))
			s++;
		ue = s;
		if (ue[-1] == ',') {
			/* no descriptors */
			while (ue > u && ue[-1] == ',')
				ue--;
			d = de = s;
		} else {
			d = s;
			while (*s && !(*s == ',' && depth == 0)) {
				if (*s == '(')
					depth++;
				else if (*s == ')' && depth > 0)
					depth--;
				s++;
			}
			de = s;
		}
		/* the descriptors: Nx, Nw (Nh: not used) */
		while (d < de) {
			const char *t;
			while (d < de && is_ws(*d))
				d++;
			t = d;
			while (d < de && !is_ws(*d))
				d++;
			if (d == t)
				break;
			if (d[-1] == 'w' && !hasw && !hasx) {
				const char *q = t;
				w = 0;
				while (q < d - 1 && *q >= '0' && *q <= '9')
					w = w * 10 + (*q++ - '0');
				bad |= q != d - 1 || w <= 0 || w > 100000;
				hasw = 1;
			} else if (d[-1] == 'x' && !hasw && !hasx) {
				const char *q = t;
				int32_t ip = 0, fr = 0, sc = 1;
				while (q < d - 1 && *q >= '0' && *q <= '9')
					ip = ip * 10 + (*q++ - '0');
				if (q < d - 1 && *q == '.')
					for (q++; q < d - 1 && *q >= '0' && *q <= '9'; q++)
						if (sc < 10000) {
							fr = fr * 10 + (*q - '0');
							sc *= 10;
						}
				x = ip * 1024 + fr * 1024 / sc;
				bad |= q != d - 1 || x <= 0 || ip > 100;
				hasx = 1;
			} else if (d[-1] != 'h') {
				bad = 1;
			}
		}
		if (!bad && ue > u) {
			c[n].u = u;
			c[n].n = (uint32_t) (ue - u);
			c[n].x = hasx ? x : 0;
			c[n].w = hasw ? w : 0;
			n++;
		}
		if (*s == ',')
			s++;
	}
	return n;
}

/* from a srcset (and an img's src as 1x when it may be one), the
   candidate nearest the screen's density at or above it (the least to
   fetch that still looks sharp), else the densest; its address and its
   density (x 1024), 0 when there is none */
static const char *choose(L *l, const char *set, const char *sizes, const char *src, int32_t *dens)
{
	CAND c[MAXCAND + 1];
	int n = srcset(set, c, MAXCAND), i, best = -1, anyw = 0, one = 0, real = 0;
	int32_t slot = -1, want = l->zoom, bd = 0;
	for (i = 0; i < n; i++) {
		anyw |= c[i].w > 0;
		one |= c[i].w == 0 && (c[i].x == 0 || c[i].x == 1024);
		real |= !is_data(c[i].u);
	}
	if (src != NULL && *src != 0 && !anyw && !one) {
		c[n].u = src;
		c[n].n = (uint32_t) strlen(src);
		c[n].x = 1024;
		c[n].w = 0;
		real |= !is_data(src);
		n++;
	}
	if (anyw) {
		if (sizes != NULL && *sizes != 0)
			slot = ec_sizes(l->p->d->css, sizes, strlen(sizes));
		if (slot <= 0)
			slot = (int32_t) ((int64_t) l->p->width * 1024 / l->zoom);	/* 100vw */
		if (slot <= 0)
			slot = 1;
	}
	for (i = 0; i < n; i++) {
		int32_t d = c[i].w > 0 ? (int32_t) ((int64_t) c[i].w * 1024 / slot) : c[i].x ? c[i].x : 1024;
		if (real && is_data(c[i].u))
			continue;		/* a placeholder */
		if (best < 0 || (bd < want ? d > bd : d >= want && d < bd)) {
			best = i;
			bd = d;
		}
	}
	if (best < 0)
		return NULL;
	*dens = bd > 0 ? bd : 1024;
	return astrdup(l->a, c[best].u, c[best].n);
}

/* a <source>'s type: one EWeb reads (JPEG, PNG, GIF), or none given */
static int img_type_ok(const char *t)
{
	static const char *const ok[] = { "image/jpeg", "image/jpg", "image/pjpeg", "image/png", "image/gif" };
	size_t i, n;
	if (t == NULL)
		return 1;
	while (is_ws(*t))
		t++;
	for (n = 0; t[n] && !is_ws(t[n]) && t[n] != ';'; n++)
		;
	if (n == 0)
		return 1;
	for (i = 0; i < sizeof ok / sizeof ok[0]; i++)
		if (strlen(ok[i]) == n && contains_ci(t, n, ok[i]))
			return 1;
	return 0;
}

/* the picture an <img> shows: a <picture>'s first <source> whose type
   EWeb reads and whose media holds, else its own srcset with its src,
   else where a page that loads its pictures as they are scrolled to
   keeps the real one (data-srcset, data-src and the like) when src is
   missing or only a placeholder; and its density (x 1024: a picture
   chosen for 2x is shown at half its size) */
static const char *img_src(L *l, dnode *n, int32_t *dens)
{
	static const char *const lazy[] = { "data-src", "data-lazy-src", "data-original" };
	const char *s = dn_attr(n, "src"), *set, *r;
	size_t i;
	*dens = 1024;
	if (n->parent != NULL && n->parent->tag == T_PICTURE && n->parent->ns == DN_NS_HTML) {
		dnode *k;
		for (k = n->parent->first; k != NULL && k != n; k = k->next) {
			const char *m;
			if (k->type != DN_ELEMENT || k->tag != T_SOURCE)
				continue;
			m = dn_attr(k, "media");
			if (!img_type_ok(dn_attr(k, "type")) || (m != NULL && *m != 0 &&
								 !ec_media_ok(l->p->d->css, m, strlen(m))))
				continue;
			set = dn_attr(k, "srcset");
			if (set == NULL || *set == 0 || (is_data(set) && dn_attr(k, "data-srcset") != NULL))
				set = dn_attr(k, "data-srcset");
			if (set != NULL && (r = choose(l, set, dn_attr(k, "sizes"), NULL, dens)) != NULL)
				return r;
		}
	}
	set = dn_attr(n, "srcset");
	if (set != NULL && *set != 0 && (r = choose(l, set, dn_attr(n, "sizes"),
						 s != NULL && !is_data(s) ? s : NULL, dens)) != NULL && !is_data(r))
		return r;
	*dens = 1024;
	if (s != NULL && *s != 0 && !is_data(s))
		return s;
	set = dn_attr(n, "data-srcset");
	if (set != NULL && *set != 0 && (r = choose(l, set, dn_attr(n, "data-sizes") ? dn_attr(n, "data-sizes") :
						 dn_attr(n, "sizes"), NULL, dens)) != NULL && !is_data(r))
		return r;
	*dens = 1024;
	for (i = 0; i < sizeof lazy / sizeof lazy[0]; i++) {
		const char *v = dn_attr(n, lazy[i]);
		if (v != NULL && *v != 0 && !is_data(v))
			return v;
	}
	return s != NULL && *s != 0 ? s : NULL;
}

static void pseudo(L *l, box *parent, dnode *n, const ec_style *ps)
{
	const ec_content *ct;
	char buf[256];
	size_t o = 0;
	int i;

	if (ps == NULL || EC_K(ps, EP_CONTENT) != EK_PTR || kw(ps, EP_DISPLAY) == KW_NONE)
		return;
	ct = EC_V(ps, EP_CONTENT).p;
	for (i = 0; i < ct->n; i++) {
		const char *s = NULL;
		if (ct->item[i].type == EC_CONTENT_STRING && ct->item[i].s != NULL)
			s = ct->item[i].s->s;
		else if (ct->item[i].type == EC_CONTENT_ATTR && ct->item[i].s != NULL)
			s = dn_attr(n, ct->item[i].s->s);
		else if (ct->item[i].type == EC_CONTENT_QUOTE)
			s = ct->item[i].kw == KW_OPEN_QUOTE ? "\xe2\x80\x9c" :
			    ct->item[i].kw == KW_CLOSE_QUOTE ? "\xe2\x80\x9d" : NULL;
		if (s != NULL) {
			size_t k = strlen(s);
			if (o + k >= sizeof buf)
				k = sizeof buf - 1 - o;
			memcpy(buf + o, s, k);
			o += k;
		}
	}
	{
		/* as build_element makes an element's box: an inline-block an
		   atom in its line; with no content, a box only where it has a
		   size of its own (a dot, a bar: a block, an inline-block, a
		   flex or grid item, a float, one positioned) */
		int d = kw(ps, EP_DISPLAY), pos = kw(ps, EP_POSITION), fl = kw(ps, EP_FLOAT) != KW_NONE;
		int out = pos == KW_ABSOLUTE || pos == KW_FIXED;
		int ib = (d == KW_INLINE_BLOCK || d == KW_INLINE_FLEX || d == KW_INLINE_GRID || d == KW_INLINE_TABLE) &&
			 !fl && !out;
		int blk = block_level(d) || ib || parent->flex || parent->grid;
		box *b;
		if (o == 0 && !blk && !fl && !out)
			return;
		b = new_box(l, blk || fl || out ? BX_BLOCK : BX_INLINE, NULL, ps, parent);
		if (b == NULL)
			return;
		b->ib = (uint8_t) ib;
		if (o > 0)
			add_text_box(l, b, ps, astrdup(l->a, buf, o), (uint32_t) o);
	}
}

static void build_element(L *l, box *parent, dnode *c)
{
	CODE_PAD((uintptr_t) c == 1, CP_LAYOUT_BUILD_ELEMENT);
	const ec_style *st = c->e.style;
	int d;
	box *b;
	NEVER_PAD(parent == (box *) 1, PAD_BUILD_EL);

	if (st == NULL)
		return;
	d = kw(st, EP_DISPLAY);
	if (d == KW_NONE || d == KW_TABLE_COLUMN || d == KW_TABLE_COLUMN_GROUP)
		return;
	if (c->ns != DN_NS_HTML && c->tag != T_SVG) {
		/* MathML and the like: its text, inline */
		build(l, parent, c);
		return;
	}
	if (c->tag == T_SVG && c->ns == DN_NS_SVG) {
		/* an inline SVG: a picture made of it, laid out as an <img> */
		int32_t iw = 0, ih = 0;
		void *h = l->p->opt.svg != NULL ? l->p->opt.svg(l->p->opt.ud, c, color(st, EP_COLOR) & 0xffffff, &iw, &ih)
						 : NULL;
		box *in = parent;
		int ratio = iw < 0 && ih < 0;	/* a viewBox and no size: its proportions, as an <img>'s */
		if (h == NULL)
			return;
		if (ratio)
			iw = -iw, ih = -ih;
		if (block_level(d)) {
			in = new_box(l, BX_BLOCK, c, st, parent);
			if (in == NULL)
				return;
			in->repl = 1;
			if (parent->link)
				in->link = parent->link;
		}
		atom(l, in, c, st, AT_IMAGE, NULL, AUTO, AUTO);
		if (in->last != NULL && in->last->n == c) {
			bxw(l, in->last)->img = h;
			bxw(l, in->last)->iw = iw;
			bxw(l, in->last)->ih = ih;
			in->last->ratio = (uint8_t) ratio;	/* (google.com's apps icon, 24 px in its button, was 300) */
		}
		return;
	}
	if (c->tag == T_IFRAME) {
		/* an iframe: its document's page in its box (frame_items), laid
		   out as a picture in a block of its own (its border, padding) */
		int id = l->p->opt.frame != NULL ? l->p->opt.frame(l->p->opt.ud, c) : 0;
		box *in;
		if (id <= 0)
			return;
		in = new_box(l, BX_BLOCK, c, st, parent);
		if (in == NULL)
			return;
		in->repl = 1;
		in->ib = (uint8_t) (!block_level(d) && kw(st, EP_FLOAT) == KW_NONE &&
				    kw(st, EP_POSITION) != KW_ABSOLUTE && kw(st, EP_POSITION) != KW_FIXED);
		atom(l, in, c, st, AT_IMAGE, NULL, AUTO, AUTO);
		if (in->last != NULL && in->last->n == c) {
			bxw(l, in->last)->img = (void *) (intptr_t) id;
			in->last->frame = 1;
			bxw(l, in->last)->iw = 300;
			bxw(l, in->last)->ih = 150;
		}
		return;
	}
	switch (c->tag) {
	case T_SVG: case T_CANVAS: case T_VIDEO: case T_AUDIO: case T_IFRAME: case T_OBJECT:
	case T_EMBED: case T_TEMPLATE: case T_SCRIPT: case T_STYLE: case T_WBR:
		return;
	case T_BR:
		new_box(l, BX_BR, c, st, parent);
		return;
	case T_IMG: {
		int32_t iw = 0, ih = 0, dens;
		int ratio;
		const char *alt = dn_attr(c, "alt"), *src = img_src(l, c, &dens);
		void *h = NULL;
		if (src != NULL && l->p->opt.image != NULL)
			h = l->p->opt.image(l->p->opt.ud, src, 0, &iw, &ih);
		ratio = iw < 0 && ih < 0;
		if (ratio)
			iw = -iw, ih = -ih;
		if (h != NULL && dens != 1024 && iw > 0 && ih > 0) {
			/* chosen for another density: its size in CSS px */
			iw = (int32_t) ((int64_t) iw * 1024 / dens);
			ih = (int32_t) ((int64_t) ih * 1024 / dens);
			if (iw < 1)
				iw = 1;
			if (ih < 1)
				ih = 1;
		}
		if (h != NULL) {
			box *in = parent;
			if (block_level(d)) {
				/* floated or display: block: a block of its own round it */
				in = new_box(l, BX_BLOCK, c, st, parent);
				if (in == NULL)
					return;
				in->repl = 1;
				if (parent->link)
					in->link = parent->link;
			}
			atom(l, in, c, st, AT_IMAGE, alt, AUTO, AUTO);
			if (in->last != NULL && in->last->n == c) {
				bxw(l, in->last)->img = h;
				bxw(l, in->last)->iw = iw;
				bxw(l, in->last)->ih = ih;
				in->last->ratio = (uint8_t) ratio;
			}
		} else if (alt != NULL && *alt != 0) {
			atom(l, parent, c, st, AT_LABEL, alt, AUTO, AUTO);
		}
		return;
	}
	case T_INPUT: case T_TEXTAREA: case T_SELECT: case T_BUTTON:
		control(l, parent, c, st);
		return;
	default:
		break;
	}
	if (d == KW_CONTENTS) {
		build(l, parent, c);
		return;
	}
	{
		/* inline-block and its kin, in the flow: a block that is an atom
		   in its line (floated or out of the flow, a block as any) */
		int ib = (d == KW_INLINE_BLOCK || d == KW_INLINE_FLEX || d == KW_INLINE_GRID ||
			  d == KW_INLINE_TABLE) && kw(st, EP_FLOAT) == KW_NONE &&
			 kw(st, EP_POSITION) != KW_ABSOLUTE && kw(st, EP_POSITION) != KW_FIXED;
		b = new_box(l, block_level(d) || ib ? BX_BLOCK : BX_INLINE, c, st, parent);
		if (b == NULL)
			return;
		b->ib = (uint8_t) ib;
		if (ib && parent->link)
			b->link = parent->link;	/* a button in a link: the link's */
	}
	if (c->tag == T_A) {
		const char *dl, *tg, *href = link_attrs(c, &dl, &tg);
		if (href != NULL)
			b->link = add_link(l, href, dl, tg);
	}
	b->list = d == KW_LIST_ITEM ? LB_ITEM : 0;
	if (d == KW_LIST_ITEM && kw(st, EP_LIST_STYLE_POSITION) == KW_INSIDE && kw(st, EP_LIST_STYLE_TYPE) != KW_NONE)
		new_box(l, BX_MARK, NULL, st, b);	/* the marker first, before ::before (CSS Lists 3, 3.1) */
	b->tablerow = d == KW_TABLE_ROW;
	b->table = d == KW_TABLE || d == KW_INLINE_TABLE;
	if (d == KW_TABLE_ROW)
		b->row = 1;
	b->grid = d == KW_GRID || d == KW_INLINE_GRID;
	if (d == KW_FLEX || d == KW_INLINE_FLEX) {
		b->flex = 1;
		/* a row's items measure side by side */
		b->row = kw(st, EP_FLEX_DIRECTION) == KW_ROW || kw(st, EP_FLEX_DIRECTION) == KW_ROW_REVERSE;
		b->wrap = kw(st, EP_FLEX_WRAP) == KW_WRAP || kw(st, EP_FLEX_WRAP) == KW_WRAP_REVERSE;
	}
	pseudo(l, b, c, st->before);
	build(l, b, c);
	pseudo(l, b, c, st->after);
}

/* a details element (the HTML Standard, 15.5.4: its two slots): its
   summary is shown always, the rest only when it is open. Without a
   summary it has one of the layout's own, "Details" after the triangle,
   in its style. The summary's box is where a click opens and closes it
   (LB_SUM). Returns 1 when it is closed; *sum: its summary */
static int details_start(L *l, box *parent, dnode *n, const ec_style *pst, dnode **sum)
{
	int open = dn_attr(n, "open") != NULL;
	*sum = dn_summary(n);
	if (*sum == NULL) {
		box *b = new_box(l, BX_BLOCK, NULL, pst, parent), *m;
		if (b != NULL) {
			b->anon = 1;
			b->list = LB_SUM;
			bxw(l, b)->img = n;
			m = new_box(l, BX_MARK, NULL, pst, b);
			if (m != NULL)
				bxw(l, m)->num = open ? KW_DISCLOSURE_OPEN : KW_DISCLOSURE_CLOSED;
			add_text_box(l, b, pst, "Details", 7);
		}
	}
	return !open;
}

/* a details' summary (det's first summary child) built: its box is where
   a click opens and closes det (LB_SUM). One with display: contents has
   no box, but a click on what is in it is one in it all the same (the
   HTML Standard's activation behaviour): its blocks are marked, and each
   run of its inline boxes goes in an anonymous inline of its own, laid
   out as its parent's run, whose parts on the lines are where a click
   opens and closes det, as an inline summary's are (collect) */
static void build_summary(L *l, box *parent, dnode *sum, dnode *det)
{
	box *before = parent->last, *b, *prev;
	build_element(l, parent, sum);
	b = before != NULL ? before->next : parent->first;
	if (sum->e.style == NULL || kw(sum->e.style, EP_DISPLAY) != KW_CONTENTS) {
		for (; b != NULL; b = b->next)
			if (b->n == sum) {	/* (none when display: none) */
				b->list |= LB_SUM;
				bxw(l, b)->img = det;
				break;
			}
		return;
	}
	for (prev = before; b != NULL; prev = b, b = b->next) {
		box *w, *end, *k;
		if (b->kind == BX_BLOCK) {
			b->list |= LB_SUM;
			bxw(l, b)->img = det;
			continue;
		}
		for (end = b; end->next != NULL && end->next->kind != BX_BLOCK; end = end->next)
			;
		w = amalloc(&l->ba, sizeof *w);
		if (w == NULL) {
			l->fail = 1;
			return;
		}
		memset(w, 0, sizeof *w);
		w->kind = BX_INLINE;
		w->anon = 1;
		w->list = LB_SUM;
		bxw(l, w)->img = det;
		w->st = parent->st;
		w->parent = parent;
		w->link = parent->link;
		if (w->x != NULL) w->x->aw = w->x->ah = AUTO;
		w->first = b;
		w->last = end;
		for (k = b; ; k = k->next) {
			k->parent = w;
			if (k == end)
				break;
		}
		w->next = end->next;
		end->next = NULL;
		if (prev != NULL)
			prev->next = w;
		else
			parent->first = w;
		if (w->next == NULL)
			parent->last = w;
		b = w;
	}
}

static void build(L *l, box *parent, dnode *n)
{
	dnode *c = n->first, *sum = NULL;
	const ec_style *pst = n->type == DN_ELEMENT && n->e.style ? n->e.style : parent->st;
	if (EC_DEEP()) {
		l->p->deep = 1;		/* the stack's floor: no deeper */
		return;
	}
	if (n->tag == T_DETAILS && n->ns == DN_NS_HTML) {
		int closed = details_start(l, parent, n, pst, &sum);
		/* its summary first, whatever comes before it (the summary's
		   slot comes first); closed, nothing else */
		if (sum != NULL)
			build_summary(l, parent, sum, n);
		if (closed)
			return;
	}
	for (; c != NULL && !l->fail; c = c->next) {
		if (c == sum)
			continue;
		if (c->type == DN_TEXT) {
			box *t;
			/* (a text never moved: one in the document's arena, not
			   one grown past DOC_BIG, which doc_text_fit may move) */
			if (c->len > 0 && (t = add_text_box(l, parent, pst, c->text, c->len)) != NULL &&
			    t->text == c->text && c->cap * 2 + 1 < DOC_BIG)
				t->doctext = 1;
		} else if (c->type == DN_ELEMENT) {
			build_element(l, parent, c);
		}
	}
}

/* ---------------------------------------------------------------- fixing up */

static int blank(const char *s, uint32_t n)
{
	uint32_t i;
	for (i = 0; i < n; i++)
		if (!(s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || s[i] == '\f'))
			return 0;
	return 1;
}

static int keeps_space(const ec_style *s)
{
	int w = kw(s, EP_WHITE_SPACE);
	return w == KW_PRE || w == KW_PRE_WRAP || w == KW_BREAK_SPACES;
}

/* (an element's box, or a ::before's or an ::after's: no element, not
   anonymous; webdriveruniversity.com's accordion floats its '+' right
   from an ::after, on the line of the title before it) */
static inline int floated(const box *c)
{
	return c->kind == BX_BLOCK && !c->anon && kw(c->st, EP_FLOAT) != KW_NONE;
}

/* a float among a block's (or an inline's) text: it goes with the line
   it is met on (CSS 2.1, 9.5.1: at that line's top, or below it when it
   doesn't fit there), so the text round it isn't broken into anonymous
   blocks there; but not in a flex or grid container (its children are
   items) nor among a table's parts */
static inline int text_float(const box *b, const box *c)
{
	return !b->row && !b->flex && !b->grid && !b->table && floated(c);
}

static int row_group(const box *g);
static int out_of_flow(const box *c);
static void fixup(L *l, box *b);

/* a table's anonymous parts (CSS 2.1, 17.2.1), where a table or a row
   group has cells of its own (Bootstrap's input group: a table of a
   field floated and a cell beside it, no row; webdriveruniversity.com's
   datepicker had the cell under its field, as a block): each run of
   children that aren't rows, row groups or captions and has a cell in it
   goes in a row of its own, and in that row what isn't a cell in a cell
   of its own (a cell floated or positioned is a block), white space
   between them dropped. A run with no cell but text or blocks goes in
   a row and a cell too (CSS 2.1, 17.2.1: pouet.net's boxes, a
   display: table of a heading and a paragraph, were 1px wide); white
   space alone, or rows in a wrapper, are left as they were */
static int is_cell(const box *c)
{
	return c->kind == BX_BLOCK && !c->anon && c->st != NULL && !c->ib &&
	       kw(c->st, EP_DISPLAY) == KW_TABLE_CELL && kw(c->st, EP_FLOAT) == KW_NONE;
}

static int is_rowish(const box *c)
{
	return c->kind == BX_BLOCK && (c->tablerow || row_group(c) ||
				       (!c->anon && c->st != NULL && kw(c->st, EP_DISPLAY) == KW_TABLE_CAPTION));
}

/* an anonymous block of b's (a row, rows set; else a cell) round the run
   first..end, put in its place after prev */
static box *anon_round(L *l, box *b, box *prev, box *first, box *end, int rows)
{
	box *a = amalloc(&l->ba, sizeof *a), *k, *next = end->next;
	if (a == NULL) {
		l->fail = 1;
		return NULL;
	}
	memset(a, 0, sizeof *a);
	a->kind = BX_BLOCK;
	a->anon = 1;
	a->st = b->st;
	a->parent = b;
	a->link = b->link;
	if (a->x != NULL) a->x->aw = a->x->ah = AUTO;
	a->tablerow = (uint8_t) rows;
	a->row = (uint8_t) rows;
	a->first = first;
	a->last = end;
	for (k = first; ; k = k->next) {
		k->parent = a;
		if (k == end)
			break;
	}
	end->next = NULL;
	a->next = next;
	if (prev)
		prev->next = a;
	else
		b->first = a;
	if (next == NULL)
		b->last = a;
	return a;
}

/* in an anonymous row: what isn't a cell in cells, white space dropped */
static void anon_cells(L *l, box *row)
{
	box *c, *prev = NULL, *next;
	for (c = row->first; c != NULL; c = next) {
		box *end = c, *a;
		int blank_run = 1;
		next = c->next;
		if (is_cell(c) || out_of_flow(c)) {
			prev = c;
			continue;
		}
		for (;;) {
			if (end->kind != BX_TEXT || !blank(end->text, end->len) || keeps_space(end->st))
				blank_run = 0;
			if (end->next == NULL || is_cell(end->next) || out_of_flow(end->next))
				break;
			end = end->next;
		}
		next = end->next;
		if (blank_run) {
			if (prev)
				prev->next = next;
			else
				row->first = next;
			if (next == NULL)
				row->last = prev;
			continue;
		}
		if ((a = anon_round(l, row, prev, c, end, 0)) == NULL)
			return;
		fixup(l, a);	/* (its blocks or its lines) */
		prev = a;
	}
}

static void table_anon(L *l, box *b)
{
	box *c, *prev = NULL, *next;
	for (c = b->first; c != NULL; c = next) {
		box *end = c, *a;
		int cells = 0, content = 0, wrapper = 0;
		next = c->next;
		if (is_rowish(c)) {
			prev = c;
			continue;
		}
		for (;;) {
			cells |= is_cell(end);
			if (!(end->kind == BX_TEXT && blank(end->text, end->len) && !keeps_space(end->st)) &&
			    !out_of_flow(end))
				content = 1;
			if (end->first != NULL && !end->table) {
				/* (a block round rows; a table in the table is
				   content, its rows its own: pouet.net's prod page,
				   a display: table of a <table> and boxes of
				   display: table, was 1px wide, the boxes beside
				   the table narrower, and centred by their width) */
				box *k;
				for (k = end->first; k != NULL; k = k->next)
					if (is_rowish(k))
						wrapper = 1;
			}
			if (end->next == NULL || is_rowish(end->next))
				break;
			end = end->next;
		}
		next = end->next;
		if (!cells && (!content || wrapper)) {
			prev = end;
			continue;
		}
		if ((a = anon_round(l, b, prev, c, end, 1)) == NULL)
			return;
		anon_cells(l, a);
		prev = a;
	}
}

/* a cell, a row or a row group not in a table (CSS 2.1, 17.2.1, its
   third rule): each run of them in a block, with the white space between
   them, goes in an anonymous table of its own, made as a table's parts
   are (AtariAge's forum list: a list item of four cells, an icon, the
   forum, its count and its last post, side by side) */
static int table_part(const box *c)
{
	return is_cell(c) || (c->kind == BX_BLOCK && !c->anon && (c->tablerow || row_group(c)));
}

static void loose_cells(L *l, box *b)
{
	box *c, *prev = NULL;
	for (c = b->first; c != NULL; prev = c, c = c->next) {
		box *end = c, *k, *a;
		if (!table_part(c))
			continue;
		for (k = c->next; k != NULL; k = k->next) {
			if (table_part(k))
				end = k;
			else if (k->kind != BX_TEXT || !blank(k->text, k->len) || keeps_space(k->st))
				break;
		}
		if ((a = anon_round(l, b, prev, c, end, 0)) == NULL)
			return;
		a->table = 1;
		table_anon(l, a);
		if (l->fail)
			return;
		c = a;
	}
}

/* fixup_block's bytes that never run, so that the code after fixup stays
   where it was in 1.22 modulo 256 (the Makefile sets them for the Atari's
   builds, none elsewhere; the speed pairs time the change, not where it
   moved code) */
static void fixup_block(L *l, box *b);

static void fixup(L *l, box *b)
{
	box *c;
	if (EC_DEEP()) {
		l->p->deep = 1;		/* the stack's floor: what is in it left out */
		b->first = b->last = NULL;
		return;
	}

	for (c = b->first; c != NULL; c = c->next) {
		if (c->first != NULL)
			fixup(l, c);
		if (c->kind == BX_INLINE) {
			box *k;
			for (k = c->first; k != NULL; k = k->next)
				if (k->kind == BX_BLOCK && !k->ib && !text_float(c, k))
					c->kind = BX_BLOCK;
			/* an inline with a block in it, a block now: its text in
			   anonymous blocks as any block's (its own fixup was done
			   as an inline's, so its text beside the block was left
			   loose and not laid out: pouet.net's prod names beside
			   their group's block, 20 Nov 2026) */
			if (c->kind == BX_BLOCK) {
				fixup_block(l, c);
				if (l->fail)
					return;
			}
		}
	}
	fixup_block(l, b);
}

/* fixup's part for b itself, its children done: a block's runs of inline
   boxes in anonymous blocks, a table's parts, a flex or grid's items */
static void fixup_block(L *l, box *b)
{
	box *c, *prev, *next;
	int has_block = 0, has_inline = 0, has_float = 0, tf;
	if (b->kind != BX_BLOCK)
		return;
#ifdef LAYOUT_PAD	/* (none where the Makefile sets none: the host's builds) */
	if (b->first == b)	/* (never: bytes that keep the code after fixup at 1.22's places, LAYOUT_PAD) */
		__asm__ __volatile__(".skip " LAYOUT_PAD);
#endif
	if (b->table || row_group(b)) {
		table_anon(l, b);
		if (l->fail)
			return;
	} else if (!b->row && !b->tablerow && !b->flex && !b->grid) {
		loose_cells(l, b);
		if (l->fail)
			return;
	}
	if (b->flex || b->grid) {
		/* a flex or grid container's element children are its items, blocks
		   (its text and pictures go in anonymous items) */
		for (c = b->first; c != NULL; c = c->next) {
			c->ib = 0;	/* (an inline-block item: an item as any) */
			if (c->kind == BX_INLINE && c->n != NULL) {
				c->kind = BX_BLOCK;
				fixup(l, c);
			}
		}
	}
	tf = !b->row && !b->flex && !b->grid && !b->table;	/* text_float's */
	for (c = b->first; c != NULL; c = c->next) {
		if (c->kind == BX_BLOCK && !c->ib) {
			if (tf && floated(c))
				has_float = 1;
			else
				has_block = 1;
		} else if (c->ib) {
			has_inline = 1;
		} else if (c->kind != BX_TEXT || !blank(c->text, c->len) || keeps_space(c->st)) {
			has_inline = 1;
		}
	}
	if (!has_block && (has_inline || !has_float) && !b->row && !b->flex && !b->grid) {
		/* text (the floats in it with their lines), or nothing */
		b->inl = 1;
		return;
	}
	if (!has_inline) {
		/* only blocks: white space between them goes */
		prev = NULL;
		for (c = b->first; c != NULL; c = next) {
			next = c->next;
			if (c->kind == BX_BLOCK && !c->ib) {
				prev = c;
				continue;
			}
			if (prev)
				prev->next = next;
			else
				b->first = next;
			if (b->last == c)
				b->last = prev;
		}
		return;
	}
	/* runs of inline boxes (and the floats among them) go in anonymous
	   blocks */
	prev = NULL;
	for (c = b->first; c != NULL; c = next) {
		box *a, *k, *end;
		next = c->next;
		if (c->kind == BX_BLOCK && !c->ib && !(has_float && floated(c))) {
			prev = c;
			continue;
		}
		end = c;
		while (end->next != NULL && (end->next->kind != BX_BLOCK || end->next->ib ||
					     (has_float && floated(end->next))))
			end = end->next;
		next = end->next;
		/* a run of nothing but collapsible white space (and floats):
		   the white space dropped, the floats left as blocks */
		for (k = c; ; k = k->next) {
			if ((k->kind != BX_BLOCK || k->ib) &&
			    (k->kind != BX_TEXT || !blank(k->text, k->len) || keeps_space(k->st)))
				break;
			if (k == end) {
				k = NULL;
				break;
			}
		}
		if (k == NULL) {
			for (k = c; ; k = k->next) {
				if (k->kind == BX_BLOCK) {
					if (prev)
						prev->next = k;
					else
						b->first = k;
					prev = k;
				}
				if (k == end)
					break;
			}
			if (prev)
				prev->next = next;
			else
				b->first = next;
			if (next == NULL)
				b->last = prev;
			continue;
		}
		a = amalloc(&l->ba, sizeof *a);
		if (a == NULL) {
			l->fail = 1;
			return;
		}
		memset(a, 0, sizeof *a);
		a->kind = BX_BLOCK;
		a->anon = 1;
		a->inl = 1;
		a->st = b->st;
		a->parent = b;
		a->link = b->link;
		if (a->x != NULL) a->x->aw = a->x->ah = AUTO;
		a->first = c;
		a->last = end;
		for (k = c; k != NULL; k = k->next) {
			k->parent = a;
			if (k == end)
				break;
		}
		end->next = NULL;
		a->next = next;
		if (prev)
			prev->next = a;
		else
			b->first = a;
		if (next == NULL)
			b->last = a;
		prev = a;
	}
}

/* ---------------------------------------------------------------- inline items */

/* (a word at a time, for clearing an ITEM in place) */
typedef uint32_t __attribute__((may_alias)) u32a;

/* the items' room doubled: 0 when there is none */
static __attribute__((noinline)) int item_grow(L *l)
{
	long cap = l->itcap ? l->itcap * 2 : IT_FIRST;
	ITEM *n = realloc(l->it, cap * sizeof *n);
	if (n == NULL) {
		l->fail = 1;
		return 0;
	}
	l->it = n;
	l->itcap = cap;
	return 1;
}

/* a new item, cleared (in line, a word at a time, not a call to memset:
   one is made for every word and space, and the call cost five times the
   stores) */
/* the next item, its fields as they were (put_item sets each) */
static inline __attribute__((always_inline)) ITEM *item_raw(L *l)
{
	if (l->nit == l->itcap && !item_grow(l))
		return NULL;
	/* (a turn every 64 words and spaces too: a long text in one box,
	   each word measured, was 0.3 s of a stock Falcon between them;
	   stopped, as when out of memory) */
	if ((l->nit & 63) == 63 && stopped(l))
		return NULL;
	return &l->it[l->nit++];
}

static inline __attribute__((always_inline, optimize("no-tree-loop-distribute-patterns"))) ITEM *item(L *l)
{
	u32a *p;
	unsigned k;
	ITEM *it = item_raw(l);
	if (it == NULL)
		return NULL;
	p = (u32a *) it;
#pragma GCC unroll 32
	for (k = 0; k < sizeof l->it[0] / 4; k++)
		*p++ = 0;
	return it;
}

static int is_space(unsigned char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int lb_letter(uint32_t c);

/* the direction of a word: 2 if it has Hebrew (or Arabic) letters, 1 if
   it has other letters, 3 if digits and no letter (a number), else 0 */
static int word_dir(const char *s, uint32_t n)
{
	const char *e = s + n;
	int ltr = 0, num = 0;
	while (s < e) {
		uint32_t c = utf8_next(&s, e);
		if ((c >= 0x590 && c < 0x900) || (c >= 0xFB1D && c < 0xFE00) || (c >= 0xFE70 && c < 0xFF00))
			return 2;
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c < 0x590 && c != 0xD7 && c != 0xF7) ||
		    (c >= 0x900 && lb_letter(c)))
			ltr = 1;
		else if (c >= '0' && c <= '9')
			num = 1;
	}
	return ltr ? 1 : num ? 3 : 0;
}

/* the same in the page: in visual Hebrew a Hebrew word is drawn as its
   letters are stored, first to last (not DLF_RTL) */
static int word_dir_in(const L *l, const char *s, uint32_t n)
{
	int d = word_dir(s, n);
	return d == 2 && l->visual ? 1 : d;
}

typedef struct {
	const ec_style *st;
	ew_font *font;
	uint32_t color, bg;		/* as ITEM's */
	uint32_t clip;			/* as L's: a background painted through its text */
	uint8_t deco, hidden;		/* deco: DLF_UNDER..., and DLF_NOHIT */
	uint8_t alpha;			/* the opacity it is in, 0..255 */
	uint16_t link;
	uint16_t ctl;			/* in a <label>: its control (1 + index into page.ctls) */
	int32_t asc, desc, shift;
	dnode *det;			/* in a summary laid out inline: its details */
#ifndef EW_ST
	dnode *node;			/* the element whose run it is */
#endif
} RUNSTATE;

/* a run's state from its element (n, st; NULL and the block's style for
   the block's own text) */
static void runstate(L *l, RUNSTATE *r, const ec_style *st, const dnode *n, const RUNSTATE *parent,
		     uint16_t link)
{
	int32_t lh, lead;
	int va;
	uint32_t bg, col;
	int d;

	r->st = st;
	r->font = font_of(l, st);
	/* the block's own opacity is in l->alpha already (and an atom that
	   is a block of its own has its block's style) */
	r->alpha = (uint8_t) (parent == NULL ? l->alpha : st == parent->st ? parent->alpha :
			      alpha_mul(parent->alpha, own_opacity(st, n)));
	r->clip = parent == NULL ? l->clip : st == parent->st ? parent->clip : clip_paint(st);
	if (r->clip == 0 && parent != NULL)
		r->clip = parent->clip;
	col = color(st, EP_COLOR);
	if ((col >> 24) == 0)
		col = text_paint(st, r->clip);
	r->color = fade(col, r->alpha);
	r->link = link;
#ifndef EW_ST
	r->node = parent ? parent->node : NULL;
#endif
	r->ctl = parent ? parent->ctl : l->ctl_in;
	r->det = parent ? parent->det : NULL;
	r->deco = (uint8_t) ((parent ? parent->deco & ~DLF_NOHIT : 0) | (no_hit(st) ? DLF_NOHIT : 0));
	r->bg = parent ? parent->bg : 0;
	r->shift = parent ? parent->shift : 0;
	r->hidden = kw(st, EP_VISIBILITY) == KW_HIDDEN || kw(st, EP_VISIBILITY) == KW_COLLAPSE;
	if (EC_K(st, EP_TEXT_DECORATION_LINE) == EK_INT) {
		d = EC_V(st, EP_TEXT_DECORATION_LINE).i;
		if (d & EC_DECO_UNDERLINE)
			r->deco |= DLF_UNDER;
		if (d & EC_DECO_OVERLINE)
			r->deco |= DLF_OVER;
		if (d & EC_DECO_LINE_THROUGH)
			r->deco |= DLF_STRIKE;
	}
	bg = color(st, EP_BACKGROUND_COLOR);
	if (bg == UA_CTL_BG)
		bg = 0;		/* (a control's own: it draws its ground itself) */
	if (parent != NULL && EC_K(st, EP_BACKGROUND_IMAGE) == EK_IMAGE)
		/* an inline's gradient: its colours' average over its colour
		   (a run is one fill) */
		bg = over(grad_average(EC_V(st, EP_BACKGROUND_IMAGE).p, color(st, EP_COLOR)), bg);
	if (parent != NULL && (bg >> 24) != 0 && kw(st, EP_BACKGROUND_CLIP) != KW_TEXT)
		r->bg = over(fade(bg, r->alpha), r->bg);	/* one fill for both, as solid as they are together */
	va = kw(st, EP_VERTICAL_ALIGN);
	if (parent != NULL) {
		if (va == KW_SUB)
			r->shift += r->font->px / 4;
		else if (va == KW_SUPER)
			r->shift -= r->font->px / 3;
	}
	lh = line_height(l, st, r->font);
	lead = lh - (r->font->ascent + r->font->descent);
	r->asc = r->font->ascent + lead / 2;
	r->desc = r->font->descent + (lead - lead / 2);
}

/* dir: a word's (word_dir), -1 to work it out */
static void put_item(L *l, const RUNSTATE *r, int kind, const char *s, uint32_t n, int32_t w, int dir)
{
	/* (each field set here, not the whole cleared first: 15,000 of a
	   news page's, a clear of 60 bytes each on an 8 MHz ST) */
	ITEM *it = item_raw(l);
	if (it == NULL)
		return;
	it->canbreak = 0;
	it->collapse = 0;
	it->ib = 0;
	it->atom = NULL;
	it->x = 0;
	it->dir = 0;
	it->kind = (uint8_t) kind;
	it->font = r->font;
	it->color = r->color;
	it->bg = r->bg;
	it->flags = r->deco;
	it->link = r->link;
	it->ctl = r->ctl;
	it->det = r->det;
	it->hidden = r->hidden;
	it->alpha = r->alpha;
#ifndef EW_ST
	it->node = r->node;
#endif
	it->asc = r->asc - r->shift;
	it->desc = r->desc + r->shift;
	it->shift = r->shift;
	it->text = s;
	it->len = n;
	it->w = w;
	if (kind == IT_WORD)
		it->dir = (uint8_t) (dir >= 0 ? dir : word_dir_in(l, s, n));
}

/* a bidi control (BD_*) on the line: no width, no line ending before it */
static void bidi_mark(L *l, const RUNSTATE *r, int code)
{
	put_item(l, r, IT_GAP, NULL, 0, 0, 0);
	if (!l->fail) {
		ITEM *it = &l->it[l->nit - 1];
		it->dir = (uint8_t) code;
		it->canbreak = 2;
		it->bg = 0;
		it->asc = it->desc = 0;
	}
}

/* a bidi control's code point's BD_*, else BD_NONE */
static int bidi_char(uint32_t c)
{
	static const uint8_t emb[] = { BD_LRE, BD_RLE, BD_PDF, BD_LRO, BD_RLO };
	static const uint8_t iso[] = { BD_LRI, BD_RLI, BD_FSI, BD_PDI };
	return c == 0x200E ? BD_LRM : c == 0x200F ? BD_RLM : c >= 0x202A && c <= 0x202E ? emb[c - 0x202A] :
	       c >= 0x2066 && c <= 0x2069 ? iso[c - 0x2066] : BD_NONE;
}

/* ---------------------------------------------------------------- places inside a word a line may end at

   UAX #14 (Unicode line breaking) for what a page's words have: after a
   hyphen or a slash between a letter or digit and a letter ("well-known",
   "and/or", a long address), after an en dash, either side of an em dash,
   either side of an ideograph (Chinese, Japanese, Korean, which have no
   spaces), at a zero width space or a soft hyphen (neither drawn; a line
   ending at a soft hyphen shows a hyphen); never before closing
   punctuation or after opening (the classes CL, CP, NS, EX, IS and OP:
   Japanese kinsoku), nor by a quotation mark (QU). Spaces are the
   breaks text_items makes already */

static int lb_letter(uint32_t c)
{
	return ((c | 32) >= 'a' && (c | 32) <= 'z') ||
	       (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3040));
}

static int lb_cjk(uint32_t c)
{
	return (c >= 0x2E80 && c < 0xA000) || (c >= 0xAC00 && c < 0xD7B0) || (c >= 0xF900 && c < 0xFB00) ||
	       (c >= 0xFE30 && c < 0xFE50) || (c >= 0xFF00 && c < 0xFF61) || (c >= 0x20000 && c < 0x40000);
}

/* no line ends before c: closing punctuation, small kana, quotation marks */
static int lb_no_before(uint32_t c)
{
	switch (c) {
	case ')': case ']': case '}': case ',': case '.': case ':': case ';': case '!': case '?':
	case '"': case '\'': case 0x2018: case 0x2019: case 0x201C: case 0x201D: case 0x2026:
	case 0x3001: case 0x3002: case 0x3005: case 0x3009: case 0x300B: case 0x300D: case 0x300F:
	case 0x3011: case 0x3015: case 0x3017: case 0x3019: case 0x301B: case 0x301E: case 0x301F:
	case 0x303B: case 0x309B: case 0x309C: case 0x309D: case 0x309E: case 0x30A0: case 0x30FB:
	case 0x30FC: case 0x30FD: case 0x30FE:
	case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063: case 0x3083:
	case 0x3085: case 0x3087: case 0x308E: case 0x3095: case 0x3096:
	case 0x30A1: case 0x30A3: case 0x30A5: case 0x30A7: case 0x30A9: case 0x30C3: case 0x30E3:
	case 0x30E5: case 0x30E7: case 0x30EE: case 0x30F5: case 0x30F6:
	case 0xFF01: case 0xFF09: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F:
	case 0xFF3D: case 0xFF5D: case 0xFF60: case 0xFF61: case 0xFF63: case 0xFF64: case 0xFF9E:
	case 0xFF9F:
		return 1;
	}
	return c >= 0x31F0 && c < 0x3200;		/* (small katakana for Ainu) */
}

/* no line ends after c: opening punctuation, quotation marks */
static int lb_no_after(uint32_t c)
{
	switch (c) {
	case '(': case '[': case '{': case '"': case '\'': case 0x2018: case 0x2019: case 0x201C:
	case 0x201D: case 0x3008: case 0x300A: case 0x300C: case 0x300E: case 0x3010: case 0x3014:
	case 0x3016: case 0x3018: case 0x301A: case 0x301D: case 0xFF08: case 0xFF3B: case 0xFF5B:
	case 0xFF5F: case 0xFF62:
		return 1;
	}
	return 0;
}

/* text_items' bytes: 1 white space (a word's end), else bits: 2 a hyphen
   or a slash, 4 the first of a character from U+0080 to U+00BF (the soft
   hyphen) or from U+2000 (the dashes, the zero width space, ideographs),
   8 the first of a Hebrew one, 16 an ASCII letter, 32 a digit, 64 other
   ASCII punctuation, 128 the first of any other (a letter of Latin, Greek,
   Cyrillic...). A word with 2 or 4, with 8 and a letter or digit
   (Hebrew and a number or Latin in one word), or with punctuation and
   letters of the other direction than the text's ("2026." or "EWeb." in
   Hebrew, "!שלום" in English), goes to word_pieces; any other is copied
   as it is */
#define LB_SPLIT(seen, rtl) (((seen) & 6) != 0 || (((seen) & 8) && ((seen) & 48)) || \
			     (((seen) & 64) && ((seen) & ((rtl) ? 48 : 8))))
static const uint8_t lb_class[256] = {
	[' '] = 1, ['\t'] = 1, ['\n'] = 1, ['\r'] = 1, ['\f'] = 1, ['-'] = 2, ['/'] = 2,
	['!' ... ','] = 64, ['.'] = 64, [':' ... '@'] = 64, ['['... '`'] = 64, ['{' ... '~'] = 64,
	['0' ... '9'] = 32, ['A' ... 'Z'] = 16, ['a' ... 'z'] = 16,
	[0xc2] = 4, [0xc3 ... 0xd5] = 128, [0xd6] = 8, [0xd7] = 8, [0xd8 ... 0xe1] = 128, [0xe2 ... 0xff] = 4
};

/* in a number (UAX #9's ET, CS, ES): a sign beside its digits, or one
   between two */
static int num_sign(uint32_t c)
{
	return c == '%' || c == '$' || c == '#' || c == '+' || c == 0xB0 || c == 0xA3 || c == 0xA5 || c == 0x20AA ||
	       c == 0x20AC || c == 0x2030;
}



/* the code point of s that ends before *j, in the word from w; 0 at its
   start. *j: where it begins */
static uint32_t lb_before(const char *s, uint32_t w, uint32_t *j)
{
	uint32_t k = *j;
	const char *p;
	if (k <= w)
		return 0;
	while (--k > w && ((unsigned char) s[k] & 0xC0) == 0x80)
		;
	p = s + k;
	k = *j;
	*j = (uint32_t) (p - s);
	return utf8_next(&p, s + k);
}

/* a line may end between a and b, the code points either side (a2 the
   one before a, 0 for none) */
static int lb_inword(uint32_t a2, uint32_t a, uint32_t b)
{
	if (a == '-' || a == '/')
		return (lb_letter(a2) || (a2 >= '0' && a2 <= '9')) && lb_letter(b);
	if (a == 0x2013)		/* en dash: after it */
		return b != 0x2013 && !lb_no_before(b);
	if (a == 0x2014 || b == 0x2014)	/* em dash: either side, not between two */
		return a != b && !lb_no_before(b) && !lb_no_after(a);
	if (lb_cjk(a) || lb_cjk(b))
		return !lb_no_before(b) && !lb_no_after(a);
	return 0;
}

/* white-space pre or nowrap: no line ends in it */
static int no_wrap(const ec_style *s)
{
	int w = s != NULL ? kw(s, EP_WHITE_SPACE) : 0;
	return w == KW_PRE || w == KW_NOWRAP;
}

/* a letter of direction d in p..e (1 left to right, its digits too; 2
   Hebrew, and digits, which act as right to left on what is between
   them: UAX #9, N1) */
static int lb_more(const char *p, const char *e, int d)
{
	while (p < e) {
		uint32_t c = utf8_next(&p, e);
		if ((c >= 0x590 && c < 0x900) ? d == 2 :
		    (c >= '0' && c <= '9') || (d == 1 && (c < 0x80 ? (lb_class[c] & 16) != 0 : lb_letter(c))))
			return 1;
	}
	return 0;
}

/* t[a..b) as a word of the line, a line ending before it as cb says */
static void word_piece(L *l, const RUNSTATE *r, char *t, uint32_t a, uint32_t b, int cb)
{
	put_item(l, r, IT_WORD, t + a, b - a, (int32_t) font_width(r->font, t + a, b - a), -1);
	if (!l->fail)
		l->it[l->nit - 1].canbreak = (uint8_t) cb;
}

/* a word with a hyphen, a slash or a character looked at, s[i..e), into t
   from o: in pieces where a line may end inside it, each piece's canbreak
   the place before it (3, 4: at a soft hyphen), its soft hyphens and zero
   width spaces left out; and where Hebrew meets a number or Latin, each
   piece of one direction for visual_order. Where t ends */
static __attribute__((noinline)) uint32_t word_pieces(L *l, const RUNSTATE *r, const char *s, uint32_t i, uint32_t e,
						       char *t, uint32_t o, int tt, int wrap, int rtl,
						       int *line_start)
{
	uint32_t j = i, start = o, nst = o, pb = 0, est = o;
	int cb = 0, brk = 0, slow = 0, pdir = 0;
	while (j < e) {
		const char *q = s + j;
		uint32_t b = utf8_next(&q, s + e);
		int was = slow, d = (b >= 0x590 && b < 0x900) ? 2 : (b < 0x80 ? (lb_class[b] & 48) != 0 : lb_letter(b));
		int bc = b >= 0x200E ? bidi_char(b) : BD_NONE;
		if (bc != BD_NONE) {
			/* a bidi control (LRM, RLI, PDI...): not drawn, a mark of
			   its own between the pieces either side, no line ending
			   at it */
			if (o > start) {
				word_piece(l, r, t, start, o, wrap ? cb : 2);
				cb = 2;
				start = o;
				pdir = 0;
			}
			bidi_mark(l, r, bc);
			j = (uint32_t) (q - s);
			continue;
		}
		if (b == 0xAD || b == 0x200B) {
			/* a soft hyphen, a zero width space: not drawn, a place
			   to end a line */
			if (o > start && brk == 0)
				brk = b == 0xAD ? 4 : 3;
			j = (uint32_t) (q - s);
			slow = 1;
			continue;
		}
		/* after a hyphen, a slash, a dash or an ideograph, or before
		   one: where a line may end */
		slow = b == '-' || b == '/' || b == 0x2013 || b == 0x2014 || lb_cjk(b);
		if (brk == 0 && o > start && (was || slow)) {
			uint32_t p = j, a = lb_before(s, i, &p), a2 = lb_before(s, i, &p);
			if (lb_inword(a2, a, b))
				brk = 3;
		}
		if (brk != 0 && wrap) {
			word_piece(l, r, t, start, o, cb);
			cb = brk;
			start = o;
			pdir = 0;
		} else if (d != 0 && pdir != 0 && d != pdir) {
			/* Hebrew and a number or Latin in one word: a piece of
			   each direction, no line ending between them (2), the
			   neutrals between them with the Hebrew (as UAX #9 has
			   them beside a number) */
			uint32_t cut = pdir == 1 && nst > start ? nst : num_sign(pb) && est > start ? est : o;
			word_piece(l, r, t, start, cut, wrap ? cb : 2);
			cb = 2;
			start = cut;
		} else if (o > start && d == 0 && pdir == (rtl ? 1 : 2) && !(num_sign(b) && pb >= '0' && pb <= '9') &&
			   !lb_more(q, s + e, pdir)) {
			/* punctuation after letters of the other direction than
			   the text's, none of theirs after it ("2026." or "EWeb."
			   in Hebrew, "!שלום" in English): a piece of its own,
			   which UAX #9 puts by the text around it */
			word_piece(l, r, t, start, o, wrap ? cb : 2);
			cb = 2;
			start = o;
			pdir = 0;
		} else if (o > start && d == (rtl ? 1 : 2) && pdir == 0 && !num_sign(pb)) {
			/* and before them ("(10" in Hebrew) */
			word_piece(l, r, t, start, o, wrap ? cb : 2);
			cb = 2;
			start = o;
		}
		brk = 0;
		if (b < 0x80) {
			char ch = (char) b;
			if (tt == KW_UPPERCASE && ch >= 'a' && ch <= 'z')
				ch -= 32;
			else if (tt == KW_LOWERCASE && ch >= 'A' && ch <= 'Z')
				ch += 32;
			t[o++] = ch;
			j++;
		} else {
			while (s + j < q)
				t[o++] = s[j++];
		}
		if (d != 0) {
			pdir = d;
			nst = o;
		}
		if (!num_sign(b))
			est = o;	/* (where the signs before a number begin: "$5") */
		pb = b;
	}
	if (o == start && cb == 0)
		return o;	/* (only soft hyphens: nothing) */
	word_piece(l, r, t, start, o, wrap ? cb : 2);	/* (2: no line ends before it, or in it) */
	*line_start = 0;
	return o;
}

/* text_items' words and spaces, the document's own s up to o, put in its
   copy t from the first difference (a node's words and spaces follow on
   in one or the other: one run to draw): t */
static const char *to_copy(L *l, const char *s, char *t, uint32_t o, long it0)
{
	long k;
	memcpy(t, s, o);
	for (k = it0; k < l->nit; k++)
		if (l->it[k].text != NULL && l->it[k].text >= s && l->it[k].text <= s + o)
			l->it[k].text = t + (l->it[k].text - s);
	return t;
}

/* text into words and spaces, collapsed as its white-space says, copied
   so that a node's words and spaces follow on (one run to draw) */
static void text_items(L *l, const RUNSTATE *r, const char *s, uint32_t n, int *line_start, int share)
{
	int ws = kw(r->st, EP_WHITE_SPACE), tt = kw(r->st, EP_TEXT_TRANSFORM);
	int keep = ws == KW_PRE || ws == KW_PRE_WRAP || ws == KW_BREAK_SPACES;
	int rtl = kw(r->st, EP_DIRECTION) == KW_RTL && !l->visual;
	int newlines = keep || ws == KW_PRE_LINE;
	int wrap = !(ws == KW_PRE || ws == KW_NOWRAP);
	int32_t sw = font_advance(r->font, ' ');
	const uint8_t *wt = font_widths(r->font);
	uint32_t i = 0, o = 0;
	long k;
	char *t = amalloc(l->a, n + 1);
	/* while what is made is the document's text as it is (share): the
	   words and spaces are the document's own, the copy given back at
	   the end; from the first difference (white space collapsed or
	   changed, case changed, a word made in pieces) the copy's (those
	   before stay the document's, the same bytes) */
	const char *ob = share && tt != KW_UPPERCASE && tt != KW_LOWERCASE ? s : t;
	long it0 = l->nit;
#define DIFFER() (ob == s ? (void) (ob = to_copy(l, s, t, o, it0)) : (void) 0)

	if (t == NULL) {
		l->fail = 1;
		return;
	}
	while (i < n && !l->fail) {
		unsigned char c = (unsigned char) s[i];
		ITEM *it;
		if (c == '\n' && newlines) {
			DIFFER();
			put_item(l, r, IT_BREAK, NULL, 0, 0, 0);
			*line_start = 1;
			i++;
			continue;
		}
		if (c == '\r' && newlines) {
			DIFFER();
			i++;
			continue;
		}
		if (is_space(c)) {
			if (keep) {
				if (c != ' ')
					DIFFER();
				if (c == '\t' && sw > 0) {
					/* to the next tab stop, every 8 spaces from the
					   line's start (CSS Text 3, tab-size: 8; the line so
					   far its items since the last line break): a gap,
					   then a space (a run of text, drawn a space to a
					   space, stops at the gap) */
					int32_t x = 0, tw;
					for (k = l->nit - 1; k >= 0 && l->it[k].kind != IT_BREAK; k--)
						if (l->it[k].kind != IT_FLOAT)
							x += l->it[k].w;
					tw = 8 * sw - x % (8 * sw);
					if (tw > sw) {
						put_item(l, r, IT_GAP, NULL, 0, tw - sw, 0);
						if (!l->fail)
							l->it[l->nit - 1].canbreak = 2;
					}
				}
				t[o] = ' ';
				put_item(l, r, IT_SPACE, ob + o, 1, sw, 0);
				o++;
				i++;
				it = &l->it[l->nit - 1];
				it->canbreak = (uint8_t) wrap;
				*line_start = 0;
				continue;
			}
			{
				uint32_t w0 = i;
				while (i < n && is_space((unsigned char) s[i]) && !(s[i] == '\n' && newlines))
					i++;
				if (i - w0 != 1 || c != ' ')
					DIFFER();	/* (more than one, or not a space) */
			}
			/* one space for the white space either side of a float */
			for (k = l->nit - 1; k >= 0 && l->it[k].kind == IT_FLOAT; k--)
				;
			if (!*line_start && !(k >= 0 && l->it[k].kind == IT_SPACE && l->it[k].collapse)) {
				t[o] = ' ';
				put_item(l, r, IT_SPACE, ob + o, 1, sw, 0);
				o++;
				it = &l->it[l->nit - 1];
				it->canbreak = (uint8_t) wrap;
				it->collapse = 1;
			} else {
				DIFFER();	/* (dropped) */
			}
			continue;
		}
		{
			/* a word: copied as it is, unless it has a hyphen, a
			   slash or a character looked at (lb_class), when it is
			   made again in pieces where a line may end inside it */
			uint32_t j = i, start = o;
			int seen = 0, k;
			int32_t ww = -1;
			if (tt != KW_UPPERCASE && tt != KW_LOWERCASE && wt != NULL) {
				/* (most text: a loop without text-transform's tests,
				   measuring the word as it goes; a byte from 0x80 on,
				   a letter's first, sets a bit of 4, 8 or 128 in seen,
				   and font_width measures that word) */
				ww = 0;
				if (ob == s) {
					/* (the document's own: no copy made, t's bytes
					   from here never read; o is j) */
					while (j < n && (k = lb_class[(unsigned char) s[j]]) != 1) {
						seen |= k;
						ww += wt[(unsigned char) s[j++]];
					}
					o = j;
				} else {
					while (j < n && (k = lb_class[(unsigned char) s[j]]) != 1) {
						seen |= k;
						ww += wt[(unsigned char) s[j]];
						t[o++] = s[j++];
					}
				}
				if (seen & (4 | 8 | 128))
					ww = -1;
			} else if (tt != KW_UPPERCASE && tt != KW_LOWERCASE) {
				while (j < n && (k = lb_class[(unsigned char) s[j]]) != 1) {
					seen |= k;
					t[o++] = s[j++];
				}
			} else {
				while (j < n && (k = lb_class[(unsigned char) s[j]]) != 1) {
					char ch = s[j++];
					seen |= k;
					if (tt == KW_UPPERCASE && ch >= 'a' && ch <= 'z')
						ch -= 32;
					else if (tt == KW_LOWERCASE && ch >= 'A' && ch <= 'Z')
						ch += 32;
					t[o++] = ch;
				}
			}
			if (LB_SPLIT(seen, rtl)) {
				if (ob == s)	/* (its pieces the copy's: the word in it) */
					memcpy(t + start, s + i, j - i);
				DIFFER();	/* (and those before it) */
				o = word_pieces(l, r, s, i, j, t, start, tt, wrap, rtl, line_start);
			} else {
				/* (its direction from its bytes: only one with
				   Hebrew or another script's letters looked at;
				   one of Hebrew and signs alone, a Hebrew letter's
				   0xD7 in it, right to left as word_dir finds it,
				   without its look at each character) */
				int d = seen & 136 ? -1 : seen & 16 ? 1 : seen & 32 ? 3 : 0;
				if (d < 0 && (seen & ~(8 | 64)) == 0 && memchr(ob + start, 0xD7, o - start) != NULL)
					d = l->visual ? 1 : 2;
				put_item(l, r, IT_WORD, ob + start, o - start,
					 ww >= 0 ? ww : (int32_t) font_width(r->font, ob + start, o - start), d);
				if (!wrap && !l->fail)
					l->it[l->nit - 1].canbreak = 2;	/* (no line ends before it, or in it) */
				*line_start = 0;
			}
			i = j;
		}
	}
	t[o] = 0;
	if (ob == s && !l->fail)
		aunalloc(l->a, t, n + 1);	/* (all the document's: BIG.HTM's 101 KB of text on
						   a stock 4 MB Falcon under NVDI; LAYOUT_OPT.share_text) */
#undef DIFFER
}

/* a whole number from an attribute ("120", "120px"), 0 if none */
static int32_t attr_px(dnode *n, const char *name)
{
	const char *v = dn_attr(n, name);
	int32_t r = 0;
	if (v == NULL)
		return 0;
	while (*v == ' ')
		v++;
	while (*v >= '0' && *v <= '9' && r < 100000)
		r = r * 10 + (*v++ - '0');
	return *v == 0 || *v == 'p' || *v == ' ' ? r : 0;
}

/* a length with a percentage in it, plain or in calc() */
static int has_pct(const ec_style *s, int p)
{
	int i;
	if (EC_K(s, p) == EK_PCT)
		return 1;
	if (EC_K(s, p) == EK_CALC) {
		const ec_calc *c = EC_V(s, p).p;
		for (i = 0; i < c->n; i++)
			if (c->a[i].pct != 0)
				return 1;
	}
	return 0;
}

/* a picture's size on the page, device px: CSS width and height (the
   width and height attributes are hints for them), else its own size,
   one from the other by its proportions (its file's, or the attributes'
   before it has come), within max-width and max-height. 0: not known
   until its file comes */
/* a picture measured at its narrowest whose width or max-width is a
   percentage: it takes none (image_size; CSS Sizing 3, 5.2.2: the
   percentage resolved against zero). A width in px with it too, as the
   width and height attributes give one: Joomla's img{max-width:100%} with
   <img width=1280> made atariscne.org's flex boxes 1212 px wide in a window
   of 608 (15 Nov 2026); browsers give way in table cells as well */
static int compressible(const L *l, const box *b)
{
	return l->minw && l->cw == AUTO && !b->frame &&
	       (has_pct(b->st, EP_WIDTH) || has_pct(b->st, EP_MAX_WIDTH));
}

/* the same picture measured at its widest: its narrowest is not this
   pass's (inline_measure keeps no narrowest from it) */
static int squeezable(const L *l, const box *b)
{
	return !l->minw && l->cw == AUTO && !b->frame &&
	       (has_pct(b->st, EP_WIDTH) || has_pct(b->st, EP_MAX_WIDTH));
}

static int image_size(L *l, box *b, int32_t *w, int32_t *h)
{
	int32_t iw = BX(b)->iw, ih = BX(b)->ih, mw, mh;
	/* what its height's percentages are of: the block it is in, when
	   that block's height is set (CSS 2.1, 10.5, 10.7: forums.atariage.com's
	   logo, max-height 100% of a header 55px high, was drawn at its file's
	   72) */
	int32_t hb = l->rhb_on ? l->rhb : l->defh;
	int guess;
	if (squeezable(l, b))
		l->squeezable = 1;
	if (compressible(l, b)) {
		l->squeezed = 1;
		/* measured at its narrowest, a picture whose width (or
		   max-width) is a percentage takes none: the percentage of
		   nothing (CSS Sizing 3, 5.2.2, compressible replaced
		   elements). As wide as its file, yaary.music's portrait in a
		   grid column of 1fr made the column 1,651 px on a page of
		   609, and was asked of the Gateway at that size, larger at each
		   picture that came, until the Falcon ran out */
		*w = *h = 0;
		return 0;
	}
	*w = l->repl && EC_K(b->st, EP_WIDTH) != EK_KW && l->cw != AUTO ? l->cw : len(l, b->st, EP_WIDTH, l->cw);
	*h = len(l, b->st, EP_HEIGHT, hb);
	if (b->ratio && *w == AUTO && *h == AUTO && !l->minw && l->cw != AUTO && iw > 0 && ih > 0) {
		/* proportions and no size of its own (an SVG of a viewBox
		   alone): as wide as its place (CSS 2.1, 10.3.2, as browsers
		   do), less its margins, borders and padding (a block of its
		   own has them already); 300 wide (its iw) where that isn't
		   known */
		const ec_style *s = b->st;
		int32_t room = l->repl ? l->cw :
			       l->cw - len0(l, s, EP_MARGIN_LEFT, l->cw) - len0(l, s, EP_MARGIN_RIGHT, l->cw) -
			       len0(l, s, EP_PADDING_LEFT, l->cw) - len0(l, s, EP_PADDING_RIGHT, l->cw) -
			       (kw(s, EP_BORDER_LEFT_STYLE) > KW_HIDDEN ? len0(l, s, EP_BORDER_LEFT_WIDTH, AUTO) : 0) -
			       (kw(s, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN ? len0(l, s, EP_BORDER_RIGHT_WIDTH, AUTO) : 0);
		if (room > 0)
			*w = room;
	}
	if (b->frame) {
		/* an iframe: its width and height each its own (the
		   attributes' hints, else 300 x 150 CSS px), not one from
		   the other (the HTML Standard, 15.4.4) */
		if (*w == AUTO)
			*w = dev(l, (attr_px(b->n, "width") > 0 ? attr_px(b->n, "width") : iw) << 10);
		if (*h == AUTO)
			*h = dev(l, (attr_px(b->n, "height") > 0 ? attr_px(b->n, "height") : ih) << 10);
		mw = len(l, b->st, EP_MAX_WIDTH, l->cw);
		if (mw != AUTO && *w > mw && mw >= 0)
			*w = mw;
		mh = len(l, b->st, EP_MAX_HEIGHT, hb);
		if (mh != AUTO && *h > mh && mh >= 0)
			*h = mh;
		/* and within min-width and min-height, which win over the
		   max (CSS 2.1, 10.4 and 10.7; webdriveruniversity.com's AI
		   Playground: an iframe of min-height 210px was 150 high) */
		mw = len(l, b->st, EP_MIN_WIDTH, l->cw);
		if (mw != AUTO && *w < mw)
			*w = mw;
		mh = len(l, b->st, EP_MIN_HEIGHT, hb);
		if (mh != AUTO && *h < mh)
			*h = mh;
		*w = *w < 0 ? 0 : *w;
		*h = *h < 0 ? 0 : *h;
		return 0;
	}
	/* a guess when its file's size is needed and not known yet */
	guess = (iw <= 0 || ih <= 0) && (*w == AUTO || *h == AUTO);
	if (iw <= 0 || ih <= 0) {
		/* the proportions the page gives, until the file says */
		iw = attr_px(b->n, "width");
		ih = attr_px(b->n, "height");
		if (iw <= 0 || ih <= 0)
			iw = ih = 0;
		else if (*w == AUTO && *h == AUTO)
			*w = dev(l, iw << 10), *h = dev(l, ih << 10);
	} else if (*w == AUTO && *h == AUTO) {
		*w = dev(l, iw << 10);
		*h = dev(l, ih << 10);
	}
	if (*w == AUTO && *h != AUTO)
		*w = iw > 0 ? (int32_t) ((int64_t) *h * iw / ih) : 0;
	else if (*h == AUTO && *w != AUTO)
		*h = iw > 0 ? (int32_t) ((int64_t) *w * ih / iw) : 0;
	if (*w == AUTO || *h == AUTO) {
		*w = *h = 0;
		return 1;
	}
	mw = len(l, b->st, EP_MAX_WIDTH, l->cw);
	if (mw != AUTO && *w > mw && mw >= 0) {
		if (iw > 0 && len(l, b->st, EP_HEIGHT, hb) == AUTO)
			*h = (int32_t) ((int64_t) *h * mw / *w);
		*w = mw;
	}
	mh = len(l, b->st, EP_MAX_HEIGHT, hb);
	if (mh != AUTO && *h > mh && mh >= 0) {
		if (iw > 0 && len(l, b->st, EP_WIDTH, l->cw) == AUTO)
			*w = (int32_t) ((int64_t) *w * mh / *h);
		*h = mh;
	}
	/* within min-width and min-height too (CSS 2.1, 10.4, 10.7): the
	   other side kept in proportion where the page didn't set it */
	mw = len(l, b->st, EP_MIN_WIDTH, l->cw);
	if (mw != AUTO && *w < mw && *w > 0) {
		if (iw > 0 && len(l, b->st, EP_HEIGHT, hb) == AUTO)
			*h = (int32_t) ((int64_t) *h * mw / *w);
		*w = mw;
	}
	mh = len(l, b->st, EP_MIN_HEIGHT, hb);
	if (mh != AUTO && *h < mh && *h > 0) {
		if (iw > 0 && len(l, b->st, EP_WIDTH, l->cw) == AUTO)
			*w = (int32_t) ((int64_t) *w * mh / *h);
		*h = mh;
	}
	if (*w < 0)
		*w = 0;
	if (*h < 0)
		*h = 0;
	return guess;
}

static int32_t atom_w(L *l, box *b, ew_font *f)
{
	int32_t w = BX(b)->aw;
	if (b->atom == AT_IMAGE) {
		int32_t h;
		image_size(l, b, &w, &h);
		if (w > 0 && h > 0)
			return w;
		if (compressible(l, b))
			return 0;	/* none at its narrowest, its alt text neither (measure's
					   rule for a picture of its own: themarker.com's long
					   Hebrew captions made a grid column 468 px of 143) */
		w = AUTO;		/* its alt text, until it comes */
	}
	if (w == AUTO)
		w = (int32_t) font_width(f, b->text, b->len);
	return w;
}

/* the control a <label> is for (its for attribute's, else the first in
   it): 1 + its index into page.ctls, 0 for none */
static uint16_t label_for(L *l, dnode *n)
{
	const char *id = dn_attr(n, "for");
	fctl *c = NULL;
	int k;
	if (id != NULL) {
		for (k = 0; k < l->p->nctls; k++) {
			const char *v = dn_attr(l->p->ctls[k]->n, "id");
			if (v != NULL && strcmp(v, id) == 0)
				return (uint16_t) (k + 1);
		}
		return 0;
	} else {
		dnode *d;
		for (d = n->first; d != NULL && c == NULL;) {
			if (d->type == DN_ELEMENT && d->ctl != NULL)
				c = d->ctl;
			else if (d->first != NULL)
				d = d->first;
			else {
				while (d != n && d->next == NULL)
					d = d->parent;
				d = d != n ? d->next : NULL;
			}
		}
	}
	for (k = 0; c != NULL && k < l->p->nctls; k++)
		if (l->p->ctls[k] == c)
			return (uint16_t) (k + 1);
	return 0;
}

static const char *marker_text(const ec_style *st, int fixed, int n, char *buf);

/* an inside marker: its text, and a space after it (the counter style's
   suffix) that the white space after it goes into (as ::marker's
   white-space: pre; CSS Lists 3, 3.1). It isn't a place the line chooses
   to break at, but the first word still goes on the next line when it
   doesn't fit beside the marker, as lines breaks before any word that
   doesn't fit where the line has no space to break at (CSS Text 3 allows
   a break there: the summary's or item's white-space is normal) */
static void mark_items(L *l, const RUNSTATE *r, const box *m, int *line_start)
{
	const box *li = m->parent;
	char buf[24];
	const char *s;
	ITEM *it;
	uint32_t n;

	while (li != NULL && !(li->list & LB_ITEM) && !BX(m)->num)
		li = li->parent;
	if (li == NULL || (s = marker_text(li->st, BX(m)->num, BX(li)->num, buf)) == NULL || *s == 0)
		return;
	n = (uint32_t) strlen(s);
	if (s == buf && (s = astrdup(l->a, buf, n)) == NULL) {
		l->fail = 1;
		return;
	}
	put_item(l, r, IT_WORD, s, n, (int32_t) font_width(r->font, s, n), -1);
	if (!BX(m)->num && EC_K(li->st, EP_LIST_STYLE_TYPE) == EK_PTR)
		return;		/* a string: as it is, the white space after it dropped */
	put_item(l, r, IT_SPACE, " ", 1, font_advance(r->font, ' '), 0);
	if (l->fail)
		return;
	it = &l->it[l->nit - 1];
	it->collapse = 1;
	*line_start = 0;
}

static void collect(L *l, box *b, const RUNSTATE *pr, int *line_start)
{
	box *c;
	if (EC_DEEP()) {
		l->p->deep = 1;
		return;
	}
	for (c = b->first; c != NULL && !l->fail; c = c->next) {
		RUNSTATE r;
		switch (c->kind) {
		case BX_TEXT:
			text_items(l, pr, c->text, c->len, line_start, c->doctext && l->p->opt.share_text);
			break;
		case BX_MARK:
			mark_items(l, pr, c, line_start);
			break;
		case BX_BR:
			put_item(l, pr, IT_BREAK, NULL, 0, 0, 0);
			*line_start = 1;
			break;
		case BX_ATOM: {
			ITEM *it;
			runstate(l, &r, c->st, c->n, pr, c->link ? c->link : pr->link);
#ifndef EW_ST
			if (c->n != NULL)
				r.node = c->n;
#endif
			if (c->atom == AT_CONTROL && c->frame)
				r.bg = pr->bg;	/* (its block draws its ground) */
			if (c->atom == AT_CONTROL && !c->frame) {
				/* a control of its own look: its margins on the
				   line (a styled one's are its block's) */
				int32_t ml = len0(l, c->st, EP_MARGIN_LEFT, AUTO);
				if (ml > 0) {
					put_item(l, &r, IT_GAP, NULL, 0, ml, 0);
					*line_start = 0;
				}
			}
			put_item(l, &r, IT_ATOM, c->text, c->len,
				 c->atom == AT_CONTROL && c->frame && l->cw != AUTO ? l->cw : atom_w(l, c, r.font), 0);
			it = &l->it[l->nit - 1];
			it->atom = c;
			it->dir = (uint8_t) word_dir_in(l, c->text, c->len);
			it->canbreak = (uint8_t) (no_wrap(c->st) ? 2 : 0);
			if (c->text != NULL && l->cw != AUTO && it->w > l->cw && l->cw > 0) {
				/* a picture's alt text (one without a size yet, or
				   none): no wider than the line, its text cut there
				   (it->len, drawn by draw_atom), as a browser shows
				   it in its box */
				int32_t iw, ih, tw = 0;
				if (c->atom == AT_LABEL ||
				    (c->atom == AT_IMAGE && (image_size(l, c, &iw, &ih), iw <= 0 || ih <= 0))) {
					const char *p = c->text, *e = p + c->len;
					it->w = l->cw;
					while (p < e) {
						const char *q = p;
						int32_t a = font_advance(it->font, utf8_next(&q, e));
						if (tw + a > it->w)
							break;
						tw += a;
						p = q;
					}
					it->len = (uint32_t) (p - c->text);
				}
			}
			if (c->atom == AT_IMAGE) {
				int32_t iw, ih;
				image_size(l, c, &iw, &ih);
				if (iw > 0 && ih > 0) {
					/* on the baseline, or its middle on the text's, or
					   at the line's top or bottom, or its middle on the
					   baseline itself (<img align=middle>), or hanging
					   from the text's top */
					int va = kw(c->st, EP_VERTICAL_ALIGN);
					it->asc = ih;
					it->desc = 0;
					if (va == KW_MIDDLE) {
						it->asc = ih / 2 + (r.font->ascent - r.font->descent) / 2;
						it->desc = ih - it->asc;
					} else if (va == KW_TOP || va == KW_BOTTOM) {
						/* left out of the line's height until it
						   is known (line_edges) */
						it->asc = 0;
						l->lined = 1;
					} else if (va == KW_WEBKIT_BASELINE_MIDDLE) {
						it->asc = ih - ih / 2;
						it->desc = ih / 2;
					} else if (va == KW_TEXT_TOP) {
						it->asc = r.font->ascent;
						it->desc = ih - it->asc;
					} else if (va == KW_TEXT_BOTTOM) {
						it->asc = ih - r.font->descent;
						it->desc = r.font->descent;
					}
					if (it->desc < 0 && va != KW_TEXT_TOP) {
						it->asc += it->desc;
						it->desc = 0;
					}
					if (va != KW_TOP && va != KW_BOTTOM) {
						/* moved with its sup or sub, the line
						   as tall as that needs (its top and
						   bottom: line_edges's, by the line) */
						it->asc -= it->shift;
						it->desc += it->shift;
					}
					it->dir = 0;
				}
			} else if (BX(c)->ah != AUTO || c->atom != AT_LABEL) {
				int32_t h = BX(c)->ah != AUTO ? BX(c)->ah : r.font->ascent + r.font->descent + 4;
				fctl *k = c->ctl ? l->p->ctls[c->ctl - 1] : NULL;
				if (k != NULL && (k->kind == FC_CHECKBOX || k->kind == FC_RADIO)) {
					/* a box or a button as tall as it is, on
					   the baseline, its line as tall as the
					   text's (browsers' 13px square) */
					it->asc = h - 1;
					it->desc = 1;
				} else {
					it->asc = h - 2 - r.font->descent;
					it->desc = r.font->descent + 2;
					if (it->asc < r.asc)
						it->asc = r.asc;
				}
				it->asc -= it->shift;
				it->desc += it->shift;
			}
			*line_start = 0;
			if (c->atom == AT_CONTROL && !c->frame) {
				int32_t mr = len0(l, c->st, EP_MARGIN_RIGHT, AUTO);
				if (mr > 0)
					put_item(l, &r, IT_GAP, NULL, 0, mr, 0);
			}
			break;
		}
		case BX_INLINE: {
			int32_t gl, gr;
			int bopen = 0, bover = 0;
			if (c->anon) {
				/* a display: contents summary's run (build_summary):
				   laid out as its parent's, its parts on the lines
				   where a click opens and closes its details; its
				   text is the summary's, for scripts */
				r = *pr;
				r.det = BX(c)->img;
#ifndef EW_ST
				r.node = dn_summary(BX(c)->img);
#endif
				l->sums = 1;
				collect(l, c, &r, line_start);
				break;
			}
			runstate(l, &r, c->st, c->n, pr, c->link ? c->link : pr->link);
#ifndef EW_ST
			if (c->n != NULL)
				r.node = c->n;
#endif
			if (c->n != NULL && c->n->tag == T_LABEL && c->n->ns == DN_NS_HTML)
				r.ctl = label_for(l, c->n);
			/* its unicode-bidi: controls around it (CSS Writing Modes
			   3, 2.4.2: embed RLE/LRE, isolate RLI/LRI, bidi-override
			   RLO/LRO, isolate-override both, plaintext FSI; then PDF,
			   PDI) */
			if (!l->visual) {
				int ub = kw(c->st, EP_UNICODE_BIDI), crtl = kw(c->st, EP_DIRECTION) == KW_RTL;
				bopen = ub == KW_EMBED ? (crtl ? BD_RLE : BD_LRE) :
					ub == KW_ISOLATE || ub == KW_ISOLATE_OVERRIDE ? (crtl ? BD_RLI : BD_LRI) :
					ub == KW_BIDI_OVERRIDE ? (crtl ? BD_RLO : BD_LRO) : ub == KW_PLAINTEXT ? BD_FSI : 0;
				bover = ub == KW_ISOLATE_OVERRIDE ? (crtl ? BD_RLO : BD_LRO) : 0;
				if (bopen)
					bidi_mark(l, &r, bopen);
				if (bover)
					bidi_mark(l, &r, bover);
			}
			if (c->list & LB_SUM) {
				/* a summary laid out inline (inline-block too): its
				   click areas are its parts on the lines */
				r.det = BX(c)->img;
				l->sums = 1;
			}
			gl = len0(l, c->st, EP_MARGIN_LEFT, AUTO) + len0(l, c->st, EP_PADDING_LEFT, AUTO) +
			     (kw(c->st, EP_BORDER_LEFT_STYLE) > KW_HIDDEN ? len0(l, c->st, EP_BORDER_LEFT_WIDTH, AUTO) : 0);
			gr = len0(l, c->st, EP_MARGIN_RIGHT, AUTO) + len0(l, c->st, EP_PADDING_RIGHT, AUTO) +
			     (kw(c->st, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN ? len0(l, c->st, EP_BORDER_RIGHT_WIDTH, AUTO) : 0);
			if (gl > 0) {
				put_item(l, &r, IT_GAP, NULL, 0, gl, 0);
				if (!l->fail && no_wrap(c->st))
					l->it[l->nit - 1].canbreak = 2;
				*line_start = 0;
			}
			collect(l, c, &r, line_start);
			if (gr > 0) {
				put_item(l, &r, IT_GAP, NULL, 0, gr, 0);
				if (!l->fail && no_wrap(c->st))
					l->it[l->nit - 1].canbreak = 2;
			}
			if (bover)
				bidi_mark(l, &r, BD_PDF);
			if (bopen)
				bidi_mark(l, &r, bopen >= BD_LRI ? BD_PDI : BD_PDF);
			break;
		}
		case BX_BLOCK: {
			ITEM *it;
			if (c->ib) {
				/* an inline-block: an atom laid out as a block when
				   its line's width is known (lines, ib_layout) */
				runstate(l, &r, c->st, c->n, pr, c->link ? c->link : pr->link);
#ifndef EW_ST
				if (c->n != NULL)
					r.node = c->n;
#endif
				put_item(l, &r, IT_ATOM, NULL, 0, 0, 0);
				if (l->fail)
					break;
				it = &l->it[l->nit - 1];
				it->atom = c;
				it->ib = 1;
				it->dir = 0;
				it->canbreak = (uint8_t) (no_wrap(pr->st) ? 2 : 0);
				it->alpha = pr->alpha;	/* the run's, for its inside (ib_layout) */
				l->ibs = 1;
				*line_start = 0;
				break;
			}
			/* a float in the text (fixup's text_float) */
			it = item(l);
			if (it != NULL) {
				it->kind = IT_FLOAT;
				it->atom = c;
				l->floats = 1;
			}
			break;
		}
		default:
			break;
		}
	}
}

/* ---------------------------------------------------------------- floats */

/* what floats of the context leave of x0..x1 between y0 and y1; 1 if
   any float is there */
static int band(L *l, int32_t y0, int32_t y1, int32_t x0, int32_t x1, int32_t *lx, int32_t *rx)
{
	int i, any = 0;
	*lx = x0;
	*rx = x1;
	for (i = l->fl0; i < l->nfl; i++) {
		const FLT *f = &l->fl[i];
		if (f->y1 <= y0 || f->y0 >= y1 || f->x1 <= x0 || f->x0 >= x1)
			continue;
		any = 1;
		if (f->right) {
			if (f->x0 < *rx)
				*rx = f->x0;
		} else if (f->x1 > *lx) {
			*lx = f->x1;
		}
	}
	return any;
}

/* the first float bottom below y that is beside x0..x1 (AUTO: none) */
static int32_t next_bottom(L *l, int32_t y, int32_t x0, int32_t x1)
{
	int i;
	int32_t b = AUTO;
	for (i = l->fl0; i < l->nfl; i++) {
		const FLT *f = &l->fl[i];
		if (f->y1 > y && f->y0 <= y && f->x1 > x0 && f->x0 < x1 && (b == AUTO || f->y1 < b))
			b = f->y1;
	}
	return b;
}

/* the lowest bottom of the context's floats on a side (KW_LEFT, KW_RIGHT,
   KW_BOTH), or AUTO */
static int32_t floats_bottom(L *l, int side)
{
	int i;
	int32_t b = AUTO;
	for (i = l->fl0; i < l->nfl; i++) {
		const FLT *f = &l->fl[i];
		if ((side == KW_BOTH || (side == KW_RIGHT) == (f->right != 0)) && (b == AUTO || f->y1 > b))
			b = f->y1;
	}
	return b;
}

/* how many blocks' places (for scripts) there are so far */
static long nblocks(const L *l)
{
#ifndef EW_ST
	return l->p->nblocks;
#else
	(void) l;
	return 0;
#endif
}

/* those from b on moved by (dx, dy), with their items */
static void shift_blocks(L *l, long b, int32_t dx, int32_t dy)
{
#ifndef EW_ST
	for (; b < l->p->nblocks; b++) {
		l->p->blocks[b].x += dx;
		l->p->blocks[b].y += dy;
	}
#else
	(void) l, (void) b, (void) dx, (void) dy;
#endif
}

/* items k0..k1-1 (a collapsed border's fills) mirrored in x0..x1: a
   right-to-left table's */
static void mirror_items(L *l, long k0, long k1, int32_t x0, int32_t x1)
{
	for (; k0 < k1; k0++)
		l->p->items[k0].x = x0 + x1 - l->p->items[k0].x - l->p->items[k0].w;
}

/* items k0..k1-1 and blocks b0..b1-1 moved by (dx, dy) */
static void shift_range2(L *l, long k0, long k1, long b0, long b1, int32_t dx, int32_t dy)
{
	for (; k0 < k1 && k0 < l->p->nitems; k0++) {
		l->p->items[k0].x += dx;
		l->p->items[k0].y += dy;
	}
#ifndef EW_ST
	for (; b0 < b1 && b0 < l->p->nblocks; b0++) {
		l->p->blocks[b0].x += dx;
		l->p->blocks[b0].y += dy;
	}
#else
	(void) b0, (void) b1;
#endif
}

/* the display list from item k on moved by (dx, dy) */
static void shift_items(L *l, long k, int32_t dx, int32_t dy)
{
	for (; k < l->p->nitems; k++) {
		l->p->items[k].x += dx;
		l->p->items[k].y += dy;
	}
}

/* a box that starts a block formatting context of its own: its floats
   are its own, and it holds them */
static int own_context(const box *b)
{
	int d;
	if (b->parent == NULL || b->anon)
		return b->parent == NULL;
	if (b->parent->row || b->parent->flex || b->parent->grid || b->table || kw(b->st, EP_FLOAT) != KW_NONE || kw(b->st, EP_POSITION) == KW_ABSOLUTE ||
	    kw(b->st, EP_POSITION) == KW_FIXED)
		return 1;
	d = kw(b->st, EP_DISPLAY);
	if (d == KW_INLINE_BLOCK || d == KW_FLOW_ROOT || d == KW_TABLE_CELL || d == KW_FLEX || d == KW_GRID ||
	    d == KW_INLINE_FLEX || d == KW_INLINE_GRID || d == KW_INLINE_TABLE)
		return 1;
	return kw(b->st, EP_OVERFLOW_X) != KW_VISIBLE || kw(b->st, EP_OVERFLOW_Y) != KW_VISIBLE;
}

/* ---------------------------------------------------------------- lines */

static void reverse(long *o, uint8_t *d, long a, long b)
{
	while (a < b) {
		long t = o[a];
		uint8_t u = d[a];
		o[a] = o[b];
		d[a] = d[b];
		o[b] = t;
		d[b] = u;
		a++;
		b--;
	}
}

/* ---------------------------------------------------------------- bidirectional text

   UAX #9 with the items for its characters: a word left to right (Latin,
   L), right to left (Hebrew, R), a number (EN) or neutral (ON: punctuation,
   a picture, an inline-block), a space (WS), a bidi control (an inline
   element's unicode-bidi, CSS Writing Modes 3, 2.4.2, or one in the text:
   a gap item of no width) and a line break (B: a <br>, a newline kept).
   Its levels are worked out once a paragraph (bidi_levels), each line then
   put in order by them (visual_order). A page in visual Hebrew is in its
   order already: as it is (the HTML Standard's rendering for ISO-8859-8,
   15.3.5: unicode-bidi: isolate-override, for the whole page, as browsers
   do it) */

enum { BC_ON, BC_L, BC_R, BC_EN, BC_WS, BC_BN, BC_ISO, BC_PDI };
#define BD_MAX 125			/* UAX #9's max_depth */

/* an item's class before the explicit levels: a word's or an atom's
   direction, a control's own */
static int bidi_class(const ITEM *it)
{
	switch (it->kind) {
	case IT_WORD:
	case IT_ATOM:
		return it->dir == 1 ? BC_L : it->dir == 2 ? BC_R : it->dir == 3 ? BC_EN : BC_ON;
	case IT_SPACE:
		return BC_WS;
	case IT_GAP:
		return it->dir == BD_LRM ? BC_L : it->dir == BD_RLM ? BC_R :
		       it->dir >= BD_LRI && it->dir <= BD_FSI ? BC_ISO : it->dir == BD_PDI ? BC_PDI : BC_BN;
	}
	return BC_BN;			/* (floats, line breaks: not in it) */
}

/* the first strong direction from item k (P2: what is between an isolate
   and its PDI passed over) to the end of the paragraph or, isolated (an
   FSI's inside), its PDI: 1 left to right, 2 right to left, 0 none */
static int bidi_first_strong(const L *l, long k, long e, int isolated)
{
	int depth = 0;
	for (; k < e; k++) {
		const ITEM *it = &l->it[k];
		int c = bidi_class(it);
		if (c == BC_ISO)
			depth++;
		else if (c == BC_PDI && depth > 0)
			depth--;
		else if (c == BC_PDI && isolated)
			return 0;
		else if (depth == 0 && (c == BC_L || c == BC_R))
			return c == BC_L ? 1 : 2;
	}
	return 0;
}

/* the levels of the paragraph's items p0..p1-1 (lvl), the paragraph's
   own (plvl) from base (0 left to right, 1 right to left; -1: its first
   strong direction, unicode-bidi: plaintext): X1-X10 (the explicit
   levels and the isolating run sequences), W7, N1, N2, I1 and I2. A word
   is one character for it (word_pieces cut words where directions
   meet); W1-W6 are the words' own (a number with its signs, "$5",
   "24/10/2026"); N0, brackets, isn't done */
static void bidi_levels(L *l, long p0, long p1, int base)
{
	long n = p1 - p0, k, m, r, nr;
	uint8_t *cls, *lv, *joins, stl[BD_MAX + 2], sto[BD_MAX + 2], sti[BD_MAX + 2];
	long *match, *run0, *run1, *runof, *seq, *prev;
	int sp, oiso = 0, oemb = 0, viso = 0, para;
	if (n <= 0)
		return;
	para = base >= 0 ? base : bidi_first_strong(l, p0, p1, 0) == 2;
	for (k = p0; k < p1; k++)
		l->lv[k] = (uint8_t) (para << 7 | para);
	if (para == 1) {
		/* a right-to-left paragraph of right-to-left words and
		   neutrals alone (most of a Hebrew page): every item at level
		   1, as the rules below make it (no embedding, no number, the
		   neutrals between R and the sos and eos of an odd level, R) */
		for (k = p0; k < p1; k++) {
			const ITEM *it = &l->it[k];
			int c = bidi_class(it);
			if (c == BC_L || c == BC_EN || c == BC_ISO || c == BC_PDI || (c == BC_BN && IT_BD(it) != BD_NONE))
				break;
		}
		if (k == p1)
			return;
	}
	cls = malloc((size_t) n * 3);
	match = malloc((size_t) n * 6 * sizeof *match);
	if (cls == NULL || match == NULL) {
		free(cls);
		free(match);
		return;
	}
	lv = cls + n;
	joins = lv + n;		/* a PDI that ends a valid isolate: the run it starts goes on its initiator's sequence */
	memset(joins, 0, (size_t) n);
	run0 = match + n;
	run1 = run0 + n;
	runof = run1 + n;
	seq = runof + n;
	prev = seq + n;

	/* X1-X8: the explicit levels; an embedding's controls go (X9: BN) */
	sp = 0;
	stl[0] = (uint8_t) para;
	sto[0] = 0;
	sti[0] = 0;
	for (k = 0; k < n; k++) {
		const ITEM *it = &l->it[p0 + k];
		int c = bidi_class(it), b = IT_BD(it);
		match[k] = -1;
		lv[k] = stl[sp];
		if (b == BD_RLE || b == BD_LRE || b == BD_RLO || b == BD_LRO) {
			int nl = (b == BD_RLE || b == BD_RLO) ? (stl[sp] + 1) | 1 : (stl[sp] + 2) & ~1;
			cls[k] = BC_BN;
			if (nl <= BD_MAX && oiso == 0 && oemb == 0) {
				sp++;
				stl[sp] = (uint8_t) nl;
				sto[sp] = (uint8_t) (b == BD_RLO ? BC_R : b == BD_LRO ? BC_L : 0);
				sti[sp] = 0;
			} else if (oiso == 0) {
				oemb++;
			}
			continue;
		}
		if (b == BD_PDF) {
			cls[k] = BC_BN;
			if (oiso > 0)
				;
			else if (oemb > 0)
				oemb--;
			else if (!sti[sp] && sp > 0)
				sp--;
			continue;
		}
		if (c == BC_ISO) {
			int rtl = b == BD_RLI || (b == BD_FSI && bidi_first_strong(l, p0 + k + 1, p1, 1) == 2);
			int nl = rtl ? (stl[sp] + 1) | 1 : (stl[sp] + 2) & ~1;
			cls[k] = sto[sp] ? sto[sp] : BC_ISO;
			if (nl <= BD_MAX && oiso == 0 && oemb == 0) {
				viso++;
				sp++;
				stl[sp] = (uint8_t) nl;
				sto[sp] = 0;
				sti[sp] = 1;
				match[k] = -2;	/* (a valid one: its PDI's index when met) */
			} else {
				oiso++;
			}
			continue;
		}
		if (c == BC_PDI) {
			if (oiso > 0) {
				oiso--;
			} else if (viso > 0) {
				oemb = 0;
				while (!sti[sp])
					sp--;
				sp--;
				viso--;
				for (m = k - 1; m >= 0; m--)	/* its initiator */
					if (match[m] == -2) {
						match[m] = k;
						joins[k] = 1;
						break;
					}
			}
			lv[k] = stl[sp];
			cls[k] = sto[sp] ? sto[sp] : BC_PDI;
			continue;
		}
		cls[k] = (uint8_t) (sto[sp] && c != BC_BN ? sto[sp] : c);
	}

	/* X10: the level runs (the BN left out), joined at a valid isolate
	   and its PDI into isolating run sequences */
	nr = 0;
	for (k = 0; k < n; k++) {
		runof[k] = -1;
		if (cls[k] == BC_BN)
			continue;
		if (nr > 0 && lv[run1[nr - 1]] == lv[k] && run1[nr - 1] < k) {
			for (m = run1[nr - 1] + 1; m < k && cls[m] == BC_BN; m++)
				;
			if (m == k) {
				run1[nr - 1] = k;
				runof[k] = nr - 1;
				continue;
			}
		}
		run0[nr] = run1[nr] = k;
		runof[k] = nr++;
	}
	for (k = 0, m = -1; k < n; k++)		/* each item's one before, BN passed over */
		if (cls[k] != BC_BN) {
			prev[k] = m;
			m = k;
		}
	for (r = 0; r < nr; r++) {
		long ns = 0, q, rr = r, last, before, after;
		int lvl, sos, eos;
		if (joins[run0[r]])
			continue;	/* (in its initiator's sequence) */
		for (;;) {
			for (q = run0[rr]; q <= run1[rr]; q++)
				if (cls[q] != BC_BN)
					seq[ns++] = q;
			last = run1[rr];
			if (match[last] < 0 || runof[match[last]] < 0)
				break;
			rr = runof[match[last]];
		}
		lvl = lv[seq[0]];
		before = prev[seq[0]];
		after = -1;
		for (q = last + 1; q < n; q++)
			if (cls[q] != BC_BN) {
				after = q;
				break;
			}
		sos = ((before >= 0 && lv[before] > lvl ? lv[before] : lvl) & 1) ? BC_R : BC_L;
		if (before < 0)
			sos = ((para > lvl ? para : lvl) & 1) ? BC_R : BC_L;
		if (after < 0 || match[last] != -1)
			eos = ((para > lvl ? para : lvl) & 1) ? BC_R : BC_L;
		else
			eos = ((lv[after] > lvl ? lv[after] : lvl) & 1) ? BC_R : BC_L;
		/* W7: a number after left-to-right letters (or the start's) is
		   theirs */
		{
			int strong = sos;
			for (q = 0; q < ns; q++) {
				int c = cls[seq[q]];
				if (c == BC_L || c == BC_R)
					strong = c;
				else if (c == BC_EN && strong == BC_L)
					cls[seq[q]] = BC_L;
			}
		}
		/* N1, N2: neutrals between two of one direction (a number as
		   right to left) take it, else the embedding's */
		for (q = 0; q < ns; q++) {
			long e;
			int a, b, c = cls[seq[q]];
			if (c != BC_ON && c != BC_WS && c != BC_ISO && c != BC_PDI)
				continue;
			for (e = q; e < ns && (cls[seq[e]] == BC_ON || cls[seq[e]] == BC_WS || cls[seq[e]] == BC_ISO ||
					       cls[seq[e]] == BC_PDI); e++)
				;
			a = q > 0 ? (cls[seq[q - 1]] == BC_L ? BC_L : BC_R) : sos;
			b = e < ns ? (cls[seq[e]] == BC_L ? BC_L : BC_R) : eos;
			for (; q < e; q++)
				cls[seq[q]] = (uint8_t) (a == b ? a : (lvl & 1) ? BC_R : BC_L);
			q--;
		}
		/* I1, I2 */
		for (q = 0; q < ns; q++) {
			int c = cls[seq[q]], v = lv[seq[q]];
			if (!(v & 1))
				v += c == BC_R ? 1 : c == BC_EN ? 2 : 0;
			else
				v += c == BC_L || c == BC_EN ? 1 : 0;
			lv[seq[q]] = (uint8_t) (v > BD_MAX + 1 ? BD_MAX + 1 : v);
		}
	}
	for (k = 0; k < n; k++)
		l->lv[p0 + k] = (uint8_t) (para << 7 | (cls[k] == BC_BN ? (k > 0 ? l->lv[p0 + k - 1] & 0x7F : para) : lv[k]));
	free(cls);
	free(match);
}

/* the levels of every paragraph of the items (a line break ends one),
   into l->lv (left NULL when out of memory: left to right) */
static void bidi_paragraphs(L *l, int base)
{
	long k, p0 = 0;
	if ((l->lv = malloc((size_t) (l->nit > 0 ? l->nit : 1))) == NULL)
		return;
	for (k = 0; k <= l->nit; k++)
		if (k == l->nit || l->it[k].kind == IT_BREAK) {
			bidi_levels(l, p0, k, base);
			if (k < l->nit)
				l->lv[k] = (uint8_t) (base > 0 ? 0x81 : 0);
			p0 = k + 1;
		}
}

/* the items i..j-1 of a line in the order they are drawn (bidi_levels'
   levels): its spaces and controls at its end at the paragraph's level
   (L1), the runs at each level or above reversed, from the highest (L2);
   a word drawn right to left (its level odd) is DLF_RTL */
static void visual_order(L *l, long i, long j, int bidi, long *ord)
{
	long k, n = j - i, s, e;
	int top = 0, v;
	uint8_t *lv;
	for (k = 0; k < n; k++) {
		ord[k] = i + k;
		l->it[i + k].flags &= (uint8_t) ~DLF_RTL;
	}
	if (!bidi || l->visual || l->lv == NULL || n <= 0 || (lv = malloc((size_t) n)) == NULL)
		return;
	for (k = 0; k < n; k++)
		lv[k] = l->lv[i + k] & 0x7F;
	for (k = n - 1; k >= 0; k--) {
		const ITEM *it = &l->it[i + k];
		if (it->kind != IT_SPACE && !IT_BD(it) && it->kind != IT_FLOAT)
			break;
		lv[k] = l->lv[i + k] >> 7;
	}
	for (k = 0; k < n; k++) {
		if ((lv[k] & 1) && l->it[i + k].kind == IT_WORD)
			l->it[i + k].flags |= DLF_RTL;	/* (a space is drawn the same either way) */
		if (lv[k] > top)
			top = lv[k];
	}
	for (v = top; v >= 1; v--)
		for (s = 0; s < n; s = e + 1) {
			while (s < n && lv[s] < v)
				s++;
			if (s >= n)
				break;
			for (e = s; e + 1 < n && lv[e + 1] >= v; e++)
				;
			reverse(ord, lv, s, e);
		}
	free(lv);
}

/* a picture's item in the display list */
static void frame_items(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t h);
#ifndef EW_ST	/* (image maps: a new feature, not in the frozen ST edition) */
static void map_items(L *l, const dnode *n, int32_t x, int32_t y, int32_t w, int32_t h);
#endif

static void image_item(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t link, ew_font *f,
		       int flags, unsigned alpha)
{
	dl_item *d;
	NEVER_PAD(w < -100000, PAD_IMAGE_ITEM);
	/* a picture whose own visibility is hidden isn't drawn, as its text
	   isn't (an inline one's item is passed over; a block or a flex
	   item's comes here: atarimania.com's Systems panel, invisible
	   below the page, drew its pictures over the news) */
	if (!b->anon && kw(b->st, EP_VISIBILITY) != KW_VISIBLE)
		return;
	if (b->frame) {
		frame_items(l, b, x, y, w, h);
		return;
	}
	d = dl_add(l);
	if (d == NULL)
		return;
	d->type = DL_IMAGE;
	d->x = x;
	d->y = y;
	d->w = w;
	d->h = h;
	d->link = link;
	d->img = BX(b)->img;
	d->ctl = b->ctl;
	d->flags = (uint8_t) flags;
	d->text = b->text;	/* its alt text, while it comes */
	d->len = b->len;
	d->font = f;
	d->rgb = (uint32_t) alpha << 24 | 0x606060;	/* its opacity; its alt text's colour */
#ifndef EW_ST
	d->node = b->n;
#endif
#ifndef EW_ST
	if (b->n != NULL && b->n->nattr > 0)
		map_items(l, b->n, x, y, w, h);
#endif
}

#ifndef EW_ST
/* an image map (the HTML Standard, 4.8.13): the <map> whose name (or id)
   usemap names after its '#', or NULL */
static inline __attribute__((always_inline)) int named(const dnode *n, const char *name, size_t len)
{
	size_t nl;
	const char *t = n->type == DN_ELEMENT && n->e.name != NULL ? ec_atom_text(n->e.name, &nl) : NULL;
	return t != NULL && nl == len && memcmp(t, name, len) == 0;
}

static dnode *map_named(dnode *n, const char *name)
{
	NEVER_PAD(name == (const char *) 1, PAD_MAP_NAMED);
	for (; n != NULL; n = n->next) {
		if (n->type == DN_ELEMENT) {
			const char *v;
			dnode *m;
			if (named(n, "map", 3) &&
			    (((v = dn_attr(n, "name")) != NULL && strcmp(v, name) == 0) ||
			     ((v = dn_attr(n, "id")) != NULL && strcmp(v, name) == 0)))
				return n;
			if (n->first != NULL && (m = map_named(n->first, name)) != NULL)
				return m;
		}
	}
	return NULL;
}

/* an area's coords: up to max numbers (CSS px), separated by commas or
   spaces; how many */
static __attribute__((noinline)) int area_coords(const char *s, int32_t *v, int max)
{
	int n = 0;
	NEVER_PAD(s == (const char *) 1, PAD_AREA_COORDS);
	while (s != NULL && *s && n < max) {
		char *e;
		long x;
		while (*s == ',' || *s == ' ' || *s == '\t' || *s == '\n' || *s == '\r' || *s == ';')
			s++;
		if (!*s)
			break;
		x = strtol(s, &e, 10);
		if (e == s)
			break;
		v[n++] = (int32_t) (x < -100000 ? -100000 : x > 100000 ? 100000 : x);
		while (*e && *e != ',' && *e != ' ' && *e != '\t' && *e != '\n' && *e != '\r' && *e != ';')
			e++;	/* (a number's fraction or units: its whole part taken) */
		s = e;
	}
	return n;
}

/* the areas of the map n's usemap names, over its picture at (x, y),
   w x h: each with an href an item drawn not at all, its link's, at the
   box of its shape (a circle's square, a polygon's bounding box); the
   first in the document is the one a click takes where two meet, so they
   go in last to first (page_link_at asks the last first) */
static __attribute__((noinline)) void map_items(L *l, const dnode *n, int32_t x, int32_t y, int32_t w, int32_t h)
{
	const char *u = n != NULL ? dn_attr(n, "usemap") : NULL;
	dnode *m, *a, *list[64];
	int k = 0;
	NEVER_PAD(w < -100000, PAD_MAP_ITEMS);
	if (u == NULL || *u != '#' || u[1] == 0 || (m = map_named(l->p->d->html, u + 1)) == NULL)
		return;
	/* (its areas, in the document's order, inside other elements too) */
	for (a = m->first; a != NULL && k < (int) (sizeof list / sizeof *list);) {
		int area = named(a, "area", 4);
		if (area)
			list[k++] = a;
		if (a->first != NULL && a->type == DN_ELEMENT && !area)
			a = a->first;
		else {
			while (a != NULL && a->next == NULL && a != m)
				a = a->parent;
			if (a == NULL || a == m)
				break;
			a = a->next;
		}
	}
	while (k-- > 0) {
		const char *dl, *tg, *href = link_attrs(list[k], &dl, &tg), *shape = dn_attr(list[k], "shape");
		int32_t c[64], ax, ay, ax1, ay1;
		int nc = area_coords(dn_attr(list[k], "coords"), c, 64), i;
		dl_item *d;
		if (href == NULL)
			continue;	/* (no href: a hole in the map, nothing to follow) */
		if (shape != NULL && (strcasecmp(shape, "default") == 0)) {
			ax = 0, ay = 0, ax1 = w, ay1 = h;
		} else if (shape != NULL && (strcasecmp(shape, "circle") == 0 || strcasecmp(shape, "circ") == 0)) {
			if (nc < 3)
				continue;
			ax = dev(l, EC_FX(c[0] - c[2])), ay = dev(l, EC_FX(c[1] - c[2]));
			ax1 = dev(l, EC_FX(c[0] + c[2])), ay1 = dev(l, EC_FX(c[1] + c[2]));
		} else if (shape != NULL && (strcasecmp(shape, "poly") == 0 || strcasecmp(shape, "polygon") == 0)) {
			if (nc < 6)
				continue;
			ax = ax1 = c[0], ay = ay1 = c[1];
			for (i = 2; i + 1 < nc; i += 2) {
				ax = c[i] < ax ? c[i] : ax, ax1 = c[i] > ax1 ? c[i] : ax1;
				ay = c[i + 1] < ay ? c[i + 1] : ay, ay1 = c[i + 1] > ay1 ? c[i + 1] : ay1;
			}
			ax = dev(l, EC_FX(ax)), ay = dev(l, EC_FX(ay)), ax1 = dev(l, EC_FX(ax1)), ay1 = dev(l, EC_FX(ay1));
		} else {	/* rect, rectangle, or none named */
			if (nc < 4)
				continue;
			ax = dev(l, EC_FX(c[0] < c[2] ? c[0] : c[2])), ay = dev(l, EC_FX(c[1] < c[3] ? c[1] : c[3]));
			ax1 = dev(l, EC_FX(c[0] < c[2] ? c[2] : c[0])), ay1 = dev(l, EC_FX(c[1] < c[3] ? c[3] : c[1]));
		}
		ax = ax < 0 ? 0 : ax, ay = ay < 0 ? 0 : ay, ax1 = ax1 > w ? w : ax1, ay1 = ay1 > h ? h : ay1;
		if (ax1 <= ax || ay1 <= ay || (d = dl_add(l)) == NULL)
			continue;
		d->type = DL_FILL;
		d->x = x + ax;
		d->y = y + ay;
		d->w = ax1 - ax;
		d->h = ay1 - ay;
		d->rgb = 0;	/* (drawn not at all: there for the pointer and clicks) */
		d->flags = DLF_AREA;
		d->link = add_link(l, href, dl, tg);
#ifndef EW_ST
		d->node = list[k];
#endif
	}
}

#endif

/* ---------------------------------------------------------------- frames */

/* frame id's page w x h (LAYOUT_OPT.frame_page), kept with the page
   (page.kids): the one made already when a block is laid out twice */
static page *kid_page(L *l, int id, int32_t w, int32_t h, int *made)
{
	page *p = l->p, *k;
	int i;
	*made = 0;
	for (i = 0; i < p->nkids; i++) {
		k = p->kids[i];
		if (k->fno == id && k->width == w && k->opt.height == h)
			return k;
	}
	if (p->opt.frame_page == NULL)
		return NULL;
	if (p->nkids == p->kidcap) {
		int cap = p->kidcap ? p->kidcap * 2 : 4;
		page **n = realloc(p->kids, (size_t) cap * sizeof *n);
		if (n == NULL)
			return NULL;
		p->kids = n;
		p->kidcap = cap;
	}
	k = p->opt.frame_page(p->opt.ud, id, w, h);
	if (k == NULL)
		return NULL;
	k->fno = id;
	p->kids[p->nkids++] = k;
	*made = 1;
	return k;
}

/* a frame's page's link j the page's own: its number (dl_item.link), the
   frame it is in (page.lfr: its own frame's, else id) */
static uint16_t kid_link(L *l, const page *k, int j, int id)
{
	page *p = l->p;
	const char *s = k->links[j], *dl = NULL, *tg;
	size_t hn = strlen(s);
	uint16_t n;
	if (s[hn + 1])
		dl = s + hn + 2;
	tg = s + hn + 2;
	tg += strlen(tg) + 1;
	n = add_link(l, s, dl, *tg ? tg : NULL);
	if (n == 0)
		return 0;
	if (p->lfr == NULL) {
		if ((p->lfr = calloc((size_t) p->linkcap, sizeof *p->lfr)) == NULL)
			return n;	/* (the page's own, as it can) */
	}
	p->lfr[n - 1] = (uint16_t) (k->lfr != NULL && k->lfr[j] ? k->lfr[j] : id);
	return n;
}

/* frame page k's items into the page at (dx, dy) within the frame's box
   (l->ovf, its clip, w x h), in the order they are drawn (its positioned
   boxes over the rest): its clips, boxes that scroll, links and controls
   the page's own; each item's element the frame's (n: a click in it is on
   the frame, for the page's scripts, which don't reach into it). Its
   canvas's picture as big as the frame at least */
static void splice(L *l, const page *k, int32_t dx, int32_t dy, int id, dnode *n, int32_t w, int32_t h)
{
	page *p = l->p;
	long *map = NULL, r;
	uint16_t *lmap = NULL, *cmap = NULL;
	unsigned cbase = (unsigned) p->nclips;
	int sbase = p->nscr, j;
	uint16_t ovf = l->ovf;
	if (k->nitems == 0)
		return;
	if (cbase + (unsigned long) k->nclips > 65535 || p->nscr + k->nscr > 32767)
		return;	/* (as many as can be: not shown) */
	map = malloc((size_t) k->nitems * sizeof *map);
	lmap = calloc((size_t) k->nlinks + 1, sizeof *lmap);
	cmap = calloc((size_t) k->nctls + 1, sizeof *cmap);
	if (map == NULL || lmap == NULL || cmap == NULL) {
		l->fail = 1;
		goto out;
	}
	for (r = 0; r < k->nitems; r++) {
		long i = page_drawn(k, r);
		const dl_item *s = &k->items[i];
		dl_item *d = dl_add(l);
		if (d == NULL)
			goto out;
		*d = *s;
		map[i] = p->nitems - 1;
		d->x += dx;
		d->y += dy;
		d->clip = s->clip ? (uint16_t) (s->clip + cbase) : ovf;
		if (s->link) {
			if (lmap[s->link] == 0)
				lmap[s->link] = kid_link(l, k, s->link - 1, id);
			d->link = lmap[s->link];
		}
		if (s->ctl) {
			if (cmap[s->ctl] == 0)
				cmap[s->ctl] = add_ctl(l, k->ctls[s->ctl - 1]);
			d->ctl = cmap[s->ctl];
		}
		if (s->type == DL_SBAR)
			d->len = s->len + (uint32_t) sbase;
#ifndef EW_ST
		d->node = n;
#endif
		if (i == k->cbg) {
			d->w = d->w > w ? d->w : w;
			d->h = d->h > h ? d->h : h;
		}
	}
	/* its clips, numbered on from the page's */
	if (k->nclips > 0) {
		long need = p->nclips + k->nclips;
		if (need > p->clipcap) {
			long *c = realloc(p->clips, (size_t) need * sizeof *c);
			if (c == NULL) {
				l->fail = 1;
				goto out;
			}
			p->clips = c;
			p->clipcap = need;
		}
		for (j = 0; j < k->nclips; j++)
			p->clips[p->nclips++] = map[k->clips[j]];
	}
	/* its boxes that scroll */
	for (j = 0; j < k->nscr; j++) {
		struct pg_scroll *sc;
		if (p->nscr == p->scrcap) {
			int cap = p->scrcap ? p->scrcap * 2 : 8;
			struct pg_scroll *ns = realloc(p->scr, (size_t) cap * sizeof *ns);
			if (ns == NULL) {
				l->fail = 1;
				goto out;
			}
			p->scr = ns;
			p->scrcap = cap;
		}
		sc = &p->scr[p->nscr++];
		*sc = k->scr[j];
		sc->clip = map[sc->clip];
		sc->bar[0] = sc->bar[0] >= 0 ? map[sc->bar[0]] : -1;
		sc->bar[1] = sc->bar[1] >= 0 ? map[sc->bar[1]] : -1;
	}
out:
	free(map);
	free(lmap);
	free(cmap);
}

/* a frame's (or an iframe's) box, w x h at (x, y): its page in it, which
   scrolls (its bars the AES's, as a box's that scrolls: scroller) but
   with scrolling=no; its canvas's colour under it when it has one, else
   what is under the frame shows through, as in a browser */
static void frame_box(L *l, box *b, dnode *n, int id, int32_t x, int32_t y, int32_t w, int32_t h)
{
	uint16_t ovf = l->ovf;
	const char *sc = dn_attr(n, "scrolling");
	int bars = sc == NULL || !(contains_ci(sc, strlen(sc), "no") || contains_ci(sc, strlen(sc), "off"));
	page *k;
	long ck;
	int made;
	if (w <= 0 || h <= 0 || id <= 0)
		return;
	ck = clip_open(l);
	if (ck < 0)
		return;
	clip_set(l, ck, 1, 1, x, y, w, h);
	k = kid_page(l, id, w, h, &made);
	if (k != NULL && bars && k->height > h && w > 2 * PAGE_SBAR(l->p)) {
		/* taller than the frame: laid out again beside its bar, as a
		   browser does (no bar across for the bar's own width); the
		   first one gone when it was made for this */
		int made2;
		page *k2 = kid_page(l, id, w - PAGE_SBAR(l->p), h, &made2);
		if (k2 != NULL) {
			page *p = l->p;
			if (made && made2 && p->nkids >= 2 && p->kids[p->nkids - 2] == k) {
				page_free(k);
				p->kids[p->nkids - 2] = k2;
				p->nkids--;
			}
			k = k2;
		}
	}
	if (k != NULL) {
		if (k->bg_set)
			fill(l, x, y, w, h, 0xff000000 | k->bg);
		splice(l, k, x, y, id, n, w, h);
	}
	l->ovf = ovf;
	if (k != NULL && bars) {
		box fb;
		if (b == NULL) {
			memset(&fb, 0, sizeof fb);	/* (a frameset's frame: its element, for scroller) */
			fb.n = n;
			b = &fb;
		}
		scroller(l, b, ck, 1, 1, x + k->right, y + k->height);
	}
}

static void frame_items(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t h)
{
	frame_box(l, b, b->n, (int) (intptr_t) BX(b)->img, x, y, w, h);
}

#define FS_MAX 32		/* rows or columns a frameset has at most */

/* a frameset's rows or cols (the HTML Standard's rules for parsing a list
   of dimensions, 2.3.4.6, and converting it to pixel values, 15.6.2): n
   sizes (device px) that fill len between them; 1 at least ("*") */
static int fs_sizes(L *l, const char *v, int32_t len, int32_t *out)
{
	int32_t val[FS_MAX];
	uint8_t kind[FS_MAX];		/* 0 absolute (CSS px), 1 percent, 2 relative */
	int n = 0, i;
	int64_t abs = 0, pct = 0, rel = 0, left = len, sum = 0;
	while (v != NULL && *v && n < FS_MAX) {
		const char *e = v;
		int32_t num = 0, got = 0;
		while (*e && *e != ',')
			e++;
		while (v < e && (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r'))
			v++;
		while (v < e && *v >= '0' && *v <= '9') {
			if (num < 100000)
				num = num * 10 + (*v - '0');
			got = 1;
			v++;
		}
		while (v < e && (*v == '.' || (*v >= '0' && *v <= '9') || *v == ' '))
			v++;	/* (a fraction: left out) */
		kind[n] = (uint8_t) (v < e && *v == '%' ? 1 : v < e && *v == '*' ? 2 : 0);
		val[n] = kind[n] == 2 && !got ? 1 : num;
		n++;
		v = *e ? e + 1 : e;
	}
	if (n == 0) {
		kind[0] = 2;
		val[n++] = 1;
	}
	for (i = 0; i < n; i++) {
		if (kind[i] == 0)
			abs += out[i] = dev(l, val[i] << 10);
		else if (kind[i] == 1)
			pct += out[i] = (int32_t) ((int64_t) len * val[i] / 100);
		else
			rel += val[i];
	}
	/* the absolute first, then the percentages, then the relative share
	   what is left (each made smaller in proportion when it doesn't fit) */
	if (abs > left && abs > 0)
		for (i = 0; i < n; i++)
			if (kind[i] == 0)
				out[i] = (int32_t) (out[i] * left / abs);
	left = abs > left ? 0 : left - abs;
	if (pct > left && pct > 0)
		for (i = 0; i < n; i++)
			if (kind[i] == 1)
				out[i] = (int32_t) (out[i] * left / pct);
	left = pct > left ? 0 : left - pct;
	for (i = 0; i < n; i++)
		if (kind[i] == 2)
			out[i] = rel > 0 ? (int32_t) (left * val[i] / rel) : 0;
	/* (what rounding leaves, or what nothing relative takes: the last's) */
	for (i = 0; i < n; i++)
		sum += out[i];
	out[n - 1] += (int32_t) (len - sum);
	if (out[n - 1] < 0)
		out[n - 1] = 0;
	return n;
}

/* a frameset's frames and the framesets in it, laid out in w x h at (x,
   y), a border bw device px wide between them; the depth it is in */
static void frameset_layout(L *l, dnode *fs, int32_t x, int32_t y, int32_t w, int32_t h, int32_t bw, int depth)
{
	int32_t rh[FS_MAX], cw[FS_MAX];
	int nr, nc, cell = 0, r, c, i;
	const char *v;
	dnode *k;
	if (depth > 8 || stopped(l))
		return;
	/* its border: its own border or frameborder attribute, else the
	   frameset's it is in */
	if ((v = dn_attr(fs, "border")) != NULL || (v = dn_attr(fs, "framespacing")) != NULL)
		bw = dev(l, attr_px(fs, dn_attr(fs, "border") != NULL ? "border" : "framespacing") << 10);
	else if ((v = dn_attr(fs, "frameborder")) != NULL)
		bw = (contains_ci(v, strlen(v), "no") || (v[0] == '0' && v[1] == 0)) ? 0 : bw > 0 ? bw : dev(l, 4 << 10);
	nr = fs_sizes(l, dn_attr(fs, "rows"), h, rh);
	nc = fs_sizes(l, dn_attr(fs, "cols"), w, cw);
	if (bw * (nr - 1) >= h || bw * (nc - 1) >= w)
		bw = 0;
	if (bw > 0) {
		/* the room the borders take, from the last row and column */
		nr = fs_sizes(l, dn_attr(fs, "rows"), h - bw * (nr - 1), rh);
		nc = fs_sizes(l, dn_attr(fs, "cols"), w - bw * (nc - 1), cw);
	}
	for (k = fs->first; k != NULL && cell < nr * nc; k = k->next) {
		int32_t cx = x, cy = y;
		if (k->type != DN_ELEMENT || (k->tag != T_FRAME && k->tag != T_FRAMESET))
			continue;
		r = cell / nc;
		c = cell % nc;
		for (i = 0; i < r; i++)
			cy += rh[i] + bw;
		for (i = 0; i < c; i++)
			cx += cw[i] + bw;
		if (k->tag == T_FRAMESET)
			frameset_layout(l, k, cx, cy, cw[c], rh[r], bw, depth + 1);
		else if (l->p->opt.frame != NULL)
			frame_box(l, NULL, k, l->p->opt.frame(l->p->opt.ud, k), cx, cy, cw[c], rh[r]);
		cell++;
	}
	/* the borders between them: grey, a lighter edge and a darker */
	if (bw > 0) {
		int32_t at = y;
		for (r = 0; r + 1 < nr; r++) {
			at += rh[r];
			fill(l, x, at, w, bw, 0xffc0c0c0);
			fill(l, x, at, w, 1, 0xffe8e8e8);
			fill(l, x, at + bw - 1, w, 1, 0xff808080);
			at += bw;
		}
		at = x;
		for (c = 0; c + 1 < nc; c++) {
			at += cw[c];
			fill(l, at, y, bw, h, 0xffc0c0c0);
			fill(l, at, y, 1, h, 0xffe8e8e8);
			fill(l, at + bw - 1, y, 1, h, 0xff808080);
			at += bw;
		}
	}
}

/* a CSS length of a gradient (22.10 px) in device px, 22.10 */
static ec_fx dev_fx(L *l, ec_fx v)
{
	return (ec_fx) ((int64_t) v * l->zoom >> 10);
}

/* a gradient as the canvas draws it: its lengths in device px,
   currentcolor the element's colour; NULL when out of memory */
static const ec_grad *grad_dev(L *l, const ec_style *s, const ec_grad *g)
{
	ec_grad *r = amalloc(l->a, sizeof *r + g->n * sizeof r->s[0]);
	uint32_t cur = color(s, EP_COLOR);
	int i;
	if (r == NULL) {
		l->fail = 1;
		return NULL;
	}
	memcpy(r, g, sizeof *r + g->n * sizeof r->s[0]);
	r->x.px = dev_fx(l, g->x.px);
	r->y.px = dev_fx(l, g->y.px);
	r->rx.px = dev_fx(l, g->rx.px);
	r->ry.px = dev_fx(l, g->ry.px);
	for (i = 0; i < g->n; i++) {
		if (g->s[i].flags & EC_GS_CUR)
			r->s[i].argb = cur;
		if (g->type != EC_GRAD_CONIC)
			r->s[i].at.px = dev_fx(l, g->s[i].at.px);
	}
	return r;
}

/* a background picture (the first layer's url()) or gradient: its item,
   here in the painting order, with the picture's size in CSS px in x and
   y (a gradient's 0 x 0: none of its own) until bg_place puts it where
   the box is; -1: none */
static long bg_item(L *l, const ec_style *s, dnode *n)
{
	const ec_str *u;
	void *h;
	int32_t iw = 0, ih = 0;
	dl_item *d;
	if (s != NULL && EC_K(s, EP_BACKGROUND_IMAGE) == EK_IMAGE) {
		const ec_grad *g = grad_dev(l, s, EC_V(s, EP_BACKGROUND_IMAGE).p);
		if (g == NULL || (d = dl_add(l)) == NULL)
			return -1;
		d->type = DL_GRAD;
		d->img = (void *) g;
		d->rgb = (uint32_t) l->alpha << 24;	/* its box's opacity */
		d->flags = DLF_TILE;
#ifndef EW_ST
		d->node = n;
#endif
		return l->p->nitems - 1;
	}
	if (s == NULL || EC_K(s, EP_BACKGROUND_IMAGE) != EK_PTR || l->p->opt.image == NULL)
		return -1;
	u = EC_V(s, EP_BACKGROUND_IMAGE).p;
	if (u == NULL || u->len == 0)
		return -1;
	h = l->p->opt.image(l->p->opt.ud, u->s, 1, &iw, &ih);
	if (iw < 0 && ih < 0)
		iw = -iw, ih = -ih;	/* (proportions alone: its size on 300 wide) */
	if (h == NULL)
		return -1;
	d = dl_add(l);
	if (d == NULL)
		return -1;
	d->type = DL_IMAGE;
	d->img = h;
	d->rgb = (uint32_t) l->alpha << 24;	/* its box's opacity */
	/* its size not known yet: placed again when it is (a known one,
	   a data: picture's or one already here, needs no new layout) */
	d->flags = DLF_TILE | (iw > 0 && ih > 0 ? 0 : DLF_NOSIZE | DLF_ALT);
	d->x = iw;
	d->y = ih;
#ifndef EW_ST
	d->node = n;
#endif
	return l->p->nitems - 1;
}

/* the background picture or gradient at item i over a box's border box
   (x, y, w, h), by its background-size, -position and -repeat, drawn
   short of it by the insets in (left, top, right, bottom: the box
   background-clip names) or NULL; a picture whose file hasn't come yet:
   over the box, nothing drawn, and the page laid out again when it has */
static void bg_place(L *l, long i, const ec_style *s, int32_t x, int32_t y, int32_t w, int32_t h,
		     int32_t bl, int32_t bt, int32_t br, int32_t bb, const int32_t *in)
{
	dl_item *d;
	dl_tile *t;
	int32_t iw, ih, pw = w - bl - br, ph = h - bt - bb, ph0 = ph, tw, th, ox, oy, x1, y1;
	int rep, sw, grad, grow = 0;
	if (i < 0 || l->fail)
		return;
	d = &l->p->items[i];
	grad = d->type == DL_GRAD;
	iw = d->x;
	ih = d->y;
	d->x = x;
	d->y = y;
	d->w = w > 0 ? w : 0;
	d->h = h > 0 ? h : 0;
	if (!grad && (iw <= 0 || ih <= 0))
		return;
	if (!grad)
		d->flags = DLF_TILE | DLF_ALT;	/* (nothing to draw) */
	if (w <= 0)
		return;		/* (a box of no height yet may grow: a row stretches its
				   cells, apollo-computer.com's empty first cell of its
				   menu under its start picture, a V4SA tester, 18 Nov 2026) */
	if (pw <= 0)
		pw = 1;
	if (ph <= 0)
		ph = 1;
	iw = dev(l, iw << 10);
	ih = dev(l, ih << 10);
	if (iw <= 0)
		iw = 1;
	if (ih <= 0)
		ih = 1;
	sw = EC_K(s, EP_BACKGROUND_SIZE_W) == EK_KW ? EC_V(s, EP_BACKGROUND_SIZE_W).i : 0;
	if (grad) {
		/* no size of its own: the area's, in each way the size doesn't
		   give (CSS Images 3, 5.3, the default sizing algorithm; cover
		   and contain alike) */
		tw = sw == KW_COVER || sw == KW_CONTAIN ? AUTO : len(l, s, EP_BACKGROUND_SIZE_W, pw);
		th = sw == KW_COVER || sw == KW_CONTAIN ? AUTO : len(l, s, EP_BACKGROUND_SIZE_H, ph);
		if (tw == AUTO)
			tw = pw;
		if (th == AUTO) {
			th = ph0 > 0 ? ph0 : 0;
			grow = 1;
		}
	} else if (sw == KW_COVER || sw == KW_CONTAIN) {
		/* as large as covers the area, or as fits in it */
		int wide = (int64_t) pw * ih > (int64_t) ph * iw;
		if (wide == (sw == KW_COVER)) {
			tw = pw;
			th = (int32_t) ((int64_t) ih * pw / iw);
		} else {
			th = ph;
			tw = (int32_t) ((int64_t) iw * ph / ih);
		}
	} else {
		tw = len(l, s, EP_BACKGROUND_SIZE_W, pw);
		th = len(l, s, EP_BACKGROUND_SIZE_H, ph);
		if (tw == AUTO && th == AUTO) {
			tw = iw;
			th = ih;
		} else if (tw == AUTO) {
			tw = (int32_t) ((int64_t) iw * th / ih);
		} else if (th == AUTO) {
			th = (int32_t) ((int64_t) ih * tw / iw);
		}
	}
	if (tw < 1)
		tw = 1;
	if (th < 1 && !grow)
		th = 1;
	/* in the padding box: a percentage is of the room the tile leaves */
	ox = x + bl + len0(l, s, EP_BACKGROUND_POSITION_X, pw - tw);
	oy = y + bt + len0(l, s, EP_BACKGROUND_POSITION_Y, ph - th);
	t = amalloc(l->a, sizeof *t);
	if (t == NULL) {
		l->fail = 1;
		return;
	}
	rep = kw(s, EP_BACKGROUND_REPEAT);
	t->rx = (uint8_t) (rep != KW_NO_REPEAT && rep != KW_REPEAT_Y);
	t->ry = (uint8_t) (rep != KW_NO_REPEAT && rep != KW_REPEAT_X);
	t->w = tw;
	t->h = th;
	t->grow = (uint8_t) grow;
	/* drawn in the border box (or the box it is clipped to), and only
	   where the tiles are */
	x1 = x + w;
	y1 = y + h;
	if (in != NULL) {
		x += in[0];
		y += in[1];
		x1 -= in[2];
		y1 -= in[3];
	}
	if (!t->rx) {
		if (ox > x)
			x = ox;
		if (ox + tw < x1)
			x1 = ox + tw;
	}
	if (!t->ry) {
		if (oy > y)
			y = oy;
		if (oy + th < y1)
			y1 = oy + th;
	}
	if (x1 <= x || (y1 < y && !grow))
		return;
	if (y1 < y)
		y1 = y;
	d->x = x;
	d->y = y;
	d->w = x1 - x;
	d->h = y1 - y;
	t->dx = ox - x;
	t->dy = oy - y;
	d->tile = t;
	d->flags = DLF_TILE;
}

/* a form control's own ground (its frame's, or its block's when the page
   sizes or pads it, or gives it a border and no ground: styled_ctl's 1
   and 3) */
static uint32_t ctl_ground(L *l, const box *b)
{
	const fctl *c = l->p->ctls[b->ctl - 1];
	return c->disabled ? 0xfff0f0f0 : !form_typed(c) && c->kind != FC_CHECKBOX ? 0xffe0e0e0 : 0xffffffff;
}

/* a form control: its frame, then its content as an item drawn from
   its state */
static void control_item(L *l, ITEM *it, int32_t x, int32_t y, int32_t h, int32_t base)
{
	box *b = it->atom;
	fctl *c = l->p->ctls[b->ctl - 1];
	dl_item *d;
	int framed = c->kind != FC_RADIO && b->frame < 2;
	int32_t in = framed ? 1 : 0;
	if (framed) {
		/* its frame round its block's padding when the page sizes or
		   pads it (its block draws the ground) */
		uint32_t edge = fade(0xff808080, it->alpha);
		int32_t fx = x, fy = y, fw = it->w, fh = h;
		if (b->frame == 1) {
			int32_t pl = len0(l, b->st, EP_PADDING_LEFT, AUTO), pt = len0(l, b->st, EP_PADDING_TOP, AUTO);
			fx -= pl;
			fy -= pt;
			fw += pl + len0(l, b->st, EP_PADDING_RIGHT, AUTO);
			fh += pt + len0(l, b->st, EP_PADDING_BOTTOM, AUTO);
		} else {
			fill(l, x, y, it->w, h, fade(ctl_ground(l, b), it->alpha));
		}
		fill(l, fx, fy, fw, 1, edge);
		fill(l, fx, fy + fh - 1, fw, 1, edge);
		fill(l, fx, fy, 1, fh, edge);
		fill(l, fx + fw - 1, fy, 1, fh, edge);
	}
	d = dl_add(l);
	if (d == NULL)
		return;
	d->type = DL_CTL;
#ifndef EW_ST
	d->node = c->n;
#endif
	d->x = x + in;
	d->y = y + in;
	d->w = it->w - 2 * in;
	d->h = h - 2 * in;
	d->base = (int16_t) (base - d->y);
	/* its text in its colour; the rest of it as solid as its opacity
	   (browsers draw a box's tick and the like in colours of their own) */
	/* (a box's tick on its own white ground: dark, whatever the page's
	   text, as browsers draw it) */
	d->ink = c->disabled ? fade(0xff808080, it->alpha) :
		 c->kind == FC_CHECKBOX ? fade(0xff000000, it->alpha) : it->color;
	d->rgb = (uint32_t) it->alpha << 24 | (d->ink & 0xffffff);
	d->flags = it->flags & DLF_NOHIT;
	{
		/* a field's text where the page aligns it (webdriveruniversity.com's
		   Login Portal: centred); left, start and justify as it was */
		int ta = kw(b->st, EP_TEXT_ALIGN);
		if (ta == KW_CENTER || ta == KW_WEBKIT_CENTER)
			d->flags |= DLF_CENTRE;
		else if (ta == KW_RIGHT || (ta == KW_END && kw(b->st, EP_DIRECTION) != KW_RTL))
			d->flags |= DLF_RIGHT;
	}
	d->font = it->font;
	d->ctl = b->ctl;
	d->link = it->link;
	if (c->kind == FC_TEXTAREA)
		d->len = (uint32_t) line_height(l, b->st, it->font);
}

/* an atom on its line (base: the line's baseline; its asc and desc are
   from there, its sup or sub's shift in them, as a word's are) */
static void draw_atom(L *l, ITEM *it, int32_t x, int32_t base)
{
	box *b = it->atom;
	int32_t h = it->asc + it->desc, y = base - it->asc;
	if (b->atom == AT_IMAGE) {
		int32_t iw, ih;
		int guess = image_size(l, b, &iw, &ih), sized = iw > 0 && ih > 0;
		/* with no size yet: its alt text, drawn below, and its place for
		   the picture to be fetched (DLF_ALT: nothing drawn) */
		image_item(l, b, x, y, sized ? iw : it->w, sized ? ih : h, it->link, it->font,
			   (guess ? DLF_NOSIZE : 0) | (sized ? 0 : DLF_ALT) | (it->flags & DLF_NOHIT), it->alpha);
		if (sized)
			return;
	}
	if (b->atom == AT_CONTROL && b->ctl) {
		control_item(l, it, x, y, h, base + it->shift);
	} else {
		ITEM t = *it;
		t.color = fade(0xff606060, it->alpha);
		t.flags &= (uint8_t) ~(DLF_UNDER);
		/* (it->len: as much of it as its width holds, collect) */
		text(l, x, base + it->shift, &t, b->text, it->len, it->w);
	}
}

/* splits the word at items[k] so that its first part is at most w wide;
   returns 0 if not even one character fits (one goes anyway) */
static void split_word(L *l, long k, int32_t w)
{
	ITEM *it = &l->it[k], copy;
	const char *s = it->text, *e = s + it->len, *p = s, *last = s;
	int32_t x = 0;
	while (p < e) {
		const char *q = p;
		int32_t a = font_advance(it->font, utf8_next(&q, e));
		if (x + a > w && p > s)
			break;
		x += a;
		last = q;
		p = q;
	}
	if (last >= e)
		return;
	copy = *it;
	if (item(l) == NULL)
		return;
	it = &l->it[k];
	memmove(&l->it[k + 2], &l->it[k + 1], (l->nit - k - 2) * sizeof *it);
	it->len = (uint32_t) (last - s);
	it->w = x;
	l->it[k + 1] = copy;
	l->it[k + 1].text = last;
	l->it[k + 1].len = (uint32_t) (e - last);
	l->it[k + 1].w = (int32_t) font_width(copy.font, last, e - last);
	l->it[k + 1].canbreak = 0;	/* (no soft hyphen before the rest) */
}

/* the pictures of items[i..end) placed by their line's top or bottom
   (vertical-align, CSS 2.1, 10.8.2), which collect left out of the
   line's height: the line as tall as they need, then each at its edge */
static void line_edges(L *l, long i, long end, int32_t *asc, int32_t *desc)
{
	int32_t top = 0, bot = 0, iw, ih;
	long k;
	int pass;
	for (pass = 0; pass < 2; pass++) {
		for (k = i; k < end; k++) {
			ITEM *it = &l->it[k];
			int va;
			if (it->kind != IT_ATOM || it->asc + it->desc != 0 || (it->atom->atom != AT_IMAGE && !it->ib))
				continue;
			va = kw(it->atom->st, EP_VERTICAL_ALIGN);
			if (va != KW_TOP && va != KW_BOTTOM)
				continue;
			if (it->ib)
				ih = it->ib == 2 ? l->ibx[it->len - 1].h : 0;
			else
				image_size(l, it->atom, &iw, &ih);
			if (pass == 0) {
				if (va == KW_TOP && ih > top)
					top = ih;
				else if (va == KW_BOTTOM && ih > bot)
					bot = ih;
				continue;
			}
			it->asc = va == KW_TOP ? *asc : ih - *desc;
			it->desc = ih - it->asc;
		}
		if (pass == 0) {
			if (top > *asc + *desc)
				*desc = top - *asc;
			if (bot > *asc + *desc)
				*asc = bot - *desc;
		}
	}
}

/* the items of the text being laid out or measured, set aside while a
   float in it is measured or laid out (with items of its own) */
typedef struct {
	ITEM *it;
	long nit, cap;
	int lined, floats, sums, ibs;
	int32_t cw;
} STASH;

static void stash(L *l, STASH *s)
{
	s->it = l->it;
	s->nit = l->nit;
	s->cap = l->itcap;
	s->lined = l->lined;
	s->floats = l->floats;
	s->sums = l->sums;
	s->ibs = l->ibs;
	s->cw = l->cw;
	l->it = NULL;
	l->nit = l->itcap = 0;
}

static void unstash(L *l, const STASH *s)
{
	free(l->it);
	l->it = s->it;
	l->nit = s->nit;
	l->itcap = s->cap;
	l->lined = s->lined;
	l->floats = s->floats;
	l->sums = s->sums;
	l->ibs = s->ibs;
	l->cw = s->cw;
}

static int32_t float_width(L *l, box *c, int32_t w, int fit);
static void place_float(L *l, box *c, int32_t x, int32_t w, int32_t y, int32_t wf);
static int32_t layout_block(L *l, box *b, int32_t x, int32_t y, int32_t cbw, int fixed_w,
			    int32_t *mb_out, int32_t *first);

/* the float in the text at items[k]: its width in a block w wide
   (kept in its len), or placed in it, its top no higher than y */
static int32_t item_float_w(L *l, long k, int32_t w)
{
	STASH s;
	box *c = l->it[k].atom;
	int32_t wf;
	if (l->it[k].len != 0)
		return (int32_t) l->it[k].len;
	stash(l, &s);
	wf = float_width(l, c, w, 0);
	unstash(l, &s);
	l->it[k].len = (uint32_t) wf;
	return wf;
}

static void item_float(L *l, long k, int32_t x, int32_t w, int32_t y)
{
	STASH s;
	box *c = l->it[k].atom;
	int32_t wf = l->it[k].len != 0 ? (int32_t) l->it[k].len : AUTO;
	l->it[k].collapse = 1;
	stash(l, &s);
	place_float(l, c, x, w, y, wf);
	unstash(l, &s);
}

/* an inline-block (item k) laid out as a block at (0, 0) in a line w
   wide: as wide as it asks, or shrunk to fit (as a float); its baseline
   its last line's (CSS 2.1, 10.8.1; an inline flex, grid or table's its
   first, CSS Flexbox 8.5, Grid 11.5, CSS 2.1 17.5.1), or its bottom
   margin edge when it has none or hides what overflows it, where
   vertical-align puts it. Its inside has the opacity and the label of
   the text round it. */
static void ib_layout(L *l, long k, int32_t w)
{
	STASH s;
	ITEM *it;
	IBX *x;
	box *c = l->it[k].atom;
	int32_t wf, hf, mb, f = AUTO, lb, base;
	long k0 = l->p->nitems, f0 = l->nlater;
#ifndef EW_ST
	long b0 = l->p->nblocks;
#endif
	unsigned alpha = l->alpha;
	uint16_t ctl = l->ctl_in;
	int va;
	l->alpha = l->it[k].alpha;
	l->ctl_in = l->it[k].ctl;
	stash(l, &s);
	wf = float_width(l, c, w, 1);
	l->last_base = AUTO;
	l->mov++;
	hf = layout_block(l, c, 0, 0, wf, 1, &mb, &f);
	l->mov--;
	lb = c->flex || c->grid || c->table ? f : l->last_base;
	unstash(l, &s);
	l->alpha = alpha;
	l->ctl_in = ctl;
	if (l->nibx == l->ibxcap) {
		long cap = l->ibxcap ? l->ibxcap * 2 : 8;
		IBX *n = realloc(l->ibx, cap * sizeof *n);
		if (n == NULL) {
			l->fail = 1;
			return;
		}
		l->ibx = n;
		l->ibxcap = cap;
	}
	x = &l->ibx[l->nibx++];
	x->h = hf;
	x->k0 = k0;
	x->k1 = l->p->nitems;
#ifndef EW_ST
	x->b0 = b0;
	x->b1 = l->p->nblocks;
#else
	x->b0 = x->b1 = 0;
#endif
	x->f0 = f0;
	x->f1 = l->nlater;
	it = &l->it[k];
	it->ib = 2;
	it->len = (uint32_t) l->nibx;
	it->w = wf;
	base = lb == AUTO || lb > hf || kw(c->st, EP_OVERFLOW_X) != KW_VISIBLE ||
	       kw(c->st, EP_OVERFLOW_Y) != KW_VISIBLE ? hf : lb;
	va = kw(c->st, EP_VERTICAL_ALIGN);
	it->asc = base;
	it->desc = hf - base;
	if (va == KW_MIDDLE) {
		it->asc = hf / 2 + (it->font->ascent - it->font->descent) / 2;
		it->desc = hf - it->asc;
	} else if (va == KW_TOP || va == KW_BOTTOM) {
		/* by the line's top or bottom (line_edges) */
		it->asc = it->desc = 0;
		l->lined = 1;
		return;
	} else if (va == KW_TEXT_TOP) {
		it->asc = it->font->ascent;
		it->desc = hf - it->asc;
	} else if (va == KW_TEXT_BOTTOM) {
		it->asc = hf - it->font->descent;
		it->desc = it->font->descent;
	}
	it->asc -= it->shift;
	it->desc += it->shift;
}

/* the places (anchors) of the blocks' nodes in top's box tree moved
   down by dy, without recursion (an inline-block may be deep already);
   those never laid out (-1) left */
static void ib_nodes(box *top, int32_t dy)
{
	box *b = top;
	for (;;) {
		if (b->n != NULL && b->kind == BX_BLOCK && b->n->y >= 0)
			b->n->y += dy;
		if (b->first != NULL && (b->kind == BX_BLOCK || b->kind == BX_INLINE)) {
			b = b->first;
			continue;
		}
		while (b != top && b->next == NULL)
			b = b->parent;
		if (b == top)
			return;
		b = b->next;
	}
}

static void place_later(L *l, long f0, long f1, int32_t dx, int32_t dy);

/* an inline-block laid out (ib_layout) put at x on its line, its top
   where its baseline (it->asc) meets the line's */
static void ib_place(L *l, const ITEM *it, int32_t x, int32_t base)
{
	const IBX *b = &l->ibx[it->len - 1];
	int32_t dy = base - it->asc;
	long k, f0 = b->f0, f1 = b->f1;
	for (k = b->k0; k < b->k1 && k < l->p->nitems; k++) {
		l->p->items[k].x += x;
		l->p->items[k].y += dy;
	}
#ifndef EW_ST
	for (k = b->b0; k < b->b1 && k < l->p->nblocks; k++) {
		l->p->blocks[k].x += x;
		l->p->blocks[k].y += dy;
	}
#endif
	if (dy != 0)
		ib_nodes(it->atom, dy);
	if (f1 > f0) {
		/* laid out now, the line's items kept aside (b is let go) */
		STASH s;
		stash(l, &s);
		place_later(l, f0, f1, x, dy);
		unstash(l, &s);
	}
}

/* lays the items out in lines from (x, y), w wide; returns the height,
   and the first baseline in *first */
static int32_t lines(L *l, const box *b, int32_t x, int32_t y, int32_t w, int32_t *first)
{
	const ec_style *st = b->st;
	ew_font *sf = font_of(l, st);
	int32_t lh = line_height(l, st, sf), lead = lh - (sf->ascent + sf->descent);
	int32_t strut_a = sf->ascent + lead / 2, strut_d = sf->descent + (lead - lead / 2);
	int ta = kw(st, EP_TEXT_ALIGN), rtl = kw(st, EP_DIRECTION) == KW_RTL, lrtl;
	int plain = kw(st, EP_UNICODE_BIDI) == KW_PLAINTEXT, bidi = rtl || plain;
	uint8_t *outer_lv;
	int32_t indent = len0(l, st, EP_TEXT_INDENT, w), cy = y;
	long i = 0, n = l->nit, *ord;
	int firstline = 1;

	/* a styled control's own block (box.frame): its text-indent is its
	   label's, inside it, not the control's place on the line (pouet.net's
	   Submit, a picture with its label put out of sight by text-indent:
	   -90px, was put 72 px out of its own box, cut away by its overflow:
	   hidden, and no click found it) */
	if (b->first != NULL && b->first->kind == BX_ATOM && b->first->atom == AT_CONTROL && b->first->frame)
		indent = 0;

	/* HTML's legacy values align the lines as the plain ones do; the
	   blocks inside are layout_block's */
	if (ta >= KW_WEBKIT_LEFT && ta <= KW_WEBKIT_CENTER)
		ta = ta == KW_WEBKIT_LEFT ? KW_LEFT : ta == KW_WEBKIT_RIGHT ? KW_RIGHT : KW_CENTER;

	/* the bidi levels, when there is right-to-left text or a control
	   (bidi_levels; none for the many pages of left-to-right text alone) */
	for (i = 0; !bidi && i < l->nit; i++)
		bidi = l->it[i].dir == 2 || IT_BD(&l->it[i]);
	outer_lv = l->lv;	/* (an inline-block's lines are laid out inside these) */
	l->lv = NULL;
	if (bidi && !l->visual)
		bidi_paragraphs(l, plain ? -1 : rtl);

	/* the inline-blocks first, now that the width is known */
	for (i = 0; l->ibs && i < l->nit && !l->fail; i++)
		if (l->it[i].ib == 1)
			ib_layout(l, i, w);
	i = 0;
	ord = malloc((n ? n : 1) * sizeof *ord);
	if (ord == NULL) {
		l->fail = 1;
		free(l->lv);
		l->lv = outer_lv;
		return 0;
	}
	while (i < l->nit) {
		long j, k, last_break = -1, end;
		int32_t lw = 0, avail, asc = strut_a, desc = strut_d, off, base, lx = x, lwid = w, rx, hy = 0;
		int any = 0, broke = 0, justify, pend = 0;

		/* the line's start: collapsible spaces go; a float there is
		   placed first, from the line's top */
		for (;;) {
			while (i < l->nit && l->it[i].kind == IT_SPACE && l->it[i].collapse)
				i++;
			if (i >= l->nit || l->it[i].kind != IT_FLOAT)
				break;
			if (!l->it[i].collapse)
				item_float(l, i, x, w, cy);
			i++;
		}
		if (i >= l->nit)
			break;
		if (l->nfl > l->fl0) {
			/* beside the floats there: below them when not even the
			   first word fits */
			int32_t need = l->it[i].w < w ? l->it[i].w : w, nb;
			int32_t hgt = l->it[i].asc + l->it[i].desc > lh ? l->it[i].asc + l->it[i].desc : lh;
			int tries;
			for (tries = 0; tries < 64; tries++) {
				if (!band(l, cy, cy + hgt, x, x + w, &lx, &rx) || rx - lx >= need)
					break;
				nb = next_bottom(l, cy, x, x + w);
				if (nb == AUTO || nb <= cy)
					break;
				cy = nb;
			}
			lwid = rx - lx;
		}
		avail = lwid - (firstline ? indent : 0);
		for (j = i; j < l->nit; j++) {
			ITEM *it = &l->it[j];
			if (it->kind == IT_BREAK) {
				broke = 1;
				break;
			}
			if (it->kind == IT_FLOAT) {
				/* a float met on the line: at the line's top, the line
				   shorter beside it, when it fits beside what is on it
				   already; else below the line, when it is done, and
				   so is every float after it on the line, none higher
				   than one before it (CSS 2.1, 9.5.1, rule 5) */
				if (it->collapse) {
					/* placed already */
				} else if (!pend && (lw == 0 || item_float_w(l, j, w) <= avail - lw)) {
					int32_t hgt = l->it[i].asc + l->it[i].desc;
					item_float(l, j, x, w, cy);
					band(l, cy, cy + (hgt > lh ? hgt : lh), x, x + w, &lx, &rx);
					lwid = rx - lx;
					avail = lwid - (firstline ? indent : 0);
				} else {
					pend = 1;
				}
				continue;
			}
			if (it->kind == IT_SPACE) {
				lw += it->w;
				if (it->canbreak)
					last_break = j;
				continue;
			}
			if (it->canbreak >= 3 && j > i &&
			    (it->canbreak == 3 || lw + font_advance(l->it[j - 1].font, '-') <= avail))
				last_break = j - 1;	/* inside a word (at a soft hyphen, if its hyphen fits) */
			if (lw + it->w > avail && any && (last_break >= i || it->canbreak != 2)) {
				/* at the last space; with none, before this word (not
				   one of white-space pre or nowrap: it goes on the
				   line, past its end) */
				if (last_break >= i)
					j = last_break + 1;
				break;
			}
			if (it->kind == IT_WORD && it->w > avail - lw && lw == 0 && it->canbreak != 2) {
				split_word(l, j, avail);
				if (l->nit > n) {
					long *o2 = realloc(ord, l->nit * sizeof *ord);
					uint8_t *v2 = l->lv != NULL ? realloc(l->lv, (size_t) l->nit) : NULL;
					if (o2 == NULL || (l->lv != NULL && v2 == NULL)) {
						l->fail = 1;
						free(o2 != NULL ? o2 : ord);
						free(v2 != NULL ? v2 : l->lv);
						l->lv = outer_lv;
						return 0;
					}
					ord = o2;
					if (v2 != NULL) {
						/* (the piece split off at j + 1: its level the word's) */
						memmove(v2 + j + 2, v2 + j + 1, (size_t) (l->nit - j - 2));
						v2[j + 1] = v2[j];
						l->lv = v2;
					}
					n = l->nit;
				}
				it = &l->it[j];
			}
			lw += it->w;
			if (it->kind != IT_GAP)
				any = 1;
		}
		end = j;
		/* trailing spaces don't count (nor floats) */
		while (end > i && ((l->it[end - 1].kind == IT_SPACE && (l->it[end - 1].collapse || l->it[end - 1].canbreak)) ||
				   l->it[end - 1].kind == IT_FLOAT))
			end--;
		lw = 0;
		for (k = i; k < end; k++) {
			ITEM *it = &l->it[k];
			lw += it->w;
			if (it->kind == IT_SPACE)
				continue;
			if (it->asc > asc)
				asc = it->asc;
			if (it->desc > desc)
				desc = it->desc;
		}
		/* the line's direction: its paragraph's (unicode-bidi: plaintext:
		   each its first strong one), else the block's */
		lrtl = plain && l->lv != NULL && i < l->nit ? l->lv[i] >> 7 : rtl;
		/* ended at a soft hyphen: its hyphen drawn (not on a right-to-left
		   line) */
		if (!broke && !lrtl && end == j && j > i && j < l->nit && l->it[j].kind == IT_WORD &&
		    l->it[j].canbreak == 4 && l->it[j - 1].kind == IT_WORD && !l->it[j - 1].hidden &&
		    l->it[j - 1].dir != 2) {
			hy = font_advance(l->it[j - 1].font, '-');
			lw += hy;
		}
		if (l->lined)
			line_edges(l, i, end, &asc, &desc);
		avail = lwid - (firstline ? indent : 0);
		off = firstline ? indent : 0;
		if (ta == KW_RIGHT || (ta == KW_END && !lrtl) || ((ta == KW_START || ta == KW_JUSTIFY || ta == 0) && lrtl))
			off += avail - lw;
		else if (ta == KW_CENTER)
			off += (avail - lw) / 2;
		if (lrtl && off < 0)
			off = 0;
		/* justified: the room left goes to the spaces, but on a line
		   that ends a paragraph or at a <br> */
		justify = ta == KW_JUSTIFY && !broke && j < l->nit && avail > lw;
		if (justify) {
			long ns = 0, si = 0;
			for (k = i; k < end; k++)
				ns += l->it[k].kind == IT_SPACE;
			if (ns == 0) {
				justify = 0;
			} else {
				int32_t room = avail - lw;
				for (k = i; k < end; k++)
					if (l->it[k].kind == IT_SPACE) {
						l->it[k].w += room / ns + (si < room % ns ? 1 : 0);
						si++;
					}
			}
		}
		base = cy + asc;
		if (*first == AUTO)
			*first = base;
		l->last_base = base;
		l->last_k = l->p->nitems;
		l->line_end = lx + off + lw;
		l->line_top = cy;
		l->line_box = b;
		visual_order(l, i, end, bidi, ord);
		l->line0 = !b->ib;	/* (an inline-block's runs part of its line's) */
		/* positions, backgrounds, then the text */
		{
			int32_t px = lx + off;
			for (k = 0; k < end - i; k++) {
				ITEM *it = &l->it[ord[k]];
				it->x = px;
				px += it->w;
			}
			for (k = 0; k < end - i; k++) {
				ITEM *it = &l->it[ord[k]];
				if ((it->bg >> 24) != 0 && !it->hidden && it->kind != IT_BREAK && !it->ib) {
					/* a run of one background: one fill (not under an
					   inline-block, which is drawn already) */
					int32_t x0 = it->x, x1 = it->x + it->w;
					while (k + 1 < end - i && l->it[ord[k + 1]].bg == it->bg && !l->it[ord[k + 1]].ib) {
						k++;
						x1 = l->it[ord[k]].x + l->it[ord[k]].w;
					}
					fill(l, x0, base - asc, x1 - x0, asc + desc, it->bg);
				}
			}
			for (k = 0; l->sums && k < end - i; k++) {
				ITEM *it = &l->it[ord[k]];
				if (it->det != NULL && it->kind != IT_BREAK && it->kind != IT_FLOAT && !it->hidden &&
				    !(it->flags & DLF_NOHIT)) {
					/* an inline summary's part of the line: one
					   click area (not where a click goes through
					   it, nor where it is hidden) */
					int32_t x0 = it->x, x1 = it->x + it->w;
					while (k + 1 < end - i && l->it[ord[k + 1]].det == it->det) {
						k++;
						x1 = l->it[ord[k]].x + l->it[ord[k]].w;
					}
					sum_rect(l, it->det, x0, base - asc, x1 - x0, asc + desc);
				}
			}
			/* the items in the order they are read (a right-to-left
			   line's, and Hebrew words in a left-to-right one's, in
			   the list as in the text: find.c reads the list so) */
			for (k = 0; k < end - i; k++) {
				ITEM *it = &l->it[i + k];
				if (it->ib) {
					/* (hidden too: what is visible in it shows, and
					   its places are kept; not when out of memory) */
					if (it->ib == 2) {
						if (l->ibx[it->len - 1].k0 < l->last_k)
							l->last_k = l->ibx[it->len - 1].k0;	/* made first */
						ib_place(l, it, it->x, base);
					}
					continue;
				}
				if (it->hidden)
					continue;
				if (it->kind == IT_ATOM) {
					draw_atom(l, it, it->x, base);
				} else if (it->kind == IT_WORD && (it->flags & DLF_RTL)) {
					/* right-to-left words and the spaces between them
					   that follow on in the text, each to the left of
					   the one before: one run, drawn from its last
					   letter at its left (a Hebrew page's words were a
					   run each: 16,200 items for the rig's page in
					   Hebrew, 2,550 in English) */
					const char *s = it->text;
					uint32_t len = it->len;
					int32_t ww = it->w, left = it->x;
					while (k + 1 < end - i) {
						ITEM *nx = &l->it[i + k + 1];
						if ((nx->kind != IT_SPACE && (nx->kind != IT_WORD || !(nx->flags & DLF_RTL))) ||
						    justify || nx->text != s + len || nx->font != it->font ||
						    nx->color != it->color || (nx->flags | DLF_RTL) != it->flags ||
						    nx->link != it->link || nx->hidden || nx->shift != it->shift ||
						    nx->x + nx->w != left)
							break;
						len += nx->len;
						ww += nx->w;
						left = nx->x;
						k++;
					}
					text(l, left, base + it->shift, it, s, len, ww);
				} else if (it->kind == IT_WORD || (it->kind == IT_SPACE && it->flags)) {
					/* one run for words and spaces that follow on in the text */
					const char *s = it->text;
					uint32_t len = it->len;
					int32_t ww = it->w;
					while (k + 1 < end - i) {
						ITEM *nx = &l->it[i + k + 1];
						if ((nx->kind != IT_WORD && nx->kind != IT_SPACE) || justify ||
						    nx->text != s + len || nx->font != it->font || nx->color != it->color ||
						    nx->flags != it->flags || nx->link != it->link || nx->hidden ||
						    nx->shift != it->shift || nx->x != it->x + ww)
							break;	/* (and not one drawn elsewhere on the line) */
						len += nx->len;
						ww += nx->w;
						k++;
					}
					text(l, it->x, base + it->shift, it, s, len, ww);
				}
			}
			if (hy > 0)
				text(l, l->it[end - 1].x + l->it[end - 1].w, base + l->it[end - 1].shift, &l->it[end - 1], "-",
				     1, hy);
		}
		cy += asc + desc;
		/* the line's floats that didn't fit on it: below it */
		for (k = i; pend && k < j; k++)
			if (l->it[k].kind == IT_FLOAT && !l->it[k].collapse)
				item_float(l, k, x, w, cy);
		firstline = 0;
		i = broke ? j + 1 : j;
		/* (GEM's turn asked at each line too: a long paragraph's lines
		   were the longest stretch of the news page's layout, 110 ms of
		   a stock Falcon's after its iframe came) */
		if (i < l->nit && stopped(l))
			break;
	}
	free(ord);
	free(l->lv);
	l->lv = outer_lv;
	return cy - y;
}

static int32_t inline_layout(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t *first)
{
	RUNSTATE r;
	int line_start = 1;
	int32_t h;
	long ibx;
	l->nit = 0;
	l->lined = l->floats = l->sums = l->ibs = 0;
	l->cw = w;
	runstate(l, &r, b->st, NULL, NULL, b->link);
#ifndef EW_ST
	{
		box *e;
		for (e = b; e != NULL && e->n == NULL; e = e->parent)
			;
		r.node = e != NULL ? e->n : NULL;
	}
#endif
	collect(l, b, &r, &line_start);
	if (l->fail)
		return 0;
	ibx = l->nibx;
	h = lines(l, b, x, y, w, first);
	l->nibx = ibx;	/* its inline-blocks are placed */
	return h;
}

/* a picture as a block of its own (floated, display: block): no line
   round it; with no size yet, its alt text on a line. The block's width
   w is the picture's, where its style gives one (L.repl: its percentage
   was of the block's containing block, not to be taken again of w) */
static int32_t repl_layout(L *l, box *b, int32_t x, int32_t y, int32_t w)
{
	box *a = b->first;
	int32_t iw, ih, fb = AUTO;
	int guess;
	l->cw = w;
	l->repl = 1;
	guess = image_size(l, a, &iw, &ih);
	l->repl = 0;
	if (iw <= 0 || ih <= 0)
		return inline_layout(l, b, x, y, w, &fb);
	image_item(l, a, x, y, iw, ih, b->link, font_of(l, b->st),
		   (guess ? DLF_NOSIZE : 0) | (no_hit(b->st) ? DLF_NOHIT : 0), l->alpha);
	return ih;
}

/* ---------------------------------------------------------------- measuring */

static int32_t measure(L *l, box *b);
static int32_t gap(L *l, const ec_style *s, int p, int32_t base);
static int columns(L *l, box *t, int32_t w, int32_t *cols, int32_t sp);
static int row_group(const box *g);
static void bedge(L *l, const box *b, int side, BEDGE *e);
static int collapses(const box *t);
static int32_t spacing(L *l, const ec_style *s, int vertical);

#define MC_N 64

/* an item measured as a block (a float in the text, an inline-block) */
#define MEASURED(l, it) (((l)->floats && (it)->kind == IT_FLOAT) || (it)->ib)

/* a block of text's widest line, unbroken (measure: none narrower when
   lines may end only at its breaks) */
static int32_t widest_line(const L *l)
{
	long i;
	int32_t lw = 0, best = 0;
	for (i = 0; i < l->nit; i++) {
		if (l->it[i].kind == IT_BREAK) {
			best = lw > best ? lw : best;
			lw = 0;
		} else {
			lw += l->it[i].w;
		}
	}
	return lw > best ? lw : best;
}

/* the widest line of a block of text, unbroken, or (l->minw) the
   narrowest it goes. Plain text's both found together and kept for the
   other (a table asks for each of its cells' in turn); with a float or an
   inline-block in it, only the one asked for (measuring them both ways at
   each level would double at each level of a deep nest) */
static int32_t inline_measure(L *l, box *b)
{
	RUNSTATE r;
	int line_start = 1;
	long i;
	int32_t lw = 0, best = 0, min, max;
	struct mcache *m = NULL;
	if (l->mc != NULL || (l->mc = calloc(MC_N, sizeof *l->mc)) != NULL) {
		m = &l->mc[((uintptr_t) b >> 4) & (MC_N - 1)];
		if (m->b == b)
			return l->minw ? m->min : m->max;
	}
	l->nit = 0;
	l->floats = l->ibs = l->squeezed = l->squeezable = 0;
	l->cw = AUTO;
	runstate(l, &r, b->st, NULL, NULL, b->link);
	collect(l, b, &r, &line_start);
	for (i = 0; (l->floats || l->ibs) && i < l->nit; i++)
		if (MEASURED(l, &l->it[i])) {
			/* a float in the text: beside the text on its line; an
			   inline-block: on it, as wide as its widest (or its
			   narrowest, measuring that) */
			STASH s;
			int32_t fw;
			stash(l, &s);
			fw = measure(l, s.it[i].atom);
			unstash(l, &s);
			l->it[i].w = fw;
		}
	max = widest_line(l);
	if (!keeps_space(b->st) && kw(b->st, EP_WHITE_SPACE) != KW_NOWRAP) {
		/* the narrowest: its widest word or picture, or run of them no
		   line may end in (white-space pre or nowrap: canbreak 2) */
		for (i = 0; i < l->nit; i++) {
			const ITEM *it = &l->it[i];
			if (it->kind == IT_BREAK || (it->kind == IT_SPACE && it->canbreak)) {
				best = lw > best ? lw : best;
				lw = 0;
			} else if (it->kind == IT_SPACE || it->canbreak == 2) {
				lw += it->w;
			} else {
				best = lw > best ? lw : best;
				lw = it->w;
			}
		}
		min = lw > best ? lw : best;
	} else {
		min = max;
	}
	if (l->floats || l->ibs || l->squeezed || l->squeezable)
		/* (a picture that gives way, measured at its widest: the
		   narrowest kept from that pass was the picture's whole width,
		   and a grid's columns of 1fr (minmax(auto, 1fr)) under it
		   were made that wide: themarker.com's pictures 1664 px across
		   a page of 608, 3 Dec 2026) */
		return l->minw ? min : max;	/* (their widths are the one asked for's; a picture
						   that gives way, none at the narrowest: a table's
						   cell kept that for its widest too, and was as
						   narrow as its words) */
	if (m != NULL && !l->fail && !l->p->deep) {
		m->b = b;
		m->min = min;
		m->max = max;
	}
	return l->minw ? min : max;
}

static int32_t extras(L *l, const box *b)
{
	const ec_style *s = b->st;
	if (b->anon || b->tablerow || row_group(b))
		return 0;
	if (collapses(b))
		return len0(l, s, EP_MARGIN_LEFT, AUTO) + len0(l, s, EP_MARGIN_RIGHT, AUTO);
	return len0(l, s, EP_MARGIN_LEFT, AUTO) + len0(l, s, EP_MARGIN_RIGHT, AUTO) +
	       len0(l, s, EP_PADDING_LEFT, AUTO) + len0(l, s, EP_PADDING_RIGHT, AUTO) +
	       (kw(s, EP_BORDER_LEFT_STYLE) > KW_HIDDEN ? len0(l, s, EP_BORDER_LEFT_WIDTH, AUTO) : 0) +
	       (kw(s, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN ? len0(l, s, EP_BORDER_RIGHT_WIDTH, AUTO) : 0);
}

/* a box positioned absolutely (or fixed): out of the flow, so no part of
   its parent's widest (CSS 2.1, 10.3.5) */
static int out_of_flow(const box *c)
{
	return !c->anon && c->kind == BX_BLOCK &&
	       (kw(c->st, EP_POSITION) == KW_ABSOLUTE || kw(c->st, EP_POSITION) == KW_FIXED);
}

#ifndef EW_ST
/* the box content_width measures: its content, not its own width */
static box *measure_content;
#endif

/* a block's widest: its border box with margins, nothing broken */
static int32_t measure(L *l, box *b)
{
	CODE_PAD((uintptr_t) b == 1, CP_LAYOUT_MEASURE);
	int32_t w = AUTO, inner = 0, mx;
	box *c;
	if (EC_DEEP()) {
		l->p->deep = 1;
		return 0;
	}
	if (stopped(l))
		return 0;	/* (a table's or a flexbox's sizing measures every box under it: polls too) */
#ifndef EW_ST	/* (the ST edition, frozen: no content keywords) */
	if (b == measure_content) {
		measure_content = NULL;
		w = AUTO;
	} else if (!b->anon && !l->minw && EC_K(b->st, EP_WIDTH) == EK_KW && EC_V(b->st, EP_WIDTH).i == KW_MIN_CONTENT) {
		/* width: min-content: its narrowest, measured at its widest too */
		l->minw = 1;
		w = measure(l, b);
		l->minw = 0;
		return w;
	} else if (!b->anon) {
		w = len(l, b->st, EP_WIDTH, AUTO);
	}
#else
	if (!b->anon)
		w = len(l, b->st, EP_WIDTH, AUTO);
#endif
	if (l->minw && w == AUTO && !b->anon && b->n != NULL && EC_K(b->st, EP_WIDTH) == EK_PCT &&
	    (b->n->tag == T_INPUT || b->n->tag == T_SELECT || b->n->tag == T_TEXTAREA)) {
		/* a field of a width in percent: at its narrowest, no wider than
		   its padding and borders (CSS Sizing 3, 5.2.2: compressible),
		   so that a table shares out what is left round it (Bootstrap's
		   input group: the field and the button beside it in 180px) */
		return extras(l, b);
	}
	if (l->minw && b->repl && !b->anon && (has_pct(b->st, EP_WIDTH) || has_pct(b->st, EP_MAX_WIDTH))) {
		/* a picture in a box of its own (display: block) whose width or
		   max-width is a percentage: at its narrowest only its padding,
		   borders and margins, its width in px or not (compressible,
		   above: atariscne.org's centred pictures came here, never to
		   the picture's own measure) */
		return extras(l, b);
	}
	if (w != AUTO) {
		if (kw(b->st, EP_BOX_SIZING) == KW_BORDER_BOX)
			return w + len0(l, b->st, EP_MARGIN_LEFT, AUTO) + len0(l, b->st, EP_MARGIN_RIGHT, AUTO);
		return w + extras(l, b);
	}
	if (b->repl) {
		int32_t ih;
		l->cw = AUTO;
		image_size(l, b->first, &inner, &ih);
		/* (no size yet: its alt text on a line; but one that takes
		   none at its narrowest takes none, its alt text too: the
		   EFTP page's icon, 75% of a grid's 140px column, made the
		   column as wide as its alt text, and was drawn 782 px wide
		   (decided 8 Nov 2026)) */
		if (inner <= 0 && !compressible(l, b->first))
			inner = inline_measure(l, b);
		else if (inner < 0)
			inner = 0;
	} else if (b->inl) {
		inner = inline_measure(l, b);
#ifndef EW_ST	/* (the ST edition, frozen) */
	} else if (b->grid && EC_K(b->st, EP_GRID_TEMPLATE_COLUMNS) != EK_PTR &&
		   EC_K(b->st, EP_GRID_AUTO_FLOW) == EK_INT && (EC_V(b->st, EP_GRID_AUTO_FLOW).i & EC_FLOW_COLUMN)) {
		/* column by column, no columns of its own: side by side, an
		   item to a column, or as many as its explicit rows hold, the
		   column as wide as its widest (one that names its rows a
		   column of its own: grid_layout's placing); github.com's
		   marquee */
		int rows = EC_K(b->st, EP_GRID_TEMPLATE_ROWS) == EK_PTR ?
			   ((const ec_tracks *) EC_V(b->st, EP_GRID_TEMPLATE_ROWS).p)->n : 1, r = 0, k = 0;
		int32_t colw = 0, g = gap(l, b->st, EP_COLUMN_GAP, AUTO);
		for (c = b->first; c != NULL; c = c->next) {
			int32_t m;
			if (out_of_flow(c))
				continue;
			m = measure(l, c);
			if (r >= rows || (r > 0 && !c->anon && EC_K(c->st, EP_GRID_ROW_START) != EK_KW)) {
				inner += colw + (k++ ? g : 0);
				colw = 0;
				r = 0;
			}
			r++;
			if (m > colw)
				colw = m;
		}
		if (r > 0)
			inner += colw + (k ? g : 0);
#endif
	} else if (b->grid && EC_K(b->st, EP_GRID_TEMPLATE_COLUMNS) == EK_PTR) {
		/* its columns' lengths, the others as wide as its widest item */
		const ec_tracks *t = EC_V(b->st, EP_GRID_TEMPLATE_COLUMNS).p;
		int32_t widest = 0, g = gap(l, b->st, EP_COLUMN_GAP, AUTO);
		int k;
		for (c = b->first; c != NULL; c = c->next) {
			int32_t m = out_of_flow(c) ? 0 : measure(l, c);
			if (m > widest)
				widest = m;
		}
		for (k = 0; k < t->n; k++) {
			int32_t v;
			if (l->minw) {
				/* at its narrowest a track is its minimum: none for
				   minmax(0, 40px) (yaary.music's eight icons in a
				   card made the card's column 291 px, its text
				   running out of it) */
				v = t->t[k].mn.k == EC_TR_LEN ? dev(l, t->t[k].mn.v) : widest;
				if (t->t[k].mn.k != EC_TR_LEN && t->t[k].mx.k == EC_TR_LEN && dev(l, t->t[k].mx.v) < v)
					v = dev(l, t->t[k].mx.v);
			} else {
				/* at its widest its maximum: a length, else its
				   widest item, no less than a minimum length
				   (minmax(0, max-content) is as wide as its item:
				   cnn.com's video cards, width max-content, measured
				   nothing for it and cut their titles) */
#ifndef EW_ST
				v = t->t[k].mx.k == EC_TR_LEN ? dev(l, t->t[k].mx.v) :
				    t->t[k].mn.k == EC_TR_LEN && dev(l, t->t[k].mn.v) > widest ? dev(l, t->t[k].mn.v) : widest;
#else
				v = t->t[k].mx.k == EC_TR_LEN ? dev(l, t->t[k].mx.v) :
				    t->t[k].mn.k == EC_TR_LEN ? dev(l, t->t[k].mn.v) : widest;
#endif
			}
			inner += v + (k ? g : 0);
		}
	} else if (b->table) {
		/* its columns at their widest, and the spacing between them */
		int32_t cols[MAXCOLS], sp = spacing(l, b->st, 0);
		int n = columns(l, b, AUTO, cols, sp), i;
		inner = sp * (n + 1);
		if (collapses(b)) {
			/* its borders in its edge cells: room for them, as
			   when they are its own */
			BEDGE e;
			bedge(l, b, 1, &e);
			inner += e.w;
			bedge(l, b, 3, &e);
			inner += e.w;
		}
		for (i = 0; i < n; i++)
			inner += cols[i];
	} else {
		int k = 0;
		int32_t run = 0;
		for (c = b->first; c != NULL; c = c->next) {
			int32_t m;
			if (out_of_flow(c))
				continue;
			m = measure(l, c);
			k++;
			if (b->row && !(b->flex && b->wrap && l->minw)) {
				inner += m;
				continue;
			}
			if (!l->minw && text_float(b, c)) {
				/* floats side by side at their widest, until one
				   clears or a block comes */
				int clr = kw(c->st, EP_CLEAR);
				run = clr == KW_LEFT || clr == KW_RIGHT || clr == KW_BOTH ? m : run + m;
				m = run;
			} else {
				run = 0;
			}
			if (m > inner)
				inner = m;
		}
		if (b->flex && b->row && k > 1 && !(b->wrap && l->minw))
			inner += gap(l, b->st, EP_COLUMN_GAP, AUTO) * (k - 1);
	}
	if (!b->anon) {
		mx = len(l, b->st, EP_MAX_WIDTH, AUTO);
		if (mx != AUTO && inner > mx)
			inner = mx;
	}
	return inner + extras(l, b);
}

/* ---------------------------------------------------------------- blocks */

static int32_t collapse(int32_t a, int32_t b)
{
	if (a >= 0 && b >= 0)
		return a > b ? a : b;
	if (a < 0 && b < 0)
		return a < b ? a : b;
	return a + b;
}

static int32_t layout_block(L *l, box *b, int32_t x, int32_t y, int32_t cbw, int fixed_w,
			    int32_t *mb_out, int32_t *first);

/* a list item's marker (CSS Lists 3; CSS Counter Styles 3, 6 and 7), from
   its style (or the counter style fixed, a summary's of the layout's
   own) and its number n: its text, in buf when it is made; NULL for none.
   A string is the marker as it is; the disclosure triangles (a details'
   summary) point the other way in a right-to-left item */
static const char *marker_text(const ec_style *st, int fixed, int n, char *buf)
{
	int t = fixed ? fixed : kw(st, EP_LIST_STYLE_TYPE);

	if (!fixed && EC_K(st, EP_LIST_STYLE_TYPE) == EK_PTR)
		return ((const ec_str *) EC_V(st, EP_LIST_STYLE_TYPE).p)->s;
	switch (t) {
	case KW_NONE: return NULL;
	case KW_CIRCLE: return "\xe2\x97\xa6";	/* ◦ */
	case KW_SQUARE: return "\xe2\x96\xaa";	/* ▪ */
	case KW_DISCLOSURE_OPEN: return "\xe2\x96\xbe";	/* ▾ */
	case KW_DISCLOSURE_CLOSED:			/* ▸, or ◂ */
		return kw(st, EP_DIRECTION) == KW_RTL ? "\xe2\x97\x82" : "\xe2\x96\xb8";
	case KW_DECIMAL: case KW_DECIMAL_LEADING_ZERO: case KW_HEBREW: case KW_ARMENIAN:
	case KW_GEORGIAN: case KW_LOWER_GREEK: {
		char d[12];
		int k = 0, o = 0;
		unsigned v = n < 0 ? (unsigned) -n : (unsigned) n;
		if (n < 0)
			buf[o++] = '-';
		do {
			d[k++] = (char) ('0' + v % 10);
			v /= 10;
		} while (v);
		if (t == KW_DECIMAL_LEADING_ZERO && k == 1 && n >= 0)
			buf[o++] = '0';
		while (k)
			buf[o++] = d[--k];
		buf[o++] = '.';
		buf[o] = 0;
		return buf;
	}
	case KW_LOWER_ALPHA: case KW_LOWER_LATIN: case KW_UPPER_ALPHA: case KW_UPPER_LATIN: {
		char d[8];
		int k = 0, o = 0, base = t == KW_UPPER_ALPHA || t == KW_UPPER_LATIN ? 'A' : 'a';
		unsigned v = n > 0 ? (unsigned) n : 1;
		while (v > 0 && k < 7) {
			v--;
			d[k++] = (char) (base + v % 26);
			v /= 26;
		}
		while (k)
			buf[o++] = d[--k];
		buf[o++] = '.';
		buf[o] = 0;
		return buf;
	}
	case KW_LOWER_ROMAN: case KW_UPPER_ROMAN: {
		static const char *const r1[] = { "", "i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix" };
		static const char *const r10[] = { "", "x", "xx", "xxx", "xl", "l", "lx", "lxx", "lxxx", "xc" };
		static const char *const r100[] = { "", "c", "cc", "ccc", "cd", "d", "dc", "dcc", "dccc", "cm" };
		unsigned v = n > 0 && n < 4000 ? (unsigned) n : 1, i;
		buf[0] = 0;
		for (i = 0; i < v / 1000; i++)
			strcat(buf, "m");
		strcat(buf, r100[v / 100 % 10]);
		strcat(buf, r10[v / 10 % 10]);
		strcat(buf, r1[v % 10]);
		if (t == KW_UPPER_ROMAN)
			for (i = 0; buf[i]; i++)
				buf[i] = (char) (buf[i] - 32);
		strcat(buf, ".");
		return buf;
	}
	default: return "\xe2\x80\xa2";		/* • */
	}
}

/* an outside marker, in the margin before the item's first line */
static void marker(L *l, box *b, int32_t x, int32_t cw, int32_t base)
{
	const ec_style *st = b->st;
	char buf[24];
	const char *s = marker_text(st, 0, BX(b)->num, buf);
	ITEM it;
	RUNSTATE r;
	int32_t w;

	if (s == NULL || *s == 0)
		return;
	runstate(l, &r, st, NULL, NULL, 0);
	memset(&it, 0, sizeof it);
	it.font = r.font;
	it.color = r.color;
	s = astrdup(l->a, s, strlen(s));
	if (s == NULL)
		return;
	w = (int32_t) font_width(r.font, s, strlen(s));
	if (kw(st, EP_DIRECTION) == KW_RTL)
		text(l, x + cw + r.font->px / 2, base, &it, s, (uint32_t) strlen(s), w);
	else
		text(l, x - w - r.font->px / 2, base, &it, s, (uint32_t) strlen(s), w);
}

static int colspan(const box *c)
{
	const char *v = c->n != NULL ? dn_attr(c->n, "colspan") : NULL;
	int n = v != NULL ? atoi(v) : 1;
	return n < 1 ? 1 : n > MAXCOLS ? MAXCOLS : n;
}

/* a table's border-spacing across (0) or down (1): none when its
   borders collapse (CSS 2.1, 17.6.2) */
static int32_t spacing(L *l, const ec_style *s, int vertical)
{
	int k = vertical ? EP_BORDER_SPACING_V : EP_BORDER_SPACING_H;
	if (kw(s, EP_BORDER_COLLAPSE) == KW_COLLAPSE || EC_K(s, k) != EK_PX)
		return 0;
	return dev(l, EC_V(s, k).i);
}

/* a cell's narrowest content, its padding and borders round it (its
   width not counted: cell_pref) */
static int32_t cell_min(L *l, box *c)
{
	int minw = l->minw;
	int32_t m = 0;
	box *k;
	l->minw = 1;
	if (c->inl) {
		m = inline_measure(l, c);
	} else {
		for (k = c->first; k != NULL; k = k->next) {
			int32_t v = out_of_flow(k) ? 0 : measure(l, k);
			if (v > m)
				m = v;
		}
	}
	l->minw = minw;
	return m + extras(l, c);
}

/* a cell's widest, or the width it asks for */
/* v (a margin box's width) no wider than c's max-width allows (CSS 2.1,
   10.4), but a cell's, which a table ignores (17.5.2: browsers do):
   pouet.net's field of width 100% and max-width 360px, an inline-block,
   was as wide as its box */
static int32_t cap_max(L *l, box *c, int32_t v, int32_t w)
{
	int32_t mx;
	if (c->anon || kw(c->st, EP_DISPLAY) == KW_TABLE_CELL || (mx = len(l, c->st, EP_MAX_WIDTH, w)) == AUTO || mx < 0)
		return v;
	mx += kw(c->st, EP_BOX_SIZING) == KW_BORDER_BOX ?
	      len0(l, c->st, EP_MARGIN_LEFT, w) + len0(l, c->st, EP_MARGIN_RIGHT, w) : extras(l, c);
	return v > mx ? mx : v;
}

#ifndef EW_ST	/* (the ST edition, frozen: no content keywords) */
/* width, min-width or max-width (p) of min-content, max-content or
   fit-content (CSS Sizing 3, 3.1 and 3.2): the content box's width from
   what it holds, given extra (its margins, borders and padding) and avail
   (its room, the content box's): fit-content its widest but no wider
   than avail, nor narrower than its narrowest; AUTO for other values.
   (github.com's marquee: a grid of width max-content, its columns each
   an item's width) */
static int32_t content_width(L *l, box *b, int p, int32_t avail, int32_t extra)
{
	int k = EC_K(b->st, p) == EK_KW ? EC_V(b->st, p).i : 0, was = l->minw;
	int32_t mx, mn;
	if (k != KW_MIN_CONTENT && k != KW_MAX_CONTENT && k != KW_FIT_CONTENT)
		return AUTO;
	l->minw = 1;
	measure_content = b;
	mn = measure(l, b) - extra;
	l->minw = 0;
	measure_content = b;
	mx = k == KW_MIN_CONTENT ? mn : measure(l, b) - extra;
	measure_content = NULL;
	l->minw = was;
	if (k == KW_FIT_CONTENT && mx > avail)
		mx = avail > mn ? avail : mn;
	return mx > 0 ? mx : 0;
}
#endif

/* v (a cell's margin box's width) no narrower than its min-width in px
   asks: as browsers do, though CSS 2.1 leaves it undefined (17.5.2;
   Bandcamp's player, its progress bar's cell of min-width 270px drawn
   3px wide, its buttons crowded on the play button, 27 Nov 2026). Not
   in percent, whose base a column's width can't be */
static int32_t cell_floor(L *l, box *c, int32_t v)
{
	int32_t mn;
	if (c->anon || (EC_K(c->st, EP_MIN_WIDTH) == EK_KW && EC_V(c->st, EP_MIN_WIDTH).i == KW_AUTO) ||
	    kw(c->st, EP_DISPLAY) != KW_TABLE_CELL || (mn = len(l, c->st, EP_MIN_WIDTH, AUTO)) == AUTO ||
	    mn <= 0)
		return v;
	mn += kw(c->st, EP_BOX_SIZING) == KW_BORDER_BOX ?
	      len0(l, c->st, EP_MARGIN_LEFT, AUTO) + len0(l, c->st, EP_MARGIN_RIGHT, AUTO) : extras(l, c);
	return v < mn ? mn : v;
}

static int32_t cell_pref(L *l, box *c, int32_t w)
{
	int32_t cw = c->anon ? AUTO : len(l, c->st, EP_WIDTH, w);
	if (cw == AUTO) {
		/* its widest, and what of its margins is a share of w (a
		   percentage, which measure can't know: margin: 0 20%) */
		int32_t m = measure(l, c);
		if (!c->anon && w != AUTO && (EC_K(c->st, EP_MARGIN_LEFT) == EK_PCT || EC_K(c->st, EP_MARGIN_LEFT) == EK_CALC ||
					    EC_K(c->st, EP_MARGIN_RIGHT) == EK_PCT || EC_K(c->st, EP_MARGIN_RIGHT) == EK_CALC))
			m += len0(l, c->st, EP_MARGIN_LEFT, w) - len0(l, c->st, EP_MARGIN_LEFT, AUTO) +
			     len0(l, c->st, EP_MARGIN_RIGHT, w) - len0(l, c->st, EP_MARGIN_RIGHT, AUTO);
		return cell_floor(l, c, cap_max(l, c, m, w));
	}
	if (kw(c->st, EP_BOX_SIZING) == KW_BORDER_BOX)
		cw += len0(l, c->st, EP_MARGIN_LEFT, w) + len0(l, c->st, EP_MARGIN_RIGHT, w);
	else
		cw += extras(l, c);
	cw = cap_max(l, c, cw, w);
	if (kw(c->st, EP_DISPLAY) == KW_TABLE_CELL) {
		/* a cell's width is the least it takes, not the most: no
		   narrower than its narrowest content (CSS 2.1, 17.5.2.2: a
		   column's least is its cells' min-content; a date picker's
		   cells of 20px, its bold "Su" wider at a zoom that makes
		   them 18). A float's, a flex or grid item's or a positioned
		   box's width is its width, its content overflowing it
		   (10.2), and costs no second measure */
		int32_t m = cell_floor(l, c, cell_min(l, c));
		/* at its narrowest a cell is its content's narrowest, its width
		   in px or in percent what its column would have, not a least:
		   a table narrower than its cells' widths takes from each, as
		   browsers do (Chromium: width 300 with two cells of 200, 150
		   each), not grown past its own (apollo-computer.com's 980px
		   tables with cells asking 1180, their text past the grey box
		   round them, a V4SA tester, 18 Nov 2026); a percentage the
		   same (AtariAge's forum list, its middle cell 100%, the cells
		   beside it pushed off the page) */
		if (l->minw)
			return m;
		return m > cw ? m : cw;
	}
	return cw;
}

static int rowspan(const box *c);

/* a cell over columns i.. (span of them): what it needs beyond their
   widths (and the spacing sp between them) given to them by their
   widths (CSS 2.1, 17.5.2.2) */
static void span_widths(L *l, box *c, int i, int span, int32_t w, int32_t *cols, int32_t sp)
{
	int last = i + span > MAXCOLS ? MAXCOLS : i + span, k;
	int32_t p = cell_pref(l, c, w), have = 0, more, given = 0;
	for (k = i; k < last; k++)
		have += cols[k];
	more = p - have - (last - i - 1) * sp;
	if (more <= 0)
		return;
	for (k = i; k < last; k++) {
		int32_t add = have > 0 ? (int32_t) ((int64_t) more * cols[k] / have) : more / (last - i);
		cols[k] += add;
		given += add;
	}
	cols[last - 1] += more - given;
}

/* the cells over several columns met in pass 0 (columns), for pass 1 */
#define SPANS 64
typedef struct {
	int n, over;			/* over: more than SPANS, pass 1 walks the rows */
	struct {
		box *c;
		int16_t i, span;
	} e[SPANS];
} SPANNED;

/* a row's cells' widths into their columns; occ: per column, the rows a
   cell from a row above still takes (as row_layout skips them). Pass 0
   takes the cells of one column and notes the others in sd; pass 1
   (only when there were more than SPANS) takes those over several
   (span_widths) */
static void col_row(L *l, box *r, int32_t w, int32_t *cols, int *n, int *occ, int pass, int32_t sp,
		    SPANNED *sd, int coll)
{
	box *c;
	int i = 0, k, taken[MAXCOLS];
	int32_t prev_r = 0;		/* where borders collapse, the right border of the cell before */
	for (k = 0; k < MAXCOLS; k++)
		taken[k] = occ[k] > 0;
	for (c = r->first; c != NULL && i < MAXCOLS; c = c->next) {
		int span = colspan(c), rs = rowspan(c);
		while (i < MAXCOLS && taken[i])
			i++;
		if (i >= MAXCOLS)
			break;
		if (span == 1 && pass == 0) {
			/* (where borders collapse, its left may be the wider right
			   of the cell before: room for that) */
			int32_t p = cell_pref(l, c, w) + prev_r;
			if (p > cols[i])
				cols[i] = p;
		} else if (span > 1 && pass == 0) {
			if (sd->n < SPANS) {
				sd->e[sd->n].c = c;
				sd->e[sd->n].i = (int16_t) i;
				sd->e[sd->n++].span = (int16_t) span;
			} else {
				sd->over = 1;
			}
		} else if (span > 1 && pass == 1) {
			span_widths(l, c, i, span, w, cols, sp);
		}
		if (coll && pass == 0) {
			BEDGE e;
			bedge(l, c, 1, &e);
			prev_r = e.w;
		}
		for (k = i; k < i + span && k < MAXCOLS; k++)
			if (rs > 1)
				occ[k] = rs;
		i += span;
	}
	for (k = 0; k < MAXCOLS; k++)
		if (occ[k] > 0)
			occ[k]--;
	if (i > MAXCOLS)
		i = MAXCOLS;
	if (i > *n)
		*n = i;
}

/* a table's columns at their widest, sp apart; returns their number */
static int columns(L *l, box *t, int32_t w, int32_t *cols, int32_t sp)
{
	box *c, *r;
	int n = 0, occ[MAXCOLS], pass, k, coll = collapses(t);
	SPANNED sd;
	memset(cols, 0, MAXCOLS * sizeof *cols);
	sd.n = sd.over = 0;
	for (pass = 0; pass < 2; pass++) {
		if (pass == 1 && !sd.over) {
			/* the cells over several columns, as noted */
			for (k = 0; k < sd.n; k++)
				span_widths(l, sd.e[k].c, sd.e[k].i, sd.e[k].span, w, cols, sp);
			break;
		}
		memset(occ, 0, sizeof occ);
		for (c = t->first; c != NULL; c = c->next) {
			if (c->tablerow)
				col_row(l, c, w, cols, &n, occ, pass, sp, &sd, coll);
			else if (!c->row)
				for (r = c->first; r != NULL; r = r->next)
					if (r->tablerow)
						col_row(l, r, w, cols, &n, occ, pass, sp, &sd, coll);
		}
	}
	return n;
}

/* fits the columns into w: shares out what is over or under. Too wide,
   each keeps the narrowest it goes (mins: its longest word) and the rest
   is shared by how much more each would take */
static void fit_columns(int32_t *cols, const int32_t *mins, int n, int32_t w, int grow)
{
	int32_t total = 0, given = 0, tmin = 0;
	int i;
	for (i = 0; i < n; i++) {
		if (cols[i] < 1)
			cols[i] = 1;
		total += cols[i];
		tmin += mins[i] < cols[i] ? mins[i] : cols[i];
	}
	if (total == w || n == 0 || (total < w && !grow))
		return;
	if (total > w && tmin <= w) {
		int32_t room = w - tmin, extra = total - tmin;
		for (i = 0; i < n; i++) {
			int32_t m = mins[i] < cols[i] ? mins[i] : cols[i];
			int32_t k = m + (extra > 0 ? (int32_t) ((int64_t) (cols[i] - m) * room / extra) : 0);
			cols[i] = k < 1 ? 1 : k;
			given += cols[i];
		}
		if (w - given > 0)
			cols[n - 1] += w - given;
		return;
	}
	for (i = 0; i < n; i++) {
		int32_t k = (int32_t) ((int64_t) cols[i] * w / total);
		if (k < 1)
			k = 1;
		cols[i] = k;
		given += k;
	}
	if (w - given > 0)
		cols[n - 1] += w - given;
}

/* a background item made dh taller: a gradient as tall as its box with
   it */
static void taller(dl_item *d, int32_t dh)
{
	d->h += dh;
	if (d->type == DL_GRAD && d->tile != NULL && d->tile->grow)
		((dl_tile *) d->tile)->h += dh;
}

/* a block's background and borders (as layout_block left them in
   last_bg, last_bd) made dh taller */
static void stretch(L *l, long bg, const long *bd, int32_t dh)
{
	dl_item *it = l->p->items;
	if (dh <= 0)
		return;
	if (bg >= 0) {
		taller(&it[bg], dh);
		if (it[bg].type == DL_FILL && (it[bg].flags & DLF_TILE))
			taller(&it[bg + 1], dh);	/* its picture or gradient */
	}
	if (bd[1] >= 0)
		it[bd[1]].y += dh;
	if (bd[2] >= 0)
		it[bd[2]].h += dh;
	if (bd[3] >= 0)
		it[bd[3]].h += dh;
	if (bd[4] >= 0)
		it[bd[4]].h += dh;	/* its clip (DL_CLIP) */
	if (bd[5] >= 0)
		it[bd[5]].h += dh;	/* its link's click area */
}

/* a flex column of no set height, as flex_layout left it (box.fc): its
   items' places in the list, backgrounds and borders, and flex-grow, for
   placing them by its justify-content and flex-grow when a grid row or a
   flex line makes it taller (cards whose buttons go to their bottom) */
struct fcol {
	int n, jc;
	int32_t sumgrow;
	struct fci {
		long k0, k1, bg, bd[NBD];
		int32_t grow;
	} i[1];
};

static void shift_range(L *l, long k0, long k1, int32_t dx, int32_t dy);
static void distribute(int how, int32_t free, int n, int32_t *start, int32_t *between);

/* a block made dh taller by its row or line: its background and borders,
   and a flex column's items placed in the room */
static void stretch_box(L *l, box *b, long bg, const long *bd, int32_t dh)
{
	const struct fcol *fc = b->fc;
	int32_t start, between, given = 0;
	int i;
	if (dh <= 0)
		return;
	stretch(l, bg, bd, dh);
	if (fc == NULL || fc->i[fc->n - 1].k1 > l->p->nitems)
		return;
	if (fc->sumgrow > 0) {
		/* taller by flex-grow, those below moved down */
		for (i = 0; i < fc->n; i++) {
			int32_t add = (int32_t) ((int64_t) dh * fc->i[i].grow / fc->sumgrow);
			shift_range(l, fc->i[i].k0, fc->i[i].k1, 0, given);
			stretch(l, fc->i[i].bg, fc->i[i].bd, add);
			given += add;
		}
		return;
	}
	distribute(fc->jc, dh, fc->n, &start, &between);
	for (i = 0; i < fc->n; i++)
		shift_range(l, fc->i[i].k0, fc->i[i].k1, 0, start + i * between);
}

/* a cell's content (its items from k0 to k1, but its background and
   borders) moved down dy: vertical-align middle or bottom */
static void cell_shift(L *l, long k0, long k1, long bg, const long *bd, int32_t dy)
{
	long k;
	int j;
	if (dy <= 0)
		return;
	if (l->last_base != AUTO && l->last_k >= k0 && l->last_k < k1)
		l->last_base += dy;
	for (k = k0; k < k1; k++) {
		if (k == bg || (bg >= 0 && k == bg + 1 && l->p->items[bg].type == DL_FILL &&
				(l->p->items[bg].flags & DLF_TILE)))
			continue;
		for (j = 0; j < NBD && bd[j] != k; j++)
			;
		if (j == NBD)
			l->p->items[k].y += dy;
	}
}

static int rowspan(const box *c)
{
	const char *v = c->n != NULL ? dn_attr(c->n, "rowspan") : NULL;
	int n = v != NULL ? atoi(v) : 1;
	return n < 1 ? 1 : n > 1000 ? 1000 : n;
}

/* ---------------------------------------------------------------- collapsed borders */

/* a row group (thead, tbody, tfoot) */
static int row_group(const box *g)
{
	int d;
	if (g == NULL || g->anon || g->st == NULL)
		return 0;
	d = kw(g->st, EP_DISPLAY);
	return d == KW_TABLE_ROW_GROUP || d == KW_TABLE_HEADER_GROUP || d == KW_TABLE_FOOTER_GROUP;
}

/* a table whose borders collapse into its cells (CSS 2.1, 17.6.2): one
   that asks, with rows of its own (in it, or in its row groups); one
   without keeps its own borders */
/* a row with a cell of the page's in it (not only an anonymous cell
   round a table's text: table_anon) */
static int real_row(const box *r)
{
	const box *k;
	if (!r->tablerow)
		return 0;
	if (!r->anon)
		return 1;
	for (k = r->first; k != NULL; k = k->next)
		if (!k->anon)
			return 1;
	return 0;
}

static int collapses(const box *t)
{
	const box *c, *r;
	if (!t->table || t->anon || kw(t->st, EP_BORDER_COLLAPSE) != KW_COLLAPSE)
		return 0;
	for (c = t->first; c != NULL; c = c->next) {
		if (real_row(c))
			return 1;
		if (row_group(c) || (c->anon && !c->tablerow))
			for (r = c->first; r != NULL; r = r->next)
				if (real_row(r))
					return 1;
	}
	return 0;
}

/* a box's border on a side (0 top, 1 right, 2 bottom, 3 left), for
   collapsing; none for an anonymous box */
static void bedge(L *l, const box *b, int side, BEDGE *e)
{
	static const int st[4] = { EP_BORDER_TOP_STYLE, EP_BORDER_RIGHT_STYLE, EP_BORDER_BOTTOM_STYLE,
				   EP_BORDER_LEFT_STYLE };
	static const int wd[4] = { EP_BORDER_TOP_WIDTH, EP_BORDER_RIGHT_WIDTH, EP_BORDER_BOTTOM_WIDTH,
				   EP_BORDER_LEFT_WIDTH };
	static const int co[4] = { EP_BORDER_TOP_COLOR, EP_BORDER_RIGHT_COLOR, EP_BORDER_BOTTOM_COLOR,
				   EP_BORDER_LEFT_COLOR };
	e->w = 0;
	e->c = 0;
	e->st = KW_NONE;
	if (b == NULL || b->anon || b->st == NULL)
		return;
	e->st = kw(b->st, st[side]);
	if (e->st > KW_HIDDEN) {
		e->w = len0(l, b->st, wd[side], AUTO);
		if (e->w == 0 && EC_V(b->st, wd[side]).i > 0)
			e->w = 1;	/* a thin one: a pixel, not nothing */
		e->c = color(b->st, co[side]);
	}
}

static int brank(int st)
{
	switch (st) {
	case KW_DOUBLE: return 8;
	case KW_SOLID: return 7;
	case KW_DASHED: return 6;
	case KW_DOTTED: return 5;
	case KW_RIDGE: return 4;
	case KW_OUTSET: return 3;
	case KW_GROOVE: return 2;
	case KW_INSET: return 1;
	default: return 0;
	}
}

/* *a becomes the one of two borders on an edge that wins (CSS 2.1,
   17.6.2.1): hidden, else the wider, else by its style; *a, given first
   (a cell before its row, the cell further left or up), on a tie */
static void bwin(BEDGE *a, const BEDGE *b)
{
	if (a->st == KW_HIDDEN)
		return;
	if (b->st == KW_HIDDEN || b->w > a->w || (b->w == a->w && brank(b->st) > brank(a->st)))
		*a = *b;
}

/* the table's rows after row r (in its group, then in the groups
   after), counted up to max */
static int rows_after(const box *r, int max)
{
	const box *k, *g;
	int n = 0;
	for (k = r->next; k != NULL && n < max; k = k->next)
		if (k->tablerow)
			n++;
	g = r->parent;
	if (g == NULL || g->table)
		return n;
	for (g = g->next; g != NULL && n < max; g = g->next) {
		if (g->tablerow)
			n++;
		else if (!g->row)
			for (k = g->first; k != NULL && n < max; k = k->next)
				if (k->tablerow)
					n++;
	}
	return n;
}

/* the borders of a row's cells where the table's collapse: each edge
   drawn once, by the cell after it (its top and left), its winner of the
   borders that meet there (the cells', the row's, the group's, the
   table's); the cells on the table's right and at its foot draw those
   too. ce: per cell, 4 edges (top, right, bottom, left) */
static void collapse_row(L *l, box *row, box **kids, const int *start, int n, const int *above,
			 const int32_t *colx, int32_t cy, BEDGE (*ce)[4], int *cover)
{
	struct coll *t = l->coll;
	const box *g = row->parent;
	BEDGE re[4], ge[4], none = { 0, 0, KW_NONE }, e, own[4];
	int grp = row_group(g), gfirst = 0, glast = 1, i, k, maxrs = 1, after;
	const box *q;
	for (k = 0; k < 4; k++) {
		bedge(l, row, k, &re[k]);
		bedge(l, grp ? g : NULL, k, &ge[k]);
	}
	if (grp) {
		for (q = g->first; q != NULL && !q->tablerow; q = q->next)
			;
		gfirst = q == row;
		for (q = row->next; q != NULL && !q->tablerow; q = q->next)
			;
		glast = q == NULL;
	}
	memset(cover, 0, MAXCOLS * sizeof *cover);
	for (i = 0; i < n; i++) {
		int r = rowspan(kids[i]);
		if (r > maxrs)
			maxrs = r;
		for (k = start[i]; k < start[i] + colspan(kids[i]) && k < l->ncols; k++)
			cover[k] = 1;
	}
	after = rows_after(row, maxrs);
	t->first = t->rows == 0;
	t->last = after == 0;
	for (k = 0; k < l->ncols; k++) {
		if (above[k])
			continue;
		if (!cover[k] && t->rows > 0 && t->bot[k].w > 0)
			/* no cell here: the line under the one above drawn all the same */
			fill(l, colx[k], cy, colx[k + 1] - colx[k], t->bot[k].w, fade(t->bot[k].c, l->alpha));
		if (!cover[k])
			t->bot[k] = none;
		t->right[k] = none;
	}
	for (i = 0; i < n; i++) {
		int c0 = start[i], c1 = c0 + colspan(kids[i]), rs = rowspan(kids[i]), end = after < rs;
		if (c0 >= l->ncols) {
			memset(ce[i], 0, sizeof ce[i]);
			continue;
		}
		if (c1 > l->ncols)
			c1 = l->ncols;
		for (k = 0; k < 4; k++)
			if (kids[i]->anon || kw(kids[i]->st, EP_VISIBILITY) == KW_VISIBLE)
				bedge(l, kids[i], k, &own[k]);
			else
				own[k] = none;	/* a hidden cell's own aren't shown (collapse_gaps) */
		/* its top: the bottom of the cells above it, or the table's */
		if (t->rows == 0) {
			e = own[0];
		} else {
			e = t->bot[c0];
			for (k = c0 + 1; k < c1; k++)
				bwin(&e, &t->bot[k]);
			bwin(&e, &own[0]);
		}
		bwin(&e, &re[0]);
		if (gfirst)
			bwin(&e, &ge[0]);
		if (t->rows == 0)
			bwin(&e, &t->t[0]);
		ce[i][0] = e;
		/* its left: the right of the cell beside it, or the table's */
		if (c0 == 0) {
			e = own[3];
			bwin(&e, &re[3]);
			bwin(&e, &ge[3]);
			bwin(&e, &t->t[3]);
		} else {
			e = t->right[c0 - 1];
			bwin(&e, &own[3]);
		}
		ce[i][3] = e;
		/* its right: the cell beside draws it, if there is one */
		if (c1 >= l->ncols) {
			e = own[1];
			bwin(&e, &re[1]);
			bwin(&e, &ge[1]);
			bwin(&e, &t->t[1]);
			ce[i][1] = e;
		} else {
			ce[i][1] = above[c1] || (i + 1 < n && start[i + 1] == c1) ? none : own[1];
		}
		t->right[c1 - 1] = own[1];
		/* its bottom: the cell below draws it, unless the table ends here */
		e = own[2];
		if (rs == 1) {
			bwin(&e, &re[2]);
			if (glast)
				bwin(&e, &ge[2]);
		}
		if (end)
			bwin(&e, &t->t[2]);
		ce[i][2] = end ? e : none;
		for (k = c0; k < c1; k++)
			t->bot[k] = end ? none : e;
	}
	t->rows++;
}

/* a row's edges collapse_row couldn't give a cell to draw, once its
   height (lineh) is known: the table's own borders beside a place with no
   cell, and the edges a hidden cell owns (its neighbours' borders, which
   show; the cell itself draws nothing) */
static void collapse_gaps(L *l, box **kids, const int *start, int n, const int *above, const int *cover,
			  const int32_t *colx, int32_t cy, int32_t lineh, BEDGE (*ce)[4])
{
	struct coll *t = l->coll;
	int i, k, nc = l->ncols;
	for (k = 0; k < nc; k++) {
		if (above[k] || cover[k])
			continue;
		if (t->first)
			fill(l, colx[k], cy, colx[k + 1] - colx[k], t->t[0].w, fade(t->t[0].c, l->alpha));
		if (t->last)
			fill(l, colx[k], cy + lineh - t->t[2].w, colx[k + 1] - colx[k], t->t[2].w,
			     fade(t->t[2].c, l->alpha));
		if (k == 0)
			fill(l, colx[0], cy, t->t[3].w, lineh, fade(t->t[3].c, l->alpha));
		if (k == nc - 1)
			fill(l, colx[nc] - t->t[1].w, cy, t->t[1].w, lineh, fade(t->t[1].c, l->alpha));
	}
	for (i = 0; i < n; i++) {
		int c0 = start[i], c1;
		int32_t x0, x1;
		if (c0 >= nc || kids[i]->anon || kw(kids[i]->st, EP_VISIBILITY) == KW_VISIBLE)
			continue;
		c1 = c0 + colspan(kids[i]);
		if (c1 > nc)
			c1 = nc;
		x0 = colx[c0];
		x1 = colx[c1];
		fill(l, x0, cy, x1 - x0, ce[i][0].w, fade(ce[i][0].c, l->alpha));
		if (rowspan(kids[i]) > 1)
			continue;	/* (its height not known yet: its top only) */
		fill(l, x0, cy + lineh - ce[i][2].w, x1 - x0, ce[i][2].w, fade(ce[i][2].c, l->alpha));
		fill(l, x0, cy, ce[i][3].w, lineh, fade(ce[i][3].c, l->alpha));
		fill(l, x1 - ce[i][1].w, cy, ce[i][1].w, lineh, fade(ce[i][1].c, l->alpha));
	}
}

/* children side by side: a table row's cells */
static int32_t row_layout(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t *first)
{
	box *c;
	int n = 0, i, col = 0;
	int32_t *pref, total = 0, h = 0, cx, lineh = 0, cy = y, *cols = b->tablerow ? l->cols : NULL;
	int32_t colx[MAXCOLS + 1];
	box **kids;
	int *start = NULL, above[MAXCOLS];
	long *k0 = NULL, *k1 = NULL, *kbg = NULL, (*kbd)[NBD] = NULL;
	int32_t *hh = NULL, *fb = NULL, rbase = AUTO, rw = 0;
	int fi = -1, rtl;
	long kc;
	BEDGE (*ce)[4] = NULL;		/* its cells' borders where they collapse */
	int cover[MAXCOLS];		/* the columns its cells take */

	for (c = b->first; c != NULL; c = c->next)
		n++;
	if (n == 0)
		return 0;
	pref = malloc(n * sizeof *pref);
	kids = malloc(n * sizeof *kids);
	start = malloc(n * sizeof *start);
	k0 = malloc(n * sizeof *k0);
	k1 = malloc(n * sizeof *k1);
	kbg = malloc(n * sizeof *kbg);
	kbd = malloc(n * sizeof *kbd);
	hh = malloc(2 * n * sizeof *hh);
	if (pref == NULL || kids == NULL || start == NULL || k0 == NULL || k1 == NULL || kbg == NULL || kbd == NULL ||
	    hh == NULL) {
		free(pref);
		free(kids);
		free(start);
		free(k0);
		free(k1);
		free(kbg);
		free(kbd);
		free(hh);
		l->fail = 1;
		return 0;
	}
	fb = hh + n;		/* each cell's first baseline, from the row's top */
	if (cols != NULL) {
		/* where each column starts; which are taken by a cell from a row above */
		colx[0] = x + l->sp_h;
		for (i = 0; i < l->ncols; i++)
			colx[i + 1] = colx[i] + cols[i] + l->sp_h;
		for (i = 0; i < MAXCOLS; i++)
			above[i] = l->spans != NULL && l->spans[i].rows > 0;
		rw = colx[l->ncols] + l->sp_h - x;	/* (the row's width) */
	}
	/* a right-to-left table's columns from its right (CSS 2.1, 17.5:
	   the table's direction): each cell laid out where its mirror is,
	   the collapsed borders' fills mirrored once made */
	rtl = cols != NULL && !l->visual && b->st != NULL && kw(b->st, EP_DIRECTION) == KW_RTL;
	for (c = b->first, i = 0; c != NULL; c = c->next, i++) {
		kids[i] = c;
		start[i] = 0;
		if (cols != NULL) {
			/* a table's row: its cells take the table's columns, past
			   those a cell from above still takes */
			int span = colspan(c), k;
			while (col < l->ncols && above[col])
				col++;
			start[i] = col;
			pref[i] = 0;
			for (k = 0; k < span && col < l->ncols; k++)
				pref[i] += cols[col++] + (k > 0 ? l->sp_h : 0);
		} else {
			pref[i] = cell_pref(l, c, w);
		}
		if (pref[i] < 1)
			pref[i] = 1;
		total += pref[i];
	}
	if (cols != NULL) {
		/* the columns already fit the table */
	} else if (!b->wrap) {
		if (total > w) {
			/* too wide: each gives up a share, none below a little */
			int32_t minw = w / (n * 2) > 24 ? 24 : w / (n * 2);
			for (i = 0; i < n; i++) {
				pref[i] = (int32_t) ((int64_t) pref[i] * w / total);
				if (pref[i] < minw)
					pref[i] = minw;
			}
		} else if (b->tablerow && total < w && n > 0) {
			/* a table row fills its width: the room goes to its cells by their size */
			int32_t room = w - total, given = 0;
			for (i = 0; i < n; i++) {
				int32_t add = (int32_t) ((int64_t) room * pref[i] / total);
				pref[i] += add;
				given += add;
			}
			pref[n - 1] += room - given;
		}
	}
	cx = x;
	if (cols != NULL) {
		cx += l->sp_h;
		cy += l->sp_v;
		if (l->coll != NULL) {
			ce = malloc(n * sizeof *ce);
			if (ce == NULL) {
				l->fail = 1;
			} else {
				kc = l->p->nitems;
				collapse_row(l, b, kids, start, n, above, colx, cy, ce, cover);
				if (rtl)
					mirror_items(l, kc, l->p->nitems, x, x + rw);
			}
		}
	}
	for (i = 0; i < n; i++) {
		int32_t mb, ch, f = AUTO, pw = pref[i] > w ? w : pref[i];
		if (cols != NULL && start[i] < l->ncols)
			cx = colx[start[i]];
		if (b->wrap && cx > x && cx + pw > x + w) {
			cy += lineh;
			lineh = 0;
			cx = x;
		}
		k0[i] = l->p->nitems;
		if (ce != NULL) {
			l->cbd = ce[i];
			l->cbd_box = kids[i];
		}
		ch = layout_block(l, kids[i], rtl ? 2 * x + rw - cx - pw : cx, cy, pw, 1, &mb, &f);
		l->cbd = NULL;
		k1[i] = l->p->nitems;
		kbg[i] = l->last_bg;
		memcpy(kbd[i], l->last_bd, sizeof kbd[i]);
		hh[i] = ch;
		fb[i] = AUTO;
		if (*first == AUTO && f != AUTO) {
			*first = f;
			fi = i;
		}
		/* a cell taking rows below doesn't set this row's height */
		if (ch > lineh && !(cols != NULL && rowspan(kids[i]) > 1 && l->spans != NULL))
			lineh = ch;
		if (b->tablerow && f != AUTO && !kids[i]->anon && kw(kids[i]->st, EP_VERTICAL_ALIGN) == KW_BASELINE &&
		    !(cols != NULL && rowspan(kids[i]) > 1 && l->spans != NULL)) {
			/* vertical-align: baseline (valign=baseline): its first
			   line's baseline on the row's (CSS 2.1, 17.5.3; one
			   taking rows below stays at its top) */
			fb[i] = f - cy;
			if (rbase == AUTO || fb[i] > rbase)
				rbase = fb[i];
		}
		cx += pw + (cols != NULL ? l->sp_h : 0);
	}
	if (rbase != AUTO) {
		/* the baseline cells' content down to the row's baseline, the
		   row as tall as that needs */
		for (i = 0; i < n; i++) {
			int32_t dy = fb[i] != AUTO ? rbase - fb[i] : 0;
			if (dy <= 0)
				continue;
			cell_shift(l, k0[i], k1[i], kbg[i], kbd[i], dy);
			if (hh[i] + dy > lineh)
				lineh = hh[i] + dy;
			if (i == fi)
				*first += dy;
		}
	}
	if (cols != NULL && l->spans != NULL) {
		int k;
		/* the cells from above that end in this row: the row as tall as
		   they need, and they as tall as their rows */
		for (k = 0; k < l->ncols; k++) {
			struct span *sp = &l->spans[k];
			if (!above[k] || --sp->rows > 0 || sp->head != k)
				continue;
			if (sp->top + sp->h > cy + lineh)
				lineh = sp->top + sp->h - cy;
		}
		for (k = 0; k < l->ncols; k++) {
			struct span *sp = &l->spans[k];
			int32_t dh = cy + lineh - sp->top - sp->h;
			if (!above[k] || sp->rows != 0 || sp->head != k)
				continue;
			stretch(l, sp->bg, sp->bd, dh);
			if (sp->va == KW_MIDDLE || sp->va == KW_BOTTOM)
				cell_shift(l, sp->k0, sp->k1, sp->bg, sp->bd, sp->va == KW_MIDDLE ? dh / 2 : dh);
		}
		/* this row's cells that take rows below */
		for (i = 0; i < n; i++) {
			int rs = rowspan(kids[i]), span = colspan(kids[i]), j;
			if (rs < 2)
				continue;
			for (j = start[i]; j < start[i] + span && j < l->ncols; j++) {
				struct span *sp = &l->spans[j];
				sp->rows = rs - 1;
				sp->head = start[i];
				sp->top = cy;
				sp->h = hh[i];
				sp->bg = kbg[i];
				memcpy(sp->bd, kbd[i], sizeof sp->bd);
				sp->k0 = k0[i];
				sp->k1 = k1[i];
				sp->va = kids[i]->anon ? 0 : kw(kids[i]->st, EP_VERTICAL_ALIGN);
			}
		}
	}
	if (b->tablerow && !b->anon && b->st != NULL) {
		/* a row's height is its least (CSS 2.1, 17.5.3: the row as
		   tall as its height and its tallest cell): apollo-computer.com's
		   menu, <tr height="37"> under 30 device px of tab pictures, was
		   a line of text tall (a V4SA tester, 18 Nov 2026) */
		int32_t rh = len(l, b->st, EP_HEIGHT, AUTO);
		if (rh != AUTO && rh > lineh)
			lineh = rh;
	}
	/* each cell as tall as its row (a flex row's items too: they
	   stretch), its content where vertical-align puts it */
	if (!b->wrap) {
		for (i = 0; i < n; i++) {
			int32_t dh = lineh - hh[i];
			int va;
			if (cols != NULL && rowspan(kids[i]) > 1 && l->spans != NULL)
				continue;
			stretch(l, kbg[i], kbd[i], dh);
			va = kids[i]->anon ? 0 : kw(kids[i]->st, EP_VERTICAL_ALIGN);
			if (b->tablerow && dh > 0 && (va == KW_MIDDLE || va == KW_BOTTOM))
				cell_shift(l, k0[i], k1[i], kbg[i], kbd[i], va == KW_MIDDLE ? dh / 2 : dh);
		}
	}
	if (ce != NULL) {
		kc = l->p->nitems;
		collapse_gaps(l, kids, start, n, above, cover, colx, cy, lineh, ce);
		if (rtl)
			mirror_items(l, kc, l->p->nitems, x, x + rw);
	}
	h = cy + lineh - y;
	free(ce);
	free(pref);
	free(kids);
	free(start);
	free(k0);
	free(k1);
	free(kbg);
	free(kbd);
	free(hh);
	return h;
}

/* a float's width in a block w wide: the width it asks for, wider than
   w or not (CSS 2.1, 10.3.5: Bandcamp's two columns of 756px in a body
   narrower, the left one pushed under the cover, 27 Nov 2026), or its
   widest within w; an inline-block's (fit) within w whatever it asks
   (as it was: a button of width 100% and padding, border-box in
   browsers' sheets but not EWeb's, would push the page wider) */
static int32_t float_width(L *l, box *c, int32_t w, int fit)
{
	CODE_PAD((uintptr_t) c == 1, CP_LAYOUT_FLOAT_WIDTH);
	int32_t wf = cell_pref(l, c, w), mn;
	if (wf > w && (fit || c->anon || EC_K(c->st, EP_WIDTH) == EK_KW))
		wf = w;
	if (!c->anon && (mn = len(l, c->st, EP_MIN_WIDTH, w)) != AUTO) {
		/* its min-width, which wins (CSS 2.1, 10.4): the border box's
		   under border-box, else its content's (a float or an
		   inline-block of min-width: webdriveruniversity.com's) */
		mn += kw(c->st, EP_BOX_SIZING) == KW_BORDER_BOX ?
		      len0(l, c->st, EP_MARGIN_LEFT, w) + len0(l, c->st, EP_MARGIN_RIGHT, w) : extras(l, c);
		if (wf < mn)
			wf = mn;
	}
	/* (an inline-block may be none wide, as measure has it: an empty one
	   at 1 pushed the text beside it past its float's width, and phpBB's
	   "Quick links" after its icon broke in two, atari-forum.com) */
	return wf < (fit ? 0 : 1) ? (fit ? 0 : 1) : wf;
}

/* a float of the block being laid out (its content x..x+w), its top no
   higher than y: laid out at its width (wf, or AUTO: float_width's),
   then put as far left or right as it goes where it fits beside the
   floats already there, else below them */
static void place_float(L *l, box *c, int32_t x, int32_t w, int32_t y, int32_t wf)
{
	int right = kw(c->st, EP_FLOAT) == KW_RIGHT, clr = kw(c->st, EP_CLEAR), tries;
	int32_t hf, mb, f = AUTO, fy, lx = x, rx = x + w, nb, lb = l->last_base;
	long k0 = l->p->nitems, b0 = nblocks(l), f0 = l->nlater, f1, lk = l->last_k;
	FLT *fl;
	if (wf == AUTO)
		wf = float_width(l, c, w, 0);
	l->mov++;
	hf = layout_block(l, c, 0, 0, wf, 1, &mb, &f);
	l->mov--;
	f1 = l->nlater;
	l->last_base = lb;	/* (not in the flow: not an inline-block's baseline) */
	l->last_k = lk;
	if (l->fail)
		return;
	fy = y > l->fl_top ? y : l->fl_top;
	if (clr == KW_LEFT || clr == KW_RIGHT || clr == KW_BOTH) {
		int32_t cb = floats_bottom(l, clr);
		if (cb != AUTO && cb > fy)
			fy = cb;
	}
	for (tries = 0; tries < 64; tries++) {
		if (!band(l, fy, fy + (hf > 0 ? hf : 1), x, x + w, &lx, &rx) || rx - lx >= wf)
			break;
		nb = next_bottom(l, fy, x, x + w);
		if (nb == AUTO || nb <= fy)
			break;
		fy = nb;
	}
	if (rx - lx < wf) {
		lx = x;
		rx = x + w;
	}
	shift_items(l, k0, right ? rx - wf : lx, fy);
	shift_blocks(l, b0, right ? rx - wf : lx, fy);
	if (c->n != NULL)
		c->n->y += fy;
	place_later(l, f0, f1, right ? rx - wf : lx, fy);
	if (l->nfl == l->flcap) {
		int cap = l->flcap ? l->flcap * 2 : 32;
		FLT *n2 = realloc(l->fl, cap * sizeof *n2);
		if (n2 == NULL) {
			l->fail = 1;
			return;
		}
		l->fl = n2;
		l->flcap = cap;
	}
	fl = &l->fl[l->nfl++];
	fl->x0 = right ? rx - wf : lx;
	fl->x1 = fl->x0 + wf;
	fl->y0 = fy;
	fl->y1 = fy + hf;
	fl->right = (uint8_t) right;
	l->fl_top = fy;
}

/* an absolutely positioned box (or fixed: the page is its containing
   block, as EWeb has no viewport of its own): out of the flow, where
   left, right and top put it in its containing block, else where it
   would have been (sx, sy) */
static void place_bots(L *l, int n, int32_t y, int32_t ch);

static void place_abs(L *l, box *c, int32_t sx, int32_t sy)
{
	int fixed = kw(c->st, EP_POSITION) == KW_FIXED;
	int32_t cbx = fixed ? 0 : l->cbx, cby = fixed ? 0 : l->cby, cbw = fixed ? l->p->width : l->cbw;
	int32_t left, right, top, bottom, wf, mb, f = AUTO, ax, ay, hgt, lb = l->last_base;
	int by_top;
	int32_t ml0, mlr;	/* its margins: the left, and both (negative ones too) */
	long k0 = l->p->nitems, b0 = nblocks(l), f0, f1, lk = l->last_k, c0 = l->p->nclips, y0 = l->nlay;
	int s0 = l->p->nscr;
	uint16_t ovf;
	CODE_PAD((uintptr_t) c == 1, CP_LAYOUT_PLACE_ABS);
	if ((fixed ? 0 : l->cbmov) < l->mov) {
		/* in a box laid out at (0, 0) to be moved, its containing block
		   outside it: placed once that box has moved (place_later) */
		if (l->nlater == l->latercap) {
			long cap = l->latercap ? l->latercap * 2 : 8;
			struct later *n = realloc(l->later, cap * sizeof *n);
			if (n == NULL) {
				l->fail = 1;
				return;
			}
			l->later = n;
			l->latercap = cap;
		}
		l->later[l->nlater].c = c;
		l->later[l->nlater].sx = sx;
		l->later[l->nlater].sy = sy;
		l->later[l->nlater].alpha = l->alpha;
		l->later[l->nlater].clip = l->clip;
		l->later[l->nlater++].ctl = l->ctl_in;
		return;
	}
	left = len(l, c->st, EP_LEFT, cbw);
	right = len(l, c->st, EP_RIGHT, cbw);
	top = len(l, c->st, EP_TOP, fixed ? (l->p->opt.height > 0 ? l->p->opt.height : AUTO) : l->cbh);
	ml0 = c->anon ? 0 : len0(l, c->st, EP_MARGIN_LEFT, cbw);
	mlr = c->anon ? 0 : ml0 + len0(l, c->st, EP_MARGIN_RIGHT, cbw);
	if (len(l, c->st, EP_WIDTH, cbw) == AUTO && left != AUTO && right != AUTO) {
		wf = cbw - left - right;	/* stretched between its sides */
	} else {
		wf = cell_pref(l, c, cbw);
		if (len(l, c->st, EP_WIDTH, cbw) == AUTO) {
			/* shrink-to-fit: its widest, but no wider than its
			   containing block has room for beside its left (or,
			   auto, where it would have been) and right, nor
			   narrower than its longest word (CSS 2.1, 10.3.7) */
			int32_t at = left != AUTO ? left : right == AUTO && sx > cbx && sx - cbx < cbw ? sx - cbx : 0;
			int32_t avail = cbw - at - (right != AUTO ? right : 0);
			if (wf > avail) {
				int was = l->minw;
				int32_t mn;
				l->minw = 1;
				mn = measure(l, c);
				l->minw = was;
				wf = avail > mn ? avail : mn;
			}
			if (mlr < 0 && wf - mlr < 1) {
				/* (a negative margin: its widest less than its margins,
				   the longest word's at least) */
				int was = l->minw;
				int32_t mn;
				l->minw = 1;
				mn = measure(l, c);
				l->minw = was;
				if (wf < mn)
					wf = mn;
			}
		}
	}
	{
		/* its min-width, which wins (CSS 2.1, 10.4), as a float's: the
		   border box's under border-box, else its content's. pouet.net's
		   body, absolute with min-width: 100%, shrank to its content,
		   and nothing could be centred in it */
		int32_t mn;
		if (!c->anon && (mn = len(l, c->st, EP_MIN_WIDTH, cbw)) != AUTO) {
			mn += kw(c->st, EP_BOX_SIZING) == KW_BORDER_BOX ?
			      len0(l, c->st, EP_MARGIN_LEFT, cbw) + len0(l, c->st, EP_MARGIN_RIGHT, cbw) : extras(l, c);
			if (wf < mn)
				wf = mn;
		}
	}
	if (wf > cbw)
		wf = cbw;
	/* (its border box a pixel at least: with a negative margin the margin
	   box wf may be less, phpBB's dropdown menus' margin-right -500px with
	   left -9px, 10.3.7's available width the margins' too. Floored at 1,
	   the menu was 501 wide, or, left of the page, dropped as text for
	   screen readers: atari-forum.com's Quick links opened nothing) */
	if (wf < (mlr < 0 ? 1 + mlr : 1))
		wf = mlr < 0 ? 1 + mlr : 1;
	f0 = l->nlater;
	ovf = l->ovf;
	l->ovf = fixed ? 0 : l->cbovf;	/* within its containing block's clips, no others */
	l->abs_box = c;
	l->abs_base = fixed ? l->p->opt.height > 0 ? l->p->opt.height : AUTO : l->cbh;
	l->abs_fill = AUTO;
	if (l->abs_base != AUTO && top != AUTO && len(l, c->st, EP_BOTTOM, l->abs_base) != AUTO &&
	    len(l, c->st, EP_HEIGHT, l->abs_base) == AUTO)
		l->abs_fill = l->abs_base - top - len(l, c->st, EP_BOTTOM, l->abs_base);	/* between top and bottom */
	{
		/* (as by_top 2 below: stretched once its containing block's
		   height is known, what is in it placed by that height then) */
		const box *saved_defer = l->defer_box;
		int will = !fixed && l->cbh == AUTO && top != AUTO && EC_K(c->st, EP_TOP) != EK_PCT &&
			   EC_K(c->st, EP_TOP) != EK_CALC && EC_K(c->st, EP_BOTTOM) == EK_PX &&
			   len(l, c->st, EP_HEIGHT, AUTO) == AUTO;
		l->defer_box = will ? c : NULL;
		l->defer_n = 0;
		l->mov++;
		hgt = layout_block(l, c, 0, 0, wf, 1, &mb, &f);
		l->mov--;
		l->defer_box = saved_defer;
		if (!will)
			l->defer_n = 0;
	}
	l->abs_box = NULL;
	l->ovf = ovf;
	f1 = l->nlater;
	l->last_base = lb;
	l->last_k = lk;
	if (l->fail)
		return;
	ax = left != AUTO ? cbx + left : right != AUTO ? cbx + cbw - right - wf : sx;
	ay = top != AUTO ? cby + top : sy;
	/* placed when the containing block's height is known: by bottom
	   (top auto), or by a top that is a share of that height */
	by_top = !fixed && l->cbh == AUTO && (EC_K(c->st, EP_TOP) == EK_PCT || EC_K(c->st, EP_TOP) == EK_CALC);
	bottom = top == AUTO && !fixed ? len(l, c->st, EP_BOTTOM, AUTO) : AUTO;
	if (!fixed && !by_top && l->cbh == AUTO && top != AUTO && EC_K(c->st, EP_BOTTOM) == EK_PX &&
	    len(l, c->st, EP_HEIGHT, AUTO) == AUTO)
		by_top = 2;	/* (as tall as its top and bottom leave: a bar beside a block) */
	{
		/* text for screen readers only: a box of a pixel that hides
		   what overflows it, or put far off the page: nothing to see,
		   so it goes (and the clips it opened: none of their items is
		   left) */
		int32_t cw = len(l, c->st, EP_WIDTH, cbw), chh = len(l, c->st, EP_HEIGHT, AUTO);
		int hides = kw(c->st, EP_OVERFLOW_X) != KW_VISIBLE || kw(c->st, EP_OVERFLOW_Y) != KW_VISIBLE;
		if ((hides && ((cw != AUTO && cw <= 2) || (chh != AUTO && chh <= 2))) || ax + ml0 + (wf - mlr) <= 0 || ay < -1000) {
			l->nbots -= l->defer_n;	/* (its own entries: their items gone too) */
			l->defer_n = 0;
			l->p->nitems = k0;
			l->p->nclips = c0;
			l->p->nscr = s0;
			l->nlay = y0;
#ifndef EW_ST
			l->p->nblocks = b0;
#endif
			place_later(l, f0, f1, AUTO, AUTO);	/* (what is in it goes too) */
			return;
		}
	}
	if ((bottom != AUTO || by_top) && f1 == f0) {
		/* by its bottom: across now, down when its containing block's
		   height is known (bottom_place); none of what is in it left
		   to place later */
		struct bot *e;
		if (l->nbots == l->botcap) {
			int cap = l->botcap ? l->botcap * 2 : 8;
			struct bot *n = realloc(l->bots, (size_t) cap * sizeof *n);
			if (n == NULL) {
				l->fail = 1;
				return;
			}
			l->bots = n;
			l->botcap = cap;
		}
		shift_items(l, k0, ax, 0);
		shift_blocks(l, b0, ax, 0);
		e = &l->bots[l->nbots++];
		e->k0 = k0;
		e->k1 = l->p->nitems;
		e->b0 = b0;
		e->b1 = nblocks(l);
		e->st = c->st;
		e->by_top = by_top;
		e->h = hgt;
		e->n = c->n;
		e->depth = l->cbdepth;
		e->bg = l->last_bg;
		memcpy(e->bd, l->last_bd, sizeof e->bd);
		e->nested = by_top == 2 ? l->defer_n : 0;
		e->cy = l->defer_cy;
		e->ch = l->defer_ch;
		if (by_top != 2 && l->defer_n > 0) {
			/* (not stretched after all: its own placed by its height now,
			   below its entry) */
			struct bot self = *e;
			l->nbots--;
			place_bots(l, l->defer_n, l->defer_cy, l->defer_ch);
			l->bots[l->nbots++] = self;
		}
		l->defer_n = 0;
		return;
	}
	if (l->defer_n > 0) {
		/* (not stretched: its own placed by its height as laid out) */
		place_bots(l, l->defer_n, l->defer_cy, l->defer_ch);
		l->defer_n = 0;
	}
	shift_items(l, k0, ax, ay);
	shift_blocks(l, b0, ax, ay);
	if (c->n != NULL)
		c->n->y += ay;
	place_later(l, f0, f1, ax, ay);
}

/* the boxes placed by bottom (or a top of a share of the height) in the
   containing block ending (depth l->cbdepth), its padding box from y
   down, ch high: down to where they go */
/* the entry on top of l->bots placed in a padding box y down and ch
   high (and, stretched, its own below it, against its height then) */
static void place_bot(L *l, int32_t y, int32_t ch)
{
	struct bot e = l->bots[--l->nbots];	/* (a copy: those below it are popped as it is placed) */
	int32_t ay = e.by_top ? y + len0(l, e.st, EP_TOP, ch) : y + ch - len0(l, e.st, EP_BOTTOM, ch) - e.h, dh = 0;
	if (e.by_top == 2) {
		dh = ch - len0(l, e.st, EP_TOP, ch) - len0(l, e.st, EP_BOTTOM, ch) - e.h;
		stretch(l, e.bg, e.bd, dh);
	}
	if (e.nested > 0)
		place_bots(l, e.nested, e.cy, e.ch + (dh > 0 ? dh : 0));
	shift_range2(l, e.k0, e.k1, e.b0, e.b1, 0, ay);
	if (e.n != NULL)
		e.n->y += ay;
}

/* n entries off the top of l->bots (theirs below them counted in n)
   placed in a padding box y down and ch high */
static void place_bots(L *l, int n, int32_t y, int32_t ch)
{
	while (n > 0 && l->nbots > 0) {
		int own = l->bots[l->nbots - 1].nested;
		place_bot(l, y, ch);
		n -= 1 + own;
	}
}

static void bottom_place(L *l, int32_t y, int32_t ch)
{
	while (l->nbots > 0 && l->bots[l->nbots - 1].depth >= l->cbdepth)
		place_bot(l, y, ch);
}

/* the absolutely positioned boxes place_abs left (f0..f1), now that the
   box they are in has moved by (dx, dy): placed where they go, from
   where they would have been (or left again, for a box round that one
   that is still to move); dx AUTO: that box went, and they with it */
static void place_later(L *l, long f0, long f1, int32_t dx, int32_t dy)
{
	long k;
	unsigned alpha = l->alpha;
	uint32_t clip = l->clip;
	uint16_t ctl = l->ctl_in;
	for (k = f0; k < f1 && k < l->nlater; k++) {
		struct later e = l->later[k];
		if (e.c == NULL)
			continue;
		l->later[k].c = NULL;
		if (dx != AUTO) {
			l->alpha = e.alpha;
			l->clip = e.clip;
			l->ctl_in = e.ctl;
			place_abs(l, e.c, e.sx + dx, e.sy + dy);
		}
	}
	l->alpha = alpha;
	l->clip = clip;
	l->ctl_in = ctl;
	/* the placed ones let go, not below f0: a box placed from a range
	   round this one may still have its own above it */
	while (l->nlater > f0 && l->later[l->nlater - 1].c == NULL)
		l->nlater--;
}

/* lays a block out with its margin box's top left at (x, y) in a
   containing block cbw wide; fixed_w: cbw is its own width (a row's
   share). Returns the margin box's height, with the bottom margin in
   *mb_out (for collapsing) and the first baseline in *first. */
/* ---------------------------------------------------------------- flex */

/* a flex container's items, laid out after CSS Flexbox's algorithm (9.2
   to 9.9): each item's base size (flex-basis, else its width, else its
   widest), shared out by flex-grow or taken back by flex-shrink (each
   kept within its min and max: an automatic min is its narrowest), lines
   when it wraps, justify-content along a line, align-items, align-self
   and align-content across. Sizes are outer (margins, borders and
   padding in) along the main axis; items are laid out at their place
   along it, then moved across (their display items) where alignment puts
   them, or stretched */
typedef struct {
	box *b;
	int32_t base, hyp, mn, mx, size;	/* along the main axis, outer */
	int32_t inner;				/* the base less margins, borders, padding (shrinking's weight) */
	int32_t grow, shrink;			/* ec_fx */
	int32_t pos, cross, f;			/* its place on its line; laid out: across, its first baseline */
	int32_t top;				/* where it was laid out across */
	long k0, k1, bg, bd[NBD];
	int line, frozen, align, autos, order;
} FITEM;

/* gap: row-gap or column-gap, normal 0 */
static int32_t gap(L *l, const ec_style *s, int p, int32_t base)
{
	int32_t g = len(l, s, p, base);
	return g == AUTO || g < 0 ? 0 : g;
}

/* an item's align-self, auto being its container's align-items; normal
   is stretch, start-ish are flex-start */
static int fl_align(const FITEM *it, int ai)
{
	int a = it->b->anon ? KW_AUTO : kw(it->b->st, EP_ALIGN_SELF);
	if (a == KW_AUTO || a == 0)
		a = ai;
	if (a == KW_NORMAL || a == 0)
		a = KW_STRETCH;
	if (a == KW_START || a == KW_SELF_START)
		a = KW_FLEX_START;
	if (a == KW_END || a == KW_SELF_END)
		a = KW_FLEX_END;
	return a;
}

/* the display items from k0 to k1 moved */
static void shift_range(L *l, long k0, long k1, int32_t dx, int32_t dy)
{
	long k;
	if (dx == 0 && dy == 0)
		return;
	if (l->last_base != AUTO && l->last_k >= k0 && l->last_k < k1)
		l->last_base += dy;	/* an inline-block's last line with them */
	for (k = k0; k < k1; k++) {
		l->p->items[k].x += dx;
		l->p->items[k].y += dy;
	}
}

/* where free room puts a line's first item and what goes between them
   (justify-content or align-content's distribution) */
static void distribute(int how, int32_t free, int n, int32_t *start, int32_t *between)
{
	*start = 0;
	*between = 0;
	if (free < 0 && (how == KW_SPACE_BETWEEN))
		how = KW_FLEX_START;
	if (free < 0 && (how == KW_SPACE_AROUND || how == KW_SPACE_EVENLY))
		how = KW_CENTER;
	switch (how) {
	case KW_FLEX_END: case KW_END: case KW_RIGHT:
		*start = free;
		break;
	case KW_CENTER:
		*start = free / 2;
		break;
	case KW_SPACE_BETWEEN:
		if (n > 1)
			*between = free / (n - 1);
		break;
	case KW_SPACE_AROUND:
		*between = free / n;
		*start = *between / 2;
		break;
	case KW_SPACE_EVENLY:
		*between = free / (n + 1);
		*start = *between;
		break;
	default:
		break;
	}
}

/* a line's items' sizes along the main axis: room shared out by
   flex-grow, or what is over taken back by flex-shrink (by flex-shrink
   times its base), each within its min and max (9.7) */
static void flex_resolve(FITEM *it, int n, int32_t room)
{
	int32_t used = 0, init_free;
	int i, growing, round;
	for (i = 0; i < n; i++)
		used += it[i].hyp;
	growing = used < room;
	for (i = 0; i < n; i++) {
		it[i].size = it[i].hyp;
		it[i].frozen = (growing ? it[i].grow == 0 : it[i].shrink == 0) ||
			       (growing && it[i].base > it[i].hyp) || (!growing && it[i].base < it[i].hyp);
	}
	init_free = room;
	for (i = 0; i < n; i++)
		init_free -= it[i].frozen ? it[i].size : it[i].base;
	for (round = 0; round <= n; round++) {
		int64_t sum = 0, sumw = 0;
		int32_t free = room, viol = 0;
		for (i = 0; i < n; i++) {
			if (it[i].frozen) {
				free -= it[i].size;
			} else {
				free -= it[i].base;
				sum += growing ? it[i].grow : it[i].shrink;
				sumw += (int64_t) it[i].shrink * it[i].inner;
			}
		}
		if (sum == 0)
			break;
		/* factors adding to less than 1 take only that share of the room */
		if (sum < 1024) {
			int32_t part = (int32_t) ((int64_t) init_free * sum / 1024);
			if (growing ? part < free : part > free)
				free = part;
		}
		for (i = 0; i < n; i++) {
			int32_t want, got;
			if (it[i].frozen)
				continue;
			if (growing)
				want = it[i].base + (int32_t) ((int64_t) free * it[i].grow / sum);
			else
				want = it[i].base + (sumw > 0 ? (int32_t) ((int64_t) free * it[i].shrink * it[i].inner / sumw) : 0);
			got = want;
			if (got > it[i].mx)
				got = it[i].mx;
			if (got < it[i].mn)
				got = it[i].mn;
			it[i].size = got;
			viol += got - want;
		}
		for (i = 0; i < n; i++) {
			if (it[i].frozen)
				continue;
			if (viol == 0 || (viol > 0 && it[i].size == it[i].mn) || (viol < 0 && it[i].size == it[i].mx))
				it[i].frozen = 1;
		}
		if (viol == 0)
			break;
	}
}

/* hdef its content height when set (within min- and max-height), else
   AUTO; hmin its min-height then (a row that doesn't wrap as tall, a
   column's free space within it), else AUTO */
static int32_t flex_layout(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t hdef, int32_t hmin,
			   int32_t *first)
{
	const ec_style *s = b->st;
	int dir = kw(s, EP_FLEX_DIRECTION), column = dir == KW_COLUMN || dir == KW_COLUMN_REVERSE;
	int rev = dir == KW_ROW_REVERSE || dir == KW_COLUMN_REVERSE;
	/* right to left: a row's main start at the right, a column's cross
	   start (CSS Flexbox 1, 2: the writing mode's) */
	int rtl = kw(s, EP_DIRECTION) == KW_RTL && !l->visual;
	int wrap = !column && b->wrap, wrev = kw(s, EP_FLEX_WRAP) == KW_WRAP_REVERSE;
	int jc = kw(s, EP_JUSTIFY_CONTENT), ai = kw(s, EP_ALIGN_ITEMS), ac = kw(s, EP_ALIGN_CONTENT);
	int32_t cgap = gap(l, s, EP_COLUMN_GAP, w), rgap = gap(l, s, EP_ROW_GAP, hdef);
	int n = 0, i, j, nl = 0;
	int32_t total = 0, *ltop = NULL, *lh = NULL, *lstart = NULL;
	FITEM *it;
	box *c;

	for (c = b->first; c != NULL; c = c->next)
		n++;
	if (n == 0)
		return 0;
	it = calloc((size_t) n, sizeof *it);
	lh = malloc((size_t) (n + 1) * sizeof *lh);
	ltop = malloc((size_t) (n + 1) * sizeof *ltop);
	lstart = malloc((size_t) (n + 1) * sizeof *lstart);
	if (it == NULL || lh == NULL || ltop == NULL || lstart == NULL) {
		free(it);
		free(lh);
		free(ltop);
		free(lstart);
		l->fail = 1;
		return 0;
	}
	/* the items, by order (as they come when it is the same); those
	   positioned absolutely are out of the flow */
	n = 0;
	for (c = b->first; c != NULL; c = c->next) {
		FITEM t;
		if (!c->anon && (kw(c->st, EP_POSITION) == KW_ABSOLUTE || kw(c->st, EP_POSITION) == KW_FIXED)) {
			place_abs(l, c, x, y);
			continue;
		}
		memset(&t, 0, sizeof t);
		t.b = c;
		t.order = c->anon || EC_K(c->st, EP_ORDER) != EK_INT ? 0 : EC_V(c->st, EP_ORDER).i;
		for (j = n; j > 0 && it[j - 1].order > t.order; j--)
			it[j] = it[j - 1];
		it[j] = t;
		n++;
	}
	if (n == 0)
		goto done;

	if (!column) {
		/* each item's base size, its min and max, along the row */
		for (i = 0; i < n; i++) {
			const ec_style *cs = it[i].b->st;
			int anon = it[i].b->anon;
			int32_t ex = extras(l, it[i].b), bw = AUTO, v;
			int bbox = !anon && kw(cs, EP_BOX_SIZING) == KW_BORDER_BOX;
			int32_t mex = anon ? 0 : len0(l, cs, EP_MARGIN_LEFT, w) + len0(l, cs, EP_MARGIN_RIGHT, w);
			if (!anon && EC_K(cs, EP_FLEX_BASIS) != EK_KW)
				bw = len(l, cs, EP_FLEX_BASIS, w);
			if (bw != AUTO)
				it[i].base = bw + (bbox ? mex : ex);
			else
				it[i].base = cell_pref(l, it[i].b, w);
			it[i].inner = it[i].base - ex > 0 ? it[i].base - ex : 0;
			it[i].mx = INT32_MAX;
			v = anon ? AUTO : len(l, cs, EP_MAX_WIDTH, w);
			if (v != AUTO)
				it[i].mx = v + (bbox ? mex : ex);
			v = anon ? AUTO : len(l, cs, EP_MIN_WIDTH, w);
			if (v != AUTO) {
				it[i].mn = v + (bbox ? mex : ex);
			} else if (anon || kw(cs, EP_OVERFLOW_X) == KW_VISIBLE) {
				/* automatic: its narrowest (a word), no wider than its width */
				int was = l->minw;
				int32_t sw = anon ? AUTO : len(l, cs, EP_WIDTH, w);
				l->minw = 1;
				it[i].mn = measure(l, it[i].b);
				l->minw = was;
				if (sw != AUTO && sw + (bbox ? mex : ex) < it[i].mn)
					it[i].mn = sw + (bbox ? mex : ex);
				if (it[i].mn > it[i].mx)
					it[i].mn = it[i].mx;
			}
			it[i].hyp = it[i].base < it[i].mn ? it[i].mn : it[i].base > it[i].mx ? it[i].mx : it[i].base;
			it[i].grow = anon || EC_K(cs, EP_FLEX_GROW) != EK_NUM ? 0 : EC_V(cs, EP_FLEX_GROW).i;
			it[i].shrink = anon ? 1024 : EC_K(cs, EP_FLEX_SHRINK) != EK_NUM ? 1024 : EC_V(cs, EP_FLEX_SHRINK).i;
			it[i].align = fl_align(&it[i], ai);
			it[i].autos = !anon && ((EC_K(cs, EP_MARGIN_LEFT) == EK_KW && kw(cs, EP_MARGIN_LEFT) == KW_AUTO) +
						(EC_K(cs, EP_MARGIN_RIGHT) == EK_KW && kw(cs, EP_MARGIN_RIGHT) == KW_AUTO));
		}
		/* lines: as many items as go in the width (one, when it doesn't wrap) */
		for (i = 0; i < n; ) {
			int32_t sum = 0;
			lstart[nl] = i;
			for (j = i; j < n; j++) {
				int32_t add = it[j].hyp + (j > i ? cgap : 0);
				if (wrap && j > i && sum + add > w)
					break;
				sum += add;
				it[j].line = nl;
			}
			i = j;
			nl++;
		}
		lstart[nl] = n;
		/* each line: sizes, places along it, laid out */
		for (j = 0; j < nl; j++) {
			int a = lstart[j], e = lstart[j + 1], k, nauto = 0;
			int32_t free, start, between, pos, maxasc = AUTO, h = 0;
			flex_resolve(it + a, e - a, w - cgap * (e - a - 1));
			free = w - cgap * (e - a - 1);
			for (k = a; k < e; k++) {
				free -= it[k].size;
				nauto += it[k].autos;
			}
			if (nauto > 0 && free > 0) {
				/* auto margins take the room, justify-content none */
				int32_t each = free / nauto;
				start = 0;
				between = 0;
				pos = 0;
				for (k = a; k < e; k++) {
					const ec_style *cs = it[k].b->st;
					if (!it[k].b->anon && EC_K(cs, EP_MARGIN_LEFT) == EK_KW && kw(cs, EP_MARGIN_LEFT) == KW_AUTO)
						pos += each;
					it[k].pos = pos;
					pos += it[k].size + cgap;
					if (!it[k].b->anon && EC_K(cs, EP_MARGIN_RIGHT) == EK_KW && kw(cs, EP_MARGIN_RIGHT) == KW_AUTO)
						pos += each;
				}
			} else {
				distribute(jc, free, e - a, &start, &between);
				pos = start;
				for (k = a; k < e; k++) {
					it[k].pos = pos;
					pos += it[k].size + cgap + between;
				}
			}
			ltop[j] = y + total;
			for (k = a; k < e; k++) {
				int32_t mb, f = AUTO, ix = rev != rtl ? x + w - it[k].pos - it[k].size : x + it[k].pos;
				it[k].k0 = l->p->nitems;
				it[k].cross = layout_block(l, it[k].b, ix, ltop[j], it[k].size, 1, &mb, &f);
				it[k].k1 = l->p->nitems;
				it[k].bg = l->last_bg;
				memcpy(it[k].bd, l->last_bd, sizeof it[k].bd);
				it[k].f = f;
				it[k].top = ltop[j];
				if (it[k].align == KW_BASELINE && f != AUTO && f - ltop[j] > maxasc)
					maxasc = f - ltop[j];
			}
			/* baseline items: their first lines' baselines lined up */
			for (k = a; k < e; k++) {
				int32_t d = 0;
				if (it[k].align == KW_BASELINE && it[k].f != AUTO && maxasc != AUTO)
					d = maxasc - (it[k].f - ltop[j]);
				if (d > 0) {
					shift_range(l, it[k].k0, it[k].k1, 0, d);
					it[k].top += d;
					if (it[k].f != AUTO)
						it[k].f += d;
				}
				if (it[k].top - ltop[j] + it[k].cross > h)
					h = it[k].top - ltop[j] + it[k].cross;
			}
			/* a line that doesn't wrap fills a container of a set height */
			if (!wrap && hdef != AUTO && hdef > h)
				h = hdef;
			else if (!wrap && hdef == AUTO && hmin != AUTO && hmin > h)
				h = hmin;
			lh[j] = h;
			total += h + (j < nl - 1 ? rgap : 0);
		}
		/* the lines across: align-content in a container of a set
		   height (stretch: each line taller), wrap-reverse from the
		   bottom up */
		{
			int32_t room = hdef != AUTO && wrap ? hdef - total : 0, start = 0, between = 0, extra = 0, at;
			int how = ac == KW_NORMAL || ac == 0 ? KW_STRETCH : ac;
			if (room > 0) {
				if (how == KW_STRETCH)
					extra = room / nl;
				else
					distribute(how, room, nl, &start, &between);
			}
			at = start;
			for (j = 0; j < nl; j++) {
				int32_t top;
				lh[j] += extra;
				top = wrev ? y + (hdef != AUTO && wrap ? hdef : total + nl * extra) - at - lh[j] : y + at;
				for (i = lstart[j]; i < lstart[j + 1]; i++) {
					int32_t d = top - ltop[j], room2 = lh[j] - (it[i].top - ltop[j]) - it[i].cross;
					/* within its line: align-self */
					if (it[i].align == KW_CENTER)
						d += room2 / 2;
					else if (it[i].align == KW_FLEX_END)
						d += room2;
					shift_range(l, it[i].k0, it[i].k1, 0, d);
					if (it[i].f != AUTO)
						it[i].f += d;
					if (it[i].align == KW_STRETCH && (it[i].b->anon || EC_K(it[i].b->st, EP_HEIGHT) == EK_KW))
						stretch_box(l, it[i].b, it[i].bg, it[i].bd, room2);
				}
				at += lh[j] + rgap + between;
			}
			total += nl * extra;
			if (hdef != AUTO && wrap && hdef > total)
				total = hdef;
		}
		for (i = 0; i < n && *first == AUTO; i++)
			if (it[i].line == 0 && it[i].f != AUTO)
				*first = it[i].f;
	} else {
		/* a column: each item as wide as align-self makes it, laid out
		   down in turn; in a container of a set height, flex-grow
		   shares the room left and justify-content places them */
		int32_t cy = 0, free, start, between, sumgrow = 0, given = 0;
		for (i = 0; i < n; i++) {
			const ec_style *cs = it[i].b->st;
			int anon = it[i].b->anon;
			int32_t iw = w, mb, f = AUTO, ox = 0, bh;
			it[i].align = fl_align(&it[i], ai);
			it[i].grow = anon || EC_K(cs, EP_FLEX_GROW) != EK_NUM ? 0 : EC_V(cs, EP_FLEX_GROW).i;
			if (!(it[i].align == KW_STRETCH && (anon || EC_K(cs, EP_WIDTH) == EK_KW))) {
				int ml = !anon && EC_K(cs, EP_MARGIN_LEFT) == EK_KW && kw(cs, EP_MARGIN_LEFT) == KW_AUTO;
				int mr = !anon && EC_K(cs, EP_MARGIN_RIGHT) == EK_KW && kw(cs, EP_MARGIN_RIGHT) == KW_AUTO;
				iw = cell_pref(l, it[i].b, w);
				/* an auto width shrinks to fit; a width of its own is
				   kept, wider than the column or not (CSS Flexbox 1,
				   9.4: its cross size definite; Bandcamp's page body
				   of 915px in a column as wide as the window, its
				   columns squeezed under the cover, 27 Nov 2026) */
				if (iw > w && (anon || EC_K(cs, EP_WIDTH) == EK_KW))
					iw = w;
				if (ml || mr)
					/* auto margins take the room left before
					   align-self does (8.1), none when there is
					   none (9.6, step 13) */
					ox = ml && mr ? (w - iw) / 2 : ml ? w - iw : 0;
				else if (it[i].align == KW_CENTER)
					ox = (w - iw) / 2;
				else if ((it[i].align == KW_FLEX_END) != rtl)
					ox = w - iw;
				/* too wide, kept from the left (the alignment's
				   safe overflow, Box Alignment 3, 4.4): what is
				   left of the page can't be scrolled to */
				if (ox < 0)
					ox = 0;
			}
			it[i].k0 = l->p->nitems;
			bh = layout_block(l, it[i].b, x + ox, y + cy, iw, 1, &mb, &f);
			it[i].k1 = l->p->nitems;
			it[i].bg = l->last_bg;
			memcpy(it[i].bd, l->last_bd, sizeof it[i].bd);
			/* a flex-basis of a length makes it at least that tall */
			if (!anon && EC_K(cs, EP_FLEX_BASIS) == EK_PX && EC_K(cs, EP_HEIGHT) == EK_KW) {
				int32_t want = dev(l, EC_V(cs, EP_FLEX_BASIS).i) + len0(l, cs, EP_MARGIN_TOP, w) +
					       len0(l, cs, EP_MARGIN_BOTTOM, w) + len0(l, cs, EP_PADDING_TOP, w) +
					       len0(l, cs, EP_PADDING_BOTTOM, w) +
					       (kw(cs, EP_BORDER_TOP_STYLE) > KW_HIDDEN ? len0(l, cs, EP_BORDER_TOP_WIDTH, AUTO) : 0) +
					       (kw(cs, EP_BORDER_BOTTOM_STYLE) > KW_HIDDEN ? len0(l, cs, EP_BORDER_BOTTOM_WIDTH, AUTO) : 0);
				if (want > bh) {
					stretch_box(l, it[i].b, it[i].bg, it[i].bd, want - bh);
					bh = want;
				}
			}
			it[i].pos = cy;
			it[i].size = bh;
			it[i].f = f;
			sumgrow += it[i].grow;
			cy += bh + (i < n - 1 ? rgap : 0);
		}
		total = cy;
		/* (an auto height made taller by min-height: as though set) */
		if (hdef == AUTO && hmin != AUTO && hmin > total)
			hdef = hmin;
		free = hdef != AUTO ? hdef - total : 0;
		b->fc = NULL;
		if (hdef == AUTO && !rev && (sumgrow > 0 || (jc != KW_FLEX_START && jc != KW_START && jc != KW_NORMAL &&
							     jc != KW_STRETCH && jc != 0 && jc != KW_LEFT))) {
			/* (a row or line may make it taller: its items then
			   placed as they would be at that height) */
			struct fcol *fc = amalloc(&l->ba, sizeof *fc + (size_t) (n - 1) * sizeof fc->i[0]);
			if (fc != NULL) {
				fc->n = n;
				fc->jc = jc;
				fc->sumgrow = sumgrow;
				for (i = 0; i < n; i++) {
					fc->i[i].k0 = it[i].k0;
					fc->i[i].k1 = it[i].k1;
					fc->i[i].bg = it[i].bg;
					memcpy(fc->i[i].bd, it[i].bd, sizeof fc->i[i].bd);
					fc->i[i].grow = it[i].grow;
				}
				b->fc = fc;
			}
		}
		if (free > 0 && sumgrow > 0) {
			/* taller by flex-grow, those below moved down */
			for (i = 0; i < n; i++) {
				int32_t add = (int32_t) ((int64_t) free * it[i].grow / sumgrow);
				shift_range(l, it[i].k0, it[i].k1, 0, given);
				it[i].pos += given;
				if (add > 0)
					stretch_box(l, it[i].b, it[i].bg, it[i].bd, add);
				it[i].size += add;
				given += add;
			}
			total += given;
			free -= given;
		}
		distribute(jc, free, n, &start, &between);
		for (i = 0; i < n; i++) {
			int32_t place = start + it[i].pos + i * between, d;
			if (rev) {
				int32_t span = hdef != AUTO ? hdef : total;
				place = span - place - it[i].size;
			}
			d = place - it[i].pos;
			shift_range(l, it[i].k0, it[i].k1, 0, d);
			if (it[i].f != AUTO)
				it[i].f += d;
		}
		for (i = 0; i < n && *first == AUTO; i++)
			if (it[i].f != AUTO)
				*first = it[i].f;
	}
done:
	free(it);
	free(lh);
	free(ltop);
	free(lstart);
	return total;
}

/* ---------------------------------------------------------------- grid */

/* a grid container's items, after CSS Grid 1, in a first form: the
   explicit grid from grid-template-columns, -rows and -areas (repeat(),
   auto-fill and auto-fit), each item placed by its lines (numbers, spans,
   areas' names) or auto-placed (row by row or column by column, sparse),
   the grid growing by grid-auto-columns and -rows. Columns are sized
   from the width (lengths, percentages, min-content, max-content, auto,
   minmax(), fit-content() and fr, the items of one column giving its
   content sizes, those spanning more made room for), rows by what their
   items need (lengths, and fr in a grid of a set height); items are
   stretched or aligned in their areas by justify-self and align-self.
   Line names other than areas', subgrid and masonry are not taken */
typedef struct {
	box *b;
	int r0, r1, c0, c1;			/* its area: rows r0..r1-1, columns c0..c1-1 */
	int32_t h, f, top;			/* laid out: outer height, baseline, top */
	long k0, k1, bg, bd[NBD];
	int ja, aa;				/* justify-self, align-self */
} GITEM;

typedef struct {
	int32_t base, lim;
	ec_fx fr;				/* flexible: its fr, else 0 */
	int stretchy;				/* auto at its max: takes room left */
	int grows;				/* its max sized by content (auto, max-content):
						   items over several columns raise its limit */
	int mincontent;				/* its min sized by content (auto, min- or
						   max-content): they raise its base */
} GTRACK;

/* the track list's size at track i of an axis: the explicit list's (an
   auto repeat expanded nrep times), else the auto tracks' in turn */
static void gtrack_def(const ec_style *s, int tp, int ap, int i, int nrep, ec_tsize *mn, ec_tsize *mx)
{
	const ec_tracks *t = EC_K(s, tp) == EK_PTR ? EC_V(s, tp).p : NULL, *a = EC_K(s, ap) == EK_PTR ? EC_V(s, ap).p : NULL;
	int n = 0, k;
	if (t != NULL) {
		n = t->rep ? t->n - t->rep_n + t->rep_n * nrep : t->n;
		if (i < n) {
			if (t->rep && i >= t->rep_at)
				k = i < t->rep_at + t->rep_n * nrep ? t->rep_at + (i - t->rep_at) % t->rep_n :
					i - t->rep_n * (nrep - 1);
			else
				k = i;
			*mn = t->t[k].mn;
			*mx = t->t[k].mx;
			return;
		}
	}
	if (a != NULL) {
		k = (i - n) % a->n;
		*mn = a->t[k].mn;
		*mx = a->t[k].mx;
		return;
	}
	mn->k = mx->k = EC_TR_AUTO;
	mn->v = mx->v = 0;
}

/* a track size in px against base (a percentage's; AUTO: none), or AUTO
   when it isn't a length */
static int32_t gsize_px(L *l, const ec_tsize *z, int32_t base)
{
	if (z->k == EC_TR_LEN || z->k == EC_TR_FIT)
		return dev(l, z->v);
	if (z->k == EC_TR_PCT)
		return base == AUTO ? AUTO : (int32_t) ((int64_t) base * z->v / (100 * 1024));
	return AUTO;
}

/* how many times an auto repeat goes in avail (at least once) */
static int grid_repeats(L *l, const ec_tracks *t, int32_t avail, int32_t g)
{
	int32_t fixed = 0, rep = 0, k, n;
	if (t == NULL || !t->rep || avail == AUTO)
		return 1;
	for (k = 0; k < t->n; k++) {
		int32_t v = gsize_px(l, &t->t[k].mx, avail);
		if (v == AUTO)
			v = gsize_px(l, &t->t[k].mn, avail);
		if (v == AUTO)
			v = 0;
		if (k >= t->rep_at && k < t->rep_at + t->rep_n)
			rep += v + g;
		else
			fixed += v + g;
	}
	if (rep <= 0)
		return 1;
	n = (avail - fixed + g) / rep;
	return n < 1 ? 1 : n > 200 ? 200 : n;
}

/* the explicit tracks of an axis */
static int grid_explicit(const ec_tracks *t, int nrep)
{
	if (t == NULL)
		return 0;
	return t->rep ? t->n - t->rep_n + t->rep_n * nrep : t->n;
}

/* an item's lines on an axis from its start and end: *a..*b (b past),
   -1 for auto; span set when it only says how many */
/* the line a name names in a track list (its [names]), after an auto
   repeat's copies (rep of them), or -1: name with suffix ("-start",
   "-end") first, as an area's implicit lines, then the name itself (CSS
   Grid 8.3.1: themarker.com's [bleed-start] ... [main-start] frame) */
static int grid_named_line(const ec_tracks *t, int rep, const ec_str *nm, const char *suffix)
{
	size_t sl = suffix ? strlen(suffix) : 0;
	int i;
	if (t == NULL || t->names == NULL)
		return -1;
	for (i = 0; i < t->nnames; i++) {
		const ec_str *n = t->names[i].s;
		if (n->len == nm->len + sl && memcmp(n->s, nm->s, nm->len) == 0 &&
		    (sl == 0 || memcmp(n->s + nm->len, suffix, sl) == 0)) {
			int at = t->names[i].at;
			if (t->rep && rep > 1 && at > t->rep_at)
				at += (rep - 1) * t->rep_n;
			return at;
		}
	}
	return -1;
}

static void grid_lines_of(const ec_style *s, int ps, int pe, const ec_areas *ar, int rows, int nexp,
			  const ec_tracks *tl, int rep, int *a, int *b, int *span)
{
	int k, i;
	*a = *b = -1;
	*span = 1;
	for (k = 0; k < 2; k++) {
		int p = k ? pe : ps, v, at = -1;
		if (EC_K(s, p) == EK_INT) {
			v = EC_V(s, p).i;
			if (v >= EC_GRID_SPAN) {
				*span = v - EC_GRID_SPAN;
				continue;
			}
			at = v > 0 ? v - 1 : nexp + 1 + v;
			if (at < 0)
				at = 0;
		} else if (EC_K(s, p) == EK_PTR) {
			/* an area's name: its first line, or for the end its last */
			const ec_str *nm = EC_V(s, p).p;
			int lo = -1, hi = -1;
			for (i = 0; ar != NULL && i < ar->rows * ar->cols; i++)
				if (ar->name[i] != NULL && ar->name[i]->len == nm->len &&
				    memcmp(ar->name[i]->s, nm->s, nm->len) == 0) {
					int pos = rows ? i / ar->cols : i % ar->cols;
					if (lo < 0 || pos < lo)
						lo = pos;
					if (pos > hi)
						hi = pos;
				}
			if (lo >= 0)
				at = k ? hi + 1 : lo;
			else if ((at = grid_named_line(tl, rep, nm, k ? "-end" : "-start")) < 0)
				at = grid_named_line(tl, rep, nm, NULL);	/* a line of that name */
		}
		if (k)
			*b = at;
		else
			*a = at;
	}
	if (*a >= 0 && *b >= 0) {
		if (*b < *a) {
			int t = *a;
			*a = *b;
			*b = t;
		}
		if (*b == *a)
			*b = *a + 1;
		*span = *b - *a;
	} else if (*a < 0 && *b >= 0) {
		*a = *b - *span;
		if (*a < 0)
			*a = 0;
		*b = *a + *span;
	} else if (*a >= 0) {
		*b = *a + *span;
	}
}

/* the cells taken: rows x cols, growing as rows come */
typedef struct {
	unsigned char *m;
	int rows, cols;
} GOCC;

static int gocc_fits(GOCC *o, int r, int c, int nr, int nc)
{
	int i, j;
	if (c + nc > o->cols)
		return 0;
	for (i = r; i < r + nr; i++)
		for (j = c; j < c + nc; j++)
			if (i < o->rows && o->m[i * o->cols + j])
				return 0;
	return 1;
}

static int gocc_take(GOCC *o, int r, int c, int nr, int nc)
{
	int i, j;
	if (r + nr > o->rows) {
		int rows = r + nr + 8;
		unsigned char *m = realloc(o->m, (size_t) rows * o->cols);
		if (m == NULL)
			return 0;
		memset(m + (size_t) o->rows * o->cols, 0, (size_t) (rows - o->rows) * o->cols);
		o->m = m;
		o->rows = rows;
	}
	for (i = r; i < r + nr; i++)
		for (j = c; j < c + nc && j < o->cols; j++)
			o->m[i * o->cols + j] = 1;
	return 1;
}

/* nc columns at least, those added on the right (column by column, an
   implicit grid grows there); 0 if out of memory */
static int gocc_widen(GOCC *o, int nc)
{
	CODE_PAD(nc < -30000, CP_LAYOUT_GOCC_WIDEN);
	unsigned char *m;
	int r;
	if (nc <= o->cols)
		return 1;
	if ((m = calloc((size_t) (o->rows ? o->rows : 1) * nc, 1)) == NULL)
		return 0;
	for (r = 0; r < o->rows; r++)
		memcpy(m + r * nc, o->m + r * o->cols, (size_t) o->cols);
	free(o->m);
	o->m = m;
	o->cols = nc;
	return 1;
}

/* justify-self or align-self, auto being the container's -items, normal
   stretch, start-ish start */
static int g_align(int a, int items)
{
	if (a == KW_AUTO || a == 0)
		a = items;
	if (a == KW_NORMAL || a == 0)
		a = KW_STRETCH;
	if (a == KW_START || a == KW_SELF_START || a == KW_FLEX_START || a == KW_LEFT)
		a = KW_FLEX_START;
	if (a == KW_END || a == KW_SELF_END || a == KW_FLEX_END || a == KW_RIGHT)
		a = KW_FLEX_END;
	return a;
}

/* the tracks' sizes in room (each base grown to its limit as room
   allows, the rest to fr tracks, or the auto ones when there are none) */
static void grid_fit(GTRACK *t, int n, int32_t room, int fill_auto)
{
	int32_t used = 0, left;
	int64_t frsum = 0;
	int i, k, nflex = 0, ngrow;
	for (i = 0; i < n; i++) {
		used += t[i].base;
		if (t[i].fr > 0) {
			frsum += t[i].fr;
			nflex++;
		}
	}
	left = room - used;
	/* grow the others to their limits, evenly */
	for (k = 0; k < n && left > 0; k++) {
		int32_t each;
		ngrow = 0;
		for (i = 0; i < n; i++)
			if (t[i].fr == 0 && t[i].lim > t[i].base)
				ngrow++;
		if (ngrow == 0)
			break;
		each = left / ngrow > 0 ? left / ngrow : 1;
		for (i = 0; i < n && left > 0; i++)
			if (t[i].fr == 0 && t[i].lim > t[i].base) {
				int32_t add = t[i].lim - t[i].base < each ? t[i].lim - t[i].base : each;
				if (add > left)
					add = left;
				t[i].base += add;
				left -= add;
			}
	}
	if (nflex > 0 && left + 0 > 0) {
		/* fr: the room's share each, none below its base (those
		   bigger keep it, and the share is worked out again) */
		int32_t pool = left;
		unsigned char fixed[256];
		memset(fixed, 0, sizeof fixed);
		for (i = 0; i < n; i++)
			if (t[i].fr > 0)
				pool += t[i].base;
		for (k = 0; k < 4; k++) {
			int64_t fs = 0;
			int32_t p = pool, again = 0;
			for (i = 0; i < n && i < 256; i++)
				if (t[i].fr > 0) {
					if (fixed[i])
						p -= t[i].base;
					else
						fs += t[i].fr;
				}
			if (fs == 0)
				break;
			if (fs < 1024)
				fs = 1024;
			for (i = 0; i < n && i < 256; i++)
				if (t[i].fr > 0 && !fixed[i] && (int32_t) ((int64_t) p * t[i].fr / fs) < t[i].base) {
					fixed[i] = 1;
					again = 1;
				}
			if (again)
				continue;
			for (i = 0; i < n && i < 256; i++)
				if (t[i].fr > 0 && !fixed[i])
					t[i].base = (int32_t) ((int64_t) p * t[i].fr / fs);
			break;
		}
		(void) frsum;
	} else if (left > 0 && fill_auto) {
		/* no fr: the auto tracks share what is left (justify-content normal) */
		int na = 0;
		for (i = 0; i < n; i++)
			na += t[i].stretchy;
		for (i = 0; i < n && na > 0; i++)
			if (t[i].stretchy) {
				int32_t add = left / na;
				t[i].base += add;
				left -= add;
				na--;
			}
	}
}

/* not inlined: layout_block is on the stack once a level of the page, and
   would carry grid's locals in each */
static __attribute__((noinline)) int32_t grid_layout(L *l, box *b, int32_t x, int32_t y, int32_t w, int32_t hdef,
						     int32_t *first)
{
	CODE_PAD((uintptr_t) b == 1, CP_LAYOUT_GRID_LAYOUT);
	const ec_style *s = b->st;
	const ec_tracks *tc = EC_K(s, EP_GRID_TEMPLATE_COLUMNS) == EK_PTR ? EC_V(s, EP_GRID_TEMPLATE_COLUMNS).p : NULL;
	const ec_tracks *tr = EC_K(s, EP_GRID_TEMPLATE_ROWS) == EK_PTR ? EC_V(s, EP_GRID_TEMPLATE_ROWS).p : NULL;
	const ec_areas *ar = EC_K(s, EP_GRID_TEMPLATE_AREAS) == EK_PTR ? EC_V(s, EP_GRID_TEMPLATE_AREAS).p : NULL;
	int flow = EC_K(s, EP_GRID_AUTO_FLOW) == EK_INT ? EC_V(s, EP_GRID_AUTO_FLOW).i : 0;
	int32_t cg = gap(l, s, EP_COLUMN_GAP, w), rg = gap(l, s, EP_ROW_GAP, hdef), total = 0;
	int crep = grid_repeats(l, tc, w, cg), rrep = grid_repeats(l, tr, hdef, rg);
	int ncx = grid_explicit(tc, crep), nrx = grid_explicit(tr, rrep), ncols, nrows, n = 0, i, j, k;
	int ji = kw(s, EP_JUSTIFY_ITEMS), ai = kw(s, EP_ALIGN_ITEMS), jc = kw(s, EP_JUSTIFY_CONTENT);
	int rtl = kw(s, EP_DIRECTION) == KW_RTL && !l->visual;
	GITEM *it;
	GTRACK *col = NULL, *row = NULL;
	GOCC occ = { NULL, 0, 0 };
	int32_t *cx = NULL, *ry = NULL;
	box *c;

	if (ar != NULL) {
		if (ar->cols > ncx)
			ncx = ar->cols;
		if (ar->rows > nrx)
			nrx = ar->rows;
	}
	for (c = b->first; c != NULL; c = c->next)
		n++;
	if (n == 0)
		return hdef != AUTO ? 0 : 0;
	it = calloc((size_t) n, sizeof *it);
	if (it == NULL) {
		l->fail = 1;
		return 0;
	}
	/* each item's lines where it says */
	n = 0;
	ncols = ncx > 0 ? ncx : 1;
	nrows = nrx;
	for (c = b->first; c != NULL; c = c->next) {
		GITEM *g = &it[n];
		int sr, sc;
		if (!c->anon && (kw(c->st, EP_POSITION) == KW_ABSOLUTE || kw(c->st, EP_POSITION) == KW_FIXED)) {
			place_abs(l, c, x, y);
			continue;
		}
		g->b = c;
		if (c->anon) {
			g->r0 = g->c0 = -1;
			g->r1 = g->c1 = 1;
		} else {
			grid_lines_of(c->st, EP_GRID_ROW_START, EP_GRID_ROW_END, ar, 1, nrx, tr, rrep, &g->r0, &g->r1, &sr);
			grid_lines_of(c->st, EP_GRID_COLUMN_START, EP_GRID_COLUMN_END, ar, 0, ncx, tc, crep, &g->c0, &g->c1,
				      &sc);
			if (g->r0 < 0)
				g->r1 = sr;
			if (g->c0 < 0)
				g->c1 = sc;
		}
		if (g->c0 >= 0 && g->c1 > ncols)
			ncols = g->c1;
		if (g->c0 < 0 && g->c1 > ncols)
			ncols = g->c1;
		if (g->r0 >= 0 && g->r1 > nrows)
			nrows = g->r1;
		if (ncols > 1000)
			ncols = 1000;
		g->ja = g_align(c->anon ? KW_AUTO : kw(c->st, EP_JUSTIFY_SELF), ji);
		g->aa = g_align(c->anon ? KW_AUTO : kw(c->st, EP_ALIGN_SELF), ai);
		n++;
	}
#ifndef EW_ST
	/* in order-modified document order (CSS Grid 1, 8.5; Flexbox 5.4's
	   order: Tailwind's order-2 on a page's side column, which comes
	   after the main one on a narrow screen), the same order as written */
	for (i = 1; i < n; i++) {
		GITEM t = it[i];
		int o = t.b->anon || EC_K(t.b->st, EP_ORDER) != EK_INT ? 0 : EC_V(t.b->st, EP_ORDER).i;
		for (j = i; j > 0; j--) {
			const box *p = it[j - 1].b;
			if ((p->anon || EC_K(p->st, EP_ORDER) != EK_INT ? 0 : EC_V(p->st, EP_ORDER).i) <= o)
				break;
			it[j] = it[j - 1];
		}
		it[j] = t;
	}
#endif
	/* placing: those with both lines; then auto-placement in order (row
	   by row, or column by column), each from where the last went */
	occ.cols = ncols;
	{
		int cr = 0, cc = 0;
		for (i = 0; i < n; i++)
			if (it[i].r0 >= 0 && it[i].c0 >= 0)
				gocc_take(&occ, it[i].r0, it[i].c0, it[i].r1 - it[i].r0, it[i].c1 - it[i].c0);
		for (i = 0; i < n; i++) {
			GITEM *g = &it[i];
			int sr = g->r0 >= 0 ? g->r1 - g->r0 : g->r1, sc = g->c0 >= 0 ? g->c1 - g->c0 : g->c1, r, cc2;
			if (g->r0 >= 0 && g->c0 >= 0)
				continue;
			if (sc > ncols)
				sc = ncols;
#ifndef EW_ST
			if (g->r0 >= 0 && (flow & EC_FLOW_COLUMN)) {
				/* its row set, column by column: from the cursor's
				   column, the next one when the row is above the
				   cursor's, on till it fits, more columns on the right
				   as needed (CSS Grid 1, 8.5's step 4 with the axes
				   swapped; github.com's marquee, a row of items each
				   in rows 1 and 2) */
				if (g->r0 < cr)
					cc++;
				for (;; cc++) {
					if (!gocc_widen(&occ, cc + sc))
						break;
					ncols = occ.cols;
					if (gocc_fits(&occ, g->r0, cc, sr, sc))
						break;
				}
				g->c0 = cc;
				g->c1 = cc + sc;
				cr = g->r1;
			} else
#endif
			if (g->r0 >= 0) {
				/* its row set: the first columns free there */
				for (cc2 = 0; cc2 + sc <= ncols && !gocc_fits(&occ, g->r0, cc2, sr, sc); cc2++)
					;
				if (cc2 + sc > ncols)
					cc2 = 0;
				g->c0 = cc2;
				g->c1 = cc2 + sc;
			} else if (g->c0 >= 0) {
				/* its column set: down from the cursor's row */
				for (r = (flow & EC_FLOW_COLUMN) ? 0 : cr; !gocc_fits(&occ, r, g->c0, sr, g->c1 - g->c0); r++)
					;
				g->r0 = r;
				g->r1 = r + sr;
				if (!(flow & EC_FLOW_COLUMN)) {
					cr = r;
					cc = g->c1;
				}
			} else if (!(flow & EC_FLOW_COLUMN)) {
				for (;;) {
					if (cc + sc > ncols) {
						cc = 0;
						cr++;
						continue;
					}
					if (gocc_fits(&occ, cr, cc, sr, sc))
						break;
					cc++;
				}
				g->r0 = cr;
				g->r1 = cr + sr;
				g->c0 = cc;
				g->c1 = cc + sc;
				cc += sc;
			} else {
				/* column by column, down the explicit rows */
				int rows = nrx > 0 ? nrx : 1;
				for (;;) {
					if (cr + sr > rows && cr > 0) {
						cr = 0;
						cc++;
						continue;
					}
					if (cc + sc > ncols) {
						/* past the columns there are: more on the right */
						if (!gocc_widen(&occ, cc + sc))
							break;
						ncols = occ.cols;
					}
					if (gocc_fits(&occ, cr, cc, sr, sc))
						break;
					cr++;
				}
				g->r0 = cr;
				g->r1 = cr + sr;
				g->c0 = cc;
				g->c1 = cc + sc;
				cr += sr;
			}
			gocc_take(&occ, g->r0, g->c0, g->r1 - g->r0, g->c1 - g->c0);
			if (g->r1 > nrows)
				nrows = g->r1;
		}
	}
	free(occ.m);
	if (nrows < 1)
		nrows = 1;
	col = calloc((size_t) ncols, sizeof *col);
	row = calloc((size_t) nrows, sizeof *row);
	cx = malloc((size_t) (ncols + 1) * sizeof *cx);
	ry = malloc((size_t) (nrows + 1) * sizeof *ry);
	if (col == NULL || row == NULL || cx == NULL || ry == NULL) {
		l->fail = 1;
		goto out;
	}

	/* the columns: each one's base and limit, from its sizes and its
	   items' content (auto-fit's empty ones none) */
	for (i = 0; i < ncols; i++) {
		ec_tsize mn, mx;
		int32_t v, cmin = 0, cmax = 0;
		int content = 0;
		if (tc != NULL && tc->rep == 2 && i >= tc->rep_at && i < tc->rep_at + tc->rep_n * crep) {
			for (k = 0; k < n && !(it[k].c0 <= i && it[k].c1 > i); k++)
				;
			if (k == n)
				continue;
		}
		gtrack_def(s, EP_GRID_TEMPLATE_COLUMNS, EP_GRID_AUTO_COLUMNS, i, crep, &mn, &mx);
		content = gsize_px(l, &mn, w) == AUTO || (mx.k != EC_TR_FR && gsize_px(l, &mx, w) == AUTO) || mn.k == EC_TR_FIT;
		if (content)
			for (k = 0; k < n; k++)
				if (it[k].c0 == i && it[k].c1 == i + 1) {
					int was = l->minw;
					int32_t a, m;
					l->minw = 1;
					a = measure(l, it[k].b);
					l->minw = was;
					m = cell_pref(l, it[k].b, w);
					if (a > cmin)
						cmin = a;
					if (m > cmax)
						cmax = m;
				}
		if (cmax < cmin)
			cmax = cmin;
		v = gsize_px(l, &mn, w);
		col[i].base = v != AUTO ? v : mn.k == EC_TR_MAX ? cmax : cmin;
		if (mn.k == EC_TR_FIT)
			col[i].base = cmin;
		col[i].mincontent = gsize_px(l, &mn, w) == AUTO || mn.k == EC_TR_FIT;
		if (mx.k == EC_TR_FR) {
			col[i].fr = mx.v;
			col[i].lim = col[i].base;
		} else {
			v = gsize_px(l, &mx, w);
			col[i].lim = mx.k == EC_TR_FIT ? (cmax < v ? cmax : v) : v != AUTO ? v : mx.k == EC_TR_MIN ? cmin : cmax;
			col[i].stretchy = mx.k == EC_TR_AUTO;
			col[i].grows = v == AUTO && mx.k != EC_TR_MIN;
		}
		if (col[i].lim < col[i].base)
			col[i].lim = col[i].base;
	}
	/* an item over several columns: room for its narrowest */
	for (k = 0; k < n; k++) {
		int span = it[k].c1 - it[k].c0, was = l->minw;
		int32_t have = cg * (span - 1), need;
		if (span < 2 || it[k].c1 > ncols)
			continue;
		for (i = it[k].c0; i < it[k].c1; i++)
			have += col[i].base;
		l->minw = 1;
		need = measure(l, it[k].b);
		l->minw = was;
		if (need > have) {
			/* only the columns whose least is their content's
			   (CSS Grid 12.5): minmax(0, 1fr)'s fixed 0 keeps its
			   own, and the fr shares the room (themarker.com: an
			   article over twelve of them, a picture's full width
			   as its narrowest, 6695 pixels wide) */
			int nm = 0;
			for (i = it[k].c0; i < it[k].c1; i++)
				nm += col[i].mincontent;
			for (i = it[k].c0; i < it[k].c1 && nm > 0; i++)
				if (col[i].mincontent) {
					int32_t add = (need - have) / nm;
					col[i].base += add;
					have += add;
					nm--;
					if (col[i].lim < col[i].base)
						col[i].lim = col[i].base;
				}
		}
		{
			/* and its widest raises the limits of the columns it
			   spans that are sized by their content, the room it
			   lacks shared among them (CSS Grid 12.5, the max-content
			   maximums): themarker.com's picture over four auto
			   columns beside eight 1fr ones, its own width up to the
			   room, not the columns' content alone (2 Dec 2026) */
			int32_t want = cell_pref(l, it[k].b, w), lims = cg * (span - 1);
			int ng = 0;
			for (i = it[k].c0; i < it[k].c1; i++) {
				lims += col[i].lim;
				ng += col[i].grows && col[i].fr == 0;
			}
			if (want > lims && ng > 0) {
				int32_t more = want - lims;
				for (i = it[k].c0; i < it[k].c1 && ng > 0; i++)
					if (col[i].grows && col[i].fr == 0) {
						int32_t add = more / ng;
						col[i].lim += add;
						more -= add;
						ng--;
					}
			}
		}
	}
	grid_fit(col, ncols, w - cg * (ncols - 1), jc == KW_NORMAL || jc == KW_STRETCH || jc == 0);
	{
		/* justify-content: the columns where the room left puts them */
		int32_t used = cg * (ncols - 1), start, between;
		for (i = 0; i < ncols; i++)
			used += col[i].base;
		distribute(jc == KW_NORMAL || jc == KW_STRETCH ? KW_FLEX_START : jc, w - used, ncols, &start, &between);
		cx[0] = x + start;
		for (i = 0; i < ncols; i++)
			cx[i + 1] = cx[i] + col[i].base + cg + between;
	}

	/* the rows, top down: each item laid out where its area starts,
	   each row as tall as its items need (those over several rows in
	   their last), or its length */
	ry[0] = y;
	for (j = 0; j < nrows; j++) {
		ec_tsize mn, mx;
		int32_t h = 0, v;
		gtrack_def(s, EP_GRID_TEMPLATE_ROWS, EP_GRID_AUTO_ROWS, j, rrep, &mn, &mx);
		v = gsize_px(l, &mn, hdef);
		if (v != AUTO)
			h = v;
		row[j].fr = mx.k == EC_TR_FR && hdef != AUTO ? mx.v : 0;
		for (k = 0; k < n; k++) {
			GITEM *g = &it[k];
			int32_t aw, iw, ix, mb, f = AUTO;
			if (g->r0 != j || g->c0 >= ncols)
				continue;
			if (g->c1 > ncols)
				g->c1 = ncols;
			aw = cx[g->c1] - cx[g->c0] - cg;
			if (g->c1 == ncols)
				aw = cx[g->c1] - cx[g->c0] - cg;
			iw = aw;
			/* right to left: the columns from the right, an item's
			   start its area's right */
			ix = rtl ? 2 * x + w - cx[g->c0] - aw : cx[g->c0];
			if (g->ja != KW_STRETCH || (!g->b->anon && EC_K(g->b->st, EP_WIDTH) != EK_KW)) {
				iw = cell_pref(l, g->b, aw);
				if (iw > aw)
					iw = aw;
				if (g->ja == KW_CENTER)
					ix += (aw - iw) / 2;
				else if ((g->ja == KW_FLEX_END) != rtl)
					ix += aw - iw;
			}
			g->k0 = l->p->nitems;
			g->h = layout_block(l, g->b, ix, ry[j], iw, 1, &mb, &f);
			g->k1 = l->p->nitems;
			g->bg = l->last_bg;
			memcpy(g->bd, l->last_bd, sizeof g->bd);
			g->f = f;
			g->top = ry[j];
		}
		v = gsize_px(l, &mx, hdef);
		for (k = 0; k < n; k++) {
			GITEM *g = &it[k];
			int32_t need;
			if (g->r1 - 1 != j || g->c0 >= ncols)
				continue;
			need = g->top + g->h - ry[j];
			if (v != AUTO && mn.k != EC_TR_AUTO && mn.k != EC_TR_MIN && mn.k != EC_TR_MAX)
				continue;	/* a row of a set size */
			if (need > h)
				h = need;
		}
		if (v != AUTO && h > v && gsize_px(l, &mn, hdef) != AUTO)
			h = v;
		row[j].base = h;
		ry[j + 1] = ry[j] + h + rg;
	}
	/* fr rows in a grid of a set height: the room left, and those below
	   moved down */
	{
		int32_t used = rg * (nrows - 1), left;
		int64_t frs = 0;
		for (j = 0; j < nrows; j++) {
			used += row[j].base;
			frs += row[j].fr;
		}
		left = hdef != AUTO ? hdef - used : 0;
		if (left > 0 && frs > 0) {
			int32_t shift = 0;
			if (frs < 1024)
				frs = 1024;
			for (j = 0; j < nrows; j++) {
				int32_t add = row[j].fr > 0 ? (int32_t) ((int64_t) left * row[j].fr / frs) : 0;
				for (k = 0; k < n; k++)
					if (it[k].r0 == j && shift) {
						shift_range(l, it[k].k0, it[k].k1, 0, shift);
						it[k].top += shift;
						if (it[k].f != AUTO)
							it[k].f += shift;
					}
				row[j].base += add;
				ry[j] += shift;
				shift += add;
			}
			ry[nrows] += shift;
		}
	}
	/* each item in its area's height: stretched, or moved by align-self */
	for (k = 0; k < n; k++) {
		GITEM *g = &it[k];
		int32_t ah, room;
		if (g->c0 >= ncols)
			continue;
		ah = ry[g->r1] - ry[g->r0] - rg;
		room = ah - (g->top - ry[g->r0]) - g->h;
		if (room <= 0)
			continue;
		if (g->aa == KW_STRETCH && (g->b->anon || EC_K(g->b->st, EP_HEIGHT) == EK_KW))
			stretch_box(l, g->b, g->bg, g->bd, room);
		else if (g->aa == KW_CENTER || g->aa == KW_FLEX_END) {
			int32_t d = g->aa == KW_CENTER ? room / 2 : room;
			shift_range(l, g->k0, g->k1, 0, d);
			if (g->f != AUTO)
				g->f += d;
		}
	}
	total = ry[nrows] - rg - y;
	if (total < 0)
		total = 0;
	for (k = 0; k < n && *first == AUTO; k++)
		if (it[k].r0 == 0 && it[k].f != AUTO)
			*first = it[k].f;
out:
	free(it);
	free(col);
	free(row);
	free(cx);
	free(ry);
	return total;
}

/* of the room a block in the flow leaves beside it, what goes to its
   left margin (CSS 2.1, 10.3.3): its auto margins share it; with none,
   the end margin takes it, by its container's direction, unless the
   container's text-align is one of HTML's legacy values (<center>, and
   align on div, p and a table's parts), which centre the block or put it
   left or right (the HTML Standard, 15.3.3: "align descendants"; the
   nearest such container wins, as text-align inherits) */
static int32_t room_left(const box *b, int32_t room, int auto_l, int auto_r)
{
	const ec_style *cs;
	if (auto_l)
		return auto_r ? room / 2 : room;
	if (auto_r || b->parent == NULL)
		return 0;
	cs = b->parent->st;
	switch (kw(cs, EP_TEXT_ALIGN)) {
	case KW_WEBKIT_CENTER:
		return room / 2;
	case KW_WEBKIT_LEFT:
		return 0;
	case KW_WEBKIT_RIGHT:
		return room;
	}
	return kw(cs, EP_DIRECTION) == KW_RTL ? room : 0;
}

static int32_t layout_block(L *l, box *b, int32_t x, int32_t y, int32_t cbw, int fixed_w,
			    int32_t *mb_out, int32_t *first)
{
	CODE_PAD(x == -0x7fffffffL, CP_LAYOUT_LAYOUT_BLOCK);
	const ec_style *s = b->st;
	int32_t ml = 0, mr = 0, mt = 0, mb = 0, bl = 0, br = 0, bt = 0, bb = 0, pl = 0, pr = 0, pt = 0, pb = 0;
	int32_t w, ch = 0, cx, cy, hp, mn, mx, fb = AUTO;
	long bgi = -1, bgp = -1;
	uint32_t bg = 0;
	int auto_l = 0, auto_r = 0, wauto = 1, saved_n = l->ncols, table_n = 0;
	int32_t *saved_cols = l->cols, *table_cols = NULL, saved_sh = l->sp_h, saved_sv = l->sp_v;
	int32_t table_sh = 0, table_sv = 0, saved_top = l->fl_top;
	int32_t saved_cbx = l->cbx, saved_cby = l->cby, saved_cbw = l->cbw, saved_cbh = l->cbh;
	int32_t hbase = AUTO, hfill = AUTO;	/* (place_abs's box: abs_base, abs_fill) */
	int32_t saved_defh = l->defh;
	int saved_cbmov = l->cbmov, saved_fl0 = l->fl0, own = own_context(b), pos = b->anon ? KW_STATIC : kw(s, EP_POSITION);
	int vis = b->anon || kw(s, EP_VISIBILITY) == KW_VISIBLE;	/* its background and borders drawn */
	uint16_t saved_ctl = l->ctl_in;
	struct coll *coll = NULL, *saved_coll = l->coll;
	uint16_t saved_ovf = l->ovf, saved_cbovf = l->cbovf;
	long ck = -1;			/* its DL_CLIP item, when it hides what overflows it */
	uint16_t ckn = 0;		/* (its number: dl_item.clip of what is in it) */
	int clip_x = 0, clip_y = 0;
	int ox = KW_VISIBLE, oy = KW_VISIBLE;	/* its overflow-x and -y (not an anonymous box's) */
	BEDGE te[4];			/* a table's own borders, when they collapse */
	const BEDGE *ov = NULL;		/* a cell's, as they collapse */
	int collapsed = 0;		/* a table whose borders collapse */
	long bd[NBD] = { -1, -1, -1, -1, -1, -1 }, kstart = l->p->nitems, bstart = nblocks(l);
	struct span *saved_spans = l->spans;
	unsigned saved_alpha = l->alpha;
	uint32_t saved_clip = l->clip;
	int32_t bg_top = 0, bg_bottom = 0;	/* the background colour's fill short of the border box */
	int32_t in_l = 0, in_r = 0;
	int ctlbox = 0;
	long lay = -1;			/* positioned: its l->lay */

	if (stopped(l))
		return 0;
	if (l->abs_box == b) {
		hbase = l->abs_base;
		hfill = l->abs_fill;
		l->abs_box = NULL;
	} else if (!b->anon) {
		hbase = l->defh;	/* (in the flow: its containing block's, when set) */
	}
	if (EC_DEEP()) {
		l->p->deep = 1;		/* the stack's floor: this box and what is in it left out */
		*mb_out = 0;
		*first = AUTO;
		return 0;
	}
	if (pos != KW_STATIC)
		lay = lay_open(l, s);
	if (own) {
		/* a context of its own: the floats from here on are its */
		l->fl0 = l->nfl;
		l->fl_top = AUTO;
	}
	if (!b->anon) {
		ml = len(l, s, EP_MARGIN_LEFT, cbw);
		mr = len(l, s, EP_MARGIN_RIGHT, cbw);
		auto_l = ml == AUTO;
		auto_r = mr == AUTO;
		if (auto_l)
			ml = 0;
		if (auto_r)
			mr = 0;
		mt = len0(l, s, EP_MARGIN_TOP, cbw);
		mb = len0(l, s, EP_MARGIN_BOTTOM, cbw);
		pl = len0(l, s, EP_PADDING_LEFT, cbw);
		pr = len0(l, s, EP_PADDING_RIGHT, cbw);
		pt = len0(l, s, EP_PADDING_TOP, cbw);
		pb = len0(l, s, EP_PADDING_BOTTOM, cbw);
		if (kw(s, EP_BORDER_LEFT_STYLE) > KW_HIDDEN)
			bl = len0(l, s, EP_BORDER_LEFT_WIDTH, AUTO);
		if (kw(s, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN)
			br = len0(l, s, EP_BORDER_RIGHT_WIDTH, AUTO);
		if (kw(s, EP_BORDER_TOP_STYLE) > KW_HIDDEN)
			bt = len0(l, s, EP_BORDER_TOP_WIDTH, AUTO);
		if (kw(s, EP_BORDER_BOTTOM_STYLE) > KW_HIDDEN)
			bb = len0(l, s, EP_BORDER_BOTTOM_WIDTH, AUTO);
		/* a width of a thin border rounds to a pixel, not to nothing */
		if (kw(s, EP_BORDER_LEFT_STYLE) > KW_HIDDEN && bl == 0 && EC_V(s, EP_BORDER_LEFT_WIDTH).i > 0) bl = 1;
		if (kw(s, EP_BORDER_RIGHT_STYLE) > KW_HIDDEN && br == 0 && EC_V(s, EP_BORDER_RIGHT_WIDTH).i > 0) br = 1;
		if (kw(s, EP_BORDER_TOP_STYLE) > KW_HIDDEN && bt == 0 && EC_V(s, EP_BORDER_TOP_WIDTH).i > 0) bt = 1;
		if (kw(s, EP_BORDER_BOTTOM_STYLE) > KW_HIDDEN && bb == 0 && EC_V(s, EP_BORDER_BOTTOM_WIDTH).i > 0) bb = 1;
		if (b->n != NULL && b->n->ctl != NULL && !b->repl && !(b->first != NULL && b->first->frame) &&
		    !(b->ctl && b->n->tag == T_BUTTON)) {
			/* a floated form control's block (control): the control
			   draws its own frame and ground, as on a line (not a
			   button laid out with its elements, which draws none) */
			pl = pr = pt = pb = bl = br = bt = bb = 0;
			ctlbox = 1;
		}
		if (b->tablerow || row_group(b)) {
			/* rows and their groups have no borders, padding or
			   margins (CSS 2.1, 17.6.1; 8.3, 8.4); where borders
			   collapse, theirs are the cells' (collapse_row) */
			ml = mr = mt = mb = pl = pr = pt = pb = bl = br = bt = bb = 0;
		} else if (collapses(b)) {
			/* its borders the cells' at its edges, and no padding
			   (CSS 2.1, 17.6.2) */
			int k;
			for (k = 0; k < 4; k++)
				bedge(l, b, k, &te[k]);
			pl = pr = pt = pb = bl = br = bt = bb = 0;
			collapsed = 1;
		} else if (l->cbd != NULL && l->cbd_box == b) {
			ov = l->cbd;
			bt = ov[0].w;
			br = ov[1].w;
			bb = ov[2].w;
			bl = ov[3].w;
		}
	}
	if (fixed_w) {
		w = cbw - ml - mr - bl - br - pl - pr;
	} else {
		w = b->anon ? AUTO : len(l, s, EP_WIDTH, cbw);
		wauto = w == AUTO;
		if (!wauto && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
			w -= bl + br + pl + pr;
		if (wauto)
			w = cbw - ml - mr - bl - br - pl - pr;
#ifndef EW_ST
		if (wauto && !b->anon && EC_K(s, EP_WIDTH) == EK_KW && EC_V(s, EP_WIDTH).i != KW_AUTO) {
			int32_t cw = content_width(l, b, EP_WIDTH, w, ml + mr + bl + br + pl + pr);
			if (cw != AUTO) {
				w = cw;
				wauto = 0;
			}
		}
#endif
		if (wauto && b->ctl && b->n != NULL && b->n->tag == T_BUTTON && !b->ib) {
			/* a button of elements as a block: as wide as its
			   content, as browsers' buttons are (HTML 15.5.3), its
			   auto margins centring it (Bootstrap's center-block) */
			int32_t m = measure(l, b) - ml - mr - bl - br - pl - pr;
			if (m > 0 && m < w) {
				w = m;
				wauto = 0;
			}
		}
		if (!b->anon) {
			mx = len(l, s, EP_MAX_WIDTH, cbw);
			mn = len(l, s, EP_MIN_WIDTH, cbw);
#ifndef EW_ST
			if ((EC_K(s, EP_MAX_WIDTH) == EK_KW && EC_V(s, EP_MAX_WIDTH).i != KW_NONE) ||
			    (EC_K(s, EP_MIN_WIDTH) == EK_KW && EC_V(s, EP_MIN_WIDTH).i != KW_AUTO)) {
				/* of their content (content-box widths: box-sizing
				   doesn't reach them) */
				int32_t room = cbw - ml - mr - bl - br - pl - pr, ex = ml + mr + bl + br + pl + pr;
				int32_t cx = content_width(l, b, EP_MAX_WIDTH, room, ex);
				int32_t cn = content_width(l, b, EP_MIN_WIDTH, room, ex);
				if (cx != AUTO && w > cx) {
					w = cx;
					wauto = 0;
				}
				if (cn != AUTO && w < cn)
					w = cn;
			}
#endif
			if (mx != AUTO) {
				if (kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
					mx -= bl + br + pl + pr;
				if (w > mx) {
					w = mx;
					wauto = 0;
				}
			}
			if (mn != AUTO && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
				mn = mn > bl + br + pl + pr ? mn - (bl + br + pl + pr) : 0;	/* (as max-width) */
			if (mn != AUTO && w < mn)
				w = mn;
		}
	}
	if (wauto && !fixed_w && !b->ib && b->first != NULL && b->first->atom == AT_CONTROL && b->first->frame &&
	    BX(b->first)->aw > 0 && BX(b->first)->aw < w)
		w = BX(b->first)->aw;	/* a styled control as a block: its own width (as a replaced one) */
	if (b->repl && wauto && !fixed_w) {
		/* a picture: its own width, not its container's */
		int32_t iw, ih;
		l->cw = cbw;
		image_size(l, b->first, &iw, &ih);
		if (iw > 0 && iw < w)
			w = iw;
	}
	if (b->table) {
		/* its columns at their widest; a table without a width shrinks to them */
		int32_t *cols = amalloc(&l->ba, MAXCOLS * sizeof *cols), mins[MAXCOLS], total, sp;
		int n, i, was = l->minw;
		if (cols == NULL) {
			l->fail = 1;
			return 0;
		}
		table_sh = spacing(l, s, 0);
		table_sv = spacing(l, s, 1);
		l->minw = 1;
		columns(l, b, w, mins, table_sh);
		l->minw = was;
		n = columns(l, b, w, cols, table_sh);
		if (collapsed && n > 0) {
			/* its borders in its edge cells: room for them, as when
			   they are its own */
			cols[0] += te[3].w;
			mins[0] += te[3].w;
			cols[n - 1] += te[1].w;
			mins[n - 1] += te[1].w;
		}
		sp = table_sh * (n + 1);
		total = sp;
		for (i = 0; i < n; i++)
			total += cols[i];
		if (wauto && !fixed_w && total < w)
			w = total;
		{
			/* no narrower than its columns' narrowest (CSS 2.1,
			   17.5.2: a word, a picture, a run of white-space nowrap
			   or pre); wider than the room, the page scrolls sideways */
			int32_t tmin = sp;
			for (i = 0; i < n; i++)
				tmin += mins[i];
			if (w < tmin)
				w = tmin;
		}
		fit_columns(cols, mins, n, w - sp > n ? w - sp : n, !wauto || fixed_w);
		table_cols = cols;
		table_n = n;
	}
	if (!fixed_w && !b->anon && (!wauto || b->table || b->repl)) {
		/* narrower than its container (an auto width fills it): where
		   the room goes */
		int32_t room = cbw - ml - mr - bl - br - pl - pr - w;
		if (room > 0)
			ml += room_left(b, room, auto_l, auto_r);
	}
	if (w < 1)
		w = 1;
	if (b->n != NULL)
		b->n->y = y + mt;
	if (pos != KW_STATIC && pos != KW_STICKY) {
		/* positioned: the containing block of what is absolute in it */
		l->cbx = x + ml + bl;
		l->cby = y + mt + bt;
		l->cbw = pl + w + pr;
		l->cbmov = l->mov;
		l->cbdepth++;
		{
			/* its height, when set (or between its top and bottom) */
			int32_t hd = b->anon ? AUTO : len(l, s, EP_HEIGHT, hbase);
			if (hd != AUTO && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
				hd -= bt + bb + pt + pb;
			if (hd == AUTO && hfill != AUTO)
				hd = hfill - mt - mb - bt - bb - pt - pb;
			l->cbh = hd != AUTO && hd >= 0 ? pt + hd + pb : AUTO;
		}
	}
	if (b->table) {
		l->spans = calloc(MAXCOLS, sizeof *l->spans);
		if (collapsed && l->spans != NULL) {
			coll = calloc(1, sizeof *coll);
			if (coll == NULL) {
				free(l->spans);
				l->spans = NULL;
			} else {
				memcpy(coll->t, te, sizeof te);
			}
		}
		if (l->spans == NULL) {
			l->spans = saved_spans;
			l->fail = 1;
			return 0;
		}
	}
	if (!b->anon) {
		int clip = kw(s, EP_BACKGROUND_CLIP);
		/* what it draws, and all in it, as solid as its opacity says */
		l->alpha = alpha_mul(l->alpha, own_opacity(s, b->n));
		if (clip == KW_TEXT) {
			/* its background painted through its text, not under it:
			   text of a transparent colour drawn in it (text_paint) */
			uint32_t cp = clip_paint(s);
			if (cp != 0)
				l->clip = cp;
		} else if (!ctlbox && vis) {
			/* its colour, picture or gradient to the edge of the box
			   background-clip says (CSS Backgrounds 3, 3.7); the colour
			   not where the canvas has it */
			if (clip == KW_PADDING_BOX || clip == KW_CONTENT_BOX) {
				in_l = bl;
				in_r = br;
				bg_top = bt;
				bg_bottom = bb;
			}
			if (clip == KW_CONTENT_BOX) {
				in_l += pl;
				in_r += pr;
				bg_top += pt;
				bg_bottom += pb;
			}
			bg = color(s, EP_BACKGROUND_COLOR);
			if (bg == UA_CTL_BG)	/* (a control's, as the UA sheet has it) */
				bg = b->ctl && b->n != NULL && b->n->tag == T_BUTTON ? 0xffe0e0e0 : 0;
			bg = fade(bg, l->alpha);
			if (b->first != NULL && b->first->atom == AT_CONTROL && (b->first->frame & 1) &&
			    b->first->n == b->n && color(s, EP_BACKGROUND_COLOR) == UA_CTL_BG)
				bg = fade(ctl_ground(l, b->first), l->alpha);	/* (not one the page made transparent) */
			if ((bg >> 24) != 0 && !(b->n != NULL && b->n == l->bg_taken))
				bgi = fill(l, x + ml + in_l, y + mt + bg_top, bl + pl + w + pr + br - in_l - in_r, 1, bg);
			if (b->n != l->canvas_bg) {
				bgp = bg_item(l, s, b->n);
				if (bgp >= 0 && bgi >= 0)
					l->p->items[bgi].flags |= DLF_TILE;
			}
		}
	}
	cx = x + ml + bl + pl;
	cy = y + mt + bt + pt;
	if (b->n != NULL && !b->anon && b->n->tag == T_LABEL && b->n->ns == DN_NS_HTML)
		l->ctl_in = label_for(l, b->n);	/* a click on its text is one on its control */
	if (!b->anon) {
		/* its overflow (CSS Overflow 3): the root's and the body's are
		   the window's, and rows and their groups have none */
		ox = kw(s, EP_OVERFLOW_X);
		oy = kw(s, EP_OVERFLOW_Y);
		if ((ox != KW_VISIBLE || oy != KW_VISIBLE) &&
		    (b->tablerow || row_group(b) || b->n == l->p->d->html || b->n == l->p->d->body))
			ox = oy = KW_VISIBLE;
		else if (ox == KW_VISIBLE && oy != KW_VISIBLE && oy != KW_CLIP)
			ox = KW_AUTO;	/* (visible beside what isn't visible or clip is auto) */
		else if (oy == KW_VISIBLE && ox != KW_VISIBLE && ox != KW_CLIP)
			oy = KW_AUTO;
	}
	if ((ox != KW_VISIBLE || oy != KW_VISIBLE) && !ctlbox && !b->repl) {
		/* what is in it drawn and clicked within its padding box on the
		   axes that aren't visible; auto and scroll scroll there when
		   there is more than it shows (scroller) */
		clip_x = ox != KW_VISIBLE;
		clip_y = oy != KW_VISIBLE;
		ck = clip_open(l);
		ckn = l->ovf;
	}
	if (pos != KW_STATIC && pos != KW_STICKY)
		l->cbovf = l->ovf;	/* what is positioned in it: within its clips */
	if (b->table) {
		l->cols = table_cols;
		l->ncols = table_n;
		l->sp_h = table_sh;
		l->sp_v = table_sv;
		l->coll = coll;
	} else if (!b->tablerow && b->n != NULL && kw(s, EP_DISPLAY) != KW_TABLE_ROW_GROUP &&
		   kw(s, EP_DISPLAY) != KW_TABLE_HEADER_GROUP && kw(s, EP_DISPLAY) != KW_TABLE_FOOTER_GROUP) {
		/* inside a cell: rows of their own table only */
		l->cols = NULL;
		l->ncols = 0;
	}
	if (b->inl && b->first != NULL && b->first == b->last && b->first->atom == AT_CONTROL && b->first->frame &&
	    b->first->ctl && l->p->ctls[b->first->ctl - 1]->kind == FC_TEXTAREA) {
		/* a styled textarea: as tall as its block's content, when set */
		int32_t hd = len(l, s, EP_HEIGHT, AUTO);
		if (hd != AUTO && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
			hd -= bt + bb + pt + pb;
		if (hd != AUTO && hd > 8)
			bxw(l, b->first)->ah = hd;
	}
	if (!b->anon) {
		/* what its children's percentages are of: its content height,
		   when its height is set (a length, or a percentage of a height
		   that is), within its max-height; not a table's parts' */
		int32_t dh = AUTO, dmx;
		int dd = kw(s, EP_DISPLAY);
		if (!b->table && !b->tablerow && dd != KW_TABLE_CELL && dd != KW_TABLE_ROW_GROUP &&
		    dd != KW_TABLE_HEADER_GROUP && dd != KW_TABLE_FOOTER_GROUP) {
			dh = len(l, s, EP_HEIGHT, hbase);
			if (dh == AUTO && hfill != AUTO)
				dh = hfill - mt - mb - (kw(s, EP_BOX_SIZING) == KW_BORDER_BOX ? 0 : bt + bb + pt + pb);
			if (dh != AUTO && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
				dh -= bt + bb + pt + pb;
			dmx = len(l, s, EP_MAX_HEIGHT, AUTO);
			if (dh != AUTO && dmx != AUTO && kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
				dmx = dmx > bt + bb + pt + pb ? dmx - (bt + bb + pt + pb) : 0;
			if (dh != AUTO && dmx != AUTO && dh > dmx)
				dh = dmx;
			if (dh != AUTO && dh < 0)
				dh = 0;
		}
		l->defh = dh;
	}
	if (b->repl) {
		l->rhb = hbase;
		l->rhb_on = 1;
		ch = repl_layout(l, b, cx, cy, w);
		l->rhb_on = 0;
	} else if (b->inl) {
		ch = inline_layout(l, b, cx, cy, w, &fb);
	} else if (b->flex || b->grid) {
		int32_t hd = AUTO, hmn = AUTO;
		if (!b->anon) {
			/* its height within min-height and max-height (the
			   flexbox's 9.2: the items aligned in the height it will
			   have; webdriveruniversity.com's Actions, a height of
			   150px with a min-height of 270px), and its min-height
			   alone when its height is auto */
			int32_t edge = kw(s, EP_BOX_SIZING) == KW_BORDER_BOX ? bt + bb + pt + pb : 0, hx;
			hd = len(l, s, EP_HEIGHT, hbase);
			hmn = len(l, s, EP_MIN_HEIGHT, AUTO);
			hx = len(l, s, EP_MAX_HEIGHT, AUTO);
			if (hd != AUTO)
				hd -= edge;
			if (hmn != AUTO)
				hmn = hmn > edge ? hmn - edge : 0;
			if (hx != AUTO)
				hx = hx > edge ? hx - edge : 0;
			if (hd != AUTO && hx != AUTO && hd > hx)
				hd = hx;
			if (hd != AUTO && hmn != AUTO && hd < hmn)
				hd = hmn;
			if (hd != AUTO && hd < 0)
				hd = 0;
			if (hmn != AUTO && hx != AUTO && hmn > hx)
				hmn = hx > 0 ? hx : AUTO;
			if (hmn != AUTO && hmn <= 0)
				hmn = AUTO;
		}
		ch = b->grid ? grid_layout(l, b, cx, cy, w, hd, &fb) : flex_layout(l, b, cx, cy, w, hd, hmn, &fb);
	} else if (b->row) {
		ch = row_layout(l, b, cx, cy, w, &fb);
	} else {
		box *c;
		int32_t edge = cy, prev_mb = 0;
		int num = 0, reversed = 0;
		if (b->n != NULL && b->n->tag == T_OL) {
			const char *st = dn_attr(b->n, "start");
			num = st ? atoi(st) - 1 : 0;
			reversed = dn_attr(b->n, "reversed") != NULL;
			if (reversed) {
				box *k;
				int cnt = 0;
				for (k = b->first; k != NULL; k = k->next)
					if (k->list == LB_ITEM)
						cnt++;
				num = st ? atoi(st) + 1 : cnt + 1;
			}
		}
		box *prevc = NULL;
		for (c = b->first; c != NULL && !l->fail; prevc = c, c = c->next) {
			int32_t cmt = c->anon ? 0 : len0(l, c->st, EP_MARGIN_TOP, w), cmb = 0, cf = AUTO, h, top;
			if (c->list == LB_ITEM) {
				/* (not a summary: the HTML Standard's counter-increment:
				   list-item 0, 15.5.4) */
				const char *v = c->n ? dn_attr(c->n, "value") : NULL;
				num = v ? atoi(v) : (reversed ? num - 1 : num + 1);
				bxw(l, c)->num = num;
			}
			if (!c->anon && kw(c->st, EP_FLOAT) != KW_NONE) {
				/* out of the flow: beside what follows */
				place_float(l, c, cx, w, edge + (prev_mb > 0 ? prev_mb : 0), AUTO);
				continue;
			}
			if (!c->anon && (kw(c->st, EP_POSITION) == KW_ABSOLUTE || kw(c->st, EP_POSITION) == KW_FIXED)) {
				/* out of the flow altogether: where it would have been
				   (CSS 2.1 10.3.7's static position); an element inline
				   by HTML's default (its display made block by its
				   position: CSS 2.1 9.7) after a run of text, at that
				   run's last line's end, as browsers place it (a
				   Bandcamp page's "18 releases" after its row of covers) */
				int tg = c->n != NULL ? c->n->tag : T_OTHER;
				if (prevc != NULL && prevc->anon && l->line_box == prevc &&
				    (tg == T_A || tg == T_IMG || tg == T_BUTTON || tg == T_LABEL || tg == T_INPUT ||
				     tg == T_SELECT || tg == T_TEXTAREA) &&
				    len(l, c->st, EP_LEFT, w) == AUTO && len(l, c->st, EP_RIGHT, w) == AUTO &&
				    len(l, c->st, EP_TOP, w) == AUTO && len(l, c->st, EP_BOTTOM, w) == AUTO)
					place_abs(l, c, l->line_end, l->line_top);
				else
					place_abs(l, c, cx, edge + (prev_mb > 0 ? prev_mb : 0));
				continue;
			}
			top = edge + collapse(prev_mb, cmt) - cmt;
			if (!c->anon && l->nfl > l->fl0) {
				int clr = kw(c->st, EP_CLEAR);
				if (clr == KW_LEFT || clr == KW_RIGHT || clr == KW_BOTH) {
					/* below the floats on that side */
					int32_t cb = floats_bottom(l, clr);
					if (cb != AUTO && cb > top + cmt) {
						top = cb - cmt;
						prev_mb = 0;
					}
				}
			}
			if (l->nfl > l->fl0 && own_context(c)) {
				/* a table or a box of its own beside the floats, not under them */
				int32_t lx, rx;
				if (band(l, top + cmt, top + cmt + 1, cx, cx + w, &lx, &rx) && rx - lx > 0) {
					h = layout_block(l, c, lx, top, rx - lx, 0, &cmb, &cf);
					if (fb == AUTO && cf != AUTO)
						fb = cf;
					edge = top + h - cmb;
					prev_mb = cmb;
					continue;
				}
			}
			h = layout_block(l, c, cx, top, w, 0, &cmb, &cf);
			if (fb == AUTO && cf != AUTO)
				fb = cf;
			edge = top + h - cmb;
			prev_mb = cmb;
		}
		ch = edge - cy + (prev_mb > 0 ? prev_mb : 0);
		if (b->first == NULL)
			ch = 0;
	}
	if (b->table && ch > 0)
		ch += table_sv;		/* the spacing under the last row */
	if (own) {
		/* it holds its floats */
		int32_t fbot = floats_bottom(l, KW_BOTH);
		if (fbot != AUTO && fbot - cy > ch)
			ch = fbot - cy;
		l->nfl = l->fl0;
		l->fl0 = saved_fl0;
		l->fl_top = saved_top;
	}
	if ((b->list & LB_ITEM) && kw(s, EP_LIST_STYLE_POSITION) != KW_INSIDE)
		marker(l, b, cx, w, fb != AUTO ? fb : cy + font_of(l, s)->ascent);
	if (!b->anon) {
		/* (its content taller than its height makes it taller, but
		   where overflow-y isn't visible: there it keeps its height,
		   and what is in it is cut or scrolls) */
		int keep = clip_y, sc = ck >= 0 && vis && (scrolls(ox) || scrolls(oy));
		int32_t sx1 = INT32_MIN, sy1 = INT32_MIN;	/* what is in a box that scrolls: how far it goes */
		int32_t ch0 = ch;	/* (as tall as its content: scrollHeight's) */
		(void) ch0;		/* (none in the ST edition: no scripts) */
		if (sc)
			extent(l, ck, ckn, &sx1, &sy1);
		hp = len(l, s, EP_HEIGHT, hbase);
		if (hp == AUTO && hfill != AUTO)
			hp = hfill - mt - mb - (kw(s, EP_BOX_SIZING) == KW_BORDER_BOX ? 0 : bt + bb + pt + pb);
		if (hp != AUTO) {
			if (kw(s, EP_BOX_SIZING) == KW_BORDER_BOX)
				hp -= bt + bb + pt + pb;
			/* (a cell's height is the least it takes: its row as tall
			   as its content, CSS 2.1, 17.5.3; a date picker's cells
			   of 20px, its month's name on two lines) */
			if (hp >= 0 && !(kw(s, EP_DISPLAY) == KW_TABLE_CELL && ch > hp))
				ch = hp;
		}
		mn = len(l, s, EP_MIN_HEIGHT, AUTO);
		mx = len(l, s, EP_MAX_HEIGHT, AUTO);
		if (kw(s, EP_BOX_SIZING) == KW_BORDER_BOX) {
			/* (the border box's, as height's: CSS Box Sizing 3, 3.1;
			   webdriveruniversity.com's buttons of min-height 52px were
			   their padding and borders taller) */
			if (mn != AUTO)
				mn = mn > bt + bb + pt + pb ? mn - (bt + bb + pt + pb) : 0;
			if (mx != AUTO)
				mx = mx > bt + bb + pt + pb ? mx - (bt + bb + pt + pb) : 0;
		}
		if (mx != AUTO && hp != AUTO && hp >= 0 && ch == hp && hp > mx)
			ch = mx;	/* (a set height within max-height, whatever its overflow) */
		if (mn != AUTO && ch < mn)
			ch = mn;
		if (mx != AUTO && ch > mx && keep)
			ch = mx;
		if (sc && scrolls(ox) && sx1 != INT32_MIN && sx1 - (x + ml + bl + pl + w) > 2 && hp == AUTO &&
		    (mx == AUTO || ch < mx))
			ch += PAGE_SBAR_H(l->p);	/* (a bar across its foot, its height its own: room for it below) */
		if (bgi >= 0)
			l->p->items[bgi].h = bt + pt + ch + pb + bb - bg_top - bg_bottom;
		if (ck >= 0)
			clip_set(l, ck, clip_x, clip_y, x + ml + bl, y + mt + bt, pl + w + pr, pt + ch + pb);
		l->ovf = saved_ovf;	/* (its own background and borders not within it) */
		if (sc)
			scroller(l, b, ck, scrolls(ox), scrolls(oy), sx1 == INT32_MIN ? sx1 : sx1 + pr,
				 sy1 == INT32_MIN ? sy1 : sy1 + pb);
		{
			int32_t in[4];
			in[0] = in_l;
			in[1] = bg_top;
			in[2] = in_r;
			in[3] = bg_bottom;
			bg_place(l, bgp, s, x + ml, y + mt, bl + pl + w + pr + br, bt + pt + ch + pb + bb, bl, bt, br, bb,
				 in);
		}
		{
			int32_t bx = x + ml, by = y + mt, bw = bl + pl + w + pr + br, bh = bt + pt + ch + pb + bb;
			int drawn = 0;
#ifndef EW_ST
			uint32_t sc4[4];
			int32_t bw4[4];
			if (vis && !collapsed && (pl + w + pr <= 0 || pt + ch + pb <= 0)) {
				/* (no room inside: its sides may meet on the diagonals) */
				bw4[0] = bt, bw4[1] = br, bw4[2] = bb, bw4[3] = bl;
				sc4[0] = fade(ov ? ov[0].c : color(s, EP_BORDER_TOP_COLOR), l->alpha);
				sc4[1] = fade(ov ? ov[1].c : color(s, EP_BORDER_RIGHT_COLOR), l->alpha);
				sc4[2] = fade(ov ? ov[2].c : color(s, EP_BORDER_BOTTOM_COLOR), l->alpha);
				sc4[3] = fade(ov ? ov[3].c : color(s, EP_BORDER_LEFT_COLOR), l->alpha);
				drawn = mitred(l, bx, by, bw, bh, bw4, sc4);
			}
#endif
			if (vis && !drawn) {
				bd[0] = fill(l, bx, by, bw, bt, fade(ov ? ov[0].c : color(s, EP_BORDER_TOP_COLOR), l->alpha));
				bd[1] = fill(l, bx, by + bh - bb, bw, bb,
					     fade(ov ? ov[2].c : color(s, EP_BORDER_BOTTOM_COLOR), l->alpha));
				bd[2] = fill(l, bx, by + bt, bl, bh - bt - bb,
					     fade(ov ? ov[3].c : color(s, EP_BORDER_LEFT_COLOR), l->alpha));
				bd[3] = fill(l, bx + bw - br, by + bt, br, bh - bt - bb,
					     fade(ov ? ov[1].c : color(s, EP_BORDER_RIGHT_COLOR), l->alpha));
			}
#ifndef EW_ST
			if (b->n != NULL && !b->anon)
				block_rect(l, b->n, bx, by, bw, bh, pt + ch0 + pb);
#endif
			if (b->link && !b->anon && vis && !no_hit(s) && (b->parent == NULL || b->parent->link != b->link))
				bd[5] = link_area(l, b, bx, by, bw, bh);
		}
	}
	if (b->list & LB_SUM)
		sum_item(l, b, x + ml, y + mt, bl + pl + w + pr + br, bt + pt + ch + pb + bb);
	l->cols = saved_cols;
	l->ncols = saved_n;
	l->sp_h = saved_sh;
	l->sp_v = saved_sv;
	l->ctl_in = saved_ctl;
	if (b->table) {
		free(l->spans);
		l->spans = saved_spans;
		free(coll);
		l->coll = saved_coll;
	}
	if (pos == KW_RELATIVE) {
		/* moved where top, left, bottom and right say, its place kept */
		int32_t dx = len(l, s, EP_LEFT, cbw), dy = len(l, s, EP_TOP, AUTO);
		if (dx == AUTO) {
			dx = len(l, s, EP_RIGHT, cbw);
			dx = dx == AUTO ? 0 : -dx;
		}
		if (dy == AUTO) {
			dy = len(l, s, EP_BOTTOM, AUTO);
			dy = dy == AUTO ? 0 : -dy;
		}
		if (dx != 0 || dy != 0) {
			shift_items(l, kstart, dx, dy);
			shift_blocks(l, bstart, dx, dy);
		}
	}
	if (EC_V(s, EP_TRANSLATE_X).i != 0 || EC_V(s, EP_TRANSLATE_Y).i != 0) {
		/* transform's translations (the rest of it isn't drawn): moved
		   as a relative box is, a percentage of its own border box
		   (CSS Transforms 1, 3: the reference box). A drawer kept off
		   the page by translateX(-100%) stays off it */
		int32_t dx = len0(l, s, EP_TRANSLATE_X, bl + pl + w + pr + br);
		int32_t dy = len0(l, s, EP_TRANSLATE_Y, bt + pt + ch + pb + bb);
		if (dx != 0 || dy != 0) {
			shift_items(l, kstart, dx, dy);
			shift_blocks(l, bstart, dx, dy);
		}
	}
	if (pos != KW_STATIC && pos != KW_STICKY) {
		if (b == l->defer_box) {
			/* to be stretched (place_abs): its own entries left for then */
			int n = 0;
			while (n < l->nbots && l->bots[l->nbots - 1 - n].depth >= l->cbdepth)
				n++;
			l->defer_n = n;
			l->defer_cy = l->cby;
			l->defer_ch = pt + ch + pb;
		} else if (l->nbots > 0) {
			bottom_place(l, l->cby, pt + ch + pb);
		}
		l->cbdepth--;
		l->cbmov = saved_cbmov;
		l->cbovf = saved_cbovf;
		l->cbx = saved_cbx;
		l->cby = saved_cby;
		l->cbw = saved_cbw;
		l->cbh = saved_cbh;
	}
	l->ovf = saved_ovf;
	bd[4] = ck;
	l->last_bg = bgi >= 0 ? bgi : bgp;
	memcpy(l->last_bd, bd, sizeof bd);
	l->alpha = saved_alpha;
	l->clip = saved_clip;
	if (lay >= 0 && lay < l->nlay)
		l->lay[lay].k1 = l->p->nitems;
	l->defh = saved_defh;
	*mb_out = mb;
	*first = fb;
	return mt + bt + pt + ch + pb + bb + mb;
}

/* ---------------------------------------------------------------- the page */

#define RIGHT_MAX 16384		/* the widest a page scrolls to (device px) */
#define RIGHT_SLACK 8		/* past the window by no more: not scrolled to */

/* ---------------------------------------------------------------- the order drawn in */

#define CTX_DEEP 32		/* stacking contexts in each other: deeper, each drawn whole */

typedef struct {
	const struct lay *y;	/* the boxes (n), and the page as one more (n: a context) */
	long *kid, *sib, *up;	/* each one's first box in it, the next beside it, the one it is in */
	long *list;		/* the boxes drawn after a context's own items (2n: room to sort) */
	struct pg_seg *seg;
	long nseg, cap, n;
	int fail;
} DO;

/* a box drawn after its context's own items (all but z-index below 0:
   those stay where they are, with all that is in them, as before) */
#define LIFTED(o, i) ((o)->y[i].z == LAY_AUTO || (o)->y[i].z >= 0)

static void do_emit(DO *o, long k0, long k1)
{
	if (k0 >= k1 || o->fail)
		return;
	if (o->nseg > 0 && o->seg[o->nseg - 1].k1 == k0) {
		o->seg[o->nseg - 1].k1 = k1;
		return;
	}
	if (o->nseg == o->cap) {
		long cap = o->cap ? o->cap * 2 : 16;
		struct pg_seg *n = realloc(o->seg, cap * sizeof *n);
		if (n == NULL) {
			o->fail = 1;
			return;
		}
		o->seg = n;
		o->cap = cap;
	}
	o->seg[o->nseg].k0 = k0;
	o->seg[o->nseg++].k1 = k1;
}

/* box m's own items: those of the boxes in it drawn later left out */
static void do_own(DO *o, long m)
{
	long k = o->y[m].k0, c;
	for (c = o->kid[m]; c >= 0; c = o->sib[c])
		if (LIFTED(o, c)) {
			do_emit(o, k, o->y[c].k0);
			k = o->y[c].k1;
		}
	do_emit(o, k, o->y[m].k1);
}

/* context m: its own items, then its positioned boxes (those in it, and
   in those with z-index auto, not those in another context): z-index
   auto or 0 in the document's order, then those above by z-index (of the
   same, in the document's order); a context's in turn */
static void do_context(DO *o, long m, long top, int depth)
{
	long c = o->kid[m], n = 0, i, j, pos = 0;
	do_own(o, m);
	while (c >= 0) {
		if (LIFTED(o, c)) {
			o->list[top + n++] = c;
			if (o->y[c].z == LAY_AUTO && o->kid[c] >= 0) {
				c = o->kid[c];
				continue;
			}
		}
		/* on to the next beside it, or beside the one it is in */
		while (c >= 0 && o->sib[c] < 0)
			c = o->up[c] == m ? -1 : o->up[c];
		if (c >= 0)
			c = o->sib[c];
	}
	/* those above 0 after the others, in their order (put aside past
	   the list, then back, sorted) */
	for (i = 0; i < n; i++)
		if (o->y[o->list[top + i]].z > 0)
			o->list[top + n + pos++] = o->list[top + i];
		else
			o->list[top + i - pos] = o->list[top + i];
	for (i = 1; i < pos; i++) {
		long v = o->list[top + n + i];
		for (j = i; j > 0 && o->y[o->list[top + n + j - 1]].z > o->y[v].z; j--)
			o->list[top + n + j] = o->list[top + n + j - 1];
		o->list[top + n + j] = v;
	}
	for (i = 0; i < pos; i++)
		o->list[top + n - pos + i] = o->list[top + n + i];
	for (i = 0; i < n; i++) {
		long x = o->list[top + i];
		if (o->y[x].z == LAY_AUTO)
			do_own(o, x);
		else if (depth < CTX_DEEP)
			do_context(o, x, top + n, depth + 1);
		else
			do_emit(o, o->y[x].k0, o->y[x].k1);
	}
}

/* the order the items are drawn in (CSS 2.1, Appendix E, as far as EWeb
   goes): positioned boxes over what isn't, by z-index (page.seg); NULL
   when that is the document's order, or there is no room for it (then
   they are drawn in it, as before) */
static void draw_order(L *l)
{
	page *p = l->p;
	long n = l->nlay, i, sp = 0, *st, *tail;
	struct lay *y;
	DO o;
	if (n == 0)
		return;
	memset(&o, 0, sizeof o);
	o.n = n;
	/* (one more: the page) */
	y = realloc(l->lay, (size_t) (n + 1) * sizeof *y);
	if (y == NULL)
		return;
	l->lay = y;
	l->laycap = n + 1;
	y[n].k0 = 0;
	y[n].k1 = p->nitems;
	y[n].z = 0;
	o.y = y;
	o.kid = malloc((size_t) (n + 1) * 5 * sizeof *o.kid);
	o.list = malloc((size_t) (2 * n + 1) * sizeof *o.list);
	if (o.kid == NULL || o.list == NULL)
		goto out;
	o.sib = o.kid + n + 1;
	o.up = o.sib + n + 1;
	st = o.up + n + 1;
	tail = st + n + 1;
	for (i = 0; i <= n; i++)
		o.kid[i] = o.sib[i] = tail[i] = -1;
	/* each in the one round it: they come in the document's order, one
	   in another after it; one not done (a page stopped) to the end */
	st[sp++] = n;
	for (i = 0; i < n; i++) {
		long k0 = y[i].k0, k1 = y[i].k1 < 0 || y[i].k1 > p->nitems ? p->nitems : y[i].k1;
		y[i].k1 = k1;
		if (k0 >= k1) {
			y[i].z = -1;	/* (no items: as if it weren't) */
			continue;
		}
		while (sp > 1 && k0 >= y[st[sp - 1]].k1)
			sp--;
		if (k1 > y[st[sp - 1]].k1)
			goto out;	/* (not one in another: never so; drawn in order) */
		o.up[i] = st[sp - 1];
		if (tail[o.up[i]] < 0)	/* (after the last in the one round it) */
			o.kid[o.up[i]] = i;
		else
			o.sib[tail[o.up[i]]] = i;
		tail[o.up[i]] = i;
		st[sp++] = i;
	}
	do_context(&o, n, 0, 0);
	if (!o.fail && (o.nseg > 1 || (o.nseg == 1 && (o.seg[0].k0 != 0 || o.seg[0].k1 != p->nitems)))) {
		long r = 0;
		for (i = 0; i < o.nseg; i++) {
			o.seg[i].r0 = r;
			r += o.seg[i].k1 - o.seg[i].k0;
		}
		if (r == p->nitems) {
			p->seg = o.seg;
			p->nseg = o.nseg;
			o.seg = NULL;
		}
	}
out:
	free(o.kid);
	free(o.list);
	free(o.seg);
}

long page_drawn(const page *p, long r)
{
	long a = 0, b;
	if (p->seg == NULL)
		return r;
	b = p->nseg - 1;
	while (a < b) {
		long m = (a + b + 1) / 2;
		if (p->seg[m].r0 <= r)
			a = m;
		else
			b = m - 1;
	}
	return p->seg[a].k0 + r - p->seg[a].r0;
}

/* the items drawn: range s of them (the order they are drawn in) */
static long nsegs(const page *p)
{
	return p->seg != NULL ? p->nseg : 1;
}

#define SEG_K0(p, s) ((p)->seg != NULL ? (p)->seg[s].k0 : 0)
#define SEG_K1(p, s) ((p)->seg != NULL ? (p)->seg[s].k1 : (p)->nitems)

/* the page as tall as what is drawn on it: what overflows a box of fixed
   height (the body's too) is scrolled to, as the page's own overflow
   (CSS 2.1, 11.1.1); what a box hides isn't */
static void page_overflow(page *p)
{
	long i;
	for (i = 0; i < p->nitems; i++) {
		const dl_item *d = &p->items[i];
		int32_t x0 = d->x, y0 = d->y, x1 = d->x + d->w, y1 = d->y + d->h;
		if (d->type == DL_CLIP || y1 <= p->height || d->h <= 0)
			continue;
		if (d->clip && !page_clip(p, d->clip, &x0, &y0, &x1, &y1))
			continue;
		if (y1 > p->height)
			p->height = y1;
	}
}

/* the items by strips of the page, so that drawing a part of it looks
   only at the items there; and how far right they go (page.right: wide,
   else the page's width), the canvas's picture (cbg) aside */
static void index_items(page *p, int wide, long cbg)
{
	CODE_PAD(wide < -30000, CP_LAYOUT_INDEX_ITEMS);
	long i, k, n = 0, bottom = p->height;
	int32_t right = p->width;
	p->wide = wide;
	for (i = 0; i < p->nitems; i++) {
		const dl_item *d = &p->items[i];
		int32_t x0, y0, x1, y1;
		if (d->type == DL_CLIP)
			continue;	/* (not drawn: in no strip) */
		if (d->y + d->h > bottom)
			bottom = d->y + d->h;
		if (d->x + d->w <= right || !wide || i == cbg || d->w <= 0)
			continue;
		/* (what a box hiding what overflows it hides: not shown) */
		x0 = d->x;
		y0 = d->y;
		x1 = d->x + d->w;
		y1 = d->y + d->h;
		if (d->clip && !page_clip(p, d->clip, &x0, &y0, &x1, &y1))
			continue;
		if (x1 > right)
			right = x1;
	}
	/* (no further than something put far off to the right; not for the
	   few pixels a width rounded up goes past the window) */
	p->right = right > RIGHT_MAX ? RIGHT_MAX : right <= p->width + RIGHT_SLACK ? p->width : right;
	if (cbg >= 0 && p->right > p->width) {
		/* the canvas's picture is placed in the window's width but
		   painted over the whole canvas (CSS Backgrounds 3, 2.11.2):
		   on to the page's right where its tiles go (forum.atari-home.de's
		   925 px, sideways; decided 22 Nov 2026) */
		dl_item *d = &p->items[cbg];
		if (d->flags == DLF_TILE && d->tile != NULL && d->x + d->w >= p->width) {
			int32_t x1 = d->tile->rx ? p->right : d->x + d->tile->dx + d->tile->w;
			if (x1 > p->right)
				x1 = p->right;
			if (x1 > d->x + d->w)
				d->w = x1 - d->x;
		}
	}
	p->nstrips = bottom / PAGE_STRIP + 1;
	p->strip = calloc((size_t) p->nstrips + 1, sizeof *p->strip);
	if (p->strip == NULL)
		return;
	/* how many in each strip, then where each strip's start */
	for (i = 0; i < p->nitems; i++) {
		const dl_item *d = &p->items[i];
		long s0 = d->y < 0 ? 0 : d->y / PAGE_STRIP, s1 = d->y + d->h <= 0 ? 0 : (d->y + d->h - 1) / PAGE_STRIP;
		if (d->type == DL_CLIP)
			continue;
		for (k = s0; k <= s1; k++)
			p->strip[k + 1]++;
		n += s1 - s0 + 1;
	}
	for (k = 0; k < p->nstrips; k++)
		p->strip[k + 1] += p->strip[k];
	p->sidx = malloc((size_t) (n ? n : 1) * sizeof *p->sidx);
	if (p->sidx == NULL) {
		free(p->strip);
		p->strip = NULL;
		return;
	}
	{
		long *at = malloc((size_t) p->nstrips * sizeof *at);
		if (at == NULL) {
			free(p->strip);
			free(p->sidx);
			p->strip = p->sidx = NULL;
			return;
		}
		long s, r = 0;
		memcpy(at, p->strip, (size_t) p->nstrips * sizeof *at);
		for (s = 0; s < nsegs(p); s++)
			for (i = SEG_K0(p, s); i < SEG_K1(p, s); i++, r++) {
				const dl_item *d = &p->items[i];
				long s0 = d->y < 0 ? 0 : d->y / PAGE_STRIP;
				long s1 = d->y + d->h <= 0 ? 0 : (d->y + d->h - 1) / PAGE_STRIP;
				if (d->type == DL_CLIP)
					continue;
				for (k = s0; k <= s1; k++)
					p->sidx[at[k]++] = r;
			}
		free(at);
	}
}

/* the root or the body hides what overflows it sideways (overflow-x
   hidden or clip): the window doesn't scroll that way */
static int hides_x(const dnode *n)
{
	int o;
	if (n == NULL || n->e.style == NULL)
		return 0;
	o = kw(n->e.style, EP_OVERFLOW_X);
	return o == KW_HIDDEN || o == KW_CLIP;
}

static unsigned long page_serial;

/* GEM's turn between the last steps of a long page's layout (the news
   page's, after its pictures came, were 110 ms of a stock Falcon in one:
   the guidelines' Speed, 31 Oct 2026); a stop is seen after it, the page
   kept */
static void end_turn(void)
{
	if (doc_poll != NULL)
		doc_poll(DOC_POLL_LAYOUT);
}

#ifndef EW_ST
static dl_item *dl_kept;	/* (layout_keep_list) */
static long dl_kept_cap;
#endif

page *layout_page(doc *d, const LAYOUT_OPT *o)
{
	L l;
	page *p = calloc(1, sizeof *p);
	struct arena *a = calloc(1, sizeof *a);
	box *root;
	dnode *html = d->html;
	int32_t mb, fb = AUTO;
	long cbg = -1;

	if (p == NULL || a == NULL) {
		free(p);
		free(a);
		return NULL;
	}
	memset(&l, 0, sizeof l);
	l.p = p;
	l.a = a;
	p->d = d;
	p->serial = ++page_serial;
	p->mem = a;
	p->opt = *o;
	p->width = o->width;
	p->bg = 0xffffff;
	p->cbg = -1;
	l.alpha = 255;
	l.last_base = AUTO;
	l.zoom = o->zoom > 0 ? o->zoom : 1024;
	l.text = o->text > 0 ? o->text : 1024;
	l.cbw = o->width;		/* the page: the containing block of what is absolute in nothing positioned */
	l.cbh = o->height > 0 ? o->height : AUTO;	/* (its first screen) */
	l.defh = AUTO;
	l.last_bg = -1;
	l.visual = strcmp(d->charset, "ISO-8859-8") == 0;
	if (html == NULL || html->e.style == NULL) {
		p->height = 0;
		return p;
	}
	/* the display list as big as the page will want, about an item an
	   element: grown later, the old list and the new are both there
	   while it is copied, a big page's highest use of memory (100 KB
	   on the stock 4 MB Falcon's 130 KB test page) */
	if ((long) d->elements > DL_FIRST) {
		p->cap = (long) d->elements + (long) d->elements / 8;
#ifndef EW_ST
		if (dl_kept != NULL) {
			p->items = dl_kept;
			p->cap = dl_kept_cap;
			dl_kept = NULL;
		} else
#endif
		if ((p->items = malloc((size_t) p->cap * sizeof *p->items)) == NULL)
			p->cap = 0;
#ifndef EW_ST
		/* and the blocks' places, fewer than the elements: grown by
		   doubling, a big page's were room for 4,096 for 2,400 (106 KB),
		   and both lists there while it was copied */
		p->blockcap = (long) d->elements;
		if ((p->blocks = malloc((size_t) p->blockcap * sizeof *p->blocks)) == NULL)
			p->blockcap = 0;
#endif
	}
#ifndef EW_ST
	layout_fit_list(0);	/* (one this page didn't take: given back) */
#endif
	/* the canvas: the root's background, else the body's; one less than
	   solid on white, as browsers show what is under a canvas (CSS
	   Backgrounds 3, The Canvas Background, leaves it to them) */
	{
		uint32_t hb = color(html->e.style, EP_BACKGROUND_COLOR);
		if ((hb >> 24) != 0 || EC_K(html->e.style, EP_BACKGROUND_IMAGE) == EK_PTR ||
		    EC_K(html->e.style, EP_BACKGROUND_IMAGE) == EK_IMAGE) {
			if ((hb >> 24) != 0) {
				p->bg = over(hb, 0xffffffff) & 0xffffff;
				p->bg_set = 1;
				l.bg_taken = html;	/* painted once, there */
			}
			l.canvas_bg = html;
		} else if (d->body != NULL && d->body->e.style != NULL) {
			uint32_t bb = color(d->body->e.style, EP_BACKGROUND_COLOR);
			if ((bb >> 24) != 0) {
				p->bg = over(bb, 0xffffffff) & 0xffffff;
				p->bg_set = 1;
				l.bg_taken = d->body;
			}
			l.canvas_bg = d->body;
		}
		/* its picture over the whole page, first */
		if (l.canvas_bg != NULL && kw(l.canvas_bg->e.style, EP_DISPLAY) != KW_NONE)
			cbg = bg_item(&l, l.canvas_bg->e.style, l.canvas_bg);
	}
	{
		/* a frameset in place of a body: its frames fill the window */
		dnode *fs;
		for (fs = html->first; fs != NULL; fs = fs->next)
			if (fs->type == DN_ELEMENT && (fs->tag == T_FRAMESET || fs->tag == T_BODY))
				break;
		if (fs != NULL && fs->tag == T_FRAMESET && o->frame != NULL) {
			p->frameset = 1;
			p->height = o->height > 0 ? o->height : o->width * 3 / 4;
			frameset_layout(&l, fs, 0, 0, o->width, p->height, dev(&l, 4 << 10), 0);
			goto laid;
		}
	}
	root = new_box(&l, BX_BLOCK, html, html->e.style, NULL);
	if (root != NULL) {
		if (kw(html->e.style, EP_DISPLAY) != KW_NONE) {
			pseudo(&l, root, html, html->e.style->before);
			build(&l, root, html);
		}
		fixup(&l, root);
		p->height = layout_block(&l, root, 0, 0, o->width, 0, &mb, &fb);
		page_overflow(p);
		if (l.nbots > 0)
			bottom_place(&l, 0, o->height > 0 ? o->height : p->height);	/* (the first screen) */
		bg_place(&l, cbg, l.canvas_bg != NULL ? l.canvas_bg->e.style : NULL, 0, 0, o->width,
			 p->height, 0, 0, 0, 0, NULL);
		p->cbg = cbg;
	}
laid:
	if (!l.fail)
		draw_order(&l);
	end_turn();
	free(l.it);
	free(l.mc);
	free(l.ibx);
	free(l.later);
	free(l.bots);
	free(l.fl);
	free(l.lay);
	/* the boxes: nothing on the page points at them (a big page's
	   278 KB of 3,753 on the stock 4 MB Falcon's test page) */
	afree(&l.ba);
	if (l.fail) {
		end_turn();	/* (what was freed, a turn of its own) */
		page_free(p);
		return NULL;
	}
	end_turn();
	if (p->cap > p->nitems + 64) {
		/* (the room left over given back: kept as long as the page is) */
		dl_item *n = realloc(p->items, (size_t) (p->nitems > 0 ? p->nitems : 1) * sizeof *n);
		if (n != NULL) {
			p->items = n;
			p->cap = p->nitems;
		}
	}
#ifndef EW_ST
	if (p->blockcap > p->nblocks + 64) {
		struct pg_block *n = realloc(p->blocks, (size_t) (p->nblocks > 0 ? p->nblocks : 1) * sizeof *n);
		if (n != NULL) {
			p->blocks = n;
			p->blockcap = p->nblocks;
		}
	}
#endif
	end_turn();
	scrollers_place(p);
	index_items(p, !hides_x(html) && !hides_x(d->body), cbg);
	end_turn();
	if (o->was != NULL && o->was->d == d) {
		/* the boxes scrolled on the page before: as far again */
		int i, j;
		for (i = 0; i < o->was->nscr; i++) {
			const struct pg_scroll *w = &o->was->scr[i];
			int32_t x, y, ww, hh;
			if ((w->sx == 0 && w->sy == 0) || w->n == NULL)
				continue;	/* (a ::before's or ::after's: no element to know it by) */
			for (j = 0; j < p->nscr; j++)
				if (p->scr[j].n == w->n) {
					page_scroll(p, j, w->sx, w->sy, &x, &y, &ww, &hh);
					break;
				}
		}
	}
	p->opt.was = NULL;
	return p;
}

void page_free(page *p)
{
	if (p == NULL)
		return;
	free(p->items);
	free(p->clips);
	free(p->scr);
	free(p->links);
	free(p->ctls);
#ifndef EW_ST
	free(p->blocks);
#endif
	free(p->strip);
	free(p->sidx);
	free(p->seg);
	free(p->lfr);
	while (p->nkids > 0)
		page_free(p->kids[--p->nkids]);
	free(p->kids);
	if (p->mem != NULL) {
		afree(p->mem);
		free(p->mem);
	}
	free(p);
}

#ifndef EW_ST
/* a is n or one of its ancestors */
static int holds(const dnode *a, const dnode *n)
{
	for (; n != NULL; n = n->parent)
		if (n == a)
			return 1;
	return 0;
}

dnode *page_node_at(const page *p, int32_t x, int32_t y)
{
	long i, s, best = -1;
	for (s = nsegs(p) - 1; s >= 0; s--)
		for (i = SEG_K1(p, s) - 1; i >= SEG_K0(p, s); i--) {
			const dl_item *d = &p->items[i];
			if (d->node != NULL && !(d->flags & DLF_NOHIT) && x >= d->x && x < d->x + d->w &&
			    y >= d->y && y < d->y + d->h && in_clips(p, d, x, y))
				return d->node;
		}
	/* the innermost block there: the smallest of those holding it; of
	   the same size a child rather than its parent (a closed details
	   as big as its summary: the summary), else the last laid out (a
	   block's rectangle is put when its children are done); not one a
	   click goes through (pointer-events: none) */
	for (i = 0; i < p->nblocks; i++) {
		const struct pg_block *b = &p->blocks[i];
		int64_t a, ba;
		if (b->n->e.style != NULL && no_hit(b->n->e.style))
			continue;
		if (x < b->x || x >= b->x + b->w || y < b->y || y >= b->y + b->h)
			continue;
		if (b->clip != 0) {
			/* (where a box that hides what overflows it shows it) */
			int32_t x0 = x, y0 = y, x1 = x + 1, y1 = y + 1;
			if (!page_clip(p, b->clip, &x0, &y0, &x1, &y1))
				continue;
		}
		a = (int64_t) b->w * b->h;
		ba = best >= 0 ? (int64_t) p->blocks[best].w * p->blocks[best].h : 0;
		if (best < 0 || a < ba || (a == ba && !holds(b->n, p->blocks[best].n)))
			best = i;
	}
	return best >= 0 ? p->blocks[best].n : NULL;
}

int page_node_rect(const page *p, const dnode *n, int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
	long i;
	int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	int found = 0;
	for (i = 0; i < p->nblocks; i++)
		if (p->blocks[i].n == n) {
			*x = p->blocks[i].x;
			*y = p->blocks[i].y;
			*w = p->blocks[i].w;
			*h = p->blocks[i].h;
			return 1;
		}
	for (i = 0; i < p->nitems; i++) {
		const dl_item *d = &p->items[i];
		const dnode *k;
		for (k = d->node; k != NULL && k != n; k = k->parent)
			;
		if (k == NULL || d->node == NULL)
			continue;
		if (!found || d->x < x0)
			x0 = d->x;
		if (!found || d->y < y0)
			y0 = d->y;
		if (!found || d->x + d->w > x1)
			x1 = d->x + d->w;
		if (!found || d->y + d->h > y1)
			y1 = d->y + d->h;
		found = 1;
	}
	*x = x0;
	*y = y0;
	*w = x1 - x0;
	*h = y1 - y0;
	return found;
}
#endif

#ifndef EW_ST
/* how far a node's content reaches from its box's top left (scrollWidth,
   scrollHeight): its box, or its descendants' boxes and items where they
   go further (hidden by an overflow of its, or by a max-height) */
int page_node_extent(const page *p, const dnode *n, int32_t *w, int32_t *h)
{
	int32_t x, y, bw, bh, x1, y1;
	long i;
	if (!page_node_rect(p, n, &x, &y, &bw, &bh))
		return 0;
	x1 = x + bw;
	y1 = y + bh;
	for (i = 0; i < p->nblocks; i++) {
		const struct pg_block *b = &p->blocks[i];
		const dnode *k;
		if (b->n == n) {
			/* as tall as its content made it, before its height or
			   max-height (an accordion's panel of max-height 0) */
			if (b->y + b->sh > y1)
				y1 = b->y + b->sh;
			continue;
		}
		for (k = b->n; k != NULL && k != n; k = k->parent)
			;
		if (k == NULL)
			continue;
		if (b->x + b->w > x1)
			x1 = b->x + b->w;
		if (b->y + b->h > y1)
			y1 = b->y + b->h;
	}
	for (i = 0; i < p->nitems; i++) {
		const dl_item *d = &p->items[i];
		const dnode *k;
		if (d->node == NULL)
			continue;
		for (k = d->node; k != NULL && k != n; k = k->parent)
			;
		if (k == NULL)
			continue;
		if (d->x + d->w > x1)
			x1 = d->x + d->w;
		if (d->y + d->h > y1)
			y1 = d->y + d->h;
	}
	*w = x1 - x;
	*h = y1 - y;
	return 1;
}
#endif

const char *page_link_download(const page *p, int link)
{
	const char *s = p->links[link];
	s += strlen(s) + 1;
	return *s ? s + 1 : NULL;
}

const char *page_link_target(const page *p, int link)
{
	const char *s = p->links[link];
	s += strlen(s) + 2;
	return s + strlen(s) + 1;
}

int page_link_frame(const page *p, int link)
{
	return p->lfr != NULL && link >= 0 && link < p->nlinks ? p->lfr[link] : 0;
}

/* (the whole of a link as add_link keeps it: its href, download and target) */
static size_t link_size(const char *s)
{
	size_t n = strlen(s) + 2;
	n += strlen(s + n) + 1;
	return n + strlen(s + n) + 1;
}

int page_set_link(page *p, int link, const char *href)
{
	const char *o = p->links[link], *rest = o + strlen(o) + 1;
	size_t hn = strlen(href), rn = link_size(o) - (size_t) (rest - o);
	char *s = amalloc(p->mem, hn + 1 + rn);
	if (s == NULL)
		return 0;
	memcpy(s, href, hn + 1);
	memcpy(s + hn + 1, rest, rn);
	p->links[link] = s;
	return 1;
}

/* (the last item drawn there first; not one a click goes through) */
int page_link_at(const page *p, int32_t x, int32_t y)
{
	long i, s;
	for (s = nsegs(p) - 1; s >= 0; s--)
		for (i = SEG_K1(p, s) - 1; i >= SEG_K0(p, s); i--) {
			const dl_item *d = &p->items[i];
			if (d->link && !(d->flags & DLF_NOHIT) && x >= d->x && x < d->x + d->w && y >= d->y &&
			    y < d->y + d->h && in_clips(p, d, x, y))
				return d->link - 1;
		}
	return -1;
}

fctl *page_ctl_at(const page *p, int32_t x, int32_t y, const dl_item **it)
{
	long i, s;
	NEVER_PAD(x < -2000000000L, PAD_CTL_AT);
	for (s = nsegs(p) - 1; s >= 0; s--)
		for (i = SEG_K1(p, s) - 1; i >= SEG_K0(p, s); i--) {
			const dl_item *d = &p->items[i];
#ifndef EW_ST
			if (d->type == DL_FILL && (d->flags & DLF_AREA) && x >= d->x && x < d->x + d->w && y >= d->y &&
			    y < d->y + d->h && in_clips(p, d, x, y))
				return NULL;	/* (an image map's area over a picture button: its link's) */
#endif
			if (d->ctl && !(d->flags & DLF_NOHIT) && x >= d->x && x < d->x + d->w && y >= d->y &&
			    y < d->y + d->h && in_clips(p, d, x, y)) {
				if (it != NULL)
					*it = d;
				return p->ctls[d->ctl - 1];
			}
		}
	return NULL;
}

/* (the smallest there: an inner details' summary in an outer one's,
   whose item comes after it, as a box's comes after its children's; of
   the same size the last laid out) */
dnode *page_summary_at(const page *p, int32_t x, int32_t y)
{
	long i, s, best = -1;
	for (s = nsegs(p) - 1; s >= 0; s--)
		for (i = SEG_K1(p, s) - 1; i >= SEG_K0(p, s); i--) {
			const dl_item *d = &p->items[i];
			if (d->type == DL_SUM && x >= d->x && x < d->x + d->w && y >= d->y && y < d->y + d->h &&
			    in_clips(p, d, x, y) &&
			    (best < 0 || (int64_t) d->w * d->h < (int64_t) p->items[best].w * p->items[best].h))
				best = i;
		}
	return best >= 0 ? p->items[best].det : NULL;
}

const dl_item *page_ctl_item(const page *p, const fctl *c)
{
	long i;
	int k;
	for (k = 0; k < p->nctls; k++)
		if (p->ctls[k] == c)
			break;
	if (k == p->nctls)
		return NULL;
	/* the control's own item, not a label's text */
	for (i = 0; i < p->nitems; i++)
		if (p->items[i].ctl == k + 1 && (p->items[i].type == DL_CTL || p->items[i].type == DL_IMAGE))
			return &p->items[i];
	return NULL;
}

/* in document order, without recursion: the first element of that id
   (or an a of that name) that is laid out, or that a closed details folds
   away (its y then from an earlier layout, or none) */
static dnode *anchor_in(dnode *top, const char *id)
{
	dnode *n = top;
	for (;;) {
		if (n->type == DN_ELEMENT) {
			const char *v = dn_attr(n, "id");
			if (((v != NULL && strcmp(v, id) == 0) ||
			     (n->tag == T_A && (v = dn_attr(n, "name")) != NULL && strcmp(v, id) == 0)) &&
			    (n->y >= 0 || dn_folded(n)))
				return n;
		}
		if (n->first != NULL) {
			n = n->first;
			continue;
		}
		while (n != top && n->next == NULL)
			n = n->parent;
		if (n == top)
			return NULL;
		n = n->next;
	}
}

dnode *page_anchor_node(const page *p, const char *id)
{
	if (p->d == NULL || p->d->root == NULL || id == NULL || *id == 0)
		return NULL;
	return anchor_in(p->d->root, id);
}

/* how far the boxes that scroll that n is in are scrolled down, together */
static int32_t scrolled_y(const page *p, const dnode *n)
{
	const dnode *a;
	int32_t s = 0;
	int i;
	for (a = n->parent; a != NULL && p->nscr > 0; a = a->parent)
		for (i = 0; i < p->nscr; i++)
			if (p->scr[i].n == a)
				s += p->scr[i].sy;
	return s;
}

int32_t page_anchor(page *p, const char *id)
{
	const dnode *n = page_anchor_node(p, id);
	if (n == NULL || dn_folded(n))
		return -1;
	/* (n->y is where it was laid out: the boxes that scroll that it is in
	   scrolled to it first, and it is above by how far they are) */
	if (p->nscr > 0)
		page_reveal(p, n, n->y - scrolled_y(p, n), 1, 1);
	return n->y - scrolled_y(p, n);
}

#ifndef EW_ST
/* a display list as big as the page's that went for a big one, taken at
   once in its place: a reload of the stock 4 MB Falcon's 130 KB test page under NVDI
   wanted 135 KB in one block, and with the old one's freed the parse's
   pieces had cut into it, and it was "EWeb can't show this page" with 173
   KB free in the heap but none of it in one block (21 Nov 2026) */
void layout_keep_list(long cap)
{
	layout_fit_list(0);
	if (cap > DL_FIRST && (dl_kept = malloc((size_t) cap * sizeof *dl_kept)) != NULL)
		dl_kept_cap = cap;
}

void layout_fit_list(long elements)
{
	long cap = elements + elements / 8;
	dl_item *n;
	NEVER_PAD(elements < -100000, PAD_FIT_LIST);
	if (dl_kept == NULL)
		return;
	if (elements > DL_FIRST) {
		/* (cut to it in place, or grown; else as it is, which held as
		   many items as the page before had: a page loaded again needs
		   no more, and it grows as a list does where it must) */
		if ((n = realloc(dl_kept, (size_t) cap * sizeof *dl_kept)) != NULL) {
			dl_kept = n;
			dl_kept_cap = cap;
		}
		return;
	}
	free(dl_kept);
	dl_kept = NULL;
	dl_kept_cap = 0;
}
#endif
