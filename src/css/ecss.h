/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* EWeb's CSS engine: stylesheets in, a computed style for every element
 * out, written for a 68030 (see docs/CSS.md).
 *
 * The host gives the engine its document as ec_node elements, whose names,
 * ids, classes and attribute names are atoms from ec_intern(). Matching
 * reads them directly: there are no callbacks. Numbers are 22.10 fixed
 * point (ec_fx), lengths are in CSS pixels. */
#ifndef ECSS_H
#define ECSS_H

#include <stddef.h>
#include <stdint.h>

#include "ec_tables.h"

typedef int32_t ec_fx;			/* 22.10 fixed point */
#define EC_FX(n)	((ec_fx) ((n) * 1024))

/* the properties: EP_COLOR... (inherited ones first), EC_NPROP of them */
#define EC_P_(id, name, parser, flags, kind, val) EP_##id,
enum ec_prop { EC_PROPS_INHERITED(EC_P_) EC_PROPS_OTHER(EC_P_) EC_NPROP };
#define EC_PI_(id, name, parser, flags, kind, val) EC_I_##id,
enum { EC_PROPS_INHERITED(EC_PI_) EC_NINHERITED };
#undef EC_PI_

/* the keywords: KW_AUTO... (0 is none) */
#define EC_K_(id, text) KW_##id,
enum ec_keyword { KW_NONE_ = 0, EC_KEYWORDS(EC_K_) EC_NKW };
#undef EC_K_

/* what a computed value is: k[] of a style */
enum ec_kind {
	EK_KW,		/* v.i: a keyword */
	EK_PX,		/* v.i: a length in px, ec_fx */
	EK_PCT,		/* v.i: a percentage, ec_fx (50% is EC_FX(50)) */
	EK_NUM,		/* v.i: a number, ec_fx */
	EK_INT,		/* v.i: an integer (font-weight, z-index, order; text-decoration-line bits) */
	EK_COLOR,	/* v.i: 0xAARRGGBB */
	EK_CURCOLOR,	/* currentcolor: the element's color */
	EK_PTR,		/* v.p: ec_family, ec_str (a URL), ec_content */
	EK_CALC,	/* v.p: ec_calc, lengths that need a percentage's base */
	/* specified values only, gone once computed */
	EK_EM, EK_EX, EK_CH, EK_REM, EK_VW, EK_VH, EK_VMIN, EK_VMAX,
	EK_CALCX,	/* v.p: a calc() not yet computed */
	EK_VAR,		/* v.p: a value waiting for var() */
	EK_IMAGE	/* v.p: a gradient (ec_grad), an image without a URL */
};

/* text-decoration-line's bits */
#define EC_DECO_UNDERLINE	1
#define EC_DECO_OVERLINE	2
#define EC_DECO_LINE_THROUGH	4
#define EC_DECO_BLINK		8

typedef union ec_v {
	int32_t i;
	const void *p;
} ec_v;

typedef struct ec_str {
	uint32_t len;
	char s[];			/* NUL-terminated */
} ec_str;

typedef struct ec_family {
	uint16_t n;			/* names before the generic one */
	uint16_t generic;		/* KW_SERIF..., or 0 */
	const ec_str *name[];
} ec_family;

/* a length that needs its percentage's base: px + pct% for each operand,
 * then min, max or clamp of them (op) */
enum { EC_CALC_SUM, EC_CALC_MIN, EC_CALC_MAX, EC_CALC_CLAMP };
typedef struct ec_calc {
	uint8_t op, n;
	struct { ec_fx px, pct; } a[];
} ec_calc;

enum { EC_CONTENT_STRING, EC_CONTENT_ATTR, EC_CONTENT_COUNTER, EC_CONTENT_QUOTE, EC_CONTENT_URL };
typedef struct ec_content {
	uint16_t n;
	struct { uint16_t type, kw; const ec_str *s; } item[];
} ec_content;

