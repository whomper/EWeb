/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * win.c - EWeb's window, as a browser's: a toolbar along the top (Back,
 * Forward, Reload, Home, Search and Stop as pictures at the left, flat
 * until the mouse is over one, its name then on the info line; the
 * address beside them, which can be typed into; at the right the
 * throbber, the AERA A with a star going round it while a page or its
 * pictures come), the page under it with the window's own
 * slider, and the status bar at the foot (a link's address under the
 * mouse, what a load is doing, a button's name; under it a thin line
 * that fills from left to right as a load comes, in each phase's colour:
 * Erez's choice of 21 Oct 2026, design C). GEM's info line takes only
 * text, so the window has none and draws its own. The page is drawn by screen.c; scrolling
 * moves what is on the screen and draws only the new rows when it can.
 */
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui.h"
#include "progbar.h"
#include "bandcamp.h"
#include "bookmark.h"
#include "canvas.h"
#include "charset.h"
#include "click.h"
#include "clip.h"
#include "form.h"
#include "img.h"
#include "iconify.h"
#include "offdraw.h"
#include "panebar.h"
#include "arrowed.h"
#include "fsel.h"
#include "text.h"
#include "util.h"
#include "inflate.h"
#include "plat.h"
#include "tbicons.h"
#include "codepad.h"
#include "throbber.h"
#ifndef EW_ST
#include "winset.h"
#endif

ewin *wins;			/* every window, the newest first */
ewin *cur;			/* the one worked on */
int win_max = 2;

#define KIND (NAME | CLOSER | FULLER | MOVER | SIZER | UPARROW | DNARROW | VSLIDE | LFARROW | RTARROW | HSLIDE)
#define POINT_HAND 3
#define TEXT_CRSR  1

static void redraw(const GRECT *area, int parts);
static int screen_lock(void);

/* ---------------------------------------------------------------- the toolbar */

/* the buttons, in the order of tbicons.h's pictures */
enum { B_BACK, B_FORWARD, B_RELOAD, B_HOME, B_SEARCH, B_STOP, NBUT };
typedef char nbut_is_win_buttons[NBUT == WIN_BUTTONS ? 1 : -1];
static const char *const names[NBUT] = { "Back", "Forward", "Reload", "Home", "Search", "Stop" };
static short tall;			/* the 20-row pictures (else the 10-row ones) */

static int enabled(int i)
{
	switch (i) {
	case B_BACK: return !loading && br_can_back(&br);
	case B_FORWARD: return !loading && br_can_forward(&br);
	case B_RELOAD: return !loading && br.cur >= 0;
	case B_HOME: return !loading;
	case B_SEARCH: return !loading && opt.search[0];
	case B_STOP: return loading || cur->stopper || br_refresh_due(&br) >= 0;	/* or the page's refresh */
	}
	return 0;
}


/* one row: the buttons at the left, the address beside them, the
   throbber at the right (where the window is wide enough for it and
   eight letters of the address), each in the middle of the row */
static void layout(void)
{
	CODE_PAD((uintptr_t) cur == 1, CP_WIN_LAYOUT);
	short x, i, ih, bh, th;
	tall = gl_hchar >= 16;
	ih = tall ? TB_TALL : TB_SHORT;
	bh = 3 + ih + 3;		/* a button: its picture in its frame */
	th = 2 + bh + 3;		/* and the line under the toolbar */
	cur->r_tool = cur->work;
	cur->r_tool.h = th;
	x = cur->work.x + 4;
#ifndef EW_ST
	cur->r_menu.w = 0;
	if (win_menu_button) {
		/* the accessory's menu first (the guidelines' 3.1) */
		cur->r_menu.x = x;
		cur->r_menu.y = cur->work.y + 2;
		cur->r_menu.w = TB_W + 6;
		cur->r_menu.h = bh;
		x += cur->r_menu.w + 2;
	}
#endif
	for (i = 0; i < NBUT; i++) {
		cur->but[i].x = x;
		cur->but[i].y = cur->work.y + 2;
		cur->but[i].w = TB_W + 6;
		cur->but[i].h = bh;
		x += cur->but[i].w + 2;
	}
	log_event("toolbar %d %d %d %d step %d", cur->but[0].x, cur->but[0].y, cur->but[0].w, cur->but[0].h,
		  cur->but[0].w + 2);	/* (the buttons, for the rigs: a press held) */
	/* the address's text on a byte, 4 pixels into its frame (the
	   guidelines' Speed: TOS 1.04 draws text off a byte seven times
	   slower; the work area is on one, wind_x8) */
	cur->r_addr.x = cur->work.x + ((x + 6 + 4 - cur->work.x + 7) & ~7) - 4;
	cur->r_addr.h = gl_hchar + 4;
	cur->r_addr.y = cur->work.y + (th - 1 - cur->r_addr.h) / 2;
	cur->r_addr.w = cur->work.x + cur->work.w - 4 - cur->r_addr.x;
	cur->r_thr.w = THR_W;
	cur->r_thr.h = tall ? THR_TALL : THR_SHORT;
	cur->r_thr.x = cur->work.x + cur->work.w - 4 - THR_W;
	cur->r_thr.y = cur->work.y + (th - 1 - cur->r_thr.h) / 2;
	if (cur->r_thr.x - 8 < cur->r_addr.x + 8 * gl_wchar)
		cur->r_thr.w = 0;
	else
		cur->r_addr.w = cur->r_thr.x - 8 - cur->r_addr.x;
	if (cur->r_addr.w < 4 * gl_wchar)
		cur->r_addr.w = 0;		/* no room for it */
	/* the status bar: its text, the ribbon along its foot */
	cur->r_stat = cur->work;
	cur->r_stat.h = gl_hchar + (tall ? 7 : 5);
	cur->r_stat.y = cur->work.y + cur->work.h - cur->r_stat.h;
	cur->r_page = cur->work;
	cur->r_page.y += th;
	cur->r_page.h -= th + cur->r_stat.h;
	if (cur->r_page.h < 0)
		cur->r_page.h = 0;
}

static short paper(void)
{
	return planes >= 4 ? grey_pen() : 0;
}

/* an edition's pictures (the throbber's frames, the toolbar's icons), all
   unpacked at once: they are deflated together (tools/mkthrobber.py,
   mktbicons.py), one Huffman table for all. NULL out of memory */
static unsigned char *unpack_all(const unsigned char *data, long len, long n)
{
	SBUF b;
	sb_init(&b);
	if (sb_reserve(&b, n) && inflate_raw(data, len, &b, n) == 1 && b.len == n)
		return (unsigned char *) b.s;
	sb_free(&b);
	return NULL;
}

/* the icons' edition for this screen, as the throbber's */
static const TB_ED *tb_ed;
static unsigned char *tb_raw;		/* its pictures unpacked (kept: a look is made when first shown) */
static char *tb_dev;			/* the buttons whole, each look of each, in the screen's own form (ST RAM), each made when first shown */
static unsigned tb_made;		/* which of them are made, a bit each */
static int tb_nodev;			/* no memory to keep them: each made as it is drawn */
static short tb_w, tb_h;		/* the buttons' size they were made at */

static const TB_ED *icons(void)
{
#ifndef EW_ST
	if (planes >= 8)
		return tall ? &tb_256_tall : &tb_256_short;
	if (planes == 4)
		return tall ? &tb_16_tall : &tb_16_short;
#else
	if (planes == 4 && !tall)
		return &tb_16_short;
#endif
	return tall ? &tb_mono_tall : &tb_mono_short;
}

/* a button's looks: as it is, greyed when it can't be used, raised and
   lit under the mouse, sunk while held down; its icon's pictures: as it
   is, greyed, lit (it wakes) */
enum { TB_ON, TB_GREYED, TB_LIT };
enum { LOOK_ON, LOOK_GREYED, LOOK_HOT, LOOK_DOWN, LOOKS };

/* a look's frame, as lines across and down from the button's corner: in
   colour where there are 16 or more, light at the top and left when it
   is raised and dark when sunk; else black, with a shadow when raised */
static short look_frame(int look, short w, short h, SCR_LINE *l)
{
	short n = 0, down = look == LOOK_DOWN;
#define LN(a, b, c, d, k) (l[n].x0 = (a), l[n].y0 = (b), l[n].x1 = (c), l[n].y1 = (d), l[n].col = (k), n++)
	if (look != LOOK_HOT && look != LOOK_DOWN)
		return 0;
	if (planes >= 4) {
		/* (the dark grey by its colour, never pen 9: a TT's and NVDI's
		   pen 9 is not TOS's dark grey; the guidelines' 5.2) */
		short dk = dark_pen(), lt = down ? dk : 0, rb = down ? 0 : dk;
		LN(0, 0, w - 1, 0, lt);
		LN(0, 0, 0, h - 1, lt);
		LN(0, h - 1, w - 1, h - 1, rb);
		LN(w - 1, 0, w - 1, h - 1, rb);
		if (down) {
			LN(1, 1, w - 2, 1, 1);
			LN(1, 1, 1, h - 2, 1);
		}
	} else {
		LN(0, 0, w - 2, 0, 1);
		LN(0, h - 2, w - 2, h - 2, 1);
		LN(0, 0, 0, h - 2, 1);
		LN(w - 2, 0, w - 2, h - 2, 1);
		if (down) {
			LN(1, 1, w - 3, 1, 1);
			LN(1, 1, 1, h - 3, 1);
		} else {
			LN(1, h - 1, w - 1, h - 1, 1);
			LN(w - 1, 1, w - 1, h - 1, 1);
		}
	}
#undef LN
	return n;
}

/* button i in its look, made whole in memory (its ground, its frame, its
   icon over them) and put on the screen in one copy, within clip: none
   of the steps is seen (on a stock Falcon the mouse going over a button
   showed it cleared, its frame, a hole and then its icon, each made
   again at every draw; Erez, 26 Oct 2026). The looks are kept once made
   (4 to 30 KB of ST RAM) */
static void draw_look(int i, int look, const GRECT *clip)
{
	const TB_ED *e = tb_ed != NULL ? tb_ed : (tb_ed = icons());
	GRECT at = cur->but[i], r = at;
	short w = at.w, h = at.h, d = look == LOOK_DOWN, nl;
	int k = look * NBUT + i, pic = look == LOOK_GREYED ? TB_GREYED : look == LOOK_ON ? TB_ON : TB_LIT;
	long size = scr_dev_size(w, h), n = (long) TB_W * e->h;
	char *f, *made = NULL;
	SCR_LINE ln[8];
	if (!rect_and(&r, clip))
		return;
	if (tb_dev != NULL && (w != tb_w || h != tb_h)) {	/* (another size of the system font) */
		scr_dev_free(tb_dev);
		tb_dev = NULL;
		tb_made = 0;
	}
	if (tb_dev == NULL && !tb_nodev) {
		if ((tb_dev = scr_dev_alloc(size * LOOKS * NBUT)) == NULL)
			tb_nodev = 1;
		tb_w = w;
		tb_h = h;
		tb_made = 0;
	}
	f = tb_dev != NULL ? tb_dev + size * k : NULL;
	if (f != NULL && (tb_made & (1u << k))) {
		scr_blit_dev(f, w, h, &at, &r);
		return;
	}
	gap_tag("icons unpacked");
	if (tb_raw == NULL && (tb_raw = unpack_all(e->data, e->off[1], n * TB_PICS)) == NULL)
		return;
	if (f == NULL && (f = made = scr_dev_alloc(size)) == NULL)
		return;
	gap_tag("a look made");
	nl = look_frame(look, w, h, ln);
	if (scr_button_dev(w, h, paper(), ln, nl, tb_raw + n * (pic * NBUT + i), e->col, e->ncol, TB_W, e->h,
			   (w - TB_W) / 2 + d, 3 + d, f)) {
		if (made == NULL)
			tb_made |= 1u << k;
		scr_blit_dev(f, w, h, &at, &r);
	}
	scr_dev_free(made);
	gap_tag("draw bars");
}

static void draw_button(int i, const GRECT *clip)
{
	short on = enabled(i);
	draw_look(i, !on ? LOOK_GREYED : i == cur->sunk ? LOOK_DOWN : i == cur->hot ? LOOK_HOT : LOOK_ON, clip);
}

static short addr_cols(void)
{
	return (cur->r_addr.w - gl_wchar) / gl_wchar;
}

static void draw_addr(void)
{
	GRECT r = cur->r_addr, in;
	short cols = addr_cols(), n = (short) strlen(cur->addr) - cur->a_first;
	if (r.w <= 0)
		return;
	fill(&r, 0);
	frame(&r, cur->a_focus ? 1 : dark_pen());
	if (n > cols)
		n = cols;
	if (cur->a_focus && cur->a_all && cur->addr[0]) {
		in.x = r.x + gl_wchar / 2;
		in.y = r.y + 2;
		in.w = n * gl_wchar;
		in.h = gl_hchar;
		fill(&in, 1);
		text_at(in.x, in.y, cur->addr + cur->a_first, n, cols, TX_LTR | TX_INVERSE);
	} else if (n > 0) {
		text_at(r.x + gl_wchar / 2, r.y + 2, cur->addr + cur->a_first, n, cols, TX_LTR | TX_WHITE);
	}
	if (cur->a_focus && !cur->a_all) {
		short cx = r.x + gl_wchar / 2 + (cur->a_cur - cur->a_first) * gl_wchar;
		line_col(cx, r.y + 2, cx, r.y + 1 + gl_hchar, 1);
	}
}

/* ---------------------------------------------------------------- the throbber */

static const THR_ED *thr_ed;		/* the edition for this screen, NULL: none */
static char *thr_dev;			/* its frames in the screen's own form (ST RAM), each made when first shown */
static unsigned thr_made;		/* which of them are made, a bit each */
static unsigned char *thr_raw;		/* the frames unpacked, until all are made */
static int thr_nodev;			/* no memory for them: each drawn as it comes */
static int thr_drawn;			/* frames drawn, for the log */
static unsigned long thr_at;		/* when the frame was last moved on (ms) */

static const THR_ED *edition(void)
{
#ifndef EW_ST
	if (planes >= 8)
		return tall ? &thr_256_tall : &thr_256_short;
	if (planes == 4)
		return tall ? &thr_16_tall : &thr_16_short;
#else
	if (planes == 4 && !tall)
		return &thr_16_short;
#endif
	return tall ? &thr_mono_tall : &thr_mono_short;
}

/* the frame shown, within clip. Unpacking a frame and making it the
   screen's took 150 ms on an 8 MHz ST, longer than a frame lasts: each is
   made once, into the screen's own form (16 frames: 3.8 KB in
   monochrome, 30 KB in 256 colours), and copied from there after */
static void draw_throbber(const GRECT *clip)
{
	GRECT r = cur->r_thr;
	const THR_ED *e = thr_ed != NULL ? thr_ed : (thr_ed = edition());
	long n = (long) THR_W * e->h, size = scr_dev_size(THR_W, e->h);
	char *f;
	if (r.w <= 0 || !rect_and(&r, clip))
		return;
	cur->r_thr.h = e->h;
	if (thr_dev == NULL && !thr_nodev && (thr_dev = scr_dev_alloc(size * THR_FRAMES)) == NULL)
		thr_nodev = 1;
	f = thr_dev != NULL ? thr_dev + size * cur->thr_frame : NULL;
	if (f != NULL && (thr_made & (1u << cur->thr_frame))) {
		scr_blit_dev(f, THR_W, e->h, &cur->r_thr, &r);
		return;
	}
	gap_tag("throbber unpacked");
	if (thr_raw == NULL && (thr_raw = unpack_all(e->data, e->off[1], n * THR_FRAMES)) == NULL)
		return;
	gap_tag("a frame made");
	if (f != NULL && scr_rgb_dev(thr_raw + n * cur->thr_frame, e->col, e->ncol, THR_W, e->h, f)) {
		thr_made |= 1u << cur->thr_frame;
		scr_blit_dev(f, THR_W, e->h, &cur->r_thr, &r);
		if (thr_made == (1u << THR_FRAMES) - 1) {
			free(thr_raw);	/* (unpacked again if they are to be made again) */
			thr_raw = NULL;
		}
	} else {
		scr_rgb(thr_raw + n * cur->thr_frame, e->col, e->ncol, THR_W, e->h, &cur->r_thr, &r);
	}
	gap_tag("draw bars");
}

void win_throb(int busy)
{
	GRECT r, a;
	short mx, my, d, hide;
	int took;
	unsigned long now = pf_ms();
	if (busy != cur->stopper) {
		/* Stop lit while what Esc stops comes, the pictures after the
		   page too (Erez, 27 Oct 2026: it was only the page's); the
		   button alone drawn */
		cur->stopper = busy;
		redraw(&cur->but[B_STOP], 1);
	}
	if (cur->h <= 0 || cur->iconified || cur->r_thr.w <= 0)
		return;
	if (busy ? now - thr_at < 110 : cur->thr_frame == 0)
		return;
	cur->thr_frame = busy ? (cur->thr_frame + 1) % THR_FRAMES : 0;
	thr_at = now;
	thr_drawn++;
	/* the mouse off only when it is near: the pointer doesn't flicker
	   eight times a second */
	graf_mkstate(&mx, &my, &d, &d);
	hide = mx > cur->r_thr.x - 20 && mx < cur->r_thr.x + cur->r_thr.w + 4 && my > cur->r_thr.y - 20 && my < cur->r_thr.y + cur->r_thr.h + 4;
	took = screen_lock();	/* (it turns while a press is held too) */
	if (hide)
		graf_mouse(M_OFF, 0);
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	while (r.w > 0 && r.h > 0) {
		a = cur->r_thr;
		if (rect_and(&a, &r)) {
			clip_on(&a);
			draw_throbber(&a);
		}
		wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
	}
	clip_off();
	if (hide)
		graf_mouse(M_ON, 0);
	press_update_end(took);
}

int win_throb_frames(void)
{
	int n = thr_drawn;
	thr_drawn = 0;
	return n;
}

/* ---------------------------------------------------------------- the status bar */

/* the progress bar (common's progbar, the guidelines' 5.9; Erez, 3 Nov
   2026): how far a load has come, 0..PB_FULL of the status bar's width,
   at its foot, filling from left to right; its colours lie fixed along
   its width (blues in 256 colours, pens 1 to 15 in 16, black else) and
   the status bar's words name the phase */

static short rib_rows(void)
{
	return tall ? 3 : 2;
}

/* the bar's box: the status bar's foot, inside its edges */
static void rib_box(GRECT *r)
{
	r->x = cur->r_stat.x + 1;
	r->w = cur->r_stat.w - 2;
	r->y = cur->r_stat.y + cur->r_stat.h - rib_rows();
	r->h = rib_rows();
}

static void draw_ribbon(void)
{
	GRECT b, g;
	short at = cur->rib_on ? cur->rib_at : 0;
	rib_box(&b);
	if (at > 0)
		progbar_fill(vdi_h, b.x, b.y, b.w, b.h, 0, at);
	g = b;
	g.x = b.x + (short) ((long) b.w * at / PB_FULL);
	g.w = b.x + b.w - g.x;
	if (g.w > 0)
		fill(&g, paper());
	cur->rib_drawn = at;
}

static void draw_status(GRECT *clip)
{
	GRECT r = cur->r_stat;
	short cols = (cur->r_stat.w - 16) / gl_wchar;	/* (8 pixels each side) */
	int off;
	if (!rect_and(&r, clip))
		return;
#ifndef EW_ST
	if (hebrew_kbd) {
		/* the words stop short of the Hebrew keyboard's badge at the
		   line's right end (Erez, 6 Nov 2026: in every app) */
		short bw, bh;
		hebrew_badge_size(vdi_h, &bw, &bh);
		cols = (short) ((cur->r_stat.w - 8 - bw - 3 - 8) / gl_wchar);
	}
#endif
	/* drawn off the screen and shown at once where TOS allows (common's
	   offdraw: the ground never shows between its words, the progress
	   ribbon's every step; the guidelines' Speed); else on the screen */
	off = r.h <= OFF_ROWS && off_begin(vdi_h, r.x, r.y, r.w, r.h);
	if (off)
		clip_on(&r);
	fill(&cur->r_stat, paper());
	hline(cur->r_stat.x, cur->r_stat.x + cur->r_stat.w - 1, cur->r_stat.y);
	if (cur->info[0] && cols > 0)
		text_at(cur->r_stat.x + 8, cur->r_stat.y + 2, cur->info, (long) strlen(cur->info), cols,
			paper() == 0 ? TX_WHITE : 0);	/* (on a byte) */
#ifndef EW_ST
	/* (nothing while the keyboard is off) */
	hebrew_badge_right(vdi_h, cur->r_stat.x, (short) (cur->r_stat.y + 1), cur->r_stat.w,
		(short) (cur->r_stat.h - 1 - rib_rows()), 1);
#endif
	draw_ribbon();
	if (off) {
		off_end();
		clip_on(clip);	/* (the caller's, for what it draws next) */
	}
}

/* the bar from what is drawn to where it is now, through the window's
   rectangle list (only what is new: the guidelines' Speed); all of it
   drawn again when it went back (another load) */
static void redraw_ribbon(void)
{
	GRECT b, r, a;
	short from = cur->rib_drawn, to = cur->rib_on ? cur->rib_at : 0;
	int took;
	rib_box(&b);
	if (to < from) {
		redraw(&b, 1);
		return;
	}
	if (to == from)
		return;
	a = b;
	a.x = b.x + (short) ((long) b.w * from / PB_FULL);
	a.w = b.x + (short) ((long) b.w * to / PB_FULL) - a.x;
	cur->rib_drawn = to;
	if (a.w <= 0)
		return;
	took = screen_lock();
	graf_mouse(M_OFF, 0);
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	while (r.w > 0 && r.h > 0) {
		GRECT c = r;
		if (rect_and(&c, &a)) {
			clip_on(&c);
			progbar_fill(vdi_h, b.x, b.y, b.w, b.h, from, to);
		}
		wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
	}
	clip_off();
	graf_mouse(M_ON, 0);
	press_update_end(took);
}

/* how far a load has come (0 to PB_FULL; phase < 0: done, the bar gone).
   The phase itself no longer has a colour (5.9): the status bar's words
   name it */
void win_progress(int phase, int at)
{
	if (phase < 0) {
		if (!cur->rib_on)
			return;
		cur->rib_on = 0;
		cur->rib_at = 0;
		cur->rib_full = 0;
	} else {
		if (at > PB_FULL)
			at = PB_FULL;
		if (at < 0)
			at = 0;
		if (cur->rib_on && at <= cur->rib_at)
			return;		/* it only goes on */
		cur->rib_on = 1;
		cur->rib_at = (short) at;
		cur->rib_full = at == PB_FULL ? pf_ms() | 1 : 0;
	}
	if (cur->h > 0 && !cur->iconified)
		redraw_ribbon();
}

int win_progress_shown(void)
{
	ewin *was = cur;
	int shown = 0;
	/* full for a moment, then gone */
	for (cur = wins; cur != NULL; cur = cur->next) {
		if (cur->rib_full && pf_ms() - cur->rib_full >= 800)
			win_progress(-1, 0);
		shown |= cur->rib_on;
	}
	cur = was;
	return shown;
}

#ifndef EW_ST
int win_menu_button;
void (*win_menu_hook)(short x, short y);

/* the accessory's menu button: the Atari font's three bars in a frame
   about them, in the middle of the button's place, as small as the
   pictures beside it (the owner, 2 Dec 2026); a click anywhere in the
   place opens the menu */
static void draw_menu_button(void)
{
	GRECT r = cur->r_menu, b;
	if (r.w <= 0)
		return;
	fill(&r, paper());
	b.w = gl_wchar + 8;
	b.h = gl_hchar + 4;
	b.x = r.x + (r.w - b.w) / 2;
	b.y = r.y + (r.h - b.h) / 2;
	fill(&b, 0);
	frame(&b, 1);
	text_at(b.x + 4, b.y + 2, "\xF0", 1, 1, TX_LTR | TX_WHITE);
}
#endif

static void draw_toolbar(GRECT *clip)
{
	CODE_PAD((uintptr_t) clip == 1, CP_WIN_DRAW_TOOLBAR);
	GRECT r = cur->r_tool;
	int i;
	if (!rect_and(&r, clip))
		return;
	{
		/* the ground around the buttons (each button draws its own:
		   nothing under one is drawn twice) */
		GRECT g = cur->r_tool, *b0 = &cur->but[0], *bn = &cur->but[NBUT - 1];
		g.h = b0->y - cur->r_tool.y;
		fill(&g, paper());
		g.y = b0->y + b0->h;
		g.h = cur->r_tool.y + cur->r_tool.h - g.y;
		fill(&g, paper());
		g.y = b0->y;
		g.h = b0->h;
		g.w = b0->x - cur->r_tool.x;
		fill(&g, paper());
		for (i = 0; i + 1 < NBUT; i++) {
			g.x = cur->but[i].x + cur->but[i].w;
			g.w = cur->but[i + 1].x - g.x;
			fill(&g, paper());
		}
		g.x = bn->x + bn->w;
		g.w = cur->r_tool.x + cur->r_tool.w - g.x;
		fill(&g, paper());
	}
	for (i = 0; i < NBUT; i++)
		draw_button(i, &r);
#ifndef EW_ST
	draw_menu_button();
#endif
	draw_addr();
	draw_throbber(&r);
	hline(cur->r_tool.x, cur->r_tool.x + cur->r_tool.w - 1, cur->r_tool.y + cur->r_tool.h - 1);
}

static void draw_bars(GRECT *clip)
{
	draw_toolbar(clip);
	draw_status(clip);
}

/* ---------------------------------------------------------------- drawing */

/* the page in the window: the one shown, or while one loads its preview
   (only drawn and scrolled: what the mouse and keys do waits for the page) */
static const page *shown(void)
{
	return br.pv_p != NULL ? br.pv_p : br.p;
}

/* a box's scroll bar (overflow auto or scroll) as panebar's (the AES's
   objects: the guidelines' 5.1), in pixels, and where it is seen on the
   screen (the boxes hiding what overflows them that it is in, the page's
   area): 0 if nowhere */
static int box_panebar(const page *p, const dl_item *d, PANEBAR *b, GRECT *seen)
{
	const struct pg_scroll *sc = &p->scr[d->len - 1];
	int32_t x0 = d->x, y0 = d->y, x1 = d->x + d->w, y1 = d->y + d->h;
	int32_t shown = d->base ? p->items[sc->clip].w : p->items[sc->clip].h;
	b->r.x = (short) (cur->r_page.x + d->x - cur->left);
	b->r.y = (short) (cur->r_page.y + d->y - cur->top);
	b->r.w = (short) d->w;
	b->r.h = (short) d->h;
	b->shown = shown;
	b->total = shown + (d->base ? sc->mx : sc->my);
	b->top = d->base ? sc->sx : sc->sy;
	b->across = d->base;
	if (!page_clip(p, d->clip, &x0, &y0, &x1, &y1))
		return 0;
	seen->x = (short) (cur->r_page.x + x0 - cur->left);
	seen->y = (short) (cur->r_page.y + y0 - cur->top);
	seen->w = (short) (x1 - x0);
	seen->h = (short) (y1 - y0);
	return rect_and(seen, &cur->r_page);
}

/* the boxes' bars over the page's copy, within clip, and the square
   where a box's two meet */
static void draw_box_bars(const page *p, const GRECT *clip)
{
	int k, a;
	if (p == NULL)
		return;
	for (k = 0; k < p->nscr; k++) {
		const struct pg_scroll *sc = &p->scr[k];
		PANEBAR b[2];
		GRECT s;
		for (a = 0; a < 2; a++)
			if (sc->bar[a] >= 0 && box_panebar(p, &p->items[sc->bar[a]], &b[a], &s) && rect_and(&s, clip))
				pb_draw(&b[a], &s);
		if (sc->bar[0] >= 0 && sc->bar[1] >= 0) {
			const dl_item *dn = &p->items[sc->bar[0]], *ac = &p->items[sc->bar[1]];
			int32_t x0 = dn->x, y0 = ac->y, x1 = dn->x + dn->w, y1 = ac->y + ac->h;
			GRECT r;
			r.x = (short) (cur->r_page.x + x0 - cur->left);
			r.y = (short) (cur->r_page.y + y0 - cur->top);
			r.w = (short) (x1 - x0);
			r.h = (short) (y1 - y0);
			if (page_clip(p, dn->clip, &x0, &y0, &x1, &y1)) {
				s.x = (short) (cur->r_page.x + x0 - cur->left);
				s.y = (short) (cur->r_page.y + y0 - cur->top);
				s.w = (short) (x1 - x0);
				s.h = (short) (y1 - y0);
				if (rect_and(&s, &cur->r_page) && rect_and(&s, clip))
					pb_corner(&r, &s);
			}
		}
	}
}

/* the speed build's AESDRAW: a scroll's copy on the screen, the slices
   drawn and the boxes' bars in them, ms */
unsigned long scr_ms_copy, scr_ms_slice, scr_ms_bars, scr_slice_rows, scr_bands;

static void draw_page(GRECT *clip)
{
	GRECT r = cur->r_page;
	if (!rect_and(&r, clip))
		return;
	if (shown() == NULL) {
		fill(&r, 0);	/* no page yet: white, at once (not made in memory a band at a time) */
		return;
	}
	unsigned long t0;
	scr_page(shown(), &r, cur->left + (r.x - cur->r_page.x), cur->top + (r.y - cur->r_page.y));
	t0 = pf_ms();
	draw_box_bars(shown(), &r);
	scr_ms_bars += pf_ms() - t0;
}

/* ---------------------------------------------------------------- the page drawn in slices

   A page's whole window takes a stock Falcon over a second to draw (the
   canvas 0.8 s, the copy to the screen 0.3: the news page, 31 Oct 2026),
   an ST three: longer than the guidelines' Speed lets a stretch run. So
   the page's part of a redraw is kept as the window's due rectangle and
   drawn from its top a slice at a time, as many rows as take about
   SLICE_MS, with GEM's turns between (the main loop's and the idle
   loop's). It is drawn in bands as before: what the user sees is the
   same, but a key, a click or Esc is answered between the bands, and a
   scroll meanwhile moves what is drawn and what is due with it. */

#ifdef EW_ST
#define SLICE_MS 40
#define SLICE_BIG 40
#define BAND_MIN 16	/* (the news page's window: an 8 MHz ST draws it in 3.9 s so, 3.3 in
			   bands of 32, whose slices are 450 ms; 3.5 s in one, before) */
