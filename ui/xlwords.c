/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * xlwords.c - the words chosen on a page, translated: the page's
 * right-click "Translate..." over a selection (the owner, 13 Dec 2026:
 * "I want a translate menu item for selected text"; AERA-Atari's
 * standards/TRANSLATION-SERVICE.md, as EMail's and EPDF's). The words go to
 * the Gateway's translategate as one short request, whatever View >
 * Translate says, and the answer is shown in a box of its own; the page
 * stays as it is. The words and the answer never reach the log (7.3). A
 * file of its own, linked last, as pwui.c: EWEB.PRG's code stays where the
 * speed rig had it. Not in the ST edition.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "tos.h"
#include "gem.h"
#include "ui.h"
#include "plat.h"
#include "util.h"
#include "alert.h"
#include "charset.h"
#include "bidi.h"
#include "conn.h"
#include "dialog.h"
#include "dlgbuild.h"
#include "popup.h"
#include "translate.h"

#define LOAD_EVERY 3000UL	/* the Gateway loading its languages: asked again this often, */
#define LOAD_FOR 60000UL	/* for up to this long (EMail's) */

/* ---------------------------------------------------------------- the box */

/* a text (Atari characters) in a box of its own, wrapped, with OK: the
   translation (EMail's words_box). Hebrew rows laid out right to left, a
   right-to-left paragraph's rows set against the right edge */
#define TB_W 44
#define TB_ROWS 12
#define TB_OBJ (TB_ROWS + 4)
static void words_box(const char *title, const char *text, long n)
{
	static OBJECT tree[TB_OBJ];
	static TEDINFO ted[2];
	static char rows[TB_ROWS][TB_W + 4];
	DLGB db;
	long s0 = 0;
	short nr = 0, i, band, ok, x, y, w, h, r;
	while (s0 < n && nr < TB_ROWS) {
		long e = s0, cut, p, pe;
		short k;
		while (e < n && text[e] != '\n' && e - s0 < TB_W)
			e++;
		cut = e;
		if (e < n && text[e] != '\n') {
			/* (a word not cut in two where a space comes before it) */
			for (p = e; p > s0 + TB_W / 2 && text[p] != ' '; p--)
				;
			if (text[p] == ' ')
				cut = p;
		}
		k = (short) (cut - s0);
		if (nr == TB_ROWS - 1 && cut < n) {
			/* more than the box holds: the last row says so */
			if (k > TB_W - 3)
				k = TB_W - 3;
			memcpy(rows[nr], text + s0, (size_t) k);
			memcpy(rows[nr] + k, "...", 3);
			k += 3;
		} else {
			memcpy(rows[nr], text + s0, (size_t) k);
		}
		rows[nr][k] = 0;
		if (bidi_has_rtl(rows[nr], k)) {
			char vis[TB_W + 4];
			short rtl;
			for (p = s0; p > 0 && text[p - 1] != '\n'; p--)
				;	/* the paragraph's start decides its direction */
			for (pe = s0; pe < n && text[pe] != '\n' && pe - p < BIDI_MAX; pe++)
				;
			rtl = bidi_is_rtl(text + p, (short) (pe - p));
			bidi_visual(rows[nr], k, rtl, vis);
			if (rtl) {
				memset(rows[nr], ' ', (size_t) (TB_W - k));
				memcpy(rows[nr] + TB_W - k, vis, (size_t) k);
				rows[nr][TB_W] = 0;
			} else {
				memcpy(rows[nr], vis, (size_t) k);
			}
		}
		nr++;
		s0 = cut;
		while (s0 < n && (text[s0] == ' ' || text[s0] == '\n' || text[s0] == '\r'))
			s0++;
	}
	if (nr == 0) {
		str_copy(rows[0], "(nothing came back)", sizeof rows[0]);
		nr = 1;
	}
	/* (the family's geometry, 6.1: margins 2, OK at W - 12, 10 wide) */
	db_init(&db, tree, TB_OBJ, ted, 2, NULL, 0, NULL, 0);
	db_begin(&db, TB_W + 4, (short) (nr + 6));
	band = db_band(&db, TB_W + 4, title);
	for (i = 0; i < nr; i++)
		db_text(&db, 2, (short) (2 + i), rows[i]);
	ok = db_button(&db, TB_W - 8, (short) (nr + 3), 10, "OK", EXIT | DEFAULT);
	db_end(&db);
	dlg_band(band);		/* (in a window: its title bar, 3.5) */
	dlg_open(tree, &x, &y, &w, &h);
	r = dlg_do(tree, 0, (short) (ok - 1));
	dlg_close();
	if (r >= 0)
		tree[r & 0x7fff].ob_state &= ~SELECTED;
	db_free(&db);
}

/* ---------------------------------------------------------------- the words */

