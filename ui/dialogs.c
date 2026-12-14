/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dialogs.c - EWeb's dialogs: Settings (^,) on the family's Settings
 * dialog (common's settings.c, the guidelines' 6.1: a black title band, the
 * pages in a list on the left, the chosen one in a black bar, that page's
 * settings on the right; the Secure page is the family's, a Direct
 * connection or the Gateway's address and port, 7.4), a question and its
 * answer (a page's prompt(), Find) and the box quitting shows, these two on
 * common's builder (dlgbuild.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "ui.h"
#include "codepad.h"
#include "charset.h"
#include "dialog.h"
#include "dlgbuild.h"
#include "settings.h"
#include "field.h"
#include "http.h"
#include "cookie.h"
#include "tls.h"
#include "util.h"
#include "alert.h"
#include "plat.h"
#include "progbar.h"
#ifndef EW_ST
#include "langs.h"
#include "popup.h"
#include "translate.h"
#endif

/* the question's and the quit box's tree (the Settings dialog has its own,
   from the heap while it is open: settings.c) */
#define DMAX 16
static OBJECT tree[DMAX];
static TEDINFO ted[4];
static LFIELD lfs[1];
static DLGB db;

static void db_start(short w, short h)
{
	db_free(&db);	/* (the last one's long field let go) */
	db_init(&db, tree, DMAX, ted, 4, NULL, 0, lfs, 1);
	db_begin(&db, w, h);
}

/* ---------------------------------------------------------------- the Hebrew keyboard's badge */

/* while the Hebrew keyboard is on, a dialog that takes typing carries
   common's badge (hebrew_badge: ayin and bet) at its title band's right
   end, as the family's dialogs do (hebrew_badge_right, placed as the main
   window's info line has it); in a dialog window the title is the AES's,
   and the main window's info line shows it (decided 6 Nov 2026) */
static OBJECT *badge_tree;
static short badge_band = -1;

static void badge_show(void)
{
#ifndef EW_ST
	short bx, by, bw, bh, c[4];
	if (badge_tree == NULL || badge_band <= 0 || !hebrew_kbd || dlg_in_window())
		return;
	objc_offset(badge_tree, badge_band, &bx, &by);
	bw = badge_tree[badge_band].ob_width;
	bh = badge_tree[badge_band].ob_height;
	c[0] = bx;
	c[1] = by;
	c[2] = (short) (bx + bw - 1);
	c[3] = (short) (by + bh - 1);
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	vs_clip(vdi_h, 1, c);
	hebrew_badge_right(vdi_h, bx, by, bw, bh, 0);	/* (white on the band's black; placed as the info line's) */
	vs_clip(vdi_h, 0, c);
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
#endif
}

static void badge_open(OBJECT *t, short band)
{
	badge_tree = t;
	badge_band = band;
	badge_show();
}

static void badge_close(void)
{
	badge_tree = NULL;
	badge_band = -1;
}

/* the keyboard switched (F10) while a dialog is open: its band again,
   with the badge or without */
void dlg_hebrew_changed(void)
{
	if (badge_tree == NULL || badge_band <= 0 || dlg_in_window())
		return;
	dlg_draw(badge_tree, badge_band);
	badge_show();
}

/* ---------------------------------------------------------------- the settings */

/* the values as the dialog changes them: its ticks, fields and the
   language; Cancel puts them back (settings.c) */
enum { T_PICTURES, T_FALCON, T_DSP, T_PICDSP, T_PALETTE, T_CACHEQUIT, T_TRANSLATE,
#ifndef EW_ST
       T_NARROW, T_SYSFSEL,
#endif
       NTICK };
static short s_on[NTICK];
#ifndef EW_ST
/* scripts: on no site, the sites chosen, every site (RUNSCRIPTS= 0, 1, 2;
   three radio buttons, decided 17 Nov 2026: D24) */
static short s_scripts;
#endif
/* the search address and the gateway hold as much as their settings,
   more than their fields show (5.4) */
static char s_zoom[4], s_search[sizeof opt.search], s_gate[sizeof opt.gate], s_gport[6], s_cache[5];
static short f_zoom, f_cache, f_gport;	/* their fields' objects (set_focus: a refused number's field) */
#ifndef EW_ST
static char s_tt[3];
static short f_tt;
#ifndef EW_ST
static char s_ckb[5];
static short f_ckb;
#endif
#endif
static int set_open;	/* the dialog drawn once: its place told (for the rigs) */

/* settings.c's hook: the dialog or its band drawn, the badge over it */
static void settings_drawn_now(OBJECT *t, short band)
{
	if (!set_open) {
		short x, y;
		objc_offset(t, 0, &x, &y);
		gap_tag("dialog: drawn");
		/* (for the rigs: where its pages' list is, and its size, which
		   puts its buttons in their row: H - 2) */
		log_event("dialog at %d %d size %d %d", x, y, t[0].ob_width, t[0].ob_height);
		/* (a page's objects in the row of air above the buttons or out
		   of the pages' area: 0, the rigs check it; decided 2 Dec 2026) */
		log_event("dialog crowded %d", settings_crowded);	/* (not "settings ...": the rigs wait for "settings kept" or "changed") */
		set_open = 1;
	}
	badge_open(t, band);
}

/* the family's Settings (decided 3 Dec 2026, the guidelines' 3.1): pages
   General, Look, Gateway, then EWeb's own, Scripts and Translate; no
   heading over a page and no explanations on it, only labels, ticks,
   fields, choices and their units (what each does is the guide's
   Settings chapter); Write a log in the Options menu only */
static void page_general(SETTINGS *s, short x, short y, void *user)
{
	CODE_PAD((uintptr_t) s == 1, CP_DIALOGS_PAGE_GENERAL);
	(void) y, (void) user;
	set_text(s, x, set_y(s, 0), "Words typed in the address go to:");
	set_long(s, x, set_y(s, 1), s_search, 40, sizeof s_search - 1, 0);
	set_text(s, x, set_y(s, 2), "Disk cache");
	f_cache = set_field(s, x + 12, set_y(s, 2), s_cache, 3, '9');
	set_text(s, x + 16, set_y(s, 2), "MB");
	set_tick(s, x + 3, set_y(s, 3), "Write it to the disk only at quit", &s_on[T_CACHEQUIT]);
#ifndef EW_ST
	set_tick(s, x, set_y(s, 4), "Pictures on the DSP", &s_on[T_PICDSP]);
	/* (the family's file dialog is the default: guidelines 5.12) */
	set_tick(s, x, set_y(s, 5), "Use the system file selector", &s_on[T_SYSFSEL]);
	/* (decided 28 Nov 2026: the least used go first when it is full) */
	set_text(s, x, set_y(s, 6), "Cookie jar");
	f_ckb = set_field(s, x + 12, set_y(s, 6), s_ckb, 4, '9');
	set_text(s, x + 17, set_y(s, 6), "KB");
	/* (decided 4 Nov 2026: the rest of the TT RAM keeps pages and
	   pictures; shown where there is TT RAM) */
	if (tt_free > 0) {
		set_text(s, x, set_y(s, 7), "TT RAM left for others");
		f_tt = set_field(s, x + 23, set_y(s, 7), s_tt, 2, '9');
		set_text(s, x + 26, set_y(s, 7), "%");
	}
#endif
}

/* what is seen (the guidelines' 3.1: Look) */
static void page_look(SETTINGS *s, short x, short y, void *user)
{
	(void) y, (void) user;
	set_tick(s, x, set_y(s, 0), "Show pages' pictures", &s_on[T_PICTURES]);
	set_text(s, x, set_y(s, 1), "Text size");
	f_zoom = set_field(s, x + 12, set_y(s, 1), s_zoom, 3, '9');
	set_text(s, x + 16, set_y(s, 1), "%");
	set_tick(s, x, set_y(s, 2), "EWeb's own colours in 256 colours", &s_on[T_PALETTE]);
#ifndef EW_ST
	/* (off: pages made for Arial in DejaVu Sans, not its narrow face:
	   some testers didn't like the narrow letters, decided 16 Nov 2026) */
	set_tick(s, x, set_y(s, 3), "Narrow letters for pages made for Arial", &s_on[T_NARROW]);
#endif
}

/* the family's Gateway page (was Secure; decided 2 Dec 2026): TLS on
   this Atari, or the Gateway, in the guidelines' words */
static void page_gateway(SETTINGS *s, short x, short y, void *user)
{
	(void) y, (void) user;
	CODE_PAD((uintptr_t) s == 1, CP_DIALOGS_PAGE_SECURE);
	/* (the same tick as Options > Direct connection: D9; its words alone,
	   as the 3 Dec 2026 standard has them, in the page's 44 columns) */
	set_tick(s, x, set_y(s, 0), "Direct connection", &s_on[T_FALCON]);
	set_tick(s, x + 3, set_y(s, 1), "Check certificates on the DSP", &s_on[T_DSP]);
	set_text(s, x, set_y(s, 2), "Through the Gateway:");
	set_text(s, x + 3, set_y(s, 3), "Address");
	set_long(s, x + 12, set_y(s, 3), s_gate, 28, sizeof s_gate - 1, 0);
	set_text(s, x + 3, set_y(s, 4), "Port");
	f_gport = set_field(s, x + 12, set_y(s, 4), s_gport, 5, '9');
}

#ifndef EW_ST
/* EWeb's Scripts page (EWEB.PRG): on no site, the sites chosen, every site */
static void page_scripts(SETTINGS *s, short x, short y, void *user)
{
	(void) y, (void) user;
	/* (decided 17 Nov 2026: D24, three of 13 wide) */
	static const char *const which[] = { "Off", "Chosen sites", "Every site" };
	short r;
	set_text(s, x, set_y(s, 0), "Run pages' scripts (JavaScript)");
	r = set_radio(s, x, set_y(s, 1), 13, which, 3, &s_scripts);
	if (!br.scripts && r > 0) {
		/* no FPU (68881, 68882): no scripts here, the choice greyed (the
		   guide says why) */
		short k;
		for (k = 0; k < 3; k++)
			set_radio_enable(s, r, k, 0);
	}
}

/* ---------------------------------------------------------------- Translate */

/* EWeb's Translate page (EWEB.PRG; AERA-Atari's
   standards/TRANSLATION-SERVICE.md, decided 8 Nov 2026): on or off (as View >
   Translate), the language pages are translated into, from those the
   Gateway has installed (asked for when the button is pressed, never
   before: with Translate off nothing goes to the Gateway), and common's
   Languages dialog for what the Gateway installs */
static char s_to[TR_LANG], to_label[17];
static short to_btn;
langs_job translate_job;
int translate_job_on;

/* a language's name for the button: the Gateway's as last asked, else
   the commonest's, else its code */
static char known_code[TR_LANGS_MAX][TR_LANG], known_name[TR_LANGS_MAX][LANGS_NAME];
static int nknown;

static void lang_label(const char *code, char *out, int size)
{
	static const char *const names[][2] = {
		{ "en", "English" }, { "he", "Hebrew" }, { "de", "German" }, { "fr", "French" },
		{ "es", "Spanish" }, { "it", "Italian" }, { "pt", "Portuguese" }, { "nl", "Dutch" },
		{ "ru", "Russian" }, { "ar", "Arabic" }, { "ja", "Japanese" }, { "zh", "Chinese" },
	};
	int i;
	for (i = 0; i < nknown; i++)
		if (!strcmp(known_code[i], code)) {
			str_copy(out, known_name[i], size);
			return;
		}
	for (i = 0; i < (int) (sizeof names / sizeof names[0]); i++)
		if (!strcmp(names[i][0], code)) {
			str_copy(out, names[i][1], size);
			return;
		}
	str_copy(out, code, size);
}

/* the Gateway's address as the Secure page has it now */
static const char *gate_now(void)
{
	static char g[sizeof s_gate];
	str_copy(g, s_gate, sizeof g);
	str_trim(g);
	return g;
}

static void say_no_gateway(const char *why)
{
	alert(1, "[1][The Gateway's languages|couldn't be had:|%.100s][ OK ]", why);
}

/* the button's words: a space, the language, "..." (a choice from the
   Gateway's list, 5.7's value button), 16 characters */
static void to_text(void)
{
	char n[LANGS_NAME];
	lang_label(s_to, n, sizeof n);
	snprintf(to_label, sizeof to_label, " %.11s...", n);
	while (strlen(to_label) < sizeof to_label - 1)
		strcat(to_label, " ");
}

/* "Translate into": the Gateway's installed languages (asked now, never
   before: with Translate off nothing goes to the Gateway) in the family's
   pop-up over the button, the one now chosen ticked (5.7) */
static void choose_language(SETTINGS *s, void *user)
{
	SBUF list;
	char err[160], *p, *e;
	static char lab[TR_LANGS_MAX][LANGS_NAME + 2];
	static const char *labp[TR_LANGS_MAX];
	short bx, by, k, n = 0, sel = 0;
	OBJECT *t = set_tree(s);
	(void) user;
	if (!gate_now()[0]) {
		say_no_gateway("set its address on the Secure page");
		return;
	}
	sb_init(&list);
	graf_mouse(BUSYBEE, 0);
	k = (short) translate_languages(gate_now(), opt.translate_port, &list, err, sizeof err);
	graf_mouse(ARROW, 0);
	if (!k) {
		sb_free(&list);
		say_no_gateway(err);
		return;
	}
	nknown = 0;
	for (p = list.s; p != NULL && *p && n < TR_LANGS_MAX; p = *e ? e + 1 : e) {
		TR_LANGINFO li;
		char *tab = strchr(p, '\t');
		e = strchr(p, '\n');
		if (e == NULL)
			e = p + strlen(p);
		if (tab == NULL || tab > e || tab - p >= TR_LANG)
			continue;
		memset(&li, 0, sizeof li);
		memcpy(li.code, p, (size_t) (tab - p));
		snprintf(li.name, sizeof li.name, "%.*s", (int) (e - tab - 1), tab + 1);
		if (li.name[0] && li.name[strlen(li.name) - 1] == '\r')
			li.name[strlen(li.name) - 1] = 0;
		str_copy(known_code[nknown], li.code, TR_LANG);
		langs_name(&li, known_name[nknown]);
		if (!strcmp(li.code, s_to))
			sel = n;
		/* (popup_m's labels: the words, the chosen one with the check
		   mark in front: popup.h) */
		snprintf(lab[n], sizeof lab[n], "%s%s", strcmp(li.code, s_to) ? "" : "\x08", known_name[nknown]);
		labp[n] = lab[n];
		nknown++;
		n++;
	}
	sb_free(&list);
	if (n == 0) {
		say_no_gateway("it has no language installed: Languages...");
		return;
	}
	/* over the button, its chosen row where the button is (settings.c's
	   pop-ups open so) */
	objc_offset(t, to_btn, &bx, &by);
	k = popup_m(bx, (short) (by - 3 - sel * (gl_hchar + 2)), labp, n);
	if (k >= 0 && k < nknown) {
		str_copy(s_to, known_code[k], sizeof s_to);
		to_text();
		log_event("translate into %s", s_to);
	}
}

/* Languages...: common's dialog; an install is a job on the Gateway that
   main.c follows on the status line (translate_job) */
static void languages(SETTINGS *s, void *user)
{
	static langs l;
	int r;
	(void) s, (void) user;
	if (!gate_now()[0]) {
		say_no_gateway("set its address on the Secure page");
		return;
	}
	memset(&l, 0, sizeof l);
	l.host = gate_now();
	l.port = opt.translate_port;
	r = langs_run(&l);
	log_event("languages %d job %d", r, l.job);
	if (r == 1 && l.job) {
		langs_job_begin(&translate_job, l.host, l.port, l.job, l.add_mb, pf_ms());
		translate_job_on = 1;
	}
}


/* EWeb's Translate page (EWEB.PRG) */
static void page_translate(SETTINGS *s, short x, short y, void *user)
{
	(void) y, (void) user;
	set_tick(s, x, set_y(s, 0), "Translate pages", &s_on[T_TRANSLATE]);
	set_text(s, x, set_y(s, 2), "Translate into");
	to_text();
	to_btn = set_value(s, x + 16, set_y(s, 2), 16, to_label, choose_language, NULL);
	set_button(s, x + 16, set_y(s, 4), 16, "Languages...", languages, NULL);
}
#endif

/* a number typed out of its range (the UI standards' D30, decided
   9 Nov 2026): the alert that says what to type, its page shown; OK
   refused, nothing changed silently (settings.c's check) */
static int settings_check(SETTINGS *s, void *user)
{
	const char *bad = NULL;
	short page = 0, field = f_zoom;
	long v;
	CODE_PAD((uintptr_t) s == 1, CP_DIALOGS_SETTINGS_CHECK);
	(void) user;
	v = atol(s_zoom);
	if (!s_zoom[0] || v < 50 || v > 200) {
		bad = "[1][The text size is a number|from 50 to 200 (per cent).][ OK ]";
		page = 1;
	} else if (s_cache[0] && atol(s_cache) > CACHE_MAX_MB) {
		bad = "[1][The disk cache can be at most|512 MB: type 512 or less.][ OK ]";
		field = f_cache;
#ifndef EW_ST
	} else if (!s_tt[0] || atol(s_tt) > 90) {
		bad = "[1][The TT RAM left for other|programs is a number from|0 to 90 (per cent).][ OK ]";
		field = f_tt;
	} else if (!s_ckb[0] || atol(s_ckb) < 64 || atol(s_ckb) > 1024) {
		bad = "[1][The cookie jar's size is a|number from 64 to 1024 (KB).][ OK ]";
		field = f_ckb;
#endif
	} else if (!s_gport[0] || (v = atol(s_gport)) < 1 || v > 65535) {
		bad = "[1][The Gateway's port is a|number from 1 to 65535.][ OK ]";
		page = 2;
		field = f_gport;
	}
	if (bad == NULL)
		return 1;
	log_event("settings refused: page %d", page + 1);
	alert(1, bad);
	if (page != set_page_now(s))
		set_show(s, page);
	set_focus(s, field);	/* (the cursor where the number is typed again: D30) */
	dlg_draw(set_tree(s), 0);	/* (what the alert covered) */
	badge_show();
	return 0;
}

/* 1 when the settings changed (they are in opt, and on the disk) */
int dlg_settings(void)
{
	CODE_PAD(set_open < -30000, CP_DIALOGS_DLG_SETTINGS);
	static const SET_PAGE pages[] = {
		{ "General", page_general }, { "Look", page_look }, { "Gateway", page_gateway },
#ifndef EW_ST
		{ "Scripts", page_scripts }, { "Translate", page_translate },
#endif
	};
	SET_DEF d;
	int r;
	s_on[T_PICTURES] = opt.pictures;
	s_on[T_FALCON] = (short) opt.falcon;
	s_on[T_DSP] = (short) opt.dsp;
	s_on[T_PICDSP] = opt.picdsp;
	s_on[T_PALETTE] = opt.palette;
	s_on[T_CACHEQUIT] = opt.cachequit;
#ifndef EW_ST
	s_scripts = opt.runscripts;
	s_on[T_NARROW] = opt.narrow;
	s_on[T_SYSFSEL] = opt.sysfsel;
	s_on[T_TRANSLATE] = opt.translate;
	str_copy(s_to, opt.translate_to, sizeof s_to);
#endif
	snprintf(s_zoom, sizeof s_zoom, "%d", opt.zoom);
	str_copy(s_search, opt.search, sizeof s_search);
	str_copy(s_gate, opt.gate, sizeof s_gate);
	snprintf(s_gport, sizeof s_gport, "%u", opt.gateport);
	snprintf(s_cache, sizeof s_cache, "%ld", cache_mb());
#ifndef EW_ST
	snprintf(s_tt, sizeof s_tt, "%d", opt.ttleave);
	snprintf(s_ckb, sizeof s_ckb, "%d", opt.cookiekb > 0 ? opt.cookiekb : CK_JAR_KB);
#endif
	memset(&d, 0, sizeof d);
	d.title = "Settings";
	d.pages = pages;
	d.npages = (short) (sizeof pages / sizeof pages[0]);
	d.page_w = 44;		/* (EWeb's long fields: settings.h) */
	/* the fullest page's rows from row 2, the row of air, the buttons'
	   row (decided 2 and 3 Dec 2026; settings_crowded 0, logged for the
	   rigs): the Gateway page's five on the ST edition; General's seven
	   in EWEB.PRG, eight with TT RAM's line (shown only where there is
	   TT RAM: under the buttons it was, a FireBee tester's screenshot,
	   13 Nov 2026) */
	d.height = 12;
#ifndef EW_ST
	d.height = 16;
	if (tt_free > 0)
		d.height = 17;
#endif
	d.check = settings_check;
	gap_tag("dialog: made");
	set_open = 0;
	settings_drawn = settings_drawn_now;
	r = settings_dialog(&d);
	settings_drawn = NULL;
	badge_close();
	if (!r)
		return 0;
	opt.pictures = s_on[T_PICTURES];
	opt.zoom = (short) atoi(s_zoom);	/* (in range: settings_check) */
	str_copy(opt.search, s_search, sizeof opt.search);
	str_copy(opt.gate, s_gate, sizeof opt.gate);
	str_trim(opt.gate);
	opt.gateport = (unsigned short) atol(s_gport);
	/* the size as it was unless it was changed (an INF without CACHE=
	   keeps following the machine's memory) */
	if (s_cache[0] && atol(s_cache) != cache_mb())
		opt.cache = (short) atol(s_cache);
#ifndef EW_ST
	if (atoi(s_tt) != opt.ttleave) {
		opt.ttleave = (short) atoi(s_tt);	/* (in range: settings_check) */
		mem_limits();
	}
	if (atoi(s_ckb) != (opt.cookiekb > 0 ? opt.cookiekb : CK_JAR_KB)) {
		opt.cookiekb = (short) atoi(s_ckb);	/* (in range: settings_check; kept once changed) */
		ck_max_bytes = opt.cookiekb * 1024L;
		ck_trim();			/* (smaller: the least used go now) */
	}
#endif
	opt.dsp = s_on[T_DSP];
	opt.picdsp = s_on[T_PICDSP];
	opt.palette = s_on[T_PALETTE];
	opt.cachequit = s_on[T_CACHEQUIT];
#ifndef EW_ST
	opt.narrow = s_on[T_NARROW];
	opt.sysfsel = s_on[T_SYSFSEL];
	opt.translate = s_on[T_TRANSLATE];
	if (s_to[0])
		str_copy(opt.translate_to, s_to, sizeof opt.translate_to);
	opt.runscripts = s_scripts;
#endif
	if (s_on[T_FALCON] != opt.falcon)
		falcon_mode_set(s_on[T_FALCON]);	/* says why when it can't */
	return 1;
}

/* ---------------------------------------------------------------- a question and its answer */

static char p_lines[3][44], p_answer[256];

/* a question (UTF-8) under a title, its answer typed in a field (UTF-8,
   what it was first); 1 OK, 0 Cancel: a page's prompt(), Edit > Find */
static int ask(const char *title, const char *text, char *answer, int size)
{
	char a[200];
	const char *s;
	short field, ok, r, x, y, w, h, k, band;
	long n;
	char *u;
	/* the question in at most three lines of 40 */
	atari_text(text, a, sizeof a);
	memset(p_lines, 0, sizeof p_lines);
	for (s = a, k = 0; *s && k < 3; k++) {
		size_t len = strlen(s), cut = len > 40 ? 40 : len;
		if (len > 40)
			while (cut > 20 && s[cut] != ' ')
				cut--;
		memcpy(p_lines[k], s, cut);
		p_lines[k][cut] = 0;
		s += cut;
		while (*s == ' ' || *s == '\n')
			s++;
	}
	atari_text(answer, p_answer, sizeof p_answer);
	/* (the family's geometry, 6.1: margins 2, Cancel at W - 24, OK at
	   W - 12, 10 wide) */
	db_start(44, 9);
	band = db_band(&db, 44, title);
	for (k = 0; k < 3; k++)
		if (p_lines[k][0])
			db_text(&db, 2, (short) (2 + k), p_lines[k]);
	field = db_framed(&db, db_long(&db, 2, 5, p_answer, 40, sizeof p_answer - 1, 0));
	db_button(&db, 20, 7, 10, "Cancel", EXIT);
	ok = db_button(&db, 32, 7, 10, "OK", EXIT | DEFAULT);
	db_end(&db);
	dlg_band(band);		/* (in a window: its title bar, 3.5) */
	dlg_open(tree, &x, &y, &w, &h);
	badge_open(tree, band);
	r = dlg_do(tree, field, (short) (ok - 1));
	badge_close();
	dlg_close();
	if (r >= 0)
		tree[r & 0x7fff].ob_state &= ~SELECTED;
	if (r < 0 || (r & 0x7fff) != ok)
		return 0;
	u = atari_to_utf8(p_answer, (long) strlen(p_answer), &n);
	if (u != NULL) {
		str_copy(answer, u, size);
		free(u);
	}
	return 1;
}

/* ---------------------------------------------------------------- the quit's box */

/* what quitting does, said while it does it, with a bar of how far it
   is (decided 29 Oct 2026: on a slow disk a quit took half a minute, the
   screen as it was). No buttons: it closes when the work is done */
static char q_what[44];
static short q_open, q_text, q_frame, q_at;

/* the bar's part from..to (1024ths), the family's progress bar
   (common's progbar, the guidelines' 5.9) inside its frame */
static void q_bar(short from, short to)
{
	short x, y;
	GRECT r;
	if (to <= from)
		return;
	CODE_PAD(from == -12345, CP_DIALOGS_Q_BAR);
	objc_offset(tree, q_frame, &x, &y);
	r.x = x + 1;
	r.y = y + 1;
	r.w = tree[q_frame].ob_width - 2;
	r.h = tree[q_frame].ob_height - 2;
	/* (only where the box shows: under MiNT a window, which another
	   may cover; else drawn by its WM_REDRAW, q_more. Under the lock, the
	   family's rule: the hub, 13 Dec 2026) */
	wind_update(BEG_UPDATE);
	if (dlg_cut(&r.x, &r.y, &r.w, &r.h)) {
		graf_mouse(M_OFF, 0);
		clip_on(&r);
		objc_offset(tree, q_frame, &x, &y);
		progbar_fill(vdi_h, x + 1, y + 1, tree[q_frame].ob_width - 2, tree[q_frame].ob_height - 2, from, to);
		graf_mouse(M_ON, 0);
	}
	wind_update(END_UPDATE);
}

/* dlg_more's: the bar in a piece of the box drawn again */
static void q_more(short x, short y, short w, short h)
{
	short fx, fy;
	GRECT r, a;
	CODE_PAD(w == -12345, CP_DIALOGS_Q_MORE);
	if (q_at <= 0)
		return;
	objc_offset(tree, q_frame, &fx, &fy);
	r.x = fx + 1;
	r.y = fy + 1;
	r.w = tree[q_frame].ob_width - 2;
	r.h = tree[q_frame].ob_height - 2;
	a.x = x, a.y = y, a.w = w, a.h = h;
	if (!rect_and(&r, &a))
		return;
	graf_mouse(M_OFF, 0);
	clip_on(&r);
	progbar_fill(vdi_h, fx + 1, fy + 1, tree[q_frame].ob_width - 2, tree[q_frame].ob_height - 2, 0, q_at);
	graf_mouse(M_ON, 0);
}

static short q_part(int permille)
{
	return (short) ((long) permille * PB_FULL / 1000);
}

/* nothing shown (the accessory's AC_CLOSE: the program in front is ending) */
int quit_box_off;

void quit_box(const char *what, int permille)
{
	short x, y, w, h;
	CODE_PAD(permille == -12345, CP_DIALOGS_QUIT_BOX);
	if (quit_box_off)
		return;
	if (permille < 0)
		permille = 0;
	if (permille > 1000)
		permille = 1000;
	str_copy(q_what, what, sizeof q_what);
	if (!q_open) {
		short band;
		db_start(44, 6);
		band = db_band(&db, 44, " Closing EWeb");
		q_text = db_text(&db, 2, 2, q_what);
		tree[q_text].ob_width = 40;	/* (the longest step's words) */
		q_frame = db_add(&db, G_BOX, 0, 0, 0x00011100L, 2, 4, 40, 1);
		db_end(&db);
		dlg_band(band);		/* (in a window: its title bar, 3.5) */
		dlg_open(tree, &x, &y, &w, &h);
		dlg_more(q_more);
		q_open = 1;
		q_at = q_part(permille);
		q_bar(0, q_at);
		log_event("quit box %d %s", permille, q_what);
		return;
	}
	dlg_draw(tree, 0);	/* the box whole: the last step's words gone */
	q_at = q_part(permille);
	q_bar(0, q_at);
	log_event("quit box %d %s", permille, q_what);
}

void quit_bar(int permille)
{
	short w;
	if (!q_open)
		return;
	if (permille > 1000)
		permille = 1000;
	w = q_part(permille);
	if (w * (long) (tree[q_frame].ob_width - 2) / PB_FULL <= q_at * (long) (tree[q_frame].ob_width - 2) / PB_FULL)
		return;		/* nothing more to show (a pixel or less) */
	q_bar(q_at, w);	/* only what is new (the guidelines' Speed) */
	q_at = w;
	log_event("quit box %d %s", permille, q_what);
}

void quit_box_close(void)
{
	CODE_PAD(q_at == -12345, CP_DIALOGS_QUIT_BOX_CLOSE);
#ifndef EW_ST
	/* the accessory: the box was opened over EWeb's window, which has
	   gone since, so the screen it kept from under it is that window's;
	   put back, it is a white box on whatever is there now (the TT
	   desktop's open window). The area drawn again by its owners, as a
	   program's end has the whole screen (the busy bee's report, 1 Dec
	   2026) */
	extern short _is_acc;
	short x = 0, y = 0, w = 0, h = 0;
	if (q_open && _is_acc)
		dlg_area(&x, &y, &w, &h);
#endif
	if (q_open)
		dlg_close();
#ifndef EW_ST
	if (w > 0 && h > 0)
		form_dial(FMD_FINISH, x - 16, y - 16, w + 32, h + 32);	/* (its frame, 3D edge and shadow too) */
#endif
	q_open = 0;
}

#ifndef EW_ST	/* the ST edition stays as 1.0 has it (decided 4 Nov 2026) */
/* ---------------------------------------------------------------- the download's box */

/* a file saved as it comes (decided 9 Nov 2026): its name, a bar of how
   much of it has come by its size (the family's progress bar, 5.9), the
   KB so far and of how many, and Cancel (Esc and Undo too: 3.5). In a
   window where the AES runs several programs (3.5), drawn over the screen
   on TOS. Opened once the file is chosen, closed when it is saved,
   stopped or failed */
static char d_name[16], d_size[48];
static short d_open, d_size_o, d_frame, d_cancel, d_at;
static long d_kb = -2, d_total;

/* n with commas for thousands: "12,345" */
static void d_num(char *out, int size, long n)
{
	char t[16];
	int len, k, o = 0;
	snprintf(t, sizeof t, "%ld", n);
	len = (int) strlen(t);
	for (k = 0; k < len && o < size - 1; k++) {
		if (k > 0 && (len - k) % 3 == 0 && o < size - 2)
			out[o++] = ',';
		out[o++] = t[k];
	}
	out[o] = 0;
}

/* the bar's part from..to (1024ths), through what shows of it */
static void d_bar(short from, short to, short cx, short cy, short cw, short ch)
{
	short x, y;
	GRECT r;
	if (to <= from)
		return;
	objc_offset(tree, d_frame, &x, &y);
	r.x = x + 1;
	r.y = y + 1;
	r.w = tree[d_frame].ob_width - 2;
	r.h = tree[d_frame].ob_height - 2;
	/* (within the piece asked for, and what of the window shows) */
	if (cw > 0) {
		short x2 = r.x + r.w, y2 = r.y + r.h;
		if (r.x < cx)
			r.x = cx;
		if (r.y < cy)
			r.y = cy;
		if (x2 > cx + cw)
			x2 = cx + cw;
		if (y2 > cy + ch)
			y2 = cy + ch;
		if (x2 <= r.x || y2 <= r.y)
			return;
		r.w = x2 - r.x;
		r.h = y2 - r.y;
	}
	if (!dlg_cut(&r.x, &r.y, &r.w, &r.h))
		return;
	graf_mouse(M_OFF, 0);
	clip_on(&r);
	objc_offset(tree, d_frame, &x, &y);
	progbar_fill(vdi_h, x + 1, y + 1, tree[d_frame].ob_width - 2, tree[d_frame].ob_height - 2, from, to);
	graf_mouse(M_ON, 0);
}

/* dlg_more's: a piece of the window drawn again, the bar in it */
static void d_more(short x, short y, short w, short h)
{
	d_bar(0, d_at, x, y, w, h);
}

/* bytes as "512 KB" or "3.4 MB" (one decimal, no floating point: the
   family's job formats, D35) */
static void d_bytes(char *out, int size, long n)
{
	long tenths;
	char t[16];
	if (n < 1024L * 1024) {
		d_num(t, sizeof t, n >> 10);
		snprintf(out, size, "%s KB", t);
		return;
	}
	tenths = ((n >> 10) * 10 + 512) >> 10;
	d_num(t, sizeof t, tenths / 10);
	snprintf(out, size, "%s.%ld MB", t, tenths % 10);
}

static void d_size_text(long got)
{
	char a[16], b[16];
	d_bytes(a, sizeof a, got);
	if (d_total > 0) {
		d_bytes(b, sizeof b, d_total);
		snprintf(d_size, sizeof d_size, "%s of %s", a, b);	/* "12 KB of 3.4 MB" */
	} else {
		snprintf(d_size, sizeof d_size, "%s", a);
	}
}

void dl_box(const char *name, long total)
{
	short x, y, w, h, band;
	if (d_open)
		dl_box_close();
	str_copy(d_name, name, sizeof d_name);
	d_total = total;
	d_at = 0;
	d_kb = 0;
	d_size_text(0);
	/* (the family's geometry, 6.1: margins 2, the button at W - 12) */
	db_start(44, 8);
	band = db_band(&db, 44, " Downloading");
	db_text(&db, 2, 2, d_name);
	d_frame = db_add(&db, G_BOX, 0, 0, 0x00011100L, 2, 4, 40, 1);
	d_size_o = db_text(&db, 2, 6, d_size);
	tree[d_size_o].ob_width = 28;	/* (the longest: "1,023 KB of 99,999.9 MB") */
	/* Stop: a job's, not a dialog's Cancel (D31) */
	d_cancel = db_button(&db, 32, 6, 10, "Stop", EXIT);
	db_end(&db);
	dlg_band(band);		/* (in a window: its title bar, 3.5) */
	dlg_open(tree, &x, &y, &w, &h);
	dlg_more(d_more);
	d_open = 1;
	objc_offset(tree, d_cancel, &x, &y);
	log_event("download box %s %ld cancel %d %d %d %d", d_name, total, x, y, tree[d_cancel].ob_width,
		  tree[d_cancel].ob_height);
	dlg_area(&x, &y, &w, &h);
	log_event("download box area %d %d %d %d%s", x, y, w, h, dlg_in_window() ? " window" : "");
}

int dl_box_up(void)
{
	return d_open;
}

void dl_box_step(long got)
{
	short w;
	if (!d_open)
		return;
	if (got >> 10 != d_kb) {
		/* the KB: the line drawn again on its ground (a G_STRING
		   leaves the last figures under the new ones) */
		d_kb = got >> 10;
		d_size_text(got);
		dlg_draw_range(tree, d_size_o, d_size_o, (short) (d_size_o + 1), 1, 0);
	}
	if (d_total <= 0)
		return;
	{
		long g = got, t = d_total;
		while (t > 0x1fffffL) {	/* (no overflow: no float on the 68030 build) */
			g >>= 1;
			t >>= 1;
		}
		w = (short) (g >= t ? PB_FULL : g * PB_FULL / t);
	}
	if (w * (long) (tree[d_frame].ob_width - 2) / PB_FULL <= d_at * (long) (tree[d_frame].ob_width - 2) / PB_FULL)
		return;		/* nothing more to show (a pixel or less) */
	d_bar(d_at, w, 0, 0, 0, 0);	/* only what is new (the guidelines' Speed) */
	d_at = w;
}

/* a press's release waited for, a tenth of a second at a time while
   the button is down: a release that came before the wait (a quick
   click) is never waited for (the box hung with its Stop pressed) */
static void d_release(short mb)
{
	short m[8], mx, my, ks;
	AEVENT e;
	while ((mb & 1) && !(evnt_multi_(MU_BUTTON | MU_TIMER, 1, 1, 0, 100, m, &e) & MU_BUTTON))
		graf_mkstate(&mx, &my, &mb, &ks);
}

/* the box's own events: 1 Stop (pressed, or Esc, Undo, its closer) */
int dl_box_event(short which, const AEVENT *ev)
{
	if (!d_open)
		return 0;
	if ((which & MU_KEYBD) && (dlg_esc(ev->kreturn) || dlg_undo(ev->kreturn)))
		return 1;
	if (which & MU_BUTTON) {
		short o = dlg_find(tree, ev->mx, ev->my), mx, my, mb, ks;
		log_event("download box click %d %d on %d", ev->mx, ev->my, o);
		graf_mkstate(&mx, &my, &mb, &ks);
		if (o == d_cancel) {
			/* Stop in a job acts on the press (D32, the written
			   exception to 5.8's release): shown pressed, the
			   release waited for so that the AES isn't left with
			   the button held */
			tree[d_cancel].ob_state |= SELECTED;
			dlg_draw(tree, d_cancel);
			d_release(mb);
			return 1;
		}
		/* a press elsewhere: its release waited for here, or the AES
		   keeps the button held and no later click comes */
		d_release(mb);
	}
	return 0;
}

void dl_box_close(void)
{
	if (!d_open)
		return;
	tree[d_cancel].ob_state &= ~SELECTED;
	dlg_close();
	d_open = 0;
}
#endif

#ifndef EW_ST	/* the ST edition runs no scripts */
int dlg_prompt(const char *text, char *answer, int size)
{
	return ask(" The page asks", text, answer, size);
}
#endif

int find_dialog(char *words, int size)
{
	return ask(" Find on this page", "Words to find (Return; then ^G finds the next, Shift-^G the one before):",
		   words, size);
}

#ifndef EW_ST
/* a bookmark's name, for its tile's pen on about:bookmarks, or a folder's,
   for the pen by its name (UTF-8 both ways) */
int rename_dialog(char *name, int size, int folder)
{
	return folder ? ask(" Rename folder", "The folder's name:", name, size) :
			ask(" Rename bookmark", "The bookmark's name:", name, size);
}
#endif