#define BAND_MAX 32	/* and at most this: a piece's rows are guessed from the rows before,
			   and where the page turns slower (pictures, controls) one band of
			   72 rows was 790 ms, the piece over its 280 (the speed rig, 13 Nov
			   2026, once the plane made most rows quicker); its time is looked
			   at after each band */
#else
#define SLICE_MS 30	/* (a line scrolled is 50 ms at most: the rows it brings in are slices) */
#define SLICE_BIG 55	/* a due over half the window (a page shown, uncovered): longer
			   slices, a key or a click still answered within 100 ms (70 made
			   the stock Falcon's home page 105 ms, the rig); in 30 ms
			   ones Erez's DFB1 drew the home page a band at a time for seconds
			   (2 Nov 2026) */
#define BAND_MIN 8	/* (a band of 16 rows of the news page was 60 to 75 ms of a stock
			   Falcon: a line scroll's slices over its 50) */
#endif
/* a due this small (in pixels: about 32 rows across the window, 16 on a
   machine without Fast RAM, the stock ones) is drawn whole in one slice: a
   field typed in, a link pressed; in bands of 8 rows its letters came a
   part at a time (Erez's clip, 2 Nov 2026). Not a scroll's rows: the stock
   Falcon's 16 of a line drawn whole were 120 ms (the rig) */
#define DUE_WHOLE (640L * 32)
#define DUE_WHOLE_STOCK (640L * 16)

/* a machine with TT or Fast RAM (a DFB1, a CT60, a TT): faster than the
   stock ones whose times the guidelines' Speed sets, so a page's redraw
   there in SLICE_BIG slices; the stock Falcon's news page in them was
   115 ms against its 100 (the rig) */
#ifndef EW_ST
static int fast_ram = -1;
#endif

static int fast_machine(void)
{
#ifdef EW_ST
	return 0;
#else
	if (fast_ram < 0)
		fast_ram = (long) Mxalloc(-1L, 1) > 0;
	return fast_ram;
#endif
}


static int sync_draw;		/* a box scrolled by a held button: drawn whole each step */
static int defer_draw;		/* a scroll: what came in drawn at the next turn, not in its stretch */
static int quiet_bars;		/* the bars' text set, not drawn: the whole window is drawn after */
static long row_cost = 0;	/* a row's ms, times 256: how many rows a slice takes (0: not
				   known yet, guessed by the machine: due_ms) */
/* a draw of WHOLE_MS or less drawn whole, in one stretch; a longer one
   (an 8 MHz ST's page, 1.3 to 3.3 s; a stock Falcon's biggest) in pieces
   of at most 100 ms, each put on the screen whole, a key or a click
   answered between them (the guidelines' Speed, Erez's B of 4 Nov 2026) */
#define WHOLE_MS 300
#ifdef EW_ST
/* the ST edition's pieces up to 300 ms (Erez, 4 Nov 2026): each turn
   between pieces is about 40 ms of an 8 MHz ST's, and in 100 ms pieces
   its pages took 58 to 105 % longer to finish than drawn whole (home
   3.1 s against 1.6, news 5.8 against 3.3: the speed rig, ST:mono) */
#define PIECE_MS 280
/* (and in bands of 32 rows at least: in 12 the news page's headlines,
   gone through again in each band they cross, were 20 ms a row of the
   canvas against 8 drawn whole, and its pieces 45 % over whole) */
#define PIECE_BAND 32
#else
#define PIECE_MS 85
#define PIECE_BAND 8
#endif
static int piece;		/* this turn's draw is a piece of a long one */

/* row_cost, guessed by the machine before any row is drawn: an ST's 11 ms
   a row, a stock Falcon's 2, a fast one's a quarter */
static long rcost(void)
{
	if (row_cost <= 0) {
#ifdef EW_ST
		row_cost = 11 * 256;
#else
		row_cost = fast_machine() ? 64 : 2 * 256;
#endif
	}
	return row_cost;
}

/* the dearest rows lately (row_cost's most, coming down slowly): whether
   a draw is whole or in pieces is told by it, before it begins (a page's
   top is often cheaper than its body: told by the rows first drawn, a
   stock Falcon's news page went on whole for 500 to 850 ms) */
static long row_cost_hi;

static void row_cost_seen(long c)
{
	row_cost = c > row_cost ? c : (row_cost + c) / 2;
	if (c > row_cost_hi)
		row_cost_hi = c;
	else
		row_cost_hi -= (row_cost_hi - c) / 16;
}

static long rcost_hi(void)
{
	return row_cost_hi > rcost() ? row_cost_hi : rcost();
}

/* the page's part of area (the screen's) added to the window's due */
static void due_add(const GRECT *area)
{
	GRECT a = *area;
	int32_t x0, y0, x1, y1;
	if (!rect_and(&a, &cur->r_page))
		return;
	a.x -= cur->r_page.x;
	a.y -= cur->r_page.y;
	if (cur->due.w <= 0 || cur->due.h <= 0) {
		cur->due = a;
		cur->due_big = a.h > cur->r_page.h / 2;
		return;
	}
	x0 = a.x < cur->due.x ? a.x : cur->due.x;
	y0 = a.y < cur->due.y ? a.y : cur->due.y;
	x1 = a.x + a.w > cur->due.x + cur->due.w ? a.x + a.w : cur->due.x + cur->due.w;
	y1 = a.y + a.h > cur->due.y + cur->due.h ? a.y + a.h : cur->due.y + cur->due.h;
	cur->due.x = (short) x0;
	cur->due.y = (short) y0;
	cur->due.w = (short) (x1 - x0);
	cur->due.h = (short) (y1 - y0);
	if (a.h > cur->r_page.h / 2)
		cur->due_big = 1;
}

/* what is on the screen moved dx, dy (a scroll's copy): what is due with it */
static void due_moved(int32_t dx, int32_t dy)
{
	GRECT a = cur->due, page;
	cur->due_scroll = 1;	/* (a scroll's rows in slices, not whole: till all is drawn) */
	if (a.w <= 0 || a.h <= 0)
		return;
	a.x = (short) (a.x + dx + cur->r_page.x);
	a.y = (short) (a.y + dy + cur->r_page.y);
	cur->due.w = 0;
	page = cur->r_page;
	if (rect_and(&a, &page))
		due_add(&a);
	cur->due_big = 0;	/* (a scroll: short slices, the next one answered soon) */
}

/* the screen's lock for a drawing (wind_update): a press's (a link drawn
   pressed, a button sunk) by common's press_update_begin, which on TOS
   takes none while the button is held, as TOS's AES holds BEG_UPDATE back
   till the release or a move (5.8; EHypView, 1 Nov 2026) */
static int pressing;	/* while a press is drawn, or held in press_track */

static int screen_lock(void)
{
	if (pressing)
		return press_update_begin();
	wind_update(BEG_UPDATE);
	return 1;
}

#ifndef EW_ST
/* ---------------------------------------------------------------- the page kept off the screen

   The page around the window's place is kept in the screen's own form
   (screen.c's store, in ST RAM where there is room: every Falcon and TT
   but a 4 MB one with a big page): a ring of bands of PIC_BAND rows,
   each holding one band of the page (page row / PIC_BAND, at its index
   modulo the ring's), enough for the window's rows, a window below and
   one above (short of room, the window's and one below, or the window's
   alone: then a part to draw is still shown whole). Bands are made at rest (win_ahead: the
   window's, then below, then above), a scroll is a copy from them to the
   screen, and a due part is made into them and then put on the screen in
   one go: what was seen a band at a time, the new rows coming down the
   window for a second after Page Down on Erez's DFB1, is a whole picture
   (2 Nov 2026). Anything that changes the page's look (a redraw of the
   page but the AES's, a picture come, the selection, a link pressed,
   another page, place across or size) forgets them all. */
static int PIC_BAND = 16;	/* rows a band: 8 on a machine without TT or Fast RAM (a
				   stock Falcon's 16 of the news page were 60 to 75 ms) */
#define PIC_WINS 16		/* windows kept at most (pic_use) */

static struct {
	ewin *w;		/* the window they are of; NULL none */
	const page *p;
	int32_t left;
	short pw, ph;		/* the window's page area they were taken for */
	short nb;		/* bands in the ring */
	int32_t *band;		/* each slot's band of the page, -1 none */
	int pressed, marked;	/* the canvas's marks they were made with */
	pg_range mark;
	uint32_t mark_rgb;
} pic;
static int pic_keep;		/* a redraw that doesn't change the look (the AES's, a scroll's) */
static int pic_fresh;		/* the bands just taken: the drawing at the next turn */
static int pic_hold;		/* a page or its pictures loading where the bands are the heap's */

static void pic_forget(void)
{
	int k;
	scr_store_part_drop();	/* (a band half made with them) */
	for (k = 0; k < pic.nb; k++)
		pic.band[k] = -1;
}

/* the page's rows y0 to y1 forgotten (a picture come where they are) */
static void pic_forget_rows(int32_t y0, int32_t y1)
{
	int k;
	scr_store_part_drop();
	for (k = 0; k < pic.nb; k++)
		if (pic.band[k] >= 0 && pic.band[k] * PIC_BAND < y1 && (pic.band[k] + 1) * PIC_BAND > y0)
			pic.band[k] = -1;
}

/* the kept bands for cur, taken or made anew where they don't fit: 1 if
   there are */
static int pic_use(void)
{
	const page *p = shown();
	pg_range m;
	uint32_t rgb = 0;
	int marked;
	if (pic_hold || p == NULL || cur->h <= 0 || cur->iconified || cur->r_page.w <= 0 || cur->r_page.h <= 0)
		return 0;
	if (pic.pw != cur->r_page.w || pic.ph != cur->r_page.h) {
		/* (taken for this size once: with no ST RAM for it, tried again
		   only at another) */
		short nb = 0;
		int k;
		int32_t *b;
		pic.w = NULL;
		pic.nb = 0;
		pic.pw = cur->r_page.w;
		pic.ph = cur->r_page.h;
		/* up to PIC_WINS windows' rows where ST RAM stays half free
		   (made at rest, the page read on: a stock Falcon draws a window
		   in about half a second, and Erez's 14 MB scrolled past three
		   in a second or two, 4 Nov 2026), else three, two, one */
		PIC_BAND = fast_machine() ? 16 : BAND_MIN;
		for (k = PIC_WINS; k >= 1 && nb == 0; k--) {
			long n = (k * (long) cur->r_page.h + PIC_BAND - 1) / PIC_BAND + 2;
			if (n * PIC_BAND > 32000)
				continue;
			if (k > 3 ? scr_store_ample(cur->r_page.w, (short) (n * PIC_BAND))
				  : scr_store(cur->r_page.w, (short) (n * PIC_BAND)))
				nb = (short) n;
		}
		if (nb == 0)
			return 0;
		b = realloc(pic.band, nb * sizeof *b);
		if (b == NULL) {
			scr_store(0, 0);
			return 0;
		}
		pic.band = b;
		pic.nb = nb;
		pic_fresh = 1;
	}
	if (pic.nb <= 0)
		return 0;
	memset(&m, 0, sizeof m);
	marked = win_mark(&m, &rgb);
	if (pic.w != cur || pic.p != p || pic.left != cur->left || pic.pressed != cur->pressed ||
	    pic.marked != marked || (marked && (memcmp(&m, &pic.mark, sizeof m) || rgb != pic.mark_rgb))) {
		pic_forget();
		pic.w = cur;
		pic.p = p;
		pic.left = cur->left;
		pic.pressed = cur->pressed;
		pic.marked = marked;
		pic.mark = m;
		pic.mark_rgb = rgb;
	}
	return 1;
}

void win_pic_busy(int busy)
{
	/* (on a machine without TT or Fast RAM the bands are the heap's, the
	   page's memory: given back while one loads, a 4 MB Falcon's news
	   page otherwise didn't fit and was loaded twice, 14 s to 28) */
	/* (2: a page loading; 1: its pictures, while which the rows are kept
	   where they aren't the heap's: a 14 MB Falcon's page was drawn
	   afresh at each scroll till its last picture came, Erez's video
	   of 4 Nov 2026) */
	pic_hold = !fast_machine() && (busy == 2 || (busy == 1 && (scr_store_heap() || pic.nb <= 0)));
	if (pic_hold && pic.nb > 0)
		win_pic_drop();
}

void win_pic_drop(void)
{
	scr_store(0, 0);	/* (and a band half made) */
	pic.w = NULL;
	pic.nb = 0;
	pic.pw = pic.ph = -1;	/* (taken again at the next drawing, if there is room) */
}

static int pic_has(int32_t b)
{
	return b >= 0 && pic.band[b % pic.nb] == b;
}

/* the page's rows y0 to y1 kept */
static int pic_kept(int32_t y0, int32_t y1)
{
	int32_t b;
	if (y0 < 0)
		y0 = 0;
	for (b = y0 / PIC_BAND; b * PIC_BAND < y1; b++)
		if (!pic_has(b))
			return 0;
	return 1;
}

/* bands of the page's rows y0 to y1 made till end (all of them with
   sync_draw): 1 when they are all kept */
static int pic_make(int32_t y0, int32_t y1, unsigned long end)
{
	int32_t b, last;
	if (y0 < 0)
		y0 = 0;
	if (y1 <= y0)
		return 1;
	last = (y1 - 1) / PIC_BAND;
	for (b = y0 / PIC_BAND; b <= last; b++) {
		unsigned long b0;
		long left, want, n, dt;
		int32_t e;
		if (pic_has(b))
			continue;
		/* a run of bands not kept, as many as the time left takes (by
		   row_cost), within the ring's end and the rows screen.c
		   draws at a time */
		left = (long) (end - pf_ms());
		want = (left > 4 ? left : 4) * 256 / rcost();
		if (sync_draw)
			want = (last - b + 1) * PIC_BAND;
		n = 1;
		e = b + 1;
		while (e <= last && !pic_has(e) && e % pic.nb != 0 && (n + 1) * PIC_BAND <= want &&
		       (n + 1) * PIC_BAND <= scr_band_rows())
			e++, n++;
		b0 = pf_ms();
		scr_store_draw(pic.p, pic.left, b * PIC_BAND, (short) (b % pic.nb * PIC_BAND), (short) (n * PIC_BAND));
		for (; b < e; b++)
			pic.band[b % pic.nb] = b;
		b--;
		dt = (long) (pf_ms() - b0);
		scr_slice_rows += (unsigned long) (n * PIC_BAND);
		scr_bands++;
		if (dt >= 10 || n * PIC_BAND >= 64) {
			long c = dt * 256 / (n * PIC_BAND);
			row_cost_seen(c);
		}
		if (!sync_draw && (long) (pf_ms() - end) >= 0)
			return pic_kept(y0, y1);
	}
	return 1;
}

/* area (the screen's, within the page's) put on the screen from the
   kept bands, through the window's rectangle list, the boxes' bars over;
   the screen's lock taken by the caller */
static void pic_put(const GRECT *area)
{
	GRECT r;
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	while (r.w > 0 && r.h > 0) {
		GRECT c = r;
		if (rect_and(&c, area) && rect_and(&c, &cur->r_page)) {
			short y, n;
			/* (this rectangle's clip before the copies: a VDI that clips
			   them, EmuTOS's, kept the last one's, and of a window partly
			   under another program's only the first rectangle came) */
			clip_on(&c);
			y = c.y;
			n = c.h;
			while (n > 0) {
				int32_t py = cur->top + (y - cur->r_page.y);
				short at = (short) (py % PIC_BAND + py / PIC_BAND % pic.nb * PIC_BAND);
				short run = (short) (pic.nb * PIC_BAND - at);	/* (to the ring's end) */
				if (run > n)
					run = n;
				scr_store_put(at, run, (short) (c.x - cur->r_page.x), c.w, c.x, y);
				y += run;
				n -= run;
			}
			draw_box_bars(pic.p, &c);
		}
		wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
	}
	clip_off();
}

/* the window's due made off the screen, a slice at a time, and put on
   the screen in one go when it is all made */
static void draw_due_kept(void)
{
	unsigned long t0 = pf_ms(), end;
	long since = (long) (t0 - ui_event_at);
	int32_t y0 = cur->top + cur->due.y, y1 = y0 + cur->due.h;
	int kept = pic_kept(y0, y1);
	/* small (a link pressed, a field typed in: DUE_WHOLE) or while a press
	   is held (no turn comes till it is let go): made and put on the
	   screen at once (the guidelines' 5.8, a press shown within 50 ms).
	   Else in 30 ms slices on every machine (nothing is seen till it is
	   all made; 55 ms ones were the first draw's 135 ms on the Falcon with
	   TT RAM under NVDI, the hub's rig), and the put on the screen a turn
	   of its own after a slice made the last bands (the stock Falcon's
	   window copy is 35 ms) */
	int small = pressing ||
		(long) cur->due.w * cur->due.h <= (fast_machine() ? DUE_WHOLE : DUE_WHOLE_STOCK);
	end = since < 0 || since > 500 ? t0 + SLICE_MS : ui_event_at + SLICE_MS;
	if (piece) {
		end = (since < 0 || since > 500 ? t0 : ui_event_at) + PIECE_MS;
		if ((long) (end - t0) < 10)
			end = t0 + 10;
	}
	gap_tag("draw");
	if (!kept && small) {
		sync_draw++;
		pic_make(y0, y1, end);
		sync_draw--;
		kept = 1;
	} else if (!kept && pic_make(y0, y1, end) && sync_draw)
		kept = 1;
	if (!kept && piece) {
		/* a piece of a long draw: the due's rows made so far from its top
		   put on the screen now, whole (the rest at the next turns) */
		int32_t b = y0 / PIC_BAND, ky;
		while (b * PIC_BAND < y1 && pic_has(b))
			b++;
		ky = b * PIC_BAND < y1 ? b * PIC_BAND : y1;
		if (ky > y0) {
			GRECT a;
			int took = screen_lock();
			a.x = (short) (cur->r_page.x + cur->due.x);
			a.y = (short) (cur->r_page.y + cur->due.y);
			a.w = cur->due.w;
			a.h = (short) (ky - y0);
			graf_mouse(M_OFF, 0);
			font_sys_push();
			pic_put(&a);
			graf_mouse(M_ON, 0);
			press_update_end(took);
			cur->due.y += a.h;
			cur->due.h -= a.h;
		}
	}
	if (kept) {
		GRECT a;
		int took = screen_lock();
		a.x = (short) (cur->r_page.x + cur->due.x);
		a.y = (short) (cur->r_page.y + cur->due.y);
		a.w = cur->due.w;
		a.h = cur->due.h;
		graf_mouse(M_OFF, 0);
		font_sys_push();
		pic_put(&a);
		graf_mouse(M_ON, 0);
		press_update_end(took);
		cur->due.w = 0;
		cur->due_scroll = 0;
	}
	scr_ms_slice += pf_ms() - t0;
}

/* bands to make at rest for the window in front: its own rows, a window
   below, a window above (1 if there are) */
static int ahead_range(int32_t *y0, int32_t *y1)
{
	const page *p = shown();
	int32_t h = cur->r_page.h, top = cur->top, end = p != NULL ? p->height : 0, a;
	int k, ks = (int) ((pic.nb - 2L) * PIC_BAND / (h > 0 ? h : 1));	/* (windows the ring holds) */
	/* the window, the one below, the one above, then on down the page
	   as far as the ring holds (a page is read down); after a scroll up,
	   the one above, the one below, then on up; where the page ends that
	   way, on the other way (at its top after ClrHome, on down: the
	   speed rig's 4 pages down were 700 ms each, not 105) */
	int f = cur->went_up ? -1 : 1, n = 0;
	for (k = 0; k < 2 * ks + 2 && n < ks; k++) {
		int32_t s = (int32_t) (k == 0 ? 0 : k == 1 ? f : k == 2 ? -f : k - 1 <= ks ? f * (k - 1) : -f * (k - ks));
		a = top + s * h;
		if (a >= end || a + h <= 0)
			continue;
		n++;
		*y0 = a < 0 ? 0 : a;
		*y1 = a + h > end ? end : a + h;
		if (*y1 > *y0 && !pic_kept(*y0, *y1))
			return 1;
	}
	return 0;
}

static ewin *ahead_win(void)
{
	short t, d;
	ewin *w;
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	for (w = wins; w != NULL; w = w->next)
		if (w->h == t && t > 0)
			return w;
	return NULL;
}

int win_ahead(void)
{
	ewin *was = cur, *w = ahead_win();
	int32_t y0, y1;
	int more = 0;
	if (w == NULL || (w->due.w > 0 && w->due.h > 0))
		return 0;
	cur = w;
	/* (the bands not taken yet for this size: taken by win_draw_ahead at
	   a turn of its own, not here, where the turn's own work went first:
	   a stock Falcon's three tries after the news page's last picture
	   were 60 ms of the load's 110, the speed rig) */
	if (!pic_hold && shown() != NULL && cur->h > 0 && !cur->iconified &&
	    (pic.pw != cur->r_page.w || pic.ph != cur->r_page.h))
		more = 1;
	else
		more = pic_use() && ahead_range(&y0, &y1);
	cur = was;
	return more;
}

/* a part of a band made ahead stops once its time is up (common's
   AES_PROFILE build: a stretch under 20 ms isn't reported) */
#define AHEAD_MS 20
#define AHEAD_RUN 4	/* bands a run made ahead at most (a stock Falcon's) */
static int ahead_stop(void *ud)
{
	return (long) (pf_ms() - *(unsigned long *) ud) >= 0;
}

void win_draw_ahead(void)
{
	ewin *was = cur, *w = ahead_win();
	int32_t y0, y1;
	if (w == NULL)
		return;
	cur = w;
	if (pic.pw != cur->r_page.w || pic.ph != cur->r_page.h) {
		/* the bands taken: this turn's work, the first band at the next */
		gap_tag("ahead: bands taken");
		pic_use();
		pic_fresh = 0;
		cur = was;
		return;
	}
	if (pic_use() && ahead_range(&y0, &y1)) {
		gap_tag("ahead");
		/* (a band at a time on a machine without TT or Fast RAM: two of
		   the news page's were 55 to 65 ms of the stock Falcon, and a key
		   that came in one waited) */
		if (!fast_machine()) {
			/* (and that band in parts, its items until the slice's
			   time and the rest at the next turns: a band of the news
			   page's big headlines was 45 to 65 ms of the stock
			   Falcon's, and a line scrolled meanwhile 55 of its 50) */
			int32_t b = (y0 > 0 ? y0 : 0) / PIC_BAND, e, k;
			unsigned long end = pf_ms() + AHEAD_MS;
			while (pic_has(b) && (b + 1) * PIC_BAND < y1)
				b++;
			if (!pic_has(b)) {
				/* a run of bands not kept, up to AHEAD_RUN of them (a
				   line of text across a run's edge is worked out again
				   in each: the news page in runs of 8 rows was 24% more
				   68030 instructions than in runs of 400, in 32 5%),
				   within the ring and 64 of its rows (a piece's, where
				   it is in pieces), and the run the same at each turn
				   till it is made */
				short at = (short) (b % pic.nb * PIC_BAND), n = (short) PIC_BAND;
				for (e = b + 1; e * PIC_BAND < y1 && !pic_has(e) && e % pic.nb != 0 &&
				     n + PIC_BAND <= AHEAD_RUN * PIC_BAND && n + PIC_BAND <= scr_band_rows() &&
				     (at % 64) + n + PIC_BAND <= 64; e++)
					n = (short) (n + PIC_BAND);
				/* (their places in the ring no longer the bands they
				   held: in true colour the part is drawn there) */
				for (k = b; k < e; k++)
					pic.band[k % pic.nb] = -1;
				if (scr_store_draw_part(pic.p, pic.left, b * PIC_BAND, at, n, ahead_stop, &end)) {
					for (k = b; k < e; k++)
						pic.band[k % pic.nb] = k;
					scr_bands++;
					scr_slice_rows += (unsigned long) n;
				}
			}
			cur = was;
			return;
		}
		pic_make(y0, y1, pf_ms() + SLICE_MS);
	}
	cur = was;
}
#else
static int pic_keep;
#endif

/* the next slice of the window's due drawn: its top rows, through the
   window's rectangle list; whole when sync_draw says so */
static void draw_due(void)
{
	unsigned long t0 = pf_ms(), end;
	int took, whole, band_n;
	if (cur->due.w <= 0 || cur->due.h <= 0)
		return;
	if (cur->h <= 0 || cur->iconified || shown() == NULL) {
		cur->due.w = 0;
		return;
	}
#ifndef EW_ST
	if (pic_use()) {
		/* (taking them, the heap tried at each size on a stock Falcon,
		   a turn of its own: with the drawing it was 105 ms of its 100) */
		if (pic_fresh && !sync_draw) {
			pic_fresh = 0;
			return;
		}
		pic_fresh = 0;
		draw_due_kept();
		return;
	}
#endif
	gap_tag("draw");
	took = screen_lock();
	graf_mouse(M_OFF, 0);
	font_sys_push();
	/* the slice ends SLICE_MS after the event that began the stretch
	   (what the event did before counts), a few rows at least; drawn
	   from a dialog's loop or a held button's (no event of the main
	   loop's for a while): a slice of its own */
	{
		long since = (long) (t0 - ui_event_at);
		int slice = cur->due_big && fast_machine() ? SLICE_BIG : SLICE_MS;
		end = since < 0 || since > 500 ? t0 + slice : ui_event_at + slice;
		if (piece) {
			/* (a piece of a long draw: within PIECE_MS of the turn's
			   event, what the turn did before counted; a band at least) */
			end = (since < 0 || since > 500 ? t0 : ui_event_at) + PIECE_MS;
			if ((long) (end - t0) < 10)
				end = t0 + 10;
		}
	}
	whole = sync_draw || (!cur->due_scroll &&
		(long) cur->due.w * cur->due.h <= (fast_machine() ? DUE_WHOLE : DUE_WHOLE_STOCK));
	band_n = 0;
	while (cur->due.w > 0 && cur->due.h > 0) {
		GRECT band, r;
		unsigned long b0 = pf_ms(), dt;
		long left = (long) (end - b0), n;
		long full;
		if (left < 4)
			left = 4;
		full = left * 256 / rcost();
		/* (a piece's band sized for nine tenths of the time left: rows
		   a little dearer than the average, after lighter ones, made
		   the last band one past its slice, the ST's home page
		   155 + 150 ms drawn as one of 305, 1.17. Whether another band
		   begins is told by all the time left, as before: told by the
		   nine tenths, each piece of the ST's page's end left 45 ms of
		   its slice and the page came a piece later, +15 to +35 ms) */
#ifdef EW_ST
		n = full;	/* (the ST's as 1.16's: its pieces are 280 ms, and the
				   nine tenths moved where they end, its scrolls' rows
				   +15 to +65 ms; its home page's overshoot was the
				   division a letter, gone) */
#else
		n = piece ? full * 9 / 10 : full;
#endif
		/* (16 rows at least, a line of text: thinner bands each went
		   through every line they crossed again, its letters looked up
		   and clipped, eight times over at 2 rows; a piece's 8, and none
		   begun after the first that its time hasn't room for: an ST's 16
		   rows were 100 to 150 ms) */
		if (piece && band_n > 0 && full < PIECE_BAND)
			break;
		if (n < (piece ? PIECE_BAND : BAND_MIN))
			n = piece ? PIECE_BAND : BAND_MIN;
#ifdef BAND_MAX
		if (n > BAND_MAX)
			n = BAND_MAX;
#endif
		if (whole)
			n = cur->due.h;
		band.x = (short) (cur->r_page.x + cur->due.x);
		band.y = (short) (cur->r_page.y + cur->due.y);
		band.w = cur->due.w;
		band.h = (short) (n < cur->due.h ? n : cur->due.h);
		wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
		while (r.w > 0 && r.h > 0) {
			GRECT c = r;
			if (rect_and(&c, &band)) {
				clip_on(&c);
				draw_page(&c);
			}
			wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
		}
		cur->due.y += band.h;
		cur->due.h -= band.h;
		band_n++;
		scr_slice_rows += (unsigned long) band.h;
		scr_bands++;
		/* what a row took, as an average of the last bands' (a tick
		   is 5 ms: bands of less are counted with the next) */
		dt = pf_ms() - b0;
		if (band.h >= BAND_MIN && (dt >= 10 || band.h >= 64)) {
			/* (more at once, so that the next slice isn't long too;
			   less as an average) */
			long c = (long) (dt * 256 / band.h);
			row_cost_seen(c);
		}
		if (!sync_draw && (long) (pf_ms() - end) >= 0)
			break;
	}
	if (cur->due.h <= 0)
		cur->due_scroll = 0;
	clip_off();
	graf_mouse(M_ON, 0);
	press_update_end(took);
	scr_ms_slice += pf_ms() - t0;
}

void win_sync(int on)
{
	sync_draw += on ? 1 : -1;
}

int win_due(void)
{
	ewin *w;
	for (w = wins; w != NULL; w = w->next)
		if ((w->due.w > 0 && w->due.h > 0) || w->due_bars)
			return 1;
	return 0;
}

static void sliders(void);

/* the bars kept for this turn: a turn of their own */
static void draw_due_bars(void)
{
	GRECT a = cur->work;
	int which = cur->due_bars;
	if (cur->h <= 0 || cur->iconified) {
		cur->due_bars = 0;
		return;
	}
	if (which & 8) {
		/* the title, a turn of its own (the AES draws the title bar
		   again: 50 ms of a stock Falcon under TOS 4.04, the speed rig,
		   31 Oct 2026) */
		cur->due_bars &= ~8;
		gap_tag("title");
		win_title();
		return;
	}
	if (!(which & 3)) {
		/* the sliders, a turn of their own (the AES draws each again:
		   55 to 75 ms of a stock Falcon for a new page's) */
		cur->due_bars = 0;
		gap_tag("sliders");
		sliders();
		return;
	}
	cur->due_bars &= 4 | 16;
	if (!(which & 2)) {
		a = cur->r_stat;
		a.h -= rib_rows();
	}
	defer_draw++;
	redraw(&a, 1);
	defer_draw--;
}

/* what the window's due takes to draw, by the rows drawn so far (rcost) */
static long due_ms(const ewin *w)
{
	return (long) w->due.h * rcost_hi() / 256 * w->due.w / (w->r_page.w > 0 ? w->r_page.w : 1);
}

/* EWEB.PRG draws whole, as 0.69 (Erez, 4 Nov 2026: whole until a page in
   pieces finishes no later than drawn whole); the ST edition in pieces
   (Erez, 7 Nov 2026: "lets do this only for the ST": its window waited
   3.3 s on the news page whole, 0.76 in pieces, the page done 12 to 17 %
   later). The speed build's DRAWWHOLE=1 and DRAWPIECES=1 measure the
   other way */
#ifdef EW_ST
int win_whole_only = 0;
#else
int win_whole_only = 1;
#endif
static long whole_ms = -1;

void win_draw_due(void)
{
	/* each window's in this turn: its title and bars, its page's rows, a
	   scroll's sliders after them; whole where it takes WHOLE_MS or less
	   (Erez, 4 Nov 2026: drawing is not a job sliced between turns), else
	   a piece of its page's rows, the rest at the next turns */
	ewin *was = cur, *w;
	for (w = wins; w != NULL; w = w->next) {
		int k, long_draw;
		cur = w;
		if (w->due.w > 0 && w->due.h > 0 && w->due_since == 0)
			w->due_since = pf_ms() | 1;
		/* (over WHOLE_MS by the dearest rows lately: in pieces, from its
		   first to its last; else whole) */
		long_draw = w->due.w > 0 && w->due.h > 0 && !win_whole_only && due_ms(w) > WHOLE_MS;
		sync_draw++;
		for (k = 0; k < 16; k++) {	/* (each step clears what it drew) */
			if (w->due_bars & ~16)
				draw_due_bars();
			else if (w->due.w > 0 && w->due.h > 0) {
				if (long_draw) {
					sync_draw--;
					piece++;
					draw_due();
					piece--;
					sync_draw++;
					long_draw = 0;
					break;	/* (a piece: the rest at the next turns) */
				} else {
					draw_due();
				}
			} else if (w->due_bars)
				draw_due_bars();	/* (a scroll's sliders, after its rows) */
			else
				break;
		}
		sync_draw--;
		if (w->due_since != 0 && !(w->due.w > 0 && w->due.h > 0)) {
			/* (its page's rows all drawn: the time from when they were
			   first met, whole or in pieces, for the speed rig) */
			whole_ms = (long) (pf_ms() - w->due_since);
			w->due_since = 0;
		}
	}
	cur = was;
}

/* area of the window, through its rectangle list: its bars at once, its
   page in slices (draw_due) */
static void redraw(const GRECT *area, int parts)
{
	CODE_PAD((uintptr_t) area == 1, CP_WIN_REDRAW);
	GRECT r, a, pg;
	int paged = 0;
	if (cur->h <= 0)
		return;
	if (cur->iconified) {
		icon_window(area);
		return;
	}
	a = area ? *area : cur->work;
	if (!rect_and(&a, &cur->work))
		return;
	if (quiet_bars)
		parts &= ~1;
	if ((parts & 2) && shown() != NULL) {
		pg = cur->r_page;
		paged = rect_and(&pg, &a);
#ifndef EW_ST
		if (!pic_keep && pic.w == cur)
			pic_forget();	/* (its look changed: the kept bands with it) */
#endif
		due_add(&a);
		parts &= ~2;
	}
	if (parts) {
		int took;
		gap_tag(parts & 2 ? "draw" : "draw bars");
		took = screen_lock();
		graf_mouse(M_OFF, 0);
		font_sys_push();	/* (the system font at its size: a dialog may have left another) */
		wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
		while (r.w > 0 && r.h > 0) {
			GRECT c = r;
			if (rect_and(&c, &a)) {
				clip_on(&c);
				if (parts & 1)
					draw_bars(&c);
				if (parts & 2)
					draw_page(&c);
			}
			wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
		}
		clip_off();
		graf_mouse(M_ON, 0);
		press_update_end(took);
	}
	/* a slice of what is due at once only for a redraw of the page (a
	   window uncovered); the bars' alone leave the page to the turns
	   (the status bar set as the news page's pictures ended drew three
	   slices in its stretch: 130 ms of a stock Falcon, the speed rig,
	   31 Oct 2026) */
	if (paged && (!defer_draw || sync_draw))
		draw_due();
}

void win_redraw(const GRECT *area)
{
	redraw(area, 3);
}

void win_redraw_page(void)
{
	redraw(&cur->r_page, 2);
}

void win_toolbar(void)
{
	redraw(&cur->r_tool, 1);
}

static void redraw_addr(void)
{
	redraw(&cur->r_addr, 1);
}

/* ---------------------------------------------------------------- scrolling */

int32_t win_page_w(void)
{
	return cur->r_page.w > 0 ? cur->r_page.w : 1;
}

int32_t win_page_h(void)
{
	return cur->r_page.h;
}

int32_t win_top(void)
{
	return cur->top;
}

void win_page_area(short *x, short *y, short *w, short *h)
{
	*x = cur->r_page.x;
	*y = cur->r_page.y;
	*w = cur->r_page.w;
	*h = cur->r_page.h;
}

static const page *shown(void);

static int32_t max_top(void)
{
	int32_t h = shown() ? shown()->height : 0, m = h - cur->r_page.h;
	return m > 0 ? m : 0;
}

/* how far it scrolls sideways */
static int32_t max_left(void)
{
	int32_t w = shown() ? shown()->right : 0, m = w - cur->r_page.w;
	return m > 0 ? m : 0;
}

static void sliders(void)
{
	const page *p = shown();
	int32_t h = p ? p->height : 0, m = max_top(), w = p ? p->right : 0, mw = max_left();
	short size = (short) (h > cur->r_page.h ? (int32_t) ((int64_t) 1000 * cur->r_page.h / h) : 1000);
	short wsize = (short) (w > cur->r_page.w ? (int32_t) ((int64_t) 1000 * cur->r_page.w / w) : 1000);
	short v[4];
	static const short what[4] = { WF_VSLSIZE, WF_VSLIDE, WF_HSLSIZE, WF_HSLIDE };
	int k;
	if (cur->h <= 0 || cur->iconified)
		return;
	v[0] = size < 30 ? 30 : size;
	v[1] = (short) (m > 0 ? (int32_t) ((int64_t) 1000 * cur->top / m) : 0);
	v[2] = wsize < 30 ? 30 : wsize;
	v[3] = (short) (mw > 0 ? (int32_t) ((int64_t) 1000 * cur->left / mw) : 0);
	/* only what changed: the AES draws a slider again at each (a line
	   scrolled set all four, 4 of a stock Falcon's 50 ms) */
	for (k = 0; k < 4; k++)
		if (!cur->sl_set || v[k] != cur->sl[k]) {
			wind_set(cur->h, what[k], v[k], 0, 0, 0);
			cur->sl[k] = v[k];
		}
	cur->sl_set = 1;
}

/* the window is in front and nothing covers it: one rectangle */
static int all_visible(void)
{
	GRECT r;
	short t, d;
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	if (t != cur->h)
		return 0;
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	return r.x == cur->work.x && r.y == cur->work.y && r.w == cur->work.w && r.h == cur->work.h;
}

/* the whole page drawn now, in this stretch (a scroll while the last
   one's rows are still due) */
static void redraw_now(void)
{
	/* (whole where the window takes WHOLE_MS or less; else in pieces by
	   the main loop: a held key's window drawn here was 935 ms of a stock
	   Falcon's stretch, the speed rig) */
	int whole = win_whole_only || (long) cur->r_page.h * rcost_hi() / 256 <= WHOLE_MS;
	if (whole)
		sync_draw++;
	pic_keep++;	/* (a scroll's: the look is the same) */
	win_redraw_page();
	pic_keep--;
	if (whole)
		sync_draw--;
}

/* the last scroll: its window and when its key, click or message came */
static ewin *scroll_w;
static unsigned long scroll_t0;

/* keys already waiting taken together (main.c, an arrow held): their
   scrolls only move the window's place, and one scroll from where it was
   to where they left it is made at the end, a copy and its new rows once
   (each a copy of its own made 16 repeats 600 ms of a stock Falcon's
   before anything was drawn, the speed rig's Falcon-14) */
static int scroll_batch;
static ewin *batch_w;
static int32_t batch_top;

void win_scroll_batch(int on)
{
	if (on) {
		scroll_batch = 1;
		batch_w = NULL;
		return;
	}
	scroll_batch = 0;
	if (batch_w != NULL) {
		ewin *was = cur, *w;
		for (w = wins; w != NULL && w != batch_w; w = w->next)
			;
		if (w != NULL && batch_top != w->top) {
			int32_t to = w->top;
			cur = w;
			w->top = batch_top;
			win_scroll_to(to);
		}
		cur = was;
		batch_w = NULL;
	}
}

void win_scroll_to(int32_t y)
{
	int32_t m = max_top(), dy;
	CODE_PAD(y == -123456789L, CP_WIN_SCROLL_TO);
	if (y > m)
		y = m;
	if (y < 0)
		y = 0;
	dy = y - cur->top;
	if (dy == 0)
		return;
	if (scroll_batch && (batch_w == NULL || batch_w == cur)) {
		if (batch_w == NULL) {
			batch_w = cur;
			batch_top = cur->top;
		}
		cur->top = y;
		return;
	}
	cur->top = y;
	cur->went_up = dy < 0;
	scroll_w = cur;
	scroll_t0 = ui_event_at;
	if (br.pv_p == NULL)
		br_scrolled(&br, cur->top);	/* (a preview's place isn't the page's) */
	/* the sliders after the page has moved and its new rows are in: a
	   turn of their own (with them a line scrolled was the AES's 20 ms
	   and the copy's 30 in one, 55 of its 50 on a stock Falcon; while a
	   key is held they follow when it is let go) */
	cur->due_bars |= 16;
	if (cur->iconified || cur->h <= 0)
		return;
#ifndef EW_ST
	if (pic_use() && (fast_machine() || !((dy < 0 ? -dy : dy) < cur->r_page.h && all_visible() &&
	    cur->r_page.y + cur->r_page.h <= scr_h && cur->r_page.x + cur->r_page.w <= scr_w))) {
		/* (on a stock Falcon or a TT without TT RAM a step within the
		   window is the copy on the screen below, the rows it brings in
		   put there from the kept bands at once after: the window's
		   copy from them is 35 ms of its 50 for a line) */
		/* the window's rows kept off the screen: put there in one copy,
		   a line or a page alike. Not all kept: made off the screen at
		   the next turns and put there whole (the window stays as it
		   was meanwhile); at once while the last scroll's are still
		   being made (a key held: each step shown whole) */
		unsigned long t0;
		int took;
		if (!pic_kept(cur->top, cur->top + cur->r_page.h)) {
			int pending = cur->due.w > 0 && cur->due.h > 0;
			cur->due.x = cur->due.y = 0;
			cur->due.w = cur->r_page.w;
			cur->due.h = cur->r_page.h;
			cur->due_big = 0;
			cur->due_scroll = 1;
			/* (a held key's step over WHOLE_MS made here was 435 to 880
			   ms of a stock Falcon's stretch: in pieces by the main
			   loop instead, the guidelines' Speed) */
			if (!pending || sync_draw || (!win_whole_only && due_ms(cur) > WHOLE_MS))
				return;
			sync_draw++;
			pic_make(cur->top, cur->top + cur->r_page.h, pf_ms());
			sync_draw--;
		}
		t0 = pf_ms();
		took = screen_lock();
		gap_tag("scroll copy");
		graf_mouse(M_OFF, 0);
		font_sys_push();
		pic_put(&cur->r_page);
		graf_mouse(M_ON, 0);
		press_update_end(took);
		cur->due.w = 0;
		cur->due_scroll = 0;
		scr_ms_copy += pf_ms() - t0;
		return;
	}
#endif
	if ((dy < 0 ? -dy : dy) < cur->r_page.h && all_visible() &&
	    cur->r_page.y + cur->r_page.h <= scr_h && cur->r_page.x + cur->r_page.w <= scr_w) {
		/* what stays on the screen moves; only the new rows are drawn */
		short pxy[8], d = (short) (dy < 0 ? -dy : dy);
		unsigned long t0;
		GRECT fresh = cur->r_page;
		/* what the last scroll brought in not drawn yet (a held arrow or
		   key: its messages come one on another, and the main loop's
		   turn that draws them never comes): drawn whole first, else
		   the copy moved the old rows along again and again, the same
		   lines repeated down the window till it was let go (Erez, 1
		   Nov 2026); more than that due (a page being drawn in
		   slices): no copy, the window drawn whole from its new place */
		if (cur->due.w > 0 && cur->due.h > 0 && !sync_draw) {
			/* (and over WHOLE_MS: a held key's batch moves hundreds of
			   rows, and what it left due drawn here was 515 to 645 ms of
			   a stock Falcon's stretch: the pieces' instead) */
			if (cur->due.h > 2 * d + BAND_MIN || (!win_whole_only && due_ms(cur) > WHOLE_MS)) {
				redraw_now();
				return;
			}
			/* (from where the page was: the copy moves it after) */
			cur->top -= dy;
			sync_draw++;
			draw_due();
			sync_draw--;
			cur->top += dy;
		}
		wind_update(BEG_UPDATE);
		if (!all_visible()) {
			/* (covered meanwhile: the check made again under the
			   lock, the family's rule, the hub 13 Dec 2026; the
			   window drawn through its rectangles instead) */
			wind_update(END_UPDATE);
			redraw_now();
			return;
		}
		graf_mouse(M_OFF, 0);
		clip_on(&cur->r_page);
		pxy[0] = pxy[4] = cur->r_page.x;
		pxy[2] = pxy[6] = cur->r_page.x + cur->r_page.w - 1;
		if (dy > 0) {
			pxy[1] = cur->r_page.y + d;
			pxy[3] = cur->r_page.y + cur->r_page.h - 1;
			pxy[5] = cur->r_page.y;
			pxy[7] = cur->r_page.y + cur->r_page.h - 1 - d;
			fresh.y = cur->r_page.y + cur->r_page.h - d;
		} else {
			pxy[1] = cur->r_page.y;
			pxy[3] = cur->r_page.y + cur->r_page.h - 1 - d;
			pxy[5] = cur->r_page.y + d;
			pxy[7] = cur->r_page.y + cur->r_page.h - 1;
		}
		fresh.h = d;
		gap_tag("scroll copy");
		t0 = pf_ms();
		scr_rows(vdi_h, pxy);	/* (by the CPU on TOS's screen: common's, the guidelines' Speed) */
		scr_ms_copy += pf_ms() - t0;
		clip_off();
		graf_mouse(M_ON, 0);
		wind_update(END_UPDATE);
		due_moved(0, -dy);	/* (what was still to draw moved too) */
		due_add(&fresh);
		/* the rows that came in at the main loop's next turn (a band
		   of a few rows took a stock Falcon 25 ms on the news page, an
		   ST 120: the key's stretch is the copy, 30 and 50 ms); now
		   in a loop of its own (a drag that scrolls) */
		if (sync_draw)
			draw_due();
		return;
	}
	/* a step of a page or more: the window from its new place, in slices;
	   but whole at once while the last one is still being drawn (a page
	   key or the bar's track held: each step's slices began again at the
	   top, the window's top drawn at each place and its rest never, Erez's
	   jumpy Page Up and Down, 1 Nov 2026) */
	if (cur->due.w > 0 && cur->due.h > 0 && !sync_draw) {
		redraw_now();
		return;
	}
	defer_draw++;
	pic_keep++;
	win_redraw_page();
	pic_keep--;
	defer_draw--;
}

void win_scroll_by(int32_t dy)
{
	win_scroll_to(cur->top + dy);
}

/* sideways, to column x: what stays on the screen moves, as up and down */
static void scroll_x_to(int32_t x)
{
	int32_t m = max_left(), dx;
	CODE_PAD(x == -123456789L, CP_WIN_SCROLL_X_TO);
	if (x > m)
		x = m;
	if (x < 0)
		x = 0;
	dx = x - cur->left;
	if (dx == 0)
		return;
	cur->left = x;
	sliders();
	log_event("sideways %ld of %ld", (long) cur->left, (long) m);
	if (cur->iconified || cur->h <= 0)
		return;
	if ((dx < 0 ? -dx : dx) < cur->r_page.w && all_visible() &&
	    cur->r_page.y + cur->r_page.h <= scr_h && cur->r_page.x + cur->r_page.w <= scr_w) {
		MFDB s;
		short pxy[8], d = (short) (dx < 0 ? -dx : dx);
		GRECT fresh = cur->r_page;
		memset(&s, 0, sizeof s);
		if (cur->due.w > 0 && cur->due.h > 0 && !sync_draw) {
			/* (as up and down: the last step's columns first) */
			if (cur->due.w > 2 * d + BAND_MIN) {
				redraw_now();
				return;
			}
			cur->left -= dx;
			sync_draw++;
			draw_due();
			sync_draw--;
			cur->left += dx;
		}
		wind_update(BEG_UPDATE);
		if (!all_visible()) {
			/* (covered meanwhile: the check made again under the
			   lock, the family's rule, the hub 13 Dec 2026; the
			   window drawn through its rectangles instead) */
			wind_update(END_UPDATE);
			redraw_now();
			return;
		}
		graf_mouse(M_OFF, 0);
		clip_on(&cur->r_page);
		pxy[1] = pxy[5] = cur->r_page.y;
		pxy[3] = pxy[7] = cur->r_page.y + cur->r_page.h - 1;
		if (dx > 0) {
			pxy[0] = cur->r_page.x + d;
			pxy[2] = cur->r_page.x + cur->r_page.w - 1;
			pxy[4] = cur->r_page.x;
			pxy[6] = cur->r_page.x + cur->r_page.w - 1 - d;
			fresh.x = cur->r_page.x + cur->r_page.w - d;
		} else {
			pxy[0] = cur->r_page.x;
			pxy[2] = cur->r_page.x + cur->r_page.w - 1 - d;
			pxy[4] = cur->r_page.x + d;
			pxy[6] = cur->r_page.x + cur->r_page.w - 1;
		}
		fresh.w = d;
		vro_cpyfm(vdi_h, 3, pxy, &s, &s);
		clip_off();
		graf_mouse(M_ON, 0);
		wind_update(END_UPDATE);
		due_moved(-dx, 0);
		due_add(&fresh);
		if (sync_draw)
			draw_due();
		return;
	}
	if (cur->due.w > 0 && cur->due.h > 0 && !sync_draw) {
		redraw_now();	/* (as up and down) */
		return;
	}
	defer_draw++;
	win_redraw_page();
	defer_draw--;
}

static int32_t col_step(void)
{
	return gl_wchar * 4;
}

/* a picture came: the part of the page from y0 to y1 drawn again, where
   it is in the window */
void win_page_drawn(int32_t y0, int32_t y1)
{
	GRECT r = cur->r_page;
	int32_t a = y0 - cur->top, b = y1 - cur->top;
#ifndef EW_ST
	if (pic.w == cur)
		pic_forget_rows(y0, y1);	/* (kept off the window too) */
#endif
	if (cur->h <= 0 || cur->iconified || b <= 0 || a >= cur->r_page.h)
		return;
	if (a < 0)
		a = 0;
	if (b > cur->r_page.h)
		b = cur->r_page.h;
	r.y = (short) (cur->r_page.y + a);
	r.h = (short) (b - a);
	redraw(&r, 2);
}

/* the page laid out again (its pictures' sizes came): the same place on
   it, all drawn */
void win_page_relaid(void)
{
	win_page_relaid_at(cur->top);
}

/* the page laid out again where it is (another text size): its place
   kept, within its new height and width; drawn by the caller */
void win_page_clamp(void)
{
	if (cur->top > max_top())
		cur->top = max_top();
	if (cur->left > max_left())
		cur->left = max_left();
	br_scrolled(&br, cur->top);
	sliders();
}

/* the window as a relayout found it (br_relaying): a word for each band
   of RL_BAND rows of what it showed (cv_bands_sum), to draw again only the
   bands whose word changes (a frame or a picture come: the news page's
   iframe drew the window whole again, 3.1 s of an ST's, 0.5 of a stock
   Falcon's, the speed rig of 4 Nov 2026) */
#define RL_BAND 8
#define RL_MAX 160
static struct {
	ewin *w;
	const doc *d;
	int32_t top, left;
	short pw, ph;
	int n;
	uint32_t sum[RL_MAX];
} rl;

static const void *rl_pic(void *img, int32_t w, int32_t h)
{
	return img_have(img, w, h);
}

static void rl_sums(const page *p, uint32_t *out, int n)
{
	/* (in one pass: a band at a time, each item's word made in every band
	   of it, "relayout: pictures shown" was 215 ms in 4 parts of the stock
	   Falcon, 0.69's 130 in 2) */
	cv_bands_sum(p, cur->top, n, RL_BAND, cur->left, cur->left + cur->r_page.w, rl_pic, out);
}

void win_relaying(browser *b, const page *old)
{
	ewin *was = cur, *w;
	rl.w = NULL;
	for (w = wins; w != NULL && &w->b != b; w = w->next)
		;
	if (w == NULL)
		return;
	cur = w;
	if (!cur->iconified && cur->h > 0 && cur->r_page.h > 0 && shown() == old &&
	    (cur->r_page.h + RL_BAND - 1) / RL_BAND <= RL_MAX) {
		rl.n = (cur->r_page.h + RL_BAND - 1) / RL_BAND;
		rl_sums(old, rl.sum, rl.n);
		rl.w = cur;
		rl.d = old->d;
		rl.top = cur->top;
		rl.left = cur->left;
		rl.pw = cur->r_page.w;
		rl.ph = cur->r_page.h;
	}
#ifndef EW_ST
	if (pic.p == old) {
		/* (kept of a page about to go: not taken for its next, which may
		   be where it was) */
		pic_forget();
		pic.w = NULL;
		pic.p = NULL;
	}
#endif
	cur = was;
}

void win_page_relaid_at(int32_t y)
{
	cur->top = y;
	if (cur->top > max_top())
		cur->top = max_top();
	if (cur->top < 0)
		cur->top = 0;
	if (cur->left > max_left())
		cur->left = max_left();
	br_scrolled(&br, cur->top);
	if (rl.w == cur && shown() != NULL && shown()->d == rl.d && cur->top == rl.top && cur->left == rl.left &&
	    cur->r_page.w == rl.pw && cur->r_page.h == rl.ph && !cur->iconified) {
		/* only the bands of the window that changed */
		uint32_t now[RL_MAX];
		int k, a = -1, z = -1;
		rl_sums(shown(), now, rl.n);
		rl.w = NULL;
		for (k = 0; k < rl.n; k++)
			if (now[k] != rl.sum[k]) {
				if (a < 0)
					a = k;
				z = k;
			}
		cur->due_bars |= 4;
		if (a >= 0) {
			defer_draw++;
			win_page_drawn(cur->top + (int32_t) a * RL_BAND, cur->top + (int32_t) (z + 1) * RL_BAND);
			defer_draw--;
		}
		return;
	}
	rl.w = NULL;
	/* the sliders and the page at the next turns, not in the stretch the
	   layout ended (a picture's relayout, then the sliders and a slice,
	   were 105 ms of a stock Falcon: the speed rig, 31 Oct 2026) */
	cur->due_bars |= 4;
	defer_draw++;
	win_redraw_page();
	defer_draw--;
}

static int32_t line_step(void)
{
	return gl_hchar * 3;
}

/* ---------------------------------------------------------------- titles and status */

void win_title(void)
{
	char t[sizeof cur->title], a[140];
	if (br.title[0]) {
		atari_text(br.title, a, sizeof a);
		snprintf(t, sizeof t, " EWeb - %s ", a);
	} else {
		snprintf(t, sizeof t, " EWeb ");
	}
	if (strcmp(t, cur->title) == 0)
		return;
	str_copy(cur->title, t, sizeof cur->title);
	if (cur->h > 0)
		wind_set_str(cur->h, WF_NAME, cur->title);
}


void win_status(const char *s)
{
	char t[sizeof cur->info];
	cur->at_rest = !*s;
	if (*s)
		snprintf(t, sizeof t, " %s", s);
	else if (br_refresh_note(&br, t + 1, (int) sizeof t - 1))
		t[0] = ' ';	/* "Going on to example.com in 5 s: Esc stays here." */
#ifndef EW_ST
	else if (br.needs_scripts)
		snprintf(t, sizeof t, " %s", BR_SCRIPTS_NOTE);	/* (one click on it runs them: win_mouse) */
#endif
	else if (br.security[0])
		snprintf(t, sizeof t, " Secure: %s", br.security);
	else
		t[0] = 0;
	if (strcmp(t, cur->info) == 0)
		return;
	str_copy(cur->info, t, sizeof cur->info);
	/* what the bar says now, for the rigs (a link's address without its
	   query, 7.3) */
	log_event("status %.*s", (int) strcspn(t + (t[0] == ' '), "?"), t + (t[0] == ' '));
	if (cur->h > 0 && !cur->iconified) {
		GRECT r = cur->r_stat;
		/* while a page is made, at the next turn: drawn in the middle
		   of its work it made a stretch of the work's and its own 40 to
		   60 ms (a stock Falcon's) */
		if (loading || quiet_bars) {
			cur->due_bars |= 1;
			return;
		}
		r.h -= rib_rows();
		redraw(&r, 1);
	}
}

#ifndef EW_ST
/* the Hebrew keyboard switched (F10): each window's info line again, its
   badge shown or gone (at the next turn while a page is made, as
   win_status's words) */
void win_hebrew_changed(void)
{
	ewin *was = cur, *w;
	for (w = wins; w != NULL; w = w->next) {
		GRECT r;
		if (w->h <= 0 || w->iconified)
			continue;
		cur = w;
		if (loading || quiet_bars) {
			cur->due_bars |= 1;
			continue;
		}
		r = cur->r_stat;
		r.h -= rib_rows();
		redraw(&r, 1);
	}
	cur = was;
}
#endif

void win_status_again(void)
{
	if (cur->at_rest)
		win_status("");
}

/* ---------------------------------------------------------------- the address field */

static void addr_show_cursor(void)
{
	short cols = addr_cols(), n = (short) strlen(cur->addr);
	if (cur->a_cur > n)
		cur->a_cur = n;
	if (cur->a_cur < cur->a_first)
		cur->a_first = cur->a_cur;
	if (cur->a_cur > cur->a_first + cols - 1)
		cur->a_first = cur->a_cur - cols + 1;
	if (cur->a_first < 0)
		cur->a_first = 0;
}

void win_address(const char *url)
{
	char a[sizeof cur->addr];
	atari_text(url, a, sizeof a);
	str_copy(cur->addr, a, sizeof cur->addr);
	cur->a_cur = (int) strlen(cur->addr);
	cur->a_first = 0;
	cur->a_all = 0;
	cur->a_focus = 0;
	if (cur->h > 0)
		redraw_addr();
}

static void ctl_blur(void);

void win_address_focus(int all)
{
	ctl_blur();
	cur->a_focus = 1;
	cur->a_all = all;
	cur->a_cur = (int) strlen(cur->addr);
	addr_show_cursor();
	if (all)
		cur->a_first = 0;
	redraw_addr();
}

int win_address_has_focus(void)
{
	return cur->a_focus;
}

static void addr_blur(void)
{
	if (!cur->a_focus)
		return;
	cur->a_focus = 0;
	cur->a_all = 0;
	cur->a_first = 0;
	redraw_addr();
}

static void addr_insert(const char *s, long n)
{
	long len = (long) strlen(cur->addr);
	if (cur->a_all) {
		cur->addr[0] = 0;
		len = 0;
		cur->a_cur = 0;
		cur->a_all = 0;
	}
	if (len + n >= (long) sizeof cur->addr)
		n = (long) sizeof cur->addr - 1 - len;
	if (n <= 0)
		return;
	memmove(cur->addr + cur->a_cur + n, cur->addr + cur->a_cur, len - cur->a_cur + 1);
	memcpy(cur->addr + cur->a_cur, s, n);
	cur->a_cur += (int) n;
}

/* a letter typed at the field's end: only its cell and the cursor after
   it drawn, through the window's rectangles (the whole field took an ST
   75 ms a letter, more than a key's 50: the guidelines' Speed); 0 when
   the field must be drawn whole */
static int addr_letter(int i)
{
	GRECT r, cell;
	short x = cur->r_addr.x + gl_wchar / 2 + (i - cur->a_first) * gl_wchar, y = cur->r_addr.y + 2;
	if (cur->h <= 0 || cur->iconified || i < cur->a_first || x + gl_wchar >= cur->r_addr.x + cur->r_addr.w - 1)
		return 0;
	cell.x = x;
	cell.y = y;
	cell.w = gl_wchar + 1;	/* (the letter, and the cursor's column after it) */
	cell.h = gl_hchar;
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	font_sys_push();
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	while (r.w > 0 && r.h > 0) {
		GRECT c = r;
		if (rect_and(&c, &cell)) {
			clip_on(&c);
			fill(&cell, 0);
			text_at(x, y, cur->addr + i, 1, 1, TX_LTR | TX_WHITE);
			line_col(x + gl_wchar, y, x + gl_wchar, y + gl_hchar - 1, 1);
		}
		wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
	}
	clip_off();
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
	return 1;
}

/* a key for the address field: 1 when taken */
static int addr_key(short kstate, short key)
{
	short scan = KEY_SCAN(key);
	unsigned char c = key_char(kstate, key);	/* (the Hebrew keyboard's when it is on) */
	int len = (int) strlen(cur->addr), shift = (kstate & (K_LSHIFT | K_RSHIFT)) != 0;
	if (key_ctrl(kstate, key)) {
		switch (scan) {
		case 0x1e:		/* ^A: all of it */
			cur->a_all = 1;
			break;
		case 0x2e:		/* ^C */
			win_clip(CLIP_COPY);
			return 1;
		case 0x2d:		/* ^X */
			win_clip(CLIP_CUT);
			return 1;
		case 0x2f:		/* ^V */
			win_clip(CLIP_PASTE);
			return 1;
		default:
			return 0;
		}
	} else if (scan == 0x1c || scan == 0x72) {	/* Return, Enter */
		char t[sizeof cur->addr];
		long n;
		char *u = atari_to_utf8(cur->addr, (long) strlen(cur->addr), &n);
		str_copy(t, u ? u : cur->addr, sizeof t);
		free(u);
		addr_blur();
		go(t);
		return 1;
	} else if (scan == 0x0f) {			/* Tab: the keyboard to the page */
		addr_blur();
		return 1;
	} else if (scan == 0x01) {			/* Esc: the page's address back, as every browser's (3.5) */
		win_address(br.url);
		win_address_focus(1);
		return 1;
	} else if (scan == 0x4b) {			/* Left */
		if (cur->a_all)
			cur->a_cur = 0;
		else if (cur->a_cur > 0)
			cur->a_cur--;
		cur->a_all = 0;
	} else if (scan == 0x4d) {			/* Right */
		if (cur->a_all)
			cur->a_cur = len;
		else if (cur->a_cur < len)
			cur->a_cur++;
		cur->a_all = 0;
	} else if (scan == 0x47) {			/* ClrHome: the start, with Shift the end */
		cur->a_cur = shift ? len : 0;
		cur->a_all = 0;
	} else if (scan == 0x0e) {			/* Backspace */
		if (cur->a_all) {
			cur->addr[0] = 0;
			cur->a_cur = 0;
			cur->a_all = 0;
		} else if (cur->a_cur > 0) {
			memmove(cur->addr + cur->a_cur - 1, cur->addr + cur->a_cur, len - cur->a_cur + 1);
			cur->a_cur--;
		}
	} else if (scan == 0x53) {			/* Delete */
		if (cur->a_all) {
			cur->addr[0] = 0;
			cur->a_cur = 0;
			cur->a_all = 0;
		} else if (cur->a_cur < len) {
			memmove(cur->addr + cur->a_cur, cur->addr + cur->a_cur + 1, len - cur->a_cur);
		}
	} else if (c >= 0x20 && c != 0x7f) {
		char s = (char) c;
		int end = !cur->a_all && cur->a_cur == len, first = cur->a_first;
		addr_insert(&s, 1);
		addr_show_cursor();
		if (end && cur->a_first == first && cur->a_cur == len + 1 && addr_letter(len))
			return 1;
	} else {
		return 0;
	}
	addr_show_cursor();
	redraw_addr();
	return 1;
}

/* ---------------------------------------------------------------- the page's forms */


/* a control's place on the screen, its frame too */
static int ctl_rect(const fctl *c, GRECT *r)
{
	const dl_item *it;
	if (br.p == NULL || (it = page_ctl_item(br.p, c)) == NULL)
		return 0;
	r->x = (short) (cur->r_page.x + it->x - cur->left - 1);
	r->y = (short) (cur->r_page.y + it->y - cur->top - 1);
	r->w = (short) (it->w + 2);
	r->h = (short) (it->h + 2);
	return 1;
}

static void ctl_redraw(const fctl *c)
{
	GRECT r;
	if (ctl_rect(c, &r) && rect_and(&r, &cur->r_page))
		redraw(&r, 2);
}

/* the window scrolled so that the control is in it */
static void ctl_show(const fctl *c)
{
	const dl_item *it;
	if (br.p == NULL || (it = page_ctl_item(br.p, c)) == NULL)
		return;
	if (page_reveal(br.p, c->n, it->y, it->h, 0))
		win_redraw_page();	/* (a box that scrolls it is in brought it into view) */
	if (it->y < cur->top)
		win_scroll_to(it->y - 8);
	else if (it->y + it->h > cur->top + cur->r_page.h)
		win_scroll_to(it->y + it->h - cur->r_page.h + 8);
	if (it->x < cur->left)
		scroll_x_to(it->x - 8);
	else if (it->x + it->w > cur->left + cur->r_page.w)
		scroll_x_to(it->x + it->w - cur->r_page.w + 8);
}


/* is c still one of the page's controls (a script may have taken it away) */
static int ctl_alive(const fctl *c)
{
	const fctl *k;
	const doc *d;
	int i;
	for (i = 0; (d = br_doc(&br, i)) != NULL; i++)	/* (the page's, its frames') */
		for (k = d->ctls; k != NULL; k = k->next)
			if (k == c)
				return 1;
	return 0;
}

void win_ctl_check(void)
{
	if (cur->f_focus != NULL && !ctl_alive(cur->f_focus)) {
		cur->f_focus = NULL;
		cur->typed = 0;
	}
}

/* a box ticked or an option chosen: input, then change */
static void choose_file(fctl *c);

static void ctl_events(fctl *c)
{
	ctl_event(c, "input");
	if (ctl_alive(c))
		ctl_event(c, "change");
}

static void ctl_blur(void)
{
	fctl *c = cur->f_focus;
	if (c == NULL)
		return;
	c->focus = 0;
	cur->f_focus = NULL;
	ctl_redraw(c);
	if (cur->typed) {
		cur->typed = 0;
		ctl_event(c, "change");
	}
}

static void addr_blur(void);

/* a click gave it the keyboard (focus_click): where it was clicked is in
   view, so the page stays where it is. Scrolled into view, live view's
   picture, three screens tall, went to its end, and the place clicked was
   worked out after the scroll: the Gateway's browser was clicked far below it,
   on the page's foot (Erez, 20 Nov 2026). Tab, a script's focus() and a
   label's text scroll it into view */
static char focus_click;

/* bytes that never run in ctl_focus and win_mouse, so that win.o's code
   after them stays at 1.22's places modulo 256 (the Makefile sets them;
   the speed pairs time the change, not where it moved the code) */
#ifndef CTL_FOCUS_PAD
#define CTL_FOCUS_PAD "0"
#endif
#ifndef WIN_MOUSE_PAD
#define WIN_MOUSE_PAD "0"
#endif

static void ctl_focus(fctl *c)
{
	if (cur->f_focus == c)
		return;
	if (c->kind > 200)	/* (never: CTL_FOCUS_PAD) */
		__asm__ __volatile__(".skip " CTL_FOCUS_PAD);
	ctl_blur();
	addr_blur();
	cur->f_focus = c;
	cur->typed = 0;
	c->focus = 1;
	if (!focus_click)
		ctl_show(c);
	ctl_redraw(c);
}

/* a new page: nothing of it has the keyboard (the page before may be
   gone; a page come back from Back may have been left with it) */
static void ctl_forget(void)
{
	fctl *c;
	const doc *d;
	int i;
	cur->f_focus = NULL;
	for (i = 0; (d = br_doc(&br, i)) != NULL; i++)
		for (c = d->ctls; c != NULL; c = c->next)
			c->focus = 0;
}

/* a form sent: the page it goes to replaces this one */
static void ctl_submit(fctl *from, fctl *by, int32_t x, int32_t y)
{
	if (cur->f_focus != NULL)
		cur->f_focus->focus = 0;
	cur->f_focus = NULL;
	submit(from, by, x, y);
}

/* a list's options in a pop-up, a screenful at a time */
static void choose(fctl *c, short mx, short my)
{
	short rows = (short) ((desk_h - 8) / (ch + 2)) - 2, n, k, r;
	int first = 0, i;
	char (*lab)[64];
	const char *items[64];
	if (rows > 60)
		rows = 60;
	if (rows < 4)
		rows = 4;
	if (c->nopt == 0 || (lab = malloc(64 * sizeof *lab)) == NULL)
		return;
	for (i = 0; i < c->nopt; i++)
		if (c->sel[i]) {
			first = i - rows / 2;
			break;
		}
	for (;;) {
		if (first > c->nopt - rows)
			first = c->nopt - rows;
		if (first < 0)
			first = 0;
		n = 0;
		if (first > 0) {
			items[n++] = "\x01 Earlier";
		}
		for (i = first; i < c->nopt && n < rows + (first > 0); i++) {
			char t[200], a[60];
			form_option_text(c->opt[i], t, sizeof t);
			atari_text(t, a, sizeof a);
			/* (popup_m's labels: the words, greyed or ticked; the UI
			   standards' D15) */
			snprintf(lab[n], sizeof lab[n], "%s%s", dn_attr(c->opt[i], "disabled") ? "~" : c->sel[i] ? "\x08" : "",
				 a[0] ? a : " ");
			items[n] = lab[n];
			n++;
		}
		k = n;
		if (i < c->nopt)
			items[n++] = "\x02 Later";
		r = popup_m(mx, my, items, n);
		if (r < 0)
			break;
		if (first > 0 && r == 0) {
			first -= rows;
			continue;
		}
		if (r == k) {
			first = i;
			continue;
		}
		form_choose(c, first + r - (first > 0));
		break;
	}
	free(lab);
	ctl_redraw(c);
}

/* a button, a box or a list clicked (or Space or Return on it) */
static void ctl_press(fctl *c, const dl_item *it, short mx, short my)
{
	if (c->disabled)
		return;
	switch (c->kind) {
	case FC_CHECKBOX:
		form_check(br_ctl_doc(&br, c), c);
		ctl_redraw(c);
		ctl_events(c);
		break;
	case FC_RADIO:
		form_check(br_ctl_doc(&br, c), c);
		win_redraw_page();	/* the rest of its group */
		ctl_events(c);
		break;
	case FC_SELECT:
		choose(c, mx, my);
		ctl_events(c);
		break;
	case FC_SUBMIT:
	case FC_IMAGE: {
		/* where on a picture, in its own pixels */
		int32_t x = 0, y = 0;
		if (c->kind == FC_IMAGE && it != NULL && br.zoom > 0) {
			x = (int32_t) (mx - cur->r_page.x + cur->left - it->x) * 1024 / br.zoom;
			y = (int32_t) (my - cur->r_page.y - (it->y - cur->top)) * 1024 / br.zoom;
			if (x < 0)
				x = 0;
			if (y < 0)
				y = 0;
		}
		ctl_submit(NULL, c, x, y);
		break;
	}
	case FC_RESET:
		form_reset(br_ctl_doc(&br, c), c->form);
		win_redraw_page();
		break;
	case FC_FILE:
		choose_file(c);
		break;
	}
}

/* a file control clicked: the file selector, from the folder of the last
   file chosen (EWeb's own folder the first time); the file chosen is the
   control's, its name shown, input and change for the page's scripts */
static void choose_file(fctl *c)
{
	static char path[256], name[64];
	char full[320], *p;
	short button = 0;
	int ok;
	if (!path[0])
		snprintf(path, sizeof path, "%s\\*.*", opt.workdir);
	ok = fsel_exinput(path, name, &button, "Choose a file to send");
	fsel_settle();
	if (!ok || !button || !name[0])
		return;
	str_copy(full, path, sizeof full);
	p = strrchr(full, '\\');
	if (p != NULL)
		p[1] = 0;
	if (strlen(full) + strlen(name) >= sizeof full)
		return;
	strcat(full, name);
	form_set_file(c, full);
	log_event("a file chosen for a control");	/* (not its name: the log has no field, 7.3) */
	ctl_redraw(c);
	ctl_events(c);
}

/* the text of the clipboard's first line (all of it into a textarea) */
static void ctl_paste(fctl *c)
{
	char *buf = malloc(4096), *u;
	long n;
	if (buf == NULL)
		return;
	n = clip_get(buf, 4096);
	if (n > 0) {
		if (c->kind != FC_TEXTAREA)
			clip_line(buf);
		u = atari_to_utf8(buf, (long) strlen(buf), &n);
		if (u != NULL) {
			form_insert(c, u, n);
			free(u);
		}
	}
	free(buf);
}

#ifndef EW_ST
/* the key's name and codes as a page's scripts see them (KeyboardEvent's
   key, keyCode; charCode for one that types a character): 0 for none */
static int key_named(short scan, unsigned char ch, char *name, size_t n, long *kc, long *cc)
{
	static const struct { short scan; const char *name; short code; } k[] = {
		{ 0x1c, "Enter", 13 }, { 0x72, "Enter", 13 }, { 0x0e, "Backspace", 8 }, { 0x53, "Delete", 46 },
		{ 0x0f, "Tab", 9 }, { 0x01, "Escape", 27 }, { 0x4b, "ArrowLeft", 37 }, { 0x48, "ArrowUp", 38 },
		{ 0x4d, "ArrowRight", 39 }, { 0x50, "ArrowDown", 40 }, { 0x47, "Home", 36 },
	};
	unsigned i;
	*cc = 0;
	for (i = 0; i < sizeof k / sizeof k[0]; i++)
		if (k[i].scan == scan) {
			str_copy(name, k[i].name, n);
			*kc = k[i].code;
			*cc = k[i].code == 13 ? 13 : 0;	/* (Enter's keypress too) */
			return 1;
		}
	if (ch >= 0x20 && ch != 0x7f) {
		unsigned long u = atari_to_uni(ch);
		if (u < 0x80) {
			name[0] = (char) u;
			name[1] = 0;
		} else if (u < 0x800 && n >= 3) {
			name[0] = (char) (0xc0 | (u >> 6));
			name[1] = (char) (0x80 | (u & 0x3f));
			name[2] = 0;
		} else if (n >= 4) {
			name[0] = (char) (0xe0 | (u >> 12));
			name[1] = (char) (0x80 | ((u >> 6) & 0x3f));
			name[2] = (char) (0x80 | (u & 0x3f));
			name[3] = 0;
		}
		/* (keydown's keyCode: a letter's capital, else the character) */
		*kc = (long) (u >= 'a' && u <= 'z' ? u - 32 : u);
		*cc = (long) u;
		return 1;
	}
	return 0;
}
#endif

static int ctl_key_take(short kstate, short key);

/* a key for the control with the keyboard: 1 when taken; told first to
   the page's scripts (keydown, a character's keypress: a listener may
   cancel it; keyup after: webdriveruniversity.com's to-do list adds its
   item at Return's keypress) */
static int ctl_key(short kstate, short key)
{
#ifndef EW_ST
	fctl *c = cur->f_focus;
	char name[12];
	long kc, cc;
	int r;
	if (c == NULL || br.d == NULL || br.d->js == NULL || key_ctrl(kstate, key) ||
	    !key_named(KEY_SCAN(key), key_char(kstate, key), name, sizeof name, &kc, &cc))
		return ctl_key_take(kstate, key);
	if (ctl_keyev(c, "keydown", name, kc, 0) || (cc && ctl_alive(c) && ctl_keyev(c, "keypress", name, cc, cc))) {
		if (ctl_alive(c))
			ctl_keyev(c, "keyup", name, kc, 0);
		return 1;
	}
	if (!ctl_alive(c) || cur->f_focus != c)
		return 1;	/* (a script took the field away, or the keyboard) */
	r = ctl_key_take(kstate, key);
	if (ctl_alive(c))
		ctl_keyev(c, "keyup", name, kc, 0);
	return r;
#else
	return ctl_key_take(kstate, key);
#endif
}

static int ctl_key_take(short kstate, short key)
{
	fctl *c = cur->f_focus;
	const dl_item *it = br.p ? page_ctl_item(br.p, c) : NULL;
	short scan = KEY_SCAN(key);
	unsigned char ch = key_char(kstate, key);	/* (the Hebrew keyboard's when it is on) */
	int shift = (kstate & (K_LSHIFT | K_RSHIFT)) != 0, typing = form_typed(c), changed = 0;

	if (it == NULL) {		/* no longer shown */
		ctl_blur();
		return 0;
	}
	if (key_ctrl(kstate, key)) {
		switch (scan) {
		case 0x2e: win_clip(CLIP_COPY); return 1;	/* ^C */
		case 0x2d: win_clip(CLIP_CUT); return 1;	/* ^X */
		case 0x2f: win_clip(CLIP_PASTE); return 1;	/* ^V */
		case 0x1e: return 1;				/* ^A: nothing to choose yet */
		}
		return 0;
	}
	switch (scan) {
	case 0x0f: {		/* Tab: the next control, with Shift the one before */
		fctl *n = c;
		do
			n = form_next(br_ctl_doc(&br, c), n, shift ? -1 : 1);	/* (in its own document) */
		while (n != NULL && page_ctl_item(br.p, n) == NULL);
		if (n != NULL) {
			ctl_focus(n);
		} else {
			ctl_blur();
			win_address_focus(1);
		}
		return 1;
	}
	case 0x01:		/* Esc: the keyboard back to the page */
		ctl_blur();
		return 1;
	case 0x1c:
	case 0x72:		/* Return, Enter */
		if (c->kind == FC_TEXTAREA) {
			changed = form_insert(c, "\n", 1);
			break;
		}
		if (typing || c->kind == FC_CHECKBOX || c->kind == FC_RADIO) {
			/* the form sent, as by its first button */
			int send;
			fctl *by = form_default(br_ctl_doc(&br, c), c, &send);
			if (send)
				ctl_submit(c, by, 0, 0);
			return 1;
		}
		ctl_press(c, it, (short) (cur->r_page.x + it->x - cur->left + 4), (short) (cur->r_page.y + it->y - cur->top + it->h));
		return 1;
	case 0x39:		/* Space: a button pressed, a box ticked */
		if (!typing) {
			ctl_press(c, it, (short) (cur->r_page.x + it->x - cur->left + 4), (short) (cur->r_page.y + it->y - cur->top + it->h));
			return 1;
		}
		break;
	}
	if (!typing)
		return 0;
	switch (scan) {
	case 0x4b:		/* Left */
		if (c->cur > 0) {
			c->cur--;
			while (c->cur > 0 && ((unsigned char) c->v[c->cur] & 0xc0) == 0x80)
				c->cur--;
		}
		changed = 1;
		break;
	case 0x4d:		/* Right */
		if (c->cur < c->len) {
			c->cur++;
			while (c->cur < c->len && ((unsigned char) c->v[c->cur] & 0xc0) == 0x80)
				c->cur++;
		}
		changed = 1;
		break;
	case 0x47:		/* ClrHome: the line's start, with Shift its end */
		c->cur = cv_ctl_line(it, c, shift ? CV_LINE_END : CV_LINE_START);
		changed = 1;
		break;
	case 0x48:		/* Up, Down: a textarea's lines */
	case 0x50:
		if (c->kind != FC_TEXTAREA)
			return 0;
		c->cur = cv_ctl_line(it, c, scan == 0x48 ? CV_UP : CV_DOWN);
		changed = 1;
		break;
	case 0x0e:		/* Backspace */
		changed = form_backspace(c);
		break;
	case 0x53:		/* Delete */
		changed = form_delete(c);
		break;
	default:
		if (ch >= 0x20 && ch != 0x7f) {
			/* the Atari's letter (Hebrew too) as UTF-8 */
			unsigned long u = atari_to_uni(ch);
			char b[4];
			int n;
			if (u < 0x80) {
				b[0] = (char) u;
				n = 1;
			} else if (u < 0x800) {
				b[0] = (char) (0xc0 | (u >> 6));
				b[1] = (char) (0x80 | (u & 0x3f));
				n = 2;
			} else {
				b[0] = (char) (0xe0 | (u >> 12));
				b[1] = (char) (0x80 | ((u >> 6) & 0x3f));
				b[2] = (char) (0x80 | (u & 0x3f));
				n = 3;
			}
			changed = form_insert(c, b, n);
			break;
		}
		return 0;
	}
	if (changed) {
		ctl_redraw(c);
		cur->typed = 1;
		ctl_event(c, "input");
	}
	return 1;
}

/* ---------------------------------------------------------------- the clipboard */

static int sel_now(void);

/* the selection's text, else the page's (page_copy_text), in the Atari's
   characters */
static char *page_text(long *n)
{
	pg_range r;
	uint32_t rgb;
	long k;
	char *u, *a;
	if (br.p == NULL)
		return NULL;
	u = page_copy_text(br.p, win_mark(&r, &rgb) ? &r : NULL, &k);
	if (u == NULL)
		return NULL;
	a = cs_to_atari(u, k, CS_UTF8, n);
	free(u);
	return a;
}

/* what a copy did, on the status line (the UI standards' D50: the
   family's two sentences, never an alert) */
static void clip_said(int ok)
{
	status(ok ? "Copied to the clipboard." : "Couldn't write the clipboard.");
}

void win_clip(int what)
{
	if (cur->f_focus != NULL && form_typed(cur->f_focus)) {
		fctl *c = cur->f_focus;
		if (what == CLIP_COPY || what == CLIP_CUT) {
			long n;
			char *a;
			if (c->kind == FC_PASSWORD)
				return;		/* a password stays where it is */
			a = cs_to_atari(c->v, c->len, CS_UTF8, &n);
			if (a != NULL) {
				clip_said(clip_put(a, n));
				free(a);
			}
			if (what == CLIP_CUT)
				form_set(c, "", 0);
		} else if (what == CLIP_PASTE) {
			ctl_paste(c);
		}
		ctl_redraw(c);
		return;
	}
	if (cur->a_focus) {
		long len = (long) strlen(cur->addr);
		if (what == CLIP_COPY || what == CLIP_CUT) {
			clip_said(clip_put(cur->addr, len));
			if (what == CLIP_CUT) {
				cur->addr[0] = 0;
				cur->a_cur = 0;
				cur->a_all = 0;
				redraw_addr();
			}
		} else if (what == CLIP_PASTE) {
			char buf[sizeof cur->addr];
			long n = clip_get(buf, sizeof buf);
			if (n > 0) {
				clip_line(buf);	/* the first line */
				addr_insert(buf, (long) strlen(buf));
				addr_show_cursor();
				redraw_addr();
			}
		}
		return;
	}
	if (what == CLIP_COPY) {
		long n;
		char *t = page_text(&n);
		if (t != NULL) {
			clip_said(clip_put(t, n));
			log_event("copied %ld bytes", n);
			free(t);
		}
	}
}

/* ---------------------------------------------------------------- find in page */

/* the text selected (dragged over, a word double-clicked, all of it, the
   words found): its two ends, where it was begun and where it goes to,
   kept as places in the page's text by the characters before them
   (page_text_index), so that it is the same text when the page has been
   laid out again (a picture came, the window was sized); on the page
   shown when it was made only */

#define SEL_RGB 0x99ccff		/* the selection's colour (Edit > Find's: yellow) */

static void sel_set(const pg_pos *from, const pg_pos *to, int found)
{
	cur->sel.at[0] = *from;
	cur->sel.at[1] = *to;
	cur->sel.on = from->item != to->item || from->off != to->off;
	cur->sel.found = found;
	cur->sel.ix[0] = cur->sel.ix[1] = -1;
	cur->sel.shows = br.shows;
	cur->sel.serial = br.p->serial;
	page_range(br.p, from, to, &cur->sel.r);
}

/* its ends as places in the text, once it is made */
static void sel_keep(void)
{
	if (cur->sel.on && cur->sel.ix[0] < 0) {
		cur->sel.ix[0] = page_text_index(br.p, &cur->sel.at[0]);
		cur->sel.ix[1] = page_text_index(br.p, &cur->sel.at[1]);
	}
}

/* the selection on the page shown, in its layout now: 0 none */
static int sel_now(void)
{
	if (!cur->sel.on || br.p == NULL || br.shows != cur->sel.shows)
		return 0;
	if (br.p->serial != cur->sel.serial) {
		int back = cur->sel.ix[0] > cur->sel.ix[1];
		if (cur->sel.ix[0] < 0 || !page_text_place(br.p, cur->sel.ix[0], back, &cur->sel.at[0]) ||
		    !page_text_place(br.p, cur->sel.ix[1], !back, &cur->sel.at[1])) {
			cur->sel.on = 0;
			return 0;
		}
		cur->sel.serial = br.p->serial;
		page_range(br.p, &cur->sel.at[0], &cur->sel.at[1], &cur->sel.r);
	}
	return 1;
}

/* the selection gone (a click on the page) */
static void sel_clear(void)
{
	if (sel_now()) {
		cur->sel.on = 0;
		win_redraw_page();
	}
	cur->sel.on = 0;
}

/* the selection marked on the screen (screen.c): 1, the stretch and its
   colour */
int win_pressed(void)
{
	return cur->pressed;
}

/* the link held down (1 + its index; 0: none), the old one's and the new
   one's runs drawn at once (the guidelines' 5.8: a press shown within
   50 ms, before anything else) */
static void link_press(int link1)
{
	int old = cur->pressed, k;
	long i;
	if (old == link1 || br.p == NULL)
		return;
	cur->pressed = link1;
	for (k = 0; k < 2; k++) {
		int l = k ? link1 : old;
		int32_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
		GRECT r;
		if (l == 0)
			continue;
		for (i = 0; i < br.p->nitems; i++) {
			const dl_item *d = &br.p->items[i];
			if (d->type != DL_TEXT || d->link != l || d->y + d->h <= cur->top ||
			    d->y >= cur->top + cur->r_page.h)
				continue;
			if (d->x < x0)
				x0 = d->x;
			if (d->y < y0)
				y0 = d->y;
			if (d->x + d->w > x1)
				x1 = d->x + d->w;
			if (d->y + d->h > y1)
				y1 = d->y + d->h;
		}
		if (x0 >= x1)
			continue;
		r.x = (short) (cur->r_page.x + x0 - cur->left);
		r.y = (short) (cur->r_page.y + y0 - cur->top);
		r.w = (short) (x1 - x0);
		r.h = (short) (y1 - y0);
		pressing++;	/* (shown while the button is held: screen_lock) */
		redraw(&r, 2);
		pressing--;
	}
}

int win_mark(pg_range *r, uint32_t *rgb)
{
	if (br.pv_p != NULL || !sel_now())	/* (a preview: the selection is the page's) */
		return 0;
	*r = cur->sel.r;
	*rgb = cur->sel.found ? 0xffff00 : SEL_RGB;
	return 1;
}

/* Edit > Select all, on the page: all its text */
void win_select_all(void)
{
	pg_pos a, b;
	long n;
	if (br.p == NULL)
		return;
	ctl_blur();		/* (^C then copies it, not a field's text; first: its
				   change event may lay the page out again) */
	if (br.p == NULL || !page_text_place(br.p, 0, 0, &a) || !page_text_place(br.p, LONG_MAX, 1, &b))
		return;
	sel_set(&a, &b, 0);
	sel_keep();
	n = cur->sel.ix[1] - cur->sel.ix[0];
	log_event("selected all: %ld", n);
	win_redraw_page();
}

static char f_words[256];		/* Edit > Find's words (UTF-8) */

/* Edit > Find (how 0: the words asked for, then the first from the
   window's top), Find next (1), Find previous (-1): marked, and the
   window (and a box that scrolls, if it is in one) brought to them */
void win_find(int how)
{
	pg_pos from, a, b;
	long n, nth, i;
	const dl_item *it;
	char line[80];
	if (br.p == NULL)
		return;
	if ((how == 0 || f_words[0] == 0) && (!find_dialog(f_words, sizeof f_words) || f_words[0] == 0))
		return;
	if (how != 0 && sel_now()) {
		/* on from the selection (the words found last): the next after
		   its start, or the one before it */
		from = cur->sel.r.a;
		if (how > 0)
			from.off++;
	} else {
		/* the first run at or below the window's top */
		from.item = br.p->nitems;
		from.off = 0;
		for (i = 0; i < br.p->nitems; i++)
			if (br.p->items[i].type == DL_TEXT && br.p->items[i].y >= cur->top) {
				from.item = i;
				break;
			}
	}
	n = page_find(br.p, f_words, &from, how < 0, &a, &b, &nth);
	if (n <= 0) {
		log_event("found none");
		status(n < 0 ? "No memory to look through the page." : "Not on this page.");
		return;
	}
	sel_set(&a, &b, 1);
	sel_keep();
	page_reveal_item(br.p, a.item, 0);	/* (a box that scrolls brought to it: drawn below) */
	it = &br.p->items[a.item];
	if (it->y < cur->top || it->y + it->h > cur->top + cur->r_page.h)
		win_scroll_to(it->y - cur->r_page.h / 3);
	if (it->x < cur->left || it->x + it->w > cur->left + cur->r_page.w)
		scroll_x_to(it->x - 8);
	win_redraw_page();
	snprintf(line, sizeof line, "%ld of %ld on this page.", nth, n);
	log_event("found %ld of %ld", nth, n);
	status(line);
}

/* ---------------------------------------------------------------- the mouse */

static int link_at(short mx, short my)
{
	if (br.p == NULL || !rect_hit(&cur->r_page, mx, my))
		return -1;
	return page_link_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top);
}