/* the translation service's refusal "loading" (translate_refusal(503)'s
   words: not called, so that common's translate.o stays as it links in 1.44,
   EWeb's speed placement) */
static int gate_loading(const char *err)
{
	return strstr(err, "is loading or busy") != NULL;
}

/* the first piece of s[0..n): at most max bytes, ending after the last
   blank line that fits, else the last line end, else the last space, else
   at max outside a UTF-8 character (translate_split's rule, kept here for
   the same reason) */
static long xl_split(const char *s, long n, long max)
{
	long i, line = 0, space = 0;
	if (n <= max)
		return n;
	for (i = max; i > 1; i--)
		if (s[i - 1] == '\n' && s[i - 2] == '\n')
			return i;
	for (i = max; i > 0; i--) {
		if (!line && s[i - 1] == '\n')
			line = i;
		if (!space && s[i - 1] == ' ')
			space = i;
	}
	if (line)
		return line;
	if (space)
		return space;
	for (i = max; i > 1 && ((unsigned char)s[i] & 0xC0) == 0x80; i--)
		;
	return i;
}

/* one piece of the words to the Gateway, appended to out; a Gateway
   loading its languages asked again every few seconds for up to a minute,
   Esc stopping it. 0 with err */
static int xl_piece(const char *u, long n, SBUF *out, int *same, char *err, int errlen)
{
	char from[TR_LANG];
	unsigned long from_ms = 0;
	long had = out->len;
	int ok;
	for (;;) {
		unsigned long at;
		from[0] = 0;
		err[0] = 0;
		conn_stop = 0;
		ok = translate_piece(opt.gate, opt.translate_port, opt.translate_to[0] ? opt.translate_to : "en",
				     NULL, u, n, out, from, same, err, errlen);
		if (ok || !gate_loading(err) || conn_stop)
			return ok;
		at = pf_ms();
		if (!from_ms)
			from_ms = at;
		win_status("Translating: the Gateway is loading its languages...");
		while (pf_ms() - at < LOAD_EVERY)
			if (busy_turn())
				break;
		if (pf_ms() - at < LOAD_EVERY || pf_ms() - from_ms >= LOAD_FOR)
			return 0;
		out->len = had;	/* (nothing of the refused try kept) */
	}
}

/* the selection's words (UTF-8) to the Gateway, in pieces of 2 KB up to
   XL_MOST (more than the box shows), the answer in the box */
#define XL_MOST 4096L
static void xl_words(void)
{
	pg_range rg;
	uint32_t rgb;
	long un, an, pos, i, k;
	char *u, *a, err[160], said[200];
	int same = 0, all_same = 1, ok = 1;
	SBUF out;
	if (br.p == NULL || !win_mark(&rg, &rgb))
		return;
	if (!opt.gate[0]) {
		win_status("To translate, set the Gateway's address in Settings > Gateway.");
		log_event("translate words: no Gateway");
		return;
	}
	u = page_copy_text(br.p, &rg, &un);
	if (u == NULL)
		return;
	for (i = k = 0; i < un; i++)	/* (the copy's line ends are CR LF: the box's are LF) */
		if (u[i] != '\r')
			u[k++] = u[i];
	un = k < XL_MOST ? k : xl_split(u, k, XL_MOST);
	sb_init(&out);
	win_status("Translating...");
	graf_mouse(BUSYBEE, 0);
	err[0] = 0;
	for (pos = 0; ok && pos < un; pos += k) {
		k = xl_split(u + pos, un - pos, TR_PIECE_DEFAULT);
		if (pos > 0)
			sb_add(&out, "\n\n", 2);
		ok = xl_piece(u + pos, k, &out, &same, err, sizeof err);
		all_same &= same;
	}
	graf_mouse(ARROW, 0);
	conn_stop = 0;
	free(u);
	log_event("translated words %d", ok);
	if (!ok) {
		sb_free(&out);
		if (!strcmp(err, "stopped") || !err[0])
			str_copy(said, "Not translated.", sizeof said);
		else
			snprintf(said, sizeof said, "Not translated: %.150s.", err);
		win_status(said);
		return;
	}
	win_status("");
	a = cs_to_atari(out.s ? out.s : "", out.len, CS_UTF8, &an);
	sb_free(&out);
	if (a != NULL) {
		words_box(all_same ? " Already in that language" : " Translation", a, an);
		free(a);
	}
}

/* the page's right-click menu (pw_popup's), with "Translate..." at its end
   over a selection; -1 when it was that */
short xl_popup(short x, short y, const char **items, short n)
{
	pg_range rg;
	uint32_t rgb;
	short r;
	if (br.p == NULL || !win_mark(&rg, &rgb))
		return popup_m(x, y, items, n);
	items[n] = "Translate...";
	if ((r = popup_m(x, y, items, (short) (n + 1))) != n)
		return r;
	log_event("translate words asked");
	xl_words();
	return -1;
}