/* a grid's track sizes (CSS Grid 7.2): grid-template-columns and -rows,
 * grid-auto-columns and -rows. A size is a length (EC_TR_LEN: px once
 * computed; until then rel is the unit, EK_EM...), a percentage, fr, auto,
 * min-content or max-content; a track is minmax(mn, mx) (a plain size: the
 * same twice; fit-content(L): EC_TR_FIT with L in both). An auto repeat
 * (repeat(auto-fill or auto-fit, ...)) is the tracks from rep_at, rep_n
 * of them, rep its keyword */
enum { EC_TR_LEN, EC_TR_PCT, EC_TR_FR, EC_TR_AUTO, EC_TR_MIN, EC_TR_MAX, EC_TR_FIT };
typedef struct ec_tsize {
	uint8_t k, rel;
	ec_fx v;
} ec_tsize;
typedef struct ec_lname {
	uint16_t at;			/* the line: 0 before the first track */
	const ec_str *s;
} ec_lname;
typedef struct ec_tracks {
	uint16_t n, rep_at, rep_n;
	uint8_t rep, rel;		/* rel: some length not yet in px */
	uint16_t nnames;		/* the lines' names ([a b]), in line order: those in a
					   repeat(N, ...) for each copy, none in an auto repeat's */
	const ec_lname *names;
	struct { ec_tsize mn, mx; } t[];
} ec_tracks;

/* a gradient (CSS Images 3 and 4): background-image's EK_IMAGE. Lengths
 * are px + pct% (ec_glen); a conic gradient's angles are percentages of
 * a turn. Stops are in the order written, a double position two stops,
 * those with no position fixed up when drawn (CSS Images 3, 3.4.3) */
enum { EC_GRAD_LINEAR, EC_GRAD_RADIAL, EC_GRAD_CONIC };
/* linear: to <side-or-corner>, these bits (0: the angle) */
#define EC_TO_TOP	1
#define EC_TO_RIGHT	2
#define EC_TO_BOTTOM	4
#define EC_TO_LEFT	8
/* radial: the ending shape's size (0: its radii given) */
enum { EC_EXT_LENGTH, EC_EXT_CLOSEST_SIDE, EC_EXT_CLOSEST_CORNER, EC_EXT_FARTHEST_SIDE,
       EC_EXT_FARTHEST_CORNER };
/* a stop's flags */
#define EC_GS_AT	1	/* it has a position */
#define EC_GS_HINT	2	/* a colour hint: a position only, where the stops on
				   either side are mixed half and half */
#define EC_GS_CUR	4	/* currentcolor (until the layout makes it the colour) */
typedef struct ec_glen {
	ec_fx px, pct;
} ec_glen;
typedef struct ec_gstop {
	uint32_t argb;			/* 0xAARRGGBB */
	uint8_t flags;			/* EC_GS_* */
	ec_glen at;
} ec_gstop;
/* a length not yet in px: v of a unit (CU_EM...) added to length at
   (stops 0..n-1, then the centre's x and y, then the radii) */
typedef struct ec_grel {
	uint8_t at, unit;
	ec_fx v;
} ec_grel;
#define EC_GL_X(g)	((g)->n)
#define EC_GL_Y(g)	((g)->n + 1)
#define EC_GL_RX(g)	((g)->n + 2)
#define EC_GL_RY(g)	((g)->n + 3)
typedef struct ec_grad {
	uint8_t type;			/* EC_GRAD_* */
	uint8_t repeat;			/* repeating-* */
	uint8_t to;			/* linear: EC_TO_* bits, 0: angle */
	uint8_t circle;			/* radial: a circle, not an ellipse */
	uint8_t extent;			/* radial: EC_EXT_* */
	uint8_t nrel;			/* rel's lengths, computed with the style */
	uint8_t approx;			/* valid, but its stops can't be placed (a min() of
					   px and %, more stops than EWeb keeps): drawn as
					   its stops' average, its positions and hints not
					   kept */
	uint8_t n;			/* stops and hints (64 at most) */
	ec_fx angle;			/* linear: its direction; conic: from; degrees */
	ec_glen x, y;			/* radial, conic: the centre */
	ec_glen rx, ry;			/* radial, EC_EXT_LENGTH: the radii (a circle: rx) */
	const ec_grel *rel;
	ec_gstop s[];
} ec_grad;