int win_stop_hit(short mx, short my)
{
	return enabled(B_STOP) && !cur->iconified && rect_hit(&cur->but[B_STOP], mx, my) &&
	       wind_find(mx, my) == cur->h;
}

static short pointer = ARROW;

/* the button under the mouse, framed (the others flat), its name on the
   info line (while nothing loads: then the line is the load's) */
static void hot_button(int b)
{
	int old = cur->hot;
	if (b == cur->hot)
		return;
	cur->hot = b;
	if (!loading)
		win_status(b >= 0 ? names[b] : "");
	if (old >= 0)
		redraw(&cur->but[old], 1);
	if (b >= 0)
		redraw(&cur->but[b], 1);
}

#ifndef EW_ST
/* the toolbar's tip for the pointer at (mx, my) (common's tooltip.c, the
   UI standards' D18: 0.7 s, BubbleGEM where it runs; the status bar
   says the button's name as before): its name and key, as the menus
   have them; 0 off the buttons */
int win_tip(short mx, short my, char *out, int size)
{
	static const char *const tips[NBUT] = { "Back (Undo)", "Forward (\x01^Z)", "Reload (^R)", "Home", "Search",
					       "Stop (Esc)" };
	short t, d;
	int i;
	if (mx < 0 || cur == NULL || cur->h <= 0 || cur->iconified || wind_find(mx, my) != cur->h)
		return 0;
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	if (t != cur->h)
		return 0;
	for (i = 0; i < NBUT; i++)
		if (rect_hit(&cur->but[i], mx, my) && enabled(i)) {
			snprintf(out, (size_t) size, "%s", tips[i]);
			log_event("tip %s", tips[i]);
			return 1;
		}
	return 0;
}
#endif