/* grid-template-areas: rows x cols names (NULL for a cell of "."), by rows */
typedef struct ec_areas {
	uint16_t rows, cols;
	const ec_str *name[];
} ec_areas;

/* grid-row-start and the like: auto (EK_KW); EK_INT a line (negative:
   from the end), or EC_GRID_SPAN + n a span of n; EK_PTR an area's name
   (ec_str). grid-auto-flow: EK_INT, these bits */
#define EC_GRID_SPAN	0x10000
#define EC_FLOW_COLUMN	1
#define EC_FLOW_DENSE	2

/* A computed style. The cascade makes every property's value (ec_full);
 * what is kept is in six groups, each shared by the styles that have the
 * same values in it (the inherited properties, the box, the borders, the
 * background, the rest of CSS 2's and the flex and grid ones): the news
 * page's 186 styles of 538 bytes had 89, 88, 5, 21, 14 and 50 different
 * groups. The ST edition, frozen, keeps the whole style (EC_FLAT). Read
 * one through EC_V and EC_K. */
#ifdef EW_ST
#define EC_FLAT 1
#endif

#define EC_NGROUPS 6
/* the group of property p, its first property, and its number of them */
#define EC_GROUP(p) ((p) >= EP_FLEX_DIRECTION ? 5 : (p) >= EP_OVERFLOW_X ? 4 : \
		     (p) >= EP_BACKGROUND_COLOR ? 3 : (p) >= EP_BORDER_TOP_WIDTH ? 2 : (p) >= EP_DISPLAY ? 1 : 0)
#define EC_GBASE(p) ((p) >= EP_FLEX_DIRECTION ? EP_FLEX_DIRECTION : (p) >= EP_OVERFLOW_X ? EP_OVERFLOW_X : \
		     (p) >= EP_BACKGROUND_COLOR ? EP_BACKGROUND_COLOR : (p) >= EP_BORDER_TOP_WIDTH ? \
		     EP_BORDER_TOP_WIDTH : (p) >= EP_DISPLAY ? EP_DISPLAY : 0)
#define EC_GEND(p) ((p) >= EP_FLEX_DIRECTION ? EC_NPROP : (p) >= EP_OVERFLOW_X ? EP_FLEX_DIRECTION : \
		    (p) >= EP_BACKGROUND_COLOR ? EP_OVERFLOW_X : (p) >= EP_BORDER_TOP_WIDTH ? \
		    EP_BACKGROUND_COLOR : (p) >= EP_DISPLAY ? EP_BORDER_TOP_WIDTH : EP_DISPLAY)

#ifdef EC_FLAT
typedef struct ec_style {
	ec_v v[EC_NPROP];
	uint8_t k[EC_NPROP];
	const struct ec_custom *custom;		/* custom properties (--name) */
	const struct ec_style *before, *after;	/* ::before and ::after, if any rule made them */
} ec_style;
typedef ec_style ec_full;
#define EC_V(s, p) ((s)->v[p])
#define EC_K(s, p) ((s)->k[p])
#else
typedef struct ec_full {
	ec_v v[EC_NPROP];
	uint8_t k[EC_NPROP];
	const struct ec_custom *custom;		/* custom properties (--name) */
	const struct ec_style *before, *after;	/* ::before and ::after, if any rule made them */
} ec_full;
typedef struct ec_style {
	const ec_v *g[EC_NGROUPS];		/* each group: its values, then their kinds */
	const struct ec_custom *custom;
	const struct ec_style *before, *after;
} ec_style;
/* a computed value of style s, property p (EP_*), and its kind (EK_*):
   for a constant p, a load from the group's place (GCC folds the rest) */