/* the screen under a tip that has gone (common's tooltip.c, tip_init's
   repaint): EWeb's own window's part drawn again at once, as anything
   EWeb draws; else the AES asked (form_dial). With form_dial alone, on
   TOS 4.04 a press on the button under the tip came to nothing for a
   second (the GUI rig's held press) */
void win_tip_repaint(const GRECT *r)
{
	short x, y, w, h;
	if (cur != NULL && cur->h > 0 && !cur->iconified) {
		wind_get(cur->h, WF_CURRXYWH, &x, &y, &w, &h);
		if (r->x >= x && r->y >= y && r->x + r->w <= x + w && r->y + r->h <= y + h) {
			redraw(r, 3);
			return;
		}
	}
	form_dial(FMD_FINISH, r->x, r->y, r->w, r->h);
}

void win_hover(short mx, short my)
{
	short h = wind_find(mx, my), t, d, want = ARROW;
	int l = -1, b = -1, i;
#if !defined EW_ST && defined WIN_HOVER_PAD
	if (mx < -30000)	/* (never: WIN_HOVER_PAD, the Makefile) */
		__asm__ __volatile__(".skip " WIN_HOVER_PAD);
#endif
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	if (h == cur->h && t == cur->h && !cur->iconified)
		for (i = 0; i < NBUT; i++)
			if (rect_hit(&cur->but[i], mx, my) && enabled(i))
				b = i;
	hot_button(b);
#ifndef EW_ST
	if (live_hold)
		return;		/* (the busy pointer, until live view's next page is shown) */
#endif
	if (h == cur->h && t == cur->h && !cur->iconified && !loading && br.p != NULL && rect_hit(&cur->r_page, mx, my)) {
		page_hover(mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top);	/* (the page's scripts: mouseover...) */
		cur->hov_page = 1;
	} else if (cur->hov_page) {
		cur->hov_page = 0;
		page_hover(-1, -1);
	}
	if (h == cur->h && t == cur->h && !cur->iconified && !loading) {
		fctl *c = br.p && rect_hit(&cur->r_page, mx, my) ? page_ctl_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, NULL)
							     : NULL;
		l = c == NULL ? link_at(mx, my) : -1;
		if (l >= 0)
			want = POINT_HAND;
		else if (rect_hit(&cur->r_addr, mx, my) || (c != NULL && form_typed(c) && !c->disabled))
			want = TEXT_CRSR;
	}
	if (want != pointer) {
		graf_mouse(want, 0);
		pointer = want;
	}
	if (!loading) {
		if (l != cur->link_shown) {
			char u[512], a[160];
			cur->link_shown = l;
			if (l >= 0) {
				br_link_url(&br, l, u, sizeof u);
				atari_text(u, a, sizeof a);
				win_status(a);
			} else {
				win_status("");
			}
		}
	}
	evnt_set_m1(1, mx, my, 1, 1);
}

/* a button held down: sunk while the mouse is on it, raised when it
   leaves; 1 when let go on it (a click), 0 when let go elsewhere (5.8).
   Held still, common's press_track waits, the throbbers turning and the
   windows redrawn; once the mouse moves, it is followed here */
static int press(int i, short mx, short my)
{
	short mb, ks, in = 1;
	int r;
	pressing++;	/* (drawn and held: screen_lock) */
	cur->sunk = i;
	redraw(&cur->but[i], 1);
	r = press_track(&cur->but[i], mx, my, ui_press_idle, ui_press_msg, NULL, NULL);
	graf_mkstate(&mx, &my, &mb, &ks);
	if (r != PRESS_DRAG)
		in = r == PRESS_IN;
	else for (;;) {
		graf_mkstate(&mx, &my, &mb, &ks);
		if (!(mb & 1))
			break;
		if (rect_hit(&cur->but[i], mx, my) != in) {
			in = !in;
			cur->sunk = in ? i : -1;
			cur->hot = in ? -1 : i;
			redraw(&cur->but[i], 1);
		}
		evnt_timer_(20);
	}
	pressing--;
	cur->sunk = -1;
	cur->hot = rect_hit(&cur->but[i], mx, my) ? i : -1;
	redraw(&cur->but[i], 1);
	if (!in)
		hot_button(-1);
	return in;
}