/* (for a p not known when compiled: each property's group, its value's
   place in it, and its kind's byte; three loads, not the comparisons) */
#define EC_PG_(id, name, parser, flags, kind, val) EC_GROUP(EP_##id),
#define EC_PO_(id, name, parser, flags, kind, val) EP_##id - EC_GBASE(EP_##id),
#define EC_PK_(id, name, parser, flags, kind, val) \
	(EC_GEND(EP_##id) - EC_GBASE(EP_##id)) * sizeof(ec_v) + EP_##id - EC_GBASE(EP_##id),
static const uint8_t ec_pgroup[EC_NPROP] = { EC_PROPS_INHERITED(EC_PG_) EC_PROPS_OTHER(EC_PG_) };
static const uint8_t ec_pvat[EC_NPROP] = { EC_PROPS_INHERITED(EC_PO_) EC_PROPS_OTHER(EC_PO_) };
static const uint16_t ec_pkat[EC_NPROP] = { EC_PROPS_INHERITED(EC_PK_) EC_PROPS_OTHER(EC_PK_) };
#undef EC_PG_
#undef EC_PO_
#undef EC_PK_
static inline const ec_v *ec_vp(const ec_style *s, int p)
{
	if (__builtin_constant_p(p))
		return &s->g[EC_GROUP(p)][p - EC_GBASE(p)];
	return &s->g[ec_pgroup[p]][ec_pvat[p]];
}
static inline uint8_t ec_kp(const ec_style *s, int p)
{
	if (__builtin_constant_p(p))
		return ((const uint8_t *) (s->g[EC_GROUP(p)] + (EC_GEND(p) - EC_GBASE(p))))[p - EC_GBASE(p)];
	return ((const uint8_t *) s->g[ec_pgroup[p]])[ec_pkat[p]];
}
#define EC_V(s, p) (*ec_vp((s), (p)))
#define EC_K(s, p) (ec_kp((s), (p)))
#endif

/* p's value and (in *k) its kind together: its group found once (for the
   layout's helpers that read both of a p not known when compiled) */
static inline const ec_v *ec_vk(const ec_style *s, int p, uint8_t *k)
{
#ifdef EC_FLAT
	*k = s->k[p];
	return &s->v[p];
#else
	const ec_v *g;
	if (__builtin_constant_p(p)) {
		g = s->g[EC_GROUP(p)];
		*k = ((const uint8_t *) (g + (EC_GEND(p) - EC_GBASE(p))))[p - EC_GBASE(p)];
		return g + (p - EC_GBASE(p));
	}
	g = s->g[ec_pgroup[p]];
	*k = ((const uint8_t *) g)[ec_pkat[p]];
	return g + ec_pvat[p];
#endif
}

/* ------------------------------------------------------------ the document */

typedef struct ec_atom ec_atom;

typedef struct ec_attr {
	const ec_atom *name;		/* lower case */
	const char *val;
	uint32_t len;
} ec_attr;

typedef struct ec_node {
	struct ec_node *parent, *prev, *next, *first;	/* elements only */
	const ec_atom *name;		/* lower case */
	const ec_atom *id;		/* or NULL */
	const ec_atom *const *cls;	/* the class attribute, split */
	const ec_attr *attr;
	uint16_t ncls, nattr;
	uint16_t index, nsib;		/* place among its element siblings from 1; their number */
	uint16_t flags;			/* EC_NODE_* */
	const ec_style *style;		/* ec_select()'s result */
	/* presentational hints: declarations made from the element's HTML
	   attributes (width, bgcolor, align...), or NULL. They cascade as
	   author rules of specificity zero before every author sheet. */
	const char *hint;
	uint32_t nhint;
} ec_node;

#define EC_NODE_LINK	1		/* an a or area with an href */
#define EC_NODE_EMPTY	2		/* no element children and no text */
#define EC_NODE_VISITED	4		/* a link (EC_NODE_LINK) whose address has been visited */
#define EC_NODE_HOVER	8		/* :hover's: the element clicked last and those it is in (EWeb's
					   hover, by a click: ec_hover_reveal) */
#define EC_NODE_UNDEFINED 16		/* a custom element no script has defined: not :defined (the
					   HTML Standard's 4.16.3; a page hides them till its scripts
					   make them, office.com's header) */

/* ------------------------------------------------------------ the engine */

typedef struct ec_ctx ec_ctx;

typedef struct ec_media {
	int32_t width, height;		/* the viewport, px */
	int32_t font_size;		/* the default font size, px */
} ec_media;

enum { EC_ORIGIN_UA, EC_ORIGIN_USER, EC_ORIGIN_AUTHOR };

#define EC_OPT_NO_VAR	1	/* var() makes a declaration invalid, as in LibCSS (for tests) */
/* For tests (tests/css/csscmp.c): each leaves out one thing LibCSS lacks,
 * so that a difference between the two engines can be put down to it. */
#define EC_COMPAT_CALC		0x0002	/* calc(), min(), max(), clamp() */
#define EC_COMPAT_GAP		0x0004	/* gap, grid-gap, row-gap */
#define EC_COMPAT_START		0x0008	/* text-align: start, end, match-parent, HTML's -webkit-*; -webkit-baseline-middle */
#define EC_COMPAT_SELECTORS	0x0010	/* Selectors 4, and pseudo-classes nsbench's LibCSS handler says no to */
#define EC_COMPAT_MEDIA		0x0020	/* media features but width, height and prefers-color-scheme */
#define EC_COMPAT_ATRULES	0x0040	/* @supports and @layer */
#define EC_COMPAT_COLOR		0x0080	/* CSS Color 4's syntax: spaces and / in rgb() and hsl() */
#define EC_COMPAT_INSET		0x0100	/* inset */
#define EC_COMPAT_KEYWORDS	0x0200	/* revert, flow-root, contents, unknown list styles */
#define EC_COMPAT_GRADIENT	0x0400	/* gradients as images */
#define EC_COMPAT_DECO		0x0800	/* text-decoration with a style or colour */
#define EC_COMPAT_NOINLINE	0x1000	/* style attributes left out */
#define EC_COMPAT_LAYERS	0x2000	/* background-image of more than one layer */

typedef struct ec_stats {
	uint32_t sheets, rules, selectors, dropped;	/* dropped: invalid or never matching */
	uint32_t pruned;	/* selectors for a name the document doesn't have (ec_prune) */
	uint32_t blocks, blocks_parsed, decls;
	uint32_t elements, shared, cached, candidates, rejected, matched;
} ec_stats;

ec_ctx *ec_create(const ec_media *media, unsigned opts);
void ec_destroy(ec_ctx *c);

/* A base context: sheets that every document has (the UA sheet), parsed
 * once. ec_share() freezes c as one: no sheet may be added to it after,
 * and it must outlive the contexts made on it. ec_create_on() makes a
 * context that has base's rules and atoms as if its sheets had been
 * added to it first (its own sheets cascade after them, as they would). */
void ec_share(ec_ctx *c);
ec_ctx *ec_create_on(const ec_media *media, unsigned opts, const ec_ctx *base);

/* an atom: the same pointer for the same bytes, until ec_destroy() */
const ec_atom *ec_intern(ec_ctx *c, const char *s, size_t len);

/* A document's name: interned as ec_intern does, and marked as the
 * document's (its elements' tags, classes and ids, their attributes'
 * names). With ec_prune(c, 1), an author sheet added to c leaves out a
 * selector whose subject needs an id, a class or a tag that no name
 * marked so is: it can't match an element of the document (a rule is
 * looked up by those names, and they are matched as atoms). For a
 * document that is whole and stays so (no scripts): a big site's sheet
 * is mostly rules for its other pages (ynet.co.il's 3.36 MB, 10,500
 * rules: 6.1 MB kept, of which a third could match). */
const ec_atom *ec_intern_used(ec_ctx *c, const char *s, size_t len);
void ec_prune(ec_ctx *c, int on);

const char *ec_atom_text(const ec_atom *a, size_t *len);
/* a CSS colour written out (#f80, rgb(), a name, transparent): 1 and it
   in *argb (0xAARRGGBB), or *cur set for currentcolor; 0 if it isn't one
   (SVG's fill and stroke, src/svg) */
int ec_color_text(const char *s, size_t len, uint32_t *argb, int *cur);

/* Adds a stylesheet (what of its text a rule keeps is copied: css may go
 * after). Sheets cascade in the order
 * they are added, within their origin. Returns 0, or -1 if out of memory. */
int ec_sheet(ec_ctx *c, const char *css, size_t len, int origin);
/* A sheet read as it comes (a big one unpacked a piece at a time: no
 * copy of the whole of it): begin, then each piece fed as it comes, then
 * end, which reads what is left and frees the stream. The rules are those
 * ec_sheet_at would add; what isn't read yet is the rule a piece ended
 * in (an @media with what is in it), and the piece. base: as
 * ec_sheet_at's. feed and end: 0, or -1 when out of memory. */
typedef struct ec_stream ec_stream;
ec_stream *ec_sheet_begin(ec_ctx *c, int origin, const char *base);
int ec_sheet_feed(ec_stream *s, const char *css, size_t len);
int ec_sheet_end(ec_stream *s);

/* A sheet from an address of its own (a <link>'s): its url()s are made
 * absolute against base by the resolver given (1 if it could; the url
 * as it is if not, or with no resolver). */
void ec_set_resolver(ec_ctx *c, int (*resolve)(const char *base, const char *rel, char *out, int size));
int ec_sheet_at(ec_ctx *c, const char *css, size_t len, int origin, const char *base);

/* @import (CSS Cascade 4, 2): the sheet an @import at the top of a sheet
 * names (href, as written; base: the importing sheet's address, NULL for
 * one in the page) is fetched by import: 1 and *data (malloc'd; the
 * engine frees it), *len and its own address in final (fsize bytes, ""
 * for none: its url()s against base), or 0. Its rules go where the
 * @import is, for the media it names (as @media), in a layer if it says
 * so (as @layer), when its supports() holds; a context's at most
 * EC_MAX_IMPORTS between ec_drop_sheets, EC_IMPORT_DEPTH deep (a loop
 * of sheets ends there). Without an importer, @import is passed over. */
#define EC_MAX_IMPORTS	32
#define EC_IMPORT_DEPTH	4
void ec_set_importer(ec_ctx *c, int (*import)(void *ud, const char *base, const char *href, char **data,
					   size_t *len, char *final, int fsize), void *ud);

/* For pictures (<source media>, <img sizes>): does a media query list
 * match c's media; the width in px that sizes gives (its first entry
 * whose condition holds), or -1 when none does */
int ec_media_ok(ec_ctx *c, const char *s, size_t len);
int32_t ec_sizes(ec_ctx *c, const char *s, size_t len);

/* Another screen (the window made wider or narrower): what is evaluated
 * from now on is for m (ec_media_ok, ec_sizes, a sheet added, viewport
 * units in a style computed); the sheets added before keep what their
 * @media gave. */
void ec_set_media(ec_ctx *c, const ec_media *m);
/* The viewport widths, *lo to *hi px, at which every media query c has
 * evaluated (made, or since ec_drop_sheets) gives what it gave: at a
 * width outside them a sheet or an @media in it goes the other way, and
 * the sheets are to be added again (Media Queries 4, 2: media queries
 * are evaluated again when the environment changes). */
void ec_media_span(const ec_ctx *c, int32_t *lo, int32_t *hi);
/* Every sheet added to c taken out (a base's rules stay), with the
 * styles (ec_unstyle): for them to be added again, as they now are for
 * another screen (ec_set_media). Their memory is given back (their text,
 * rules and declarations: added again, they take what they took); the
 * atoms stay, and a script's selectors (ec_selector). */
void ec_drop_sheets(ec_ctx *c);
/* 1 when a sheet added since ec_create or ec_drop_sheets didn't all fit
 * in memory: a rule of it, or the whole of it, left out. */
int ec_sheets_short(const ec_ctx *c);
/* 1 when a rule of c's has :hover on an element left of its subject
 * (".menu:hover .submenu", "li:hover > ul": what the mouse over an
 * element shows), which match the elements of EC_NODE_HOVER; a :hover
 * of the subject alone (a:hover's colour) matches nothing, as before */
int ec_hover_reveal(const ec_ctx *c);
/* 1 when e, hovered, would match a compound with :hover of c's rules (its
 * other selectors: ".menu" of ".menu:hover .submenu"): only then does its
 * hover change what the page shows */
int ec_hover_may(ec_ctx *c, const ec_node *e);
/* the bytes c's memory takes: its atoms, sheets and styles (the pieces
 * they are in, but what is left of the last of each) */
size_t ec_mem(const ec_ctx *c);
/* What c's arenas didn't use of their last pieces given back (ec_select
 * does it when it is done): through ec_shrink, which the host sets where
 * its heap shrinks a block in place (the Atari's); with none, nothing */
void ec_trim(ec_ctx *c);
extern int (*ec_shrink)(void *p, size_t n);
/* the most a context's arenas grow by at a time (64 KB; the ST edition 4
   KB): set before a context is made, smaller where memory is short */
extern size_t ec_chunk_max;

/* The stack's floor: the cascade, the layout and the scripts go no deeper
 * into a document than this; what is deeper isn't laid out (a page nested
 * deeper than the stack holds overwrote the program's data, and bombed).
 * The program sets it with room left under it for the deepest call below
 * a recursion; NULL: no limit. EC_DEEP(): the stack is down to it;
 * EC_DEEP_BY(n): to n bytes above it (for a recursion with more under it). */
extern char *ec_stack_floor;
#define EC_DEEP_BY(n) (ec_stack_floor != NULL && (char *)__builtin_frame_address(0) < ec_stack_floor + (n))
#define EC_DEEP() EC_DEEP_BY(0)

/* Styles root and every element under it: sets each node's style. The
 * styles last until ec_unstyle() or ec_destroy(). Returns 0, or -1 when
 * out of memory, or stopped (ec_poll): some elements have no style (NULL). */
int ec_select(ec_ctx *c, ec_node *root);
/* asked every 32 elements ec_select styles, when set: 0 stops it (Esc
 * while a long page is styled; the program's turn to keep its window
 * alive meanwhile) */
extern int (*ec_poll)(void);
void ec_unstyle(ec_ctx *c);

const ec_stats *ec_get_stats(const ec_ctx *c);

const char *ec_prop_name(int prop);
const char *ec_kw_name(int kw);

/* For scripts (querySelector, matches, closest): a selector list read
 * with c's atoms, in c's memory until ec_destroy(); NULL if it is not a
 * valid one (or out of memory). ec_matches: does e match it. */
struct ec_sellist;
const struct ec_sellist *ec_selector(ec_ctx *c, const char *s, size_t len);
int ec_matches(ec_ctx *c, const struct ec_sellist *l, const ec_node *e);

/* an inline SVG's colours from the page's sheets: the blocks of the
 * author rules that say fill, stroke or stop- and match e, least specific
 * first, each given to put; how many */
int ec_svg_decls(ec_ctx *c, const ec_node *e, void (*put)(void *ud, const char *decls, size_t len), void *ud);

/* a custom property's computed value, or NULL */
const char *ec_custom_value(const ec_style *s, const ec_atom *name, size_t *len);

#endif