/* box k of the page (one that scrolls) scrolled to v along its axis, and
   drawn again where it is on the screen */
static void box_to(int k, int axis, int32_t v)
{
	const struct pg_scroll *sc = &br.p->scr[k];
	int32_t x, y, w, h, x0, y0, x1, y1;
	GRECT r;
	if (!page_scroll(br.p, k, axis ? v : sc->sx, axis ? sc->sy : v, &x, &y, &w, &h))
		return;
	log_event("box %d scrolled to %ld,%ld", k + 1, (long) sc->sx, (long) sc->sy);
	x0 = cur->r_page.x + x - cur->left;
	y0 = cur->r_page.y + y - cur->top;
	x1 = x0 + w;
	y1 = y0 + h;
	x0 = x0 < cur->r_page.x ? cur->r_page.x : x0;
	y0 = y0 < cur->r_page.y ? cur->r_page.y : y0;
	x1 = x1 > cur->r_page.x + cur->r_page.w ? cur->r_page.x + cur->r_page.w : x1;
	y1 = y1 > cur->r_page.y + cur->r_page.h ? cur->r_page.y + cur->r_page.h : y1;
	if (x0 >= x1 || y0 >= y1)
		return;
	r.x = (short) x0;
	r.y = (short) y0;
	r.w = (short) (x1 - x0);
	r.h = (short) (y1 - y0);
	sync_draw++;	/* (held, each step whole: not a slice of the box's top each time) */
	redraw(&r, 2);
	sync_draw--;
}

/* the box whose bar (down) is held, for panebar's pb_click */
static int held_k;
static PANEBAR held;

/* n rows: an arrow's are lines (gl_hchar), a press on the track's a
   boxful less a pixel (panebar's page) */
static int held_scroll(long n)
{
	const struct pg_scroll *sc = &br.p->scr[held_k];
	int32_t was = held.across ? sc->sx : sc->sy;
	long step = held.shown > 1 ? held.shown - 1 : 1;
	if (n != step && n != -step)
		n *= gl_hchar;
	box_to(held_k, held.across, was + (int32_t) n);
	held.top = held.across ? sc->sx : sc->sy;
	return held.top != was;
}

static int held_goto(long t)
{
	const struct pg_scroll *sc = &br.p->scr[held_k];
	box_to(held_k, held.across, (int32_t) t);
	held.top = held.across ? sc->sx : sc->sy;
	return 1;
}

/* a click on a box's scroll bar (a box with overflow auto or scroll):
   panebar's (its arrows, track and slider: the guidelines' 5.1) */
static int box_bar(short mx, short my)
{
	const dl_item *bar;
	int32_t px = mx - cur->r_page.x + cur->left, py = my - cur->r_page.y + cur->top;
	GRECT seen;
	if (br.p == NULL || (bar = page_bar_at(br.p, px, py)) == NULL)
		return 0;
	if (box_panebar(br.p, bar, &held, &seen)) {
		held_k = (int) bar->len - 1;
		pb_click(&held, mx, my, held_scroll, held_goto);
	}
	return 1;
}

/* right-click: the link's commands, or the page's (Back first, as
   EHypView's) */
/* the address field's menu, at (mx, my) */
static void addr_menu(short mx, short my)
{
	static const char *const items[] = { "Copy        ^C", "Cut         ^X", "Paste       ^V", "-",
					     "Select all  ^A" };
	short r;
	if (!cur->a_focus)
		win_address_focus(1);
	r = popup_m(mx, my, items, 5);
	if (r >= 0 && r <= 2)
		win_clip(r == 0 ? CLIP_COPY : r == 1 ? CLIP_CUT : CLIP_PASTE);
	else if (r == 4)
		win_address_focus(1);
}

static void context_menu(short mx, short my);

#ifndef EW_ST
/* Insert: the menu a right-click opens, at the selection (the UI
   standards' D17, Erez's place of 10 Nov 2026): the address's at its
   text cursor when it has the keyboard; else the page's at the chosen
   words' start, or at the page's top left when none are chosen or
   they are out of sight */
static void insert_menu(void)
{
	short x = cur->r_page.x + 1, y = cur->r_page.y + 1;
	if (cur->a_focus) {
		x = (short) (cur->r_addr.x + (cur->a_cur - cur->a_first) * gl_wchar);
		y = cur->r_addr.y + cur->r_addr.h;
		log_event("insert menu at %d %d (address)", x, y);
		addr_menu(x, y);
		return;
	}
	if (sel_now() && cur->sel.r.a.item >= 0 && cur->sel.r.a.item < br.p->nitems) {
		const dl_item *d = &br.p->items[cur->sel.r.a.item];
		int32_t sx = cur->r_page.x + d->x - cur->left, sy = cur->r_page.y + d->y - cur->top;
		if (sx >= cur->r_page.x && sx < cur->r_page.x + cur->r_page.w && sy >= cur->r_page.y &&
		    sy < cur->r_page.y + cur->r_page.h) {
			x = (short) sx;
			y = (short) sy;
		}
	}
	log_event("insert menu at %d %d", x, y);
	context_menu(x, y);
}
#endif

static void context_menu(short mx, short my)
{
	CODE_PAD(mx < -30000, CP_WIN_CONTEXT_MENU);
	int l = link_at(mx, my);
	if (l >= 0) {
		static const char *items[] = { "Open the link", "Open it in a new window  Ctrl-click",
					       "Save the link's file...  Alt-click", "Copy the link's address",
					       "Play in EPlay", "Remove the bookmark", "Rename the bookmark..." };
		short r;
#ifndef EW_ST
		/* (a link to audio EPlay plays: Play in EPlay, 1.30; the owner,
		   28 Nov 2026; a bookmark's tile on about:bookmarks: Remove,
		   5 Dec 2026) */
		char lu[1024], rm[64];
		const char *its[6];
		bc_album *one = NULL;
		int play = 0, bm = 0;
		br_link_url(&br, l, lu, sizeof lu);
		bm = br_bookmark_remove_url(&br, lu, rm, sizeof rm);
		play = !bm && au_playable(lu);
		memcpy(its, items, 4 * sizeof its[0]);
		its[4] = bm ? items[5] : items[4];
		its[5] = items[6];
		r = popup_m(mx, my, its, bm ? 6 : play ? 5 : 4);
		if (r == 4 && bm) {
			go(rm);
			return;
		}
		if (r == 5 && bm) {
			rename_asked(rm, 1);	/* (its I-MARK: the remove address's) */
			return;
		}
		if (r == 4 && (one = au_one(lu, NULL)) != NULL) {
			char about[48];
			snprintf(about, sizeof about, "about:play?a=%d&from=0", one->id);
			play_tracks(about);
			return;
		}
#else
		r = popup_m(mx, my, items, 4);
#endif
		if (r == 0) {
			follow(l);
		} else if (r == 1) {
			follow_window(l);
		} else if (r == 2) {
			save_link(l);
		} else if (r == 3) {
			char u[2048], a[2048];
			br_link_url(&br, l, u, sizeof u);
			atari_text(u, a, sizeof a);
			clip_said(clip_put(a, (long) strlen(a)));
		}
	} else if (rect_hit(&cur->r_page, mx, my)) {
		const char *items[8];	/* (two more: pw_popup's) */
		static char back[40], fwd[40];
		short r;
		/* (greyed when they can't be used: popup.h's '~'; a tick
		   there was a fault, the UI standards' MD22) */
		snprintf(back, sizeof back, "%sBack           Undo", br_can_back(&br) ? "" : "~");
		snprintf(fwd, sizeof fwd, "%sForward      \x01^Z", br_can_forward(&br) ? "" : "~");
		items[0] = back;
		items[1] = fwd;
		items[2] = "Reload           ^R";
		items[3] = "-";
		items[4] = sel_now() ? "Copy             ^C" : "Copy the text    ^C";
		items[5] = "Select all       ^A";
		r = pw_popup(mx, my, items, 6);	/* (a login field's Fill saved login... its own) */
		switch (r) {
		case 0: command(C_BACK); break;
		case 1: command(C_FORWARD); break;
		case 2: command(C_RELOAD); break;
		case 4: win_clip(CLIP_COPY); break;
		case 5: win_select_all(); break;
		}
	}
}

/* the rows of the items that may be marked otherwise when the
   selection's end moves from one place to another (those between the
   two in the list, which has the text in the order it is read), drawn
   again */
static void sel_redraw(const pg_pos *was, const pg_pos *now)
{
	long lo = was->item < now->item ? was->item : now->item, hi = was->item < now->item ? now->item : was->item, i;
	int32_t y0 = INT32_MAX, y1 = INT32_MIN;
	GRECT g;
	for (i = lo; i <= hi && i < br.p->nitems; i++) {
		const dl_item *d = &br.p->items[i];
		if (d->type != DL_TEXT)
			continue;
		if (d->y < y0)
			y0 = d->y;
		if (d->y + d->h > y1)
			y1 = d->y + d->h;
	}
	y0 -= cur->top;
	y1 -= cur->top;
	if (y0 < 0)
		y0 = 0;
	if (y1 > cur->r_page.h)
		y1 = cur->r_page.h;
	if (y1 <= y0)
		return;
	g.x = cur->r_page.x;
	g.w = cur->r_page.w;
	g.y = (short) (cur->r_page.y + y0);
	g.h = (short) (y1 - y0);
	redraw(&g, 2);
}

#ifndef EW_ST
static int tile_drag(short mx, short my);
#endif

/* the left button pressed on the page at (mx, my), on no control: text
   selected as the mouse is dragged over it (once it has moved by more
   than 3 pixels), the window scrolled while it is above or below it; a
   double click on a word selects it (the page's scripts told of the
   click first; on a link or a summary it is theirs), a click with Shift
   takes the selection on to there. 0: a click (the selection gone), to
   go on as one */
static int select_text(short mx, short my, short clicks, short kstate)
{
	pg_pos at, from, to;
	short x = mx, y = my, mb = 1, ks, lx = -1, ly = -1;
	int32_t px = mx - cur->r_page.x + cur->left, py = my - cur->r_page.y + cur->top;
	int whole;
	if (br.p == NULL || !page_pos_at(br.p, px, py, &at))
		return 0;
	if (clicks >= 2) {
		pg_pos a, b;
		if (link_at(mx, my) >= 0 || page_summary_at(br.p, px, py) != NULL)
			return 0;
		if (page_click(px, py, 2) || br.p == NULL || page_pos_at(br.p, px, py, &at) != 2)
			return 1;	/* (a script said no, or there is no word there) */
		ctl_blur();
		page_word(br.p, &at, &a, &b);
		sel_set(&a, &b, 0);
		sel_keep();
		log_event("selected a word: %ld", cur->sel.ix[1] - cur->sel.ix[0]);
		win_redraw_page();
		return 1;
	}
	whole = sel_now();	/* (an old selection shown: the page drawn again at the first move) */
	if ((kstate & (K_LSHIFT | K_RSHIFT)) && whole) {
		from = cur->sel.at[0];
		to = cur->sel.at[1];
		whole = cur->sel.found;	/* (Find's yellow becomes the selection's colour) */
	} else {
		/* a link pressed: shown so at once (5.8), followed on release
		   (the click after this), drawn back if it becomes a drag */
		int pl = link_at(mx, my), r;
		short dx = 0, dy = 0;
		if (pl >= 0)
			link_press(pl + 1);
		pressing++;
		r = press_track(&cur->r_page, mx, my, ui_press_idle, ui_press_msg, &dx, &dy);
		pressing--;
		if (r != PRESS_DRAG) {
			link_press(0);	/* let go: the click (common's click.c) */
			sel_clear();
			return 0;
		}
		x = (short) (mx + dx);
		y = (short) (my + dy);
		link_press(0);
		cur->sel.on = 0;
		from = to = at;
	}
	ctl_blur();		/* (^C then copies the selection, not a field's text) */
	for (;;) {
		int32_t step = 0;
		if (y < cur->r_page.y)
			step = -line_step();
		else if (y >= cur->r_page.y + cur->r_page.h)
			step = line_step();
		if (step != 0) {
			sync_draw++;	/* (in this loop: drawn now, not at the main loop's turn) */
			win_scroll_to(cur->top + step);	/* (drawn again, the selection too) */
			sync_draw--;
		}
		if (x != lx || y != ly || step != 0) {
			lx = x;
			ly = y;
			px = (x < cur->r_page.x ? cur->r_page.x : x >= cur->r_page.x + cur->r_page.w ? cur->r_page.x + cur->r_page.w - 1 : x) - cur->r_page.x + cur->left;
			py = (y < cur->r_page.y ? cur->r_page.y : y >= cur->r_page.y + cur->r_page.h ? cur->r_page.y + cur->r_page.h - 1 : y) - cur->r_page.y + cur->top;
			if (page_pos_at(br.p, px, py, &at) && (whole || at.item != to.item || at.off != to.off)) {
				sel_set(&from, &at, 0);
				if (whole)
					win_redraw_page();
				else
					sel_redraw(&to, &at);
				whole = 0;
				to = at;
			}
		}
		if (!(mb & 1))
			break;
		evnt_timer_(20);
		graf_mkstate(&x, &y, &mb, &ks);
	}
	sel_keep();
	if (cur->sel.on)
		log_event("selected: %ld", cur->sel.ix[1] > cur->sel.ix[0] ? cur->sel.ix[1] - cur->sel.ix[0] : cur->sel.ix[0] - cur->sel.ix[1]);
	page_mouse("mouseup", px, py, 1);	/* (a drag's end: no click, as browsers) */
	return 1;
}

/* a press whose mousedown the page's script cancelled (jQuery UI's
   draggable, a slider): the mouse's moves are the page's while the
   button is held, each a mousemove (detail 1: held) where it is, and
   the release a mouseup there; no text is selected. 1 if it moved (a
   drag: no click), 0 if it was let go where it was pressed (a click,
   which goes on as one) */
static int script_drag(short mx, short my)
{
	short x = mx, y = my, mb = 1, ks, lx = mx, ly = my;
	int moved = 0;
	int32_t px = mx - cur->r_page.x + cur->left, py = my - cur->r_page.y + cur->top;
	log_event("a drag for the page's scripts");
	for (;;) {
		evnt_timer_(20);
		graf_mkstate(&x, &y, &mb, &ks);
		if (!moved && (x - mx > 2 || mx - x > 2 || y - my > 2 || my - y > 2))
			moved = 1;
		px = x - cur->r_page.x + cur->left;
		py = y - cur->r_page.y + cur->top;
		if (!(mb & 1))
			break;
		if (moved && (x != lx || y != ly)) {
			lx = x;
			ly = y;
			sync_draw++;	/* (drawn now: the page follows the mouse) */
			if (page_mouse("mousemove", px, py, 1) == 2 || br.p == NULL) {
				sync_draw--;
				return 1;	/* (a script loaded another page) */
			}
			sync_draw--;
		}
	}
	if (moved)
		page_mouse("mouseup", px, py, 1);
	return moved;
}

/* a press on an element the page made draggable (draggable="true"):
   once the mouse moves, HTML's drag and drop (the HTML Standard's 6.11)
   for its scripts: dragstart (cancelled: no drag), dragover where the
   mouse goes (with dragenter and dragleave as the element under it
   changes), and at the release a drop there if the last dragover was
   cancelled (the page says it takes it), then dragend. No text is
   selected. 1 if it was a drag (no click), 0 if let go where it was
   pressed (a click, which goes on as one) */
static int html_drag(short mx, short my)
{
	short x = mx, y = my, mb = 1, ks, lx = mx, ly = my;
	int r, over = 0;
	int32_t px, py;
	for (;;) {
		evnt_timer_(20);
		graf_mkstate(&x, &y, &mb, &ks);
		if (!(mb & 1))
			return 0;
		if (x - mx > 2 || mx - x > 2 || y - my > 2 || my - y > 2)
			break;
	}
	log_event("an HTML drag");
	sync_draw++;	/* (drawn now: the page follows the mouse) */
	r = page_mouse("dragstart", mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, 1);
	if (r != 0 || br.p == NULL) {
		sync_draw--;
		return 1;	/* (cancelled: no drag; or another page) */
	}
	lx = ly = -1;
	for (;;) {
		px = x - cur->r_page.x + cur->left;
		py = y - cur->r_page.y + cur->top;
		if (!(mb & 1))
			break;
		if (x != lx || y != ly) {
			lx = x;
			ly = y;
			if ((r = page_mouse("dragover", px, py, 1)) == 2 || br.p == NULL) {
				sync_draw--;
				return 1;
			}
			over = r;
		}
		evnt_timer_(20);
		graf_mkstate(&x, &y, &mb, &ks);
	}
	if (over && page_mouse("drop", px, py, 1) == 2) {
		sync_draw--;
		return 1;
	}
	if (br.p != NULL)
		page_mouse("dragend", px, py, 1);
	sync_draw--;
	log_event("dropped: %d", over);
	return 1;
}

int win_mouse(short mx, short my, short button, short clicks, short kstate)
{
	int i, l;
	CODE_PAD(mx == -12345, CP_WIN_WIN_MOUSE);
	if (cur->h <= 0 || wind_find(mx, my) != cur->h || cur->iconified)
		return 0;
	if (mx < -30000)	/* (never: WIN_MOUSE_PAD) */
		__asm__ __volatile__(".skip " WIN_MOUSE_PAD);
#ifndef EW_ST
	if (cur->r_menu.w > 0 && rect_hit(&cur->r_menu, mx, my)) {
		if ((button & 3) && win_menu_hook != NULL)
			win_menu_hook(cur->r_menu.x, cur->r_menu.y + cur->r_menu.h);
		return 1;
	}
#endif
	for (i = 0; i < NBUT; i++) {
		if (!rect_hit(&cur->but[i], mx, my))
			continue;
		if (!enabled(i) || !press(i, mx, my))
			return 1;
		switch (i) {
		case B_BACK: command(C_BACK); break;
		case B_FORWARD: command(C_FORWARD); break;
		case B_RELOAD: command(C_RELOAD); break;
		case B_HOME: command(C_HOME); break;
		case B_SEARCH: command(C_SEARCH); break;
		case B_STOP: command(C_STOP); break;
		}
		return 1;
	}
#ifndef EW_ST
	if (rect_hit(&cur->r_stat, mx, my) && (button & 1) && br.needs_scripts &&
	    strcmp(cur->info + (cur->info[0] == ' '), BR_SCRIPTS_NOTE) == 0) {
		/* "This page needs its scripts: click here ..." (Erez, 10 Nov
		   2026): as Options > Run this site's scripts */
		log_event("scripts note clicked");
		command(C_SCRIPTS);
		return 1;
	}
#endif
	if (rect_hit(&cur->r_addr, mx, my)) {
		if (button & 2) {
			addr_menu(mx, my);
			return 1;
		}
		/* the second press of a double click selects it all
		   (common's click.c times it, from the desktop's setting) */
		clicks = (button & 1) && press_double(1, mx, my) ? 2 : 1;
		if (!cur->a_focus || clicks >= 2) {
			win_address_focus(1);
		} else {
			cur->a_all = 0;
			cur->a_cur = cur->a_first + (mx - cur->r_addr.x - gl_wchar / 2 + gl_wchar / 2) / gl_wchar;
			addr_show_cursor();
			redraw_addr();
		}
		if (button & 1) {
			pressing++;
			press_track(&cur->r_addr, mx, my, ui_press_idle, ui_press_msg, NULL, NULL);
			pressing--;
		}
		return 1;
	}
	if (rect_hit(&cur->r_page, mx, my)) {
		const dl_item *it = NULL;
		fctl *c;
		dnode *det;
#ifndef EW_ST
		if (live_hold)
			return 1;	/* (live view's next page on its way: what is shown is the one before) */
#endif
		addr_blur();
		if (button & 2) {
			context_menu(mx, my);
			return 1;
		}
		clicks = (button & 1) && press_double(2, mx, my) ? 2 : 1;	/* (click.c) */
		if (box_bar(mx, my))
			return 1;	/* a box's scroll bar */
#ifndef EW_ST
		/* about:bookmarks' tile pressed: dragged to another place (the
		   owner, 5 Dec 2026), else a click on its link */
		if ((button & 1) && clicks == 1 && !(kstate & 0x0F) && tile_drag(mx, my))
			return 1;
#endif
		/* a snapshot's element the Gateway's browser presses: pressed there
		   (Quick links on a forum, a menu, a tab: their scripts) */
		if ((button & 1) && clicks == 1 && !(kstate & 0x0F) &&
		    page_press(mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top))
			return 1;
		/* the press told to the page's scripts (mousedown): one that
		   cancels it takes the drag that follows (a draggable, a
		   slider), and no text is selected */
		{
			int down = (button & 1) && br.p != NULL ?
				   page_mouse("mousedown", mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, clicks) : 0;
			if (down == 2 || br.p == NULL)
				return 1;	/* (a script loaded another page) */
			if (down == 1) {
				if (script_drag(mx, my))
					return 1;
			} else if ((button & 1) && page_draggable(mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top)) {
				if (html_drag(mx, my))
					return 1;
			} else if (page_ctl_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, &it) == NULL &&
				   select_text(mx, my, clicks, kstate))
				return 1;	/* text selected */
		}
		/* a click is the page's hover (Erez, 8 Nov 2026): what the page
		   shows with the mouse over an element (a menu), a click shows,
		   until the next; not on a link, which is followed */
		if ((button & 1) && link_at(mx, my) < 0)
			page_hover_click(mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top);
		/* the page's scripts first: a click event, which may say no to
		   what the click does, or change the page. What the click is on
		   is what was under the mouse before they ran (as a browser
		   fixes the event's target): what they moved there takes no
		   click (webdriveruniversity.com's autocomplete: its list went,
		   the form's submit button came under the mouse and was sent) */
		{
			fctl *c0 = br.p ? page_ctl_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, NULL) : NULL;
			int l0 = link_at(mx, my), l1, moved;
			char *h0 = l0 >= 0 && br.p->links[l0] != NULL ? strdup(br.p->links[l0]) : NULL;
			if (!(kstate & 0x08) && page_click(mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, clicks)) {
				free(h0);
				return 1;
			}
			c = br.p ? page_ctl_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top, &it) : NULL;
			l1 = link_at(mx, my);
			moved = c != c0 || (l1 >= 0) != (l0 >= 0) ||
				(l1 >= 0 && (h0 == NULL || br.p->links[l1] == NULL || strcmp(h0, br.p->links[l1]) != 0));
			free(h0);
			if (moved)
				return 1;
		}
		if (c != NULL && !loading) {
			/* a label's text stands for its control */
			int label = it->type == DL_TEXT;
			if (c->disabled || (label && (it = page_ctl_item(br.p, c)) == NULL))
				return 1;
			focus_click = !label;	/* (its label clicked: the field may be elsewhere) */
			ctl_focus(c);
			focus_click = 0;
			if (form_typed(c)) {
				c->cur = label ? c->len : cv_ctl_hit(it, c, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top);
				ctl_redraw(c);
			} else {
				if (label && c->kind == FC_SELECT)
					ctl_press(c, it, (short) (cur->r_page.x + it->x - cur->left + 4), (short) (cur->r_page.y + it->y - cur->top + it->h));
				else
					ctl_press(c, it, label ? (short) (cur->r_page.x + it->x - cur->left) : mx, label ? (short) (cur->r_page.y + it->y - cur->top) : my);
			}
			return 1;
		}
		ctl_blur();
		l = link_at(mx, my);
		if (l >= 0 && (kstate & 0x08))
			save_link(l);	/* Alternate-click (0x08): its file saved, as Safari's Option-click */
		else if (l >= 0 && (kstate & 0x04))
			follow_window(l);	/* Control-click: in a new window, as Safari's Command-click */
		else if (l >= 0)
			follow(l);
		else if (br.p != NULL && (det = page_summary_at(br.p, mx - cur->r_page.x + cur->left, my - cur->r_page.y + cur->top)) != NULL)
			details(det);	/* a details' summary: it opens or closes */
		return 1;
	}
	return 1;
}

/* ---------------------------------------------------------------- keys */

/* the box that scrolls down under the mouse (the smallest there: a frame,
   a box in it), -1 none */
static int box_under_mouse(void)
{
	short mx, my, mb, ks;
	int32_t px, py;
	long ba = 0;
	int k, best = -1;
	if (br.p == NULL || br.p->nscr == 0)
		return -1;
	graf_mkstate(&mx, &my, &mb, &ks);
	px = mx - cur->r_page.x + cur->left;
	py = my - cur->r_page.y + cur->top;
	for (k = 0; k < br.p->nscr; k++) {
		const struct pg_scroll *sc = &br.p->scr[k];
		const dl_item *c = &br.p->items[sc->clip];
		int32_t x0 = c->x, y0 = c->y, x1 = c->x + c->w, y1 = c->y + c->h;
		if (sc->my == 0 || (c->clip && !page_clip(br.p, c->clip, &x0, &y0, &x1, &y1)))
			continue;
		if (px < x0 || px >= x1 || py < y0 || py >= y1)
			continue;
		if (best < 0 || (long) c->w * c->h < ba) {
			best = k;
			ba = (long) c->w * c->h;
		}
	}
	return best;
}

#ifndef EW_ST
/* the window's arrows, up and down (WA_UPPAGE to WA_DNLINE), to the box
   that scrolls under the pointer, where there is one (the UI standards'
   D37: common's arrow_target, the pane under the pointer, else the
   slider's, the page); 1 when a box took them */
static int arrowed_box(short action)
{
	ARROW_PANE pane;
	short mx, my, mb, ks;
	int k = box_under_mouse();
	int32_t boxful;
	const struct pg_scroll *sc;
	if (k < 0)
		return 0;
	graf_mkstate(&mx, &my, &mb, &ks);
	pane.r = cur->r_page;	/* (box_under_mouse found it under the pointer, in the page) */
	pane.id = (short) k;
	if (arrow_target_at(&pane, 1, -1, mx, my) != k)
		return 0;
	sc = &br.p->scr[k];
	boxful = br.p->items[sc->clip].h - line_step();
	switch (action) {
	case WA_UPPAGE: box_to(k, 1, sc->sy - boxful); break;
	case WA_DNPAGE: box_to(k, 1, sc->sy + boxful); break;
	case WA_UPLINE: box_to(k, 1, sc->sy - line_step()); break;
	case WA_DNLINE: box_to(k, 1, sc->sy + line_step()); break;
	default: return 0;
	}
	return 1;
}
#endif

/* Up, Down, Space, ClrHome on a page that doesn't scroll down itself (a
   frameset): the box under the mouse scrolls (by a line, a boxful, to its
   top or end). 1 if one did */
static int box_key(short scan, int shift)
{
	int k;
	const struct pg_scroll *sc;
	int32_t boxful;
	if (max_top() > 0 || (k = box_under_mouse()) < 0)
		return 0;
	sc = &br.p->scr[k];
	boxful = br.p->items[sc->clip].h - line_step();
	switch (scan) {
	case 0x48: box_to(k, 1, sc->sy - (shift ? boxful : line_step())); return 1;
	case 0x50: box_to(k, 1, sc->sy + (shift ? boxful : line_step())); return 1;
	case 0x39: box_to(k, 1, sc->sy + (shift ? -boxful : boxful)); return 1;
	case 0x47: box_to(k, 1, shift ? sc->my : 0); return 1;
	}
	return 0;
}

int win_key(short kstate, short key)
{
	short scan = KEY_SCAN(key);
	int shift = (kstate & (K_LSHIFT | K_RSHIFT)) != 0;
	int32_t page = cur->r_page.h - line_step();
	if (cur->h <= 0 || cur->iconified)
		return 0;
#ifndef EW_ST	/* (the ST edition is frozen: fixes only, Erez 4 Nov 2026) */
	if (scan == 0x52 && !shift && !key_ctrl(kstate, key)) {	/* Insert: the context menu (D17) */
		insert_menu();
		return 1;
	}
#endif
	if (cur->f_focus != NULL && cur->f_focus->kind == FC_TEXTAREA && (scan == 0x48 || scan == 0x50) && !shift)
		return ctl_key(kstate, key);	/* a textarea's lines */
	if ((scan == 0x48 || scan == 0x50 || ((scan == 0x39 || scan == 0x47) && !cur->a_focus && cur->f_focus == NULL &&
	     !key_ctrl(kstate, key))) && box_key(scan, shift))
		return 1;
	/* up and down scroll the page wherever the keyboard is */
	switch (scan) {
	case 0x48:		/* Up */
		win_scroll_by(shift ? -page : -line_step());
		return 1;
	case 0x50:		/* Down */
		win_scroll_by(shift ? page : line_step());
		return 1;
	}
	if (cur->a_focus)
		return addr_key(kstate, key);
	if (cur->f_focus != NULL)
		return ctl_key(kstate, key);
	switch (scan) {
	case 0x4b:		/* Left, Right: a page wider than the window sideways */
	case 0x4d:
		scroll_x_to(cur->left + (scan == 0x4b ? -1 : 1) * (shift ? cur->r_page.w - col_step() : col_step()));
		return 1;
	case 0x39:		/* Space: a page down, with Shift up */
		if (key_ctrl(kstate, key))
			return 0;
		win_scroll_by(shift ? -page : page);
		return 1;
	case 0x47:		/* ClrHome: the top, with Shift the end */
		win_scroll_to(shift ? max_top() : 0);
		return 1;
	case 0x0f: {		/* Tab: the keyboard to the page's first control, else the address */
		fctl *n = NULL;
		if (br.d != NULL && br.p != NULL) {
			n = form_next(br.d, NULL, shift ? -1 : 1);
			while (n != NULL && page_ctl_item(br.p, n) == NULL)
				n = form_next(br.d, n, shift ? -1 : 1);
		}
		if (n != NULL)
			ctl_focus(n);
		else
			win_address_focus(1);
		return 1;
	}
	}
	return 0;
}

/* ---------------------------------------------------------------- a new page */

/* the page loading's preview: drawn from its top in place of the page,
   whose place is kept for when the load is stopped */

void win_preview(void)
{
	cur->pv_top = cur->top;
	cur->pv_left = cur->left;
	cur->top = 0;
	cur->left = 0;
	sliders();
	win_redraw_page();
}

void win_preview_gone(void)
{
	cur->top = cur->pv_top;
	cur->left = cur->pv_left;
	if (cur->top > max_top())
		cur->top = max_top();
	if (cur->left > max_left())
		cur->left = max_left();
	sliders();
	win_redraw_page();
}

void win_page_changed(void)
{
	int32_t y = br.scroll_to >= 0 ? br.scroll_to : 0;
	ctl_forget();
	gap_tag("page shown");
	/* the address and the status bar set, drawn with the rest of the bars
	   below once (each was drawn twice); the page at the next turn */
	quiet_bars++;
	win_address(br.url);
	win_status("");
	quiet_bars--;
	/* the title at the next turn, the bars at the one after, then the
	   sliders and the page */
	cur->due_bars |= 8 | 2 | 4;
	cur->top = 0;
	cur->left = 0;
	if (y > max_top())
		y = max_top();
	cur->top = y;
	br_scrolled(&br, cur->top);
	defer_draw++;
	quiet_bars++;
	win_redraw(NULL);
	quiet_bars--;
	defer_draw--;
}

/* ---------------------------------------------------------------- the window */

static void get_work(void)
{
	wind_get(cur->h, WF_WORKXYWH, &cur->work.x, &cur->work.y, &cur->work.w, &cur->work.h);
	layout();
}

static void save_place(void)
{
	wind_get(cur->h, WF_CURRXYWH, &opt.win_x, &opt.win_y, &opt.win_w, &opt.win_h);
}

#ifndef EW_ST
static int32_t layout_w(void);
#else
#define layout_w win_page_w
#endif

/* the window's size changed: the page laid out for its width again */
static void resized(void)
{
	CODE_PAD((uintptr_t) cur == 1, CP_WIN_RESIZED);
	int32_t old_w = br.width, old_h = br.height;
	get_work();
	due_moved(0, 0);	/* (what is due, within the page's new area) */
	save_place();
	br.height = win_page_h();
	if (br.p != NULL && (layout_w() != old_w || (br.p->frameset && win_page_h() != old_h))) {
		/* (a frameset is as tall as the window: its frames laid out again) */
		/* the same place in the text, as near as it can be; the busy
		   bee, as the page's sheets may be fetched for the new width */
		int32_t h0 = br.p->height;
		if (!loading)
			graf_mouse(BUSYBEE, 0);
		br_relayout(&br, layout_w());
		if (!loading)
			graf_mouse(ARROW, 0);
		if (h0 > 0)
			cur->top = (int32_t) ((int64_t) cur->top * br.p->height / h0);
	}
	br.width = layout_w();
	br_live_size(br.width, br.height, br.zoom);
	if (cur->top > max_top())
		cur->top = max_top();
	if (cur->left > max_left())
		cur->left = max_left();
	sliders();
}

#ifndef EW_ST
/* EWeb's windows in the order they were last in front, the AES's
   stacking order as far as EWeb can know it (common's winset, the
   guidelines' 3.2; decided 2 Dec 2026): ^W brings forward the one longest
   behind */
static WINSET ws;
static int ws_ready;

static WINSET *wset(void)
{
	if (!ws_ready) {
		winset_init(&ws);
		ws_ready = 1;
	}
	return &ws;
}
#endif

/* the window's border x for its work area on a multiple of 8 across
   (wind_x8: the guidelines' Speed, text on bytes), and its width less
   what that moved it where it reached the desk's right edge (a window at
   the left edge goes 7 pixels right) */
static void on_grid(short *x, short y, short *w, short h)
{
	short nx;
	/* (in true colour a byte is no boundary of a pixel's: no faster on
	   one, and a full window there kept a strip of the desk at its left,
	   a FireBee tester's screenshot under XaAES, 13 Nov 2026) */
	if (!scr_planar())
		return;
	nx = wind_x8(icon_kind(KIND), *x, y, *w, h);
	if (nx > *x && *x + *w <= desk_x + desk_w && nx + *w > desk_x + desk_w)
		*w -= nx + *w - (desk_x + desk_w);
	*x = nx;
}

int win_open(void)
{
	short x = opt.win_x, y = opt.win_y, w = opt.win_w, h = opt.win_h;
	const ewin *o;
	if (cur->h > 0) {
		wind_set(cur->h, WF_TOP, 0, 0, 0, 0);
		return 1;
	}
	/* another window's place, a little down and to the right */
	for (o = wins; o != NULL && (o == cur || o->h <= 0 || o->iconified); o = o->next)
		;
	if (o != NULL) {
		short dx = 2 * gl_wchar, dy = gl_hchar + 3;
		wind_get(o->h, WF_CURRXYWH, &x, &y, &w, &h);
		x += dx;
		y += dy;
		if (x + w > desk_x + desk_w && w - dx >= 40 * gl_wchar)
			w -= dx;	/* (smaller, where it would run off the desk) */
		if (y + h > desk_y + desk_h && h - dy >= 12 * gl_hchar)
			h -= dy;
		if (x + w > desk_x + desk_w || y + h > desk_y + desk_h) {
			x = desk_x;
			y = desk_y;
		}
	}
	if (w < 40 * gl_wchar || h < 12 * gl_hchar || x < 0 || y < desk_y ||
	    x + w > desk_x + desk_w + 4 || y + h > desk_y + desk_h + 4) {
		x = desk_x;
		y = desk_y;
		w = desk_w;
		h = desk_h;
	}
	cur->h = wind_create(icon_kind(KIND), desk_x, desk_y, desk_w, desk_h);
	cur->iconified = 0;
	if (cur->h < 0)
		return 0;
#ifndef EW_ST
	winset_add(wset(), cur->h, cur);	/* (no memory for it: ^W passes it by) */
#endif
	if (!cur->title[0])
		str_copy(cur->title, " EWeb ", sizeof cur->title);
	wind_set_str(cur->h, WF_NAME, cur->title);
	on_grid(&x, y, &w, h);		/* the work area's text on bytes */
	wind_open(cur->h, x, y, w, h);
	get_work();
	save_place();
	br.width = win_page_w();
	br.height = win_page_h();
	br_live_size(br.width, br.height, br.zoom);
	sliders();
	return 1;
}

/* the AES closed EWeb's windows itself (the accessory's AC_CLOSE): none
   to close or ask about */
int win_handles_gone;

void win_close(void)
{
	CODE_PAD((uintptr_t) cur == 1, CP_WIN_WIN_CLOSE);
	const ewin *o;
	if (cur->h <= 0)
		return;
#ifndef EW_ST
	winset_remove(wset(), cur->h);
#endif
	if (!win_handles_gone) {
		if (!cur->iconified)
			save_place();
		wind_close(cur->h);
		wind_delete(cur->h);
	}
	cur->h = -1;
	for (o = wins; o != NULL && o->h <= 0; o = o->next)
		;
	if (o != NULL)
		return;		/* (the pictures below are every window's) */
	scr_dev_free(thr_dev);		/* the throbber's frames */
	thr_dev = NULL;
	thr_made = 0;
	scr_dev_free(tb_dev);		/* the toolbar's pictures */
	tb_dev = NULL;
	tb_made = 0;
}


ewin *win_new(void)
{
	ewin *w = malloc(sizeof *w);
	if (w == NULL)
		return NULL;
	memset(w, 0, sizeof *w);
	w->h = -1;
	w->hot = w->sunk = -1;
	w->link_shown = -2;
	w->next = wins;
	wins = w;
	cur = w;
	return w;
}

void win_free(ewin *w)
{
	ewin **pp;
	ewin *was = cur;
	if (scroll_w == w)
		scroll_w = NULL;
	cur = w;
	win_close();
	br_free(&w->b);
	for (pp = &wins; *pp != NULL && *pp != w; pp = &(*pp)->next)
		;
	if (*pp != NULL)
		*pp = w->next;
#ifndef EW_ST
	if (pic.w == w)
		pic.w = NULL;
#endif
	free(w);
	cur = was != w ? was : wins;
}

void win_use(ewin *w)
{
	if (w != NULL)
		cur = w;
}

ewin *win_of(short h)
{
	ewin *w;
	for (w = wins; w != NULL && (h <= 0 || w->h != h); w = w->next)
		;
	return w;
}

int win_front(void)
{
	ewin *w;
#ifndef EW_ST
	/* (the set's order follows: the window WF_TOP names first; an
	   accessory's window in front leaves EWeb's last as it was) */
	w = winset_front(wset());
#else
	short t, d;
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	w = win_of(t);
#endif
	if (w == NULL || w == cur)
		return 0;
	if (cur != NULL && cur->hot >= 0 && cur->h > 0) {
		int b = cur->hot;	/* (the button the mouse was over, flat again) */
		cur->hot = -1;
		redraw(&cur->but[b], 1);
	}
	cur = w;
	return 1;
}

void win_next(void)
{
#ifndef EW_ST
	/* the window longest behind the others brought forward, so ^W again
	   and again goes round them all (the guidelines' 3.2, decided 2 Dec
	   2026; it was the next in the list, newest first) */
	if (cur == NULL || winset_next(wset()) == NULL)
		return;		/* (one window: nothing) */
	log_event("next window");
	win_front();
#else
	ewin *w;
	if (cur == NULL)
		return;
	for (w = cur->next != NULL ? cur->next : wins; w != cur && w->h <= 0; w = w->next != NULL ? w->next : wins)
		;
	if (w == cur)
		return;		/* (one window: nothing) */
	log_event("next window");
	wind_set(w->h, WF_TOP, 0, 0, 0, 0);
	win_front();
#endif
}

int win_count(void)
{
	const ewin *w;
	int n = 0;
	for (w = wins; w != NULL; w = w->next)
		n++;
	return n;
}

void win_page_colours(void)
{
#ifndef EW_ST
	static const page *last;
	ewin *w, *was = cur;
	if (cur == NULL || br.p == last || loading)
		return;
	last = br.p;
	if (!scr_page_colours(br.p))
		return;
	log_event("the page's colours: on the screen, the windows drawn again");
	for (w = wins; w != NULL; w = w->next) {
		cur = w;
		if (w->h > 0 && !w->iconified)
			redraw(&w->r_page, 2);
	}
	cur = was;
#endif
}

/* (the pictures were made in the screen's pens of the time) */
void win_colours(void)
{
	thr_made = 0;
	tb_made = 0;
}

static void message(const short *msg);

/* to the window it names, cur while it is done (the one in front is cur
   again at the next event, main.c's win_front) */
void win_message(const short *msg)
{
	ewin *was = cur, *w = win_of(msg[3]), *k;
	if (w == NULL)
		return;
	cur = w;
	message(msg);
	for (k = wins; k != NULL && k != was; k = k->next)
		;
	if (k != NULL)
		cur = was;	/* (unless it was closed) */
}

static void message(const short *msg)
{
	GRECT r;
	switch (msg[0]) {
	case WM_REDRAW:
		r.x = msg[4];
		r.y = msg[5];
		r.w = msg[6];
		r.h = msg[7];
		pic_keep++;	/* (uncovered: the page's look is the same) */
		win_redraw(&r);
		pic_keep--;
		break;
	case WM_TOPPED:
	case WM_NEWTOP:
		wind_set(cur->h, WF_TOP, 0, 0, 0, 0);
		break;
	case WM_BOTTOMED:
		wind_set(cur->h, WF_BOTTOM, 0, 0, 0, 0);
		break;
	case WM_CLOSED:
		if (!loading)
			command(C_CLOSE);
		break;
	case WM_ICONIFY:
	case WM_ALLICONIFY:
		if (cur->iconified)
			break;
		save_place();
		cur->iconified = 1;
		wind_set(cur->h, WF_ICONIFY, msg[4], msg[5], msg[6], msg[7]);
		break;
	case WM_UNICONIFY:
		if (!cur->iconified)
			break;
		wind_set(cur->h, WF_UNICONIFY, msg[4], msg[5], msg[6], msg[7]);
		cur->iconified = 0;
		cur->sl_set = 0;	/* (set again whole) */
		resized();
		win_redraw(NULL);
		break;
	case WM_FULLED: {
		GRECT c, f, p;
		if (cur->iconified || loading)
			break;
		wind_get(cur->h, WF_CURRXYWH, &c.x, &c.y, &c.w, &c.h);
		wind_get(cur->h, WF_FULLXYWH, &f.x, &f.y, &f.w, &f.h);
		on_grid(&f.x, f.y, &f.w, f.h);	/* (fulled: within the desk, on a byte) */
		if (c.x == f.x && c.y == f.y && c.w == f.w && c.h == f.h) {
			wind_get(cur->h, WF_PREVXYWH, &p.x, &p.y, &p.w, &p.h);
			on_grid(&p.x, p.y, &p.w, p.h);
			wind_set(cur->h, WF_CURRXYWH, p.x, p.y, p.w, p.h);
		} else {
			wind_set(cur->h, WF_CURRXYWH, f.x, f.y, f.w, f.h);
		}
		resized();
		win_redraw(NULL);
		break;
	}
	case WM_SIZED:
	case WM_MOVED: {
		short w = msg[6], h = msg[7];
		if (cur->iconified) {
			wind_set(cur->h, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
			break;
		}
		if (loading && msg[0] == WM_SIZED)
			break;		/* the page being laid out keeps its width */
		if (w < 40 * gl_wchar)
			w = 40 * gl_wchar;
		if (h < 12 * gl_hchar)
			h = 12 * gl_hchar;
		/* its work area on a byte across (the guidelines' Speed:
		   text on bytes), up to 7 pixels from where it was put */
		{
			short x = msg[4];
			on_grid(&x, msg[5], &w, h);
			wind_set(cur->h, WF_CURRXYWH, x, msg[5], w, h);
		}
		resized();
		if (msg[0] == WM_SIZED)
			win_redraw(NULL);
		break;
	}
	case WM_ARROWED:
		if (loading)
			break;
#ifndef EW_ST
		if (msg[4] <= WA_DNLINE && arrowed_box(msg[4]))
			break;	/* (a box under the pointer took it: D37) */
#endif
		switch (msg[4]) {
		case WA_UPPAGE: win_scroll_by(-(cur->r_page.h - line_step())); break;
		case WA_DNPAGE: win_scroll_by(cur->r_page.h - line_step()); break;
		case WA_UPLINE: win_scroll_by(-line_step()); break;
		case WA_DNLINE: win_scroll_by(line_step()); break;
		case WA_LFPAGE: scroll_x_to(cur->left - (cur->r_page.w - col_step())); break;
		case WA_RTPAGE: scroll_x_to(cur->left + (cur->r_page.w - col_step())); break;
		case WA_LFLINE: scroll_x_to(cur->left - col_step()); break;
		case WA_RTLINE: scroll_x_to(cur->left + col_step()); break;
		}
		/* (one click, one step: the guidelines' 5.1, common's evnt_multi_
		   dropping TOS's echo; the rigs count these) */
		log_event("arrowed %d top %ld left %ld", msg[4], (long) cur->top, (long) cur->left);
		break;
	case WM_VSLID:
		if (loading)
			break;
		win_scroll_to((int32_t) ((int64_t) max_top() * msg[4] / 1000));
		break;
	case WM_HSLID:
		if (loading)
			break;
		scroll_x_to((int32_t) ((int64_t) max_left() * msg[4] / 1000));
		break;
	}
}

#ifndef EW_ST
/* the width a page is laid out at: the window's, or for a site ticked in
   View > Desktop width (wide.c), 1024 CSS px, wider than the window, which
   scrolls sideways (decided 27 Nov 2026) */
static int32_t layout_w(void)
{
	int32_t w = win_page_w(), d = (int32_t) (1024L * br.zoom / 1024);
	return wide_site(br.url) && d > w ? d : w;
}

/* the page shown laid out at its site's width, if it isn't: as a page
   is shown (draw 0: its drawing follows), and when the tick changes */
void win_fit_width(int draw)
{
	CODE_PAD((uintptr_t) cur == 1, CP_WIN_WIN_FIT_WIDTH);
	int32_t w = layout_w();
	if (br.p == NULL || w == br.width || br.p->frameset)
		return;
	graf_mouse(BUSYBEE, 0);
	br_relayout(&br, w);
	graf_mouse(ARROW, 0);
	br.width = w;
	br_live_size(br.width, br.height, br.zoom);
	if (cur->top > max_top())
		cur->top = max_top();
	if (cur->left > max_left())
		cur->left = max_left();
	log_event("laid out %ld wide", (long) w);
	if (draw) {
		sliders();
		win_redraw_page();
	}
}
#endif

#ifndef EW_ST
/* saved passwords (pwui.c): a field filled, drawn again; and a list
   under it (popup_m), the field brought into view first: the item
   chosen, -1 none */
void win_ctl_filled(const fctl *c)
{
	ctl_redraw(c);
}

short win_ctl_list(const fctl *c, const char *const *items, short n)
{
	GRECT r;
	ctl_show(c);
	if (!ctl_rect(c, &r))
		return popup_m(cur->r_page.x + 16, cur->r_page.y + 16, items, n);
	return popup_m(r.x, (short) (r.y + r.h), items, n);
}
#endif

/* the last whole draw's time, and the last scroll's, once each (the speed
   build's AESDRAW and AESSCROLL lines, their only caller): last in the
   file, so that the timed build, which keeps them, has win.o's other code
   where the shipped one has it (common/tools/profpad.py) */
int win_scroll_whole(long *ms, int32_t *top)
{
	if (scroll_w == NULL || (scroll_w->due.w > 0 && scroll_w->due.h > 0) || scroll_w->due_bars)
		return 0;
	*ms = (long) (pf_ms() - scroll_t0);
	*top = scroll_w->top;
	scroll_w = NULL;
	return 1;
}

int win_whole(long *ms)
{
	if (whole_ms < 0)
		return 0;
	*ms = whole_ms;
	whole_ms = -1;
	return 1;
}

#ifndef EW_ST
/* the number in the id of the element at (x, y) on the page, or of the
   nearest one around it, whose id is kind and a number (about:bookmarks'
   bN, a tile, and fN, a folder's section: bmgrid.c); -1 none */
static int grid_id(int32_t x, int32_t y, char kind)
{
	CODE_PAD((uintptr_t) cur == 1, CP_WIN_GRID_ID);
	dnode *n = br.p != NULL ? page_node_at(br.p, x, y) : NULL;
	for (; n != NULL; n = n->parent) {
		const char *id = dn_attr(n, "id");
		if (id != NULL && id[0] == kind && id[1] >= '0' && id[1] <= '9')
			return atoi(id + 1);
	}
	return -1;
}

/* the outline of a w x h box at x,y, drawn or taken away (XOR, dotted, as
   the AES draws one) */
static void outline_at(short x, short y, short w, short h)
{
	short p[10];
	CODE_PAD(w == -12345, CP_WIN_OUTLINE_AT);
	p[0] = p[6] = p[8] = x;
	p[1] = p[3] = p[9] = y;
	p[2] = p[4] = (short) (x + w - 1);
	p[5] = p[7] = (short) (y + h - 1);
	GRECT r;
	v_hide_c(vdi_h);
	vswr_mode(vdi_h, MD_XOR);
	vsl_type(vdi_h, 3);
	vsl_color(vdi_h, 1);
	/* (through what shows of the page: the window's rectangles, each
	   clipped, under outline_drag's lock; a window on top kept clear,
	   the family's rule, the hub 13 Dec 2026) */
	wind_get(cur->h, WF_FIRSTXYWH, &r.x, &r.y, &r.w, &r.h);
	while (r.w > 0 && r.h > 0) {
		if (rect_and(&r, &cur->r_page)) {
			clip_on(&r);
			v_pline(vdi_h, 5, p);
		}
		wind_get(cur->h, WF_NEXTXYWH, &r.x, &r.y, &r.w, &r.h);
	}
	clip_off();
	vsl_type(vdi_h, 1);
	v_show_c(vdi_h, 0);
}

/* a w x h box's outline, from x,y, following the mouse while its button
   is held, kept inside b (graf_dragbox's work, done here: that binding
   sits early in common's gem.c, and linking it moved the AES calls after
   it from 1.37's places, the home page 15 ms slower on a stock Falcon);
   where it was let go in *nx, *ny */
static void outline_drag(short w, short h, short x, short y, const GRECT *b, short *nx, short *ny)
{
	short mx, my, mb, ks, ox, oy, px, py;
	graf_mkstate(&ox, &oy, &mb, &ks);
	wind_update(BEG_UPDATE);
	wind_update(3);	/* (BEG_MCTRL: the mouse is EWeb's until it is let go) */
	px = x;
	py = y;
	outline_at(px, py, w, h);
	while (mb & 1) {
		short qx, qy;
		graf_mkstate(&mx, &my, &mb, &ks);
		qx = (short) (x + mx - ox);
		qy = (short) (y + my - oy);
		if (qx > b->x + b->w - w)
			qx = (short) (b->x + b->w - w);
		if (qy > b->y + b->h - h)
			qy = (short) (b->y + b->h - h);
		if (qx < b->x)
			qx = b->x;
		if (qy < b->y)
			qy = b->y;
		if (qx != px || qy != py) {
			outline_at(px, py, w, h);
			px = qx;
			py = qy;
			outline_at(px, py, w, h);
		}
	}
	outline_at(px, py, w, h);
	wind_update(2);	/* (END_MCTRL) */
	wind_update(END_UPDATE);
	*nx = px;
	*ny = py;
}

/* a press on a tile of about:bookmarks: once the mouse moves, the tile's
   outline follows it (outline_drag, as the AES's graf_dragbox) and where it is let go
   says where the bookmark goes: onto another tile, that tile's place
   (the others move along, as Safari's); onto a folder's section away
   from its tiles, the end of that folder's. The move is the page's
   own address (about:bookmarks?move=I-MARK&to=..., browse.c), so the
   page is made again with it. 1 it was taken (a drag, or the click on
   the tile's link), 0 not a tile */
static int tile_drag(short mx, short my)
{
	int32_t px = mx - cur->r_page.x + cur->left, py = my - cur->r_page.y + cur->top;
	int32_t tx, ty, tw, th;
	short dx = 0, dy = 0, nx, ny, bx, by;
	int from, to, l, r, edit;
	char url[96];
	dnode *n;
	if (br.p == NULL || loading || br.cur < 0 || strncmp(br.hist[br.cur].url, "about:bookmarks", 15) != 0 ||
	    (from = grid_id(px, py, 'b')) < 0 || from >= bm_n)
		return 0;
	if ((l = link_at(mx, my)) < 0)
		return 0;	/* (its Remove, in Edit: a click as any) */
	for (n = page_node_at(br.p, px, py); n != NULL; n = n->parent) {
		const char *id = dn_attr(n, "id");
		if (id != NULL && id[0] == 'b')
			break;
	}
	if (n == NULL || !page_node_rect(br.p, n, &tx, &ty, &tw, &th))
		return 0;
	link_press(l + 1);
	pressing++;
	r = press_track(&cur->r_page, mx, my, ui_press_idle, ui_press_msg, &dx, &dy);
	pressing--;
	link_press(0);
	if (r != PRESS_DRAG) {
		if (r == PRESS_IN)
			follow(l);
		return 1;
	}
	/* the outline from the tile's place, kept in the page's part of
	   the window (where it is cut by the window's edge: inside it) */
	bx = (short) (cur->r_page.x + tx - cur->left);
	by = (short) (cur->r_page.y + ty - cur->top);
	if (tw > cur->r_page.w)
		tw = cur->r_page.w;
	if (th > cur->r_page.h)
		th = cur->r_page.h;
	if (bx < cur->r_page.x)
		bx = cur->r_page.x;
	if (by < cur->r_page.y)
		by = cur->r_page.y;
	if (bx + tw > cur->r_page.x + cur->r_page.w)
		bx = (short) (cur->r_page.x + cur->r_page.w - tw);
	if (by + th > cur->r_page.y + cur->r_page.h)
		by = (short) (cur->r_page.y + cur->r_page.h - th);
	log_event("a bookmark dragged: %d", from);
	graf_mouse(FLAT_HAND, NULL);
	outline_drag((short) tw, (short) th, (short) (bx + dx), (short) (by + dy), &cur->r_page, &nx, &ny);
	graf_mouse(ARROW, NULL);
	/* where the mouse was let go: as far from the outline's corner as
	   it was pressed from the tile's */
	px = nx + (mx - bx) - cur->r_page.x + cur->left;
	py = ny + (my - by) - cur->r_page.y + cur->top;
	edit = strncmp(br.hist[br.cur].url + 15, "?edit", 5) == 0;
	if ((to = grid_id(px, py, 'b')) >= 0 && to < bm_n) {
		if (to == from)
			return 1;
		if (to > from) {
			/* (taken to a later place: after the tile there) */
			if (to + 1 < bm_n && bm_list[to + 1].folder == bm_list[to].folder)
				snprintf(url, sizeof url, "about:bookmarks?%smove=%d-%08lx&to=%d-%08lx", edit ? "edit&" : "",
					 from, bm_mark(from), to + 1, bm_mark(to + 1));
			else
				snprintf(url, sizeof url, "about:bookmarks?%smove=%d-%08lx&to=f%d", edit ? "edit&" : "",
					 from, bm_mark(from), bm_list[to].folder);
		} else {
			snprintf(url, sizeof url, "about:bookmarks?%smove=%d-%08lx&to=%d-%08lx", edit ? "edit&" : "",
				 from, bm_mark(from), to, bm_mark(to));
		}
	} else if ((to = grid_id(px, py, 'f')) >= 0) {
		snprintf(url, sizeof url, "about:bookmarks?%smove=%d-%08lx&to=f%d", edit ? "edit&" : "",
			 from, bm_mark(from), to);
	} else {
		return 1;	/* (let go elsewhere: it stays) */
	}
	log_event("a bookmark moved: %s", url + 16);
	go(url);
	return 1;
}
#endif
