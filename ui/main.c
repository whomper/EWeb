/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * main.c - EWEB.PRG: start-up, the menu bar, the event loop, the
 * commands behind the menus, keys and toolbar, the settings (EWEB.INF,
 * next to the program), and staying alive while a page loads (Esc, Undo
 * and Stop stop it). Laid out as EFTP's main.c.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#include "charset.h"
#include "ui.h"
#include "fsel.h"
#include "text.h"
#ifndef EW_ST
#include "tlsovl.h"
#endif
#include "aboutbox.h"
#include "av.h"
#include "bookmark.h"
#ifndef EW_ST
#include "bmicon.h"
#endif
#include "history.h"
#include "clip.h"
#include "conn.h"
#include "translate.h"
#ifndef EW_ST
#include "langs.h"
extern langs_job translate_job;
#endif
#include "cookie.h"
#include "crash.h"
#include "dcache.h"
#include "dd.h"
#include "dialog.h"
#include "filepick.h"
#include "panebar.h"
#include "font.h"
#include "help.h"
#include "http.h"
#include "img.h"
#include "js.h"
#include "mbar.h"
#include "notify.h"
#include "pic.h"
#include "plat.h"
#include "secret.h"
#include "tls.h"
#include "tooltip.h"
#include "util.h"
#ifndef EW_ST
#include "dspjpeg.h"
#include "js_ovl.h"
#ifndef EW_ST
#include "tw_ovl.h"
#include "bm_ovl.h"
#endif
#endif
#include "codepad.h"
#ifndef EW_ST
#include "stpool.h"
#include "accmem.h"
#include "twin.h"
#endif

/* the stack's size (the Makefile's, crt0's too) and the room kept under
   the floor (DESIGN.md, The stack) */
#ifndef EW_STACK
#error "EW_STACK: the Makefile gives crt0's stack size"
#endif
#define EW_STACK_ROOM (16L * 1024)
#ifndef EW_ST
/* EWEB.PRG's: crt0's in the BSS is EW_BSS_STACK (the Makefile's), app_main
   runs it on one of EW_STACK taken from GEMDOS, or of EW_STACK_SMALL where
   the largest block free is under EW_STACK_AMPLE (a stock 4 MB Falcon:
   under NVDI the 256 KB in the BSS were what a big page lacked) */
#ifndef EW_BSS_STACK
#error "EW_BSS_STACK: the Makefile gives crt0's stack size for EWEB.PRG"
#endif
#define EW_STACK_SMALL (96L * 1024)
#define EW_STACK_AMPLE (4L << 20)
int on_stack(int (*fn)(void), void *top);	/* atari/onstack.S */
static char *stack_lo;				/* the stack's lowest byte */
static long stack_size;				/* and its bytes */
#endif

#ifndef EWEB_VERSION
#define EWEB_VERSION ""
#endif

short vdi_h, cw, ch, scr_w, scr_h, desk_x, desk_y, desk_w, desk_h, planes;
short gl_wchar, gl_hchar;
short ap_id;
static int user_quit;		/* Quit, or the last window closed: the user's (4.6's --back) */

#define FROGFIND "http://frogfind.com/?q=%s"
/* words typed in the address: DuckDuckGo Lite (decided 27 Nov 2026), the
   ST edition's FrogFind still (frozen, and http: no TLS of its own) */
#ifndef EW_ST
#define DDG_LITE "https://lite.duckduckgo.com/lite/?q=%s"
#define SEARCH_DEFAULT DDG_LITE
#else
#define SEARCH_DEFAULT FROGFIND
#endif

EWOPT opt = { 1, 1, "", SEARCH_DEFAULT, 100, 0, 0, 0, 0, "", 1, "", HTTP_GATEWAY_PORT, 0, "", -1, 1, 1, 1,
	       1, "", 0, 1, 1, 0, "en", 8480
#ifndef EW_ST
	       , 50, 0, 1, "", "", 0, "", 0
#endif
};	/* (runscripts, noscripts, log, trackers, cachequit, translate,
	   translate_to, translate_port, ttleave, sysfsel, narrow, wide, folder,
	   cookiekb, resume, resume_y) */
int loading;
/* 1.24's never-run pads: each function 1.24 changed made the size that
   keeps main.o's code after it at 1.23's places modulo 256, the shipped
   build's and the speed build's (AES_PROFILE) each its own, so that the
   paired speed run times the change, not where the code fell (loading is
   never so low: a test the compiler can't take out) */
#if defined EW_TOS && !defined EW_ST
#define MAIN_PAD(n) do { if (__builtin_expect(loading < -30000, 0)) __asm__ __volatile__(".skip " n); } while (0)
#else
#define MAIN_PAD(n) do { } while (0)
#endif
#ifdef AES_PROFILE
#define PAD_LOADED "118"
#define PAD_LIVE "32"
#define PAD_HANDLE "230"
#define PAD_APP_RUN "210"
#else
#define PAD_LOADED "118"
#define PAD_LIVE "32"
#define PAD_HANDLE "226"
#define PAD_APP_RUN "218"
#endif
/* live view (webgate's own page, http://webgate/live): the next page is
   shown once its picture (the Gateway's browser's screen) is in, the one
   before kept on the screen meanwhile with the busy pointer: shown at
   once, it was white with the picture's alt text until the picture came
   (decided 21 Nov 2026) */
#ifndef EW_ST	/* (live view's hold and typing: not in the frozen ST edition) */
int live_hold;
static int live_shown;		/* the page on the screen is live view's */

static int is_live(const char *url)
{
	return url != NULL && strncmp(url, "http://webgate/live", 19) == 0;
}

static void live_release(void)
{
	live_hold = 0;
	win_page_changed();
	graf_mouse(ARROW, 0);
}
#endif
static short quit;
#ifndef EW_ST
/* EWEB.ACC (DESIGN.md, The accessory: EWEB.ACC): the same file as EWEB.PRG,
   started by TOS as an accessory (crt0's _is_acc) */
extern short _is_acc;
extern void *(*pf_st_alloc)(long n);	/* atari/plat_tos.c */
extern int quit_box_off;		/* ui/dialogs.c */
static short is_acc;
static short acc_closed;		/* AC_CLOSE: the AES closed EWeb's windows */
extern const MBAR_TITLE *acc_bar;	/* acc.c: the toolbar's menu reads the bar's table */
extern MBAR *acc_mbar;
/* (the accessory's functions at the file's end: the program's code stays
   at 1.27's places, the speed rig's) */
#else
#define is_acc 0
#endif

/* the language pages are translated into, NULL with Translate off (the ST
   edition has no translation: frozen, DESIGN.md) */
static const char *translate_to(void)
{
#ifndef EW_ST
	if (opt.translate && opt.translate_to[0])
		return opt.translate_to;
#endif
	return NULL;
}
static int pics;		/* the page's pictures are coming: the window scrolls meanwhile */
#ifndef EW_ST
static int bgicons;		/* a bookmark's icon is coming, behind the scenes (icons_step) */
/* (its stretches between event calls, the longest, and when the user's
   first event came during it: logged, for the rigs, as the guidelines'
   times for a key or click) */
static unsigned long ic_at, ic_most, ic_user;
static unsigned long user_t;	/* the user's last key, click or message */
#define ICONS_REST 2000		/* (ms at rest before the icons are looked for) */
#endif
static int xlating;		/* a piece of the page is with the Gateway to translate (pics too) */
/* what came while a picture did and isn't the window's own (a menu, a
   click, a key that isn't scrolling): done in turn when the picture has
   stopped (keys typed meanwhile were lost after the first: demozoo.org,
   26 Oct 2026) */
#define LATER 32
typedef struct {
	short which, msg[8];
	AEVENT ev;
} LATER_EV;
static LATER_EV later[LATER];
/* (later's events copied to be done: what one does may put off more) */
static LATER_EV later_now[LATER];
static int nlater;



/* ---------------------------------------------------------------- the menu bar */

static const MBAR_ITEM m_desk[] = {
	{ "About EWeb...", 0, C_ABOUT },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_file[] = {
#ifdef EW_ST
	{ "New window", "^N", C_NEWWIN },
#endif
	{ "Open address...", "^L", C_OPENURL },
	{ "Open file...", "^O", C_OPENFILE },
	{ "Save page as...", "^S", C_SAVE },
#ifndef EW_ST
	{ "Import cookies...", 0, C_IMPORT },	/* (a Mac's Safari's: decided 27 Nov 2026) */
	{ "Import passwords...", 0, C_PWIMPORT },	/* (Chrome's and Safari's: decided 10 Dec 2026) */
#endif
	{ "-", 0, 0 },
	{ "Reload", "^R", C_RELOAD },
	{ "Stop", "Esc", C_STOP },
	{ "-", 0, 0 },
#ifdef EW_ST
	{ "Close window", "^U", C_CLOSE },
	{ "Next window", "^W", C_NEXTWIN },
#endif
	{ "Quit", "^Q", C_QUIT },	/* (last under its line: the windows' commands are the Window
					   menu's where there is one, decided 3 Dec 2026) */
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_edit[] = {
	{ "Cut", "^X", C_CUT },
	{ "Copy", "^C", C_COPY },
	{ "Paste", "^V", C_PASTE },
	{ "-", 0, 0 },
	{ "Select all", "^A", C_SELALL },
	{ "-", 0, 0 },
	{ "Find...", "^F", C_FIND },
	{ "Find next", "^G", C_FINDNEXT },
	{ "Find previous", "\x01^G", C_FINDPREV },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_view[] = {
	{ "Back", "Undo", C_BACK },
	{ "Forward", "\x01^Z", C_FORWARD },
	{ "Home", 0, C_HOME },
	{ "History", "^Y", C_HISTORY },
#ifndef EW_ST
	{ "Passwords", 0, C_PASSWORDS },	/* (about:passwords: decided 10 Dec 2026) */
#endif
	{ "-", 0, 0 },
	{ "Larger text", "^+", C_LARGER },
	{ "Smaller text", "^-", C_SMALLER },
	{ "Actual size", "^0", C_ACTUAL },
#ifndef EW_ST
	{ "Desktop width", 0, C_WIDE },	/* (this site laid out 1024 wide: decided 27 Nov 2026) */
#endif
	{ "Encoding...", 0, C_ENCODING },
#ifndef EW_ST
	{ "Page source", 0, C_SOURCE },	/* (decided 21 Nov 2026; the ST edition is frozen) */
#endif
	{ "-", 0, 0 },
	{ "Show pictures", 0, C_PICTURES },
#ifndef EW_ST
	{ "Translate", 0, C_TRANSLATE },	/* (the ST edition is frozen: DESIGN.md) */
#endif
	{ "-", 0, 0 },
	{ "Through the Gateway's browser", 0, C_SNAPSHOT },
	{ "Live view", 0, C_LIVE },
	{ 0, 0, 0 }
};
/* Bookmarks: the commands, then the first BM_MENU bookmarks, made again
   when they change (bm_menu) */
#define BM_MENU 20
static MBAR_ITEM m_bm[3 + BM_MENU + 1];
static char bm_text[BM_MENU][40];
static unsigned bm_seen;
static int bm_shown;		/* (the bookmarks in the menu: as many as fit, bm_items) */
#ifndef EW_ST
/* Window: EWeb's open windows, the oldest first, by their pages' titles,
   the one in front ticked; choosing one brings it to the front (the owner,
   14 Nov 2026: "the open windows list also accessible in menu just like
   any multi window applications"), after the windows' commands, New
   window, Close window and Next window, and a line (the guidelines' 3.1,
   ui/MENUS.md 1.4 and 1.5: decided 3 Dec 2026; they were in File). Made
   again when the list's words change (win_items, bm_menu); the ST edition
   is frozen (DESIGN.md) and has no Window menu */
#define WIN_MENU 8		/* (win_max's most) */
#define WIN_CMDS 4		/* (the commands and the line before the list) */
#define C_WIN (C_BM + BM_MENU)	/* C_WIN + i: the Window menu's ith window */
static MBAR_ITEM m_win[WIN_CMDS + WIN_MENU + 1];
static char win_text[WIN_MENU][40];
static ewin *win_listed[WIN_MENU];
static int win_n;
#endif
static const MBAR_ITEM m_opts[] = {
	{ "Settings...", "^,", C_SETTINGS },
	{ "-", 0, 0 },		/* (Settings, a line, the ticks: D6, D13) */
	{ "Direct connection", 0, C_FALCON },
#ifndef EW_ST
	{ "Run this site's scripts", 0, C_SCRIPTS },
#endif
	{ "Write a log", 0, C_LOG },	/* EWEB.LOG, as ECal's and EContact's */
	/* (the Hebrew keyboard is F10's alone, no menu item: the owner, 7 Nov
	   2026, the guidelines' 5.3) */
	{ "-", 0, 0 },
	{ "Use this page as home", 0, C_SETHOME },
	{ "-", 0, 0 },
	{ "Forget cookies...", 0, C_COOKIES },
	{ "Forget history...", 0, C_FORGETHG },
	{ "Empty the cache...", 0, C_CACHE },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_help[] = {
	{ "EWeb help", "Help", C_HELP },
	{ "Keys...", 0, C_KEYS },
	{ 0, 0, 0 }
};
static const MBAR_TITLE bar[] = {
	{ " EWeb ", m_desk },
	{ " File ", m_file },
	{ " Edit ", m_edit },
	{ " View ", m_view },
	{ " Bookmarks ", m_bm },
#ifndef EW_ST
	{ " Window ", m_win },
#endif
	{ " Options ", m_opts },
	{ " Help ", m_help },
	{ 0, 0 }
};
static MBAR mb;

/* the Bookmarks menu's items from the bookmarks: their titles (else
   their addresses) in the system font's characters, cut to fit */
static void bm_items(void)
{
	int i, n = 0, width = 22;	/* ("  Show bookmarks  ^B ") */
	CODE_PAD(loading < -30000, CP_MAIN_BM_ITEMS);
	m_bm[n].text = "Add bookmark";
	m_bm[n].key = "^D";
	m_bm[n++].cmd = C_BMADD;
	m_bm[n].text = "Show bookmarks";
	m_bm[n].key = "^B";
	m_bm[n++].cmd = C_BMSHOW;
	for (i = 0; i < bm_n && i < BM_MENU; i++) {
		char t[160];
		const char *u = bm_list[i].url, *s = strstr(u, "://");
		atari_text(bm_list[i].title[0] ? bm_list[i].title : s ? s + 3 : u, t, sizeof t);
		if (strlen(t) > 30)
			strcpy(t + 27, "...");
		/* the AES saves what is under a drop-down in a quarter of the
		   screen's memory: a bigger one bombs as it drops down (a
		   bookmark file from Safari, 4 Dec 2026). So the menu lists the
		   bookmarks that fit, measured as common's mbar_build makes the
		   box ("  Text  "), with its edges and the words it is saved in;
		   Show bookmarks has them all */
		{
			int w = (int)strlen(t) + 4 > width ? (int)strlen(t) + 4 : width;
			long need = ((long)w * gl_wchar + 32) * ((long)(n + 1 + (i == 0)) * gl_hchar + 4);
			if (need > (long)scr_w * scr_h / 4)
				break;
			width = w;
		}
		if (i == 0) {
			m_bm[n].text = "-";
			m_bm[n].key = 0;
			m_bm[n++].cmd = 0;
		}
		str_copy(bm_text[i], t, sizeof bm_text[i]);
		m_bm[n].text = bm_text[i];
		m_bm[n].key = 0;
		m_bm[n++].cmd = C_BM + i;
	}
	memset(&m_bm[n], 0, sizeof m_bm[n]);
	bm_shown = i;
	bm_seen = bm_changes;
}

#ifndef EW_ST
/* the Window menu's items from EWeb's windows, the oldest first: each its
   page's title (the window's name without " EWeb - "), else its address's
   host, else "New window", in the system font's characters, cut to fit;
   1 if the words changed since the menu was last made */
static int win_items(void)
{
	static const MBAR_ITEM cmds[WIN_CMDS] = {
		{ "New window", "^N", C_NEWWIN },
		{ "Close window", "^U", C_CLOSE },
		{ "Next window", "^W", C_NEXTWIN },
		{ "-", 0, 0 },
	};
	MBAR_ITEM *m_list = m_win + WIN_CMDS;
	ewin *all[WIN_MENU], *w;
	int n = 0, i, changed = 0;
	memcpy(m_win, cmds, sizeof cmds);
	for (w = wins; w != NULL && n < WIN_MENU; w = w->next)
		if (w->h > 0)
			all[n++] = w;		/* (the newest first: listed backwards) */
	if (n != win_n)
		changed = 1;
	for (i = 0; i < n; i++) {
		char t[160];
		const char *s;
		w = all[n - 1 - i];
		s = w->title;
		if (strncmp(s, " EWeb - ", 8) == 0)
			str_copy(t, s + 8, sizeof t);
		else if (w->b.url[0] && (s = strstr(w->b.url, "://")) != NULL)
			atari_text(s + 3, t, sizeof t);
		else
			str_copy(t, "New window", sizeof t);
		{
			size_t l = strlen(t);
			while (l > 0 && t[l - 1] == ' ')
				t[--l] = 0;
			if (l > 30)
				strcpy(t + 27, "...");
		}
		if (win_listed[i] != w || strcmp(win_text[i], t) != 0)
			changed = 1;
		str_copy(win_text[i], t, sizeof win_text[i]);
		win_listed[i] = w;
		m_list[i].text = win_text[i];
		m_list[i].key = 0;
		m_list[i].cmd = C_WIN + i;
	}
	if (n == 0) {		/* (before the first window: one greyed line) */
		m_list[0].text = "No window";
		m_list[0].key = 0;
		m_list[0].cmd = C_WIN;
		n = 1;
		win_listed[0] = NULL;
	}
	memset(&m_list[n], 0, sizeof m_list[n]);
	win_n = n;
	return changed;
}
#endif

/* each menu entry's state as the AES has it (1 off, 2 on; 0 not set yet):
   menu_update runs at every key and click, and asks the AES only for
   what changed (its 45 calls were most of a letter typed on an ST) */
static unsigned char menu_was[2][512];
/* each command's object in the bar, found once a bar (common's
   mbar_object walks the whole tree: 40 of them after every key and click
   were 10 ms of an 8 MHz ST's); 0: not looked for yet, else object + 1 */
#define MENU_OBJS (C_BM + BM_MENU + 8)	/* (the bookmarks' and the windows' too: made again with the bar) */
static short menu_obj[MENU_OBJS];

static short obj_of(int cmd)
{
	if (cmd <= 0 || cmd >= MENU_OBJS)
		return mbar_object(&mb, cmd);
	if (menu_obj[cmd] == 0)
		menu_obj[cmd] = (short) (mbar_object(&mb, cmd) + 1);
	return (short) (menu_obj[cmd] - 1);
}

/* the menu bar made again when the bookmarks or the windows' list
   changed */
static void bm_menu(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_BM_MENU);
	MBAR old = mb;
	int wchanged = 0;
	if (mb.tree == NULL)
		return;		/* (not made yet: start-up makes it with these) */
#ifndef EW_ST
	wchanged = win_items();
	if (bar_later(bm_seen != bm_changes || wchanged, is_acc))
		return;		/* (another program's window in front: front.c) */
#else
	if (bm_seen == bm_changes && !wchanged)
		return;
#endif
	bm_items();
	if (mbar_build(&mb, bar, gl_wchar, gl_hchar, scr_w, scr_h)) {
		mb = old;		/* no memory: the menu as it was */
		return;
	}
	if (!is_acc) {		/* (the accessory has none: its toolbar's menu reads mb) */
		menu_bar(old.tree, 0);
		menu_bar(mb.tree, 1);
	}
	mbar_free(&old);
	memset(menu_was, 0, sizeof menu_was);	/* (a new tree, as made) */
	memset(menu_obj, 0, sizeof menu_obj);
}

static void menu_set(int check, short i, int on)
{
	unsigned char v = on ? 2 : 1;
	if (i < 0)
		return;
	if (i < 512 && menu_was[check][i] == v)
		return;
	if (i < 512)
		menu_was[check][i] = v;
	if (check)
		menu_icheck(mb.tree, i, on ? 1 : 0);
	else
		menu_ienable(mb.tree, i, on ? 1 : 0);
}

static void enable(int cmd, int on)
{
	menu_set(0, obj_of(cmd), on);
}

#ifndef EW_ST
/* the site a page is of, as SCRIPTS= names it: its host, or "file" for
   pages on the disk; 0 for none (EWeb's own pages) */
static int site_of(const char *url, char *out, int size)
{
	const char *h;
	char t[128];
	size_t n;
	if (strncmp(url, "file:", 5) == 0) {
		if (out != NULL)
			str_copy(out, "file", size);
		return 1;
	}
	if (strncmp(url, "http://", 7) != 0 && strncmp(url, "https://", 8) != 0)
		return 0;
	h = strstr(url, "://") + 3;
	n = strcspn(h, "/?#:");
	if (n == 0 || n >= sizeof t)
		return 0;
	memcpy(t, h, n);
	t[n] = 0;
	if (out != NULL)
		str_copy(out, t, size);
	return 1;
}

/* a list of sites (SCRIPTS=, NOSCRIPTS=) with site in it (on) or not */
static void site_list_set(char *list, int size, const char *site, int on)
{
	char out[sizeof opt.scripts];
	const char *s = list;
	size_t n = 0;
	out[0] = 0;
	while (*s) {
		const char *w;
		while (*s == ' ' || *s == ',')
			s++;
		w = s;
		while (*s && *s != ' ' && *s != ',')
			s++;
		if (s == w || ((size_t) (s - w) == strlen(site) && strncmp(w, site, (size_t) (s - w)) == 0))
			continue;
		if (n + (size_t) (s - w) + 2 >= sizeof out)
			break;
		if (n)
			out[n++] = ' ';
		memcpy(out + n, w, (size_t) (s - w));
		n += (size_t) (s - w);
		out[n] = 0;
	}
	if (on && n + strlen(site) + 2 < sizeof out) {
		if (n)
			out[n++] = ' ';
		strcpy(out + n, site);
	}
	str_copy(list, out, size);
}

/* the settings for scripts given to a window's browser (as it is made,
   after Settings) */
static void scripts_apply(browser *b)
{
	b->script_sites = opt.scripts;
	b->noscript_sites = opt.noscripts;
	b->script_mode = opt.runscripts;
}

/* this site's scripts on or off: on the sites chosen, its name added to
   SCRIPTS= or taken out; on every site, taken out of NOSCRIPTS= or added
   (and tried again if they were too much before) */
static void scripts_toggle(void)
{
	char site[128];
	int on = !br_scripts_for(&br, br.url);
	if (!site_of(br.url, site, sizeof site))
		return;
	if (opt.runscripts == 2) {
		site_list_set(opt.noscripts, sizeof opt.noscripts, site, !on);
		if (on)
			br_scripts_retry(&br, br.url);
	} else {
		site_list_set(opt.scripts, sizeof opt.scripts, site, on);
	}
	settings_save();
	log_event("scripts %s %s", on ? "on" : "off", site);
}

#endif

#ifndef EW_ST
/* View > Desktop width's state for the page shown (menu_update) */
static const void *wide_of;
static unsigned long wide_at;
static char wide_ok, wide_on;
#endif

void menu_update(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_MENU_UPDATE);
	int addr = win_address_has_focus();
#ifndef EW_ST
	bm_menu();		/* (a window opened, closed or its page's title changed: the Window menu) */
	{
		int i;
		for (i = 0; i < win_n; i++) {
			enable(C_WIN + i, !loading && win_listed[i] != NULL);
			menu_set(1, obj_of(C_WIN + i), win_listed[i] != NULL && win_listed[i] == cur);
		}
	}
#endif
	enable(C_RELOAD, !loading && br.cur >= 0);
	enable(C_STOP, loading || br_pictures_pending(&br) || br_refresh_due(&br) >= 0 ||
	       br_translate_pending(&br, 0, 0, 0));
	enable(C_BACK, !loading && br_can_back(&br));
	enable(C_FORWARD, !loading && br_can_forward(&br));
	enable(C_HOME, !loading);
	enable(C_NEWWIN, !loading && win_count() < win_max);
	enable(C_CLOSE, !loading);
	enable(C_NEXTWIN, !loading && win_count() > 1);
	enable(C_HISTORY, !loading);
	enable(C_OPENURL, !loading);
	enable(C_OPENFILE, !loading);
#ifndef EW_ST
	/* (Import cookies and Desktop width enabled while a page loads too, a
	   press then passed over: their menu_ienable at each load's start and
	   end were 15 ms of a stock Falcon's page shown) */
	enable(C_IMPORT, 1);
	enable(C_PWIMPORT, 1);
	enable(C_PASSWORDS, 1);
	if (wide_of != &br || wide_at != br.shows) {
		/* (once a page shown: the site's host found at each event was
		   10 to 15 ms more of the stock Falcon's About box and Back) */
		wide_of = &br;
		wide_at = br.shows;
		wide_ok = (char) wide_can(br.url);
		wide_on = (char) wide_site(br.url);
	}
	enable(C_WIDE, wide_ok);
	menu_set(1, obj_of(C_WIDE), wide_on);
#endif
	enable(C_SAVE, !loading && br.src != NULL);
	enable(C_CUT, addr);
	enable(C_PASTE, addr);
	enable(C_COPY, addr || br.p != NULL);
	enable(C_SELALL, 1);
	enable(C_FIND, !loading && br.p != NULL);
	enable(C_FINDNEXT, !loading && br.p != NULL);
	enable(C_FINDPREV, !loading && br.p != NULL);
	enable(C_LARGER, !loading && opt.zoom < 200);
	enable(C_SMALLER, !loading && opt.zoom > 50);
	enable(C_ACTUAL, !loading && opt.zoom != 100);
	enable(C_SETHOME, !loading && br.cur >= 0);
	enable(C_ENCODING, !loading && br.encodable && br.src != NULL);
#ifndef EW_ST
	enable(C_SOURCE, !loading && br.src != NULL);
#endif
	enable(C_PICTURES, !loading);
#ifndef EW_ST
	enable(C_TRANSLATE, !loading);
#endif
	enable(C_SNAPSHOT, !loading && http_gateway[0]);
	enable(C_LIVE, !loading && http_gateway[0]);
	enable(C_BMADD, !loading && br.cur >= 0 && strncmp(br.url, "about:", 6) != 0);
	enable(C_BMSHOW, !loading);
	{
		int i;
		for (i = 0; i < bm_shown; i++)
			enable(C_BM + i, !loading);
	}
	enable(C_SETTINGS, !loading);
	enable(C_FALCON, !loading);
#ifndef EW_ST
	enable(C_SCRIPTS, !loading && site_of(br.url, NULL, 0));	/* without an FPU: it says why */
#endif
	{
		menu_set(1, obj_of(C_PICTURES), opt.pictures);
		menu_set(1, obj_of(C_FALCON), opt.falcon);
		menu_set(1, obj_of(C_LOG), opt.log);
		menu_set(1, obj_of(C_SNAPSHOT), opt.snapshot && http_gateway[0]);
#ifndef EW_ST
		menu_set(1, obj_of(C_TRANSLATE), opt.translate);
		menu_set(1, obj_of(C_SCRIPTS), br.scripts && br_scripts_for(&br, br.url));
#endif
	}
}

#ifndef EW_ST
/* the room for pages kept for Back and Forward and for pictures (their
   files and decoded pixels; the heap takes TT RAM first), shared by the
   windows. With TT RAM (decided 4 Nov 2026): all of what was free at the
   start but TTLEAVE= per cent of it, left for other programs, half for
   the pages and a quarter for the pictures (the rest for the page being
   made); at the 50 per cent the setting starts at, a quarter and an
   eighth, as before it, with no ceiling (24 and 16 MB were). Without:
   an eighth of the free ST RAM up to 2 MB, and a sixteenth up to 1 MB, a
   file of a million pixels at most (GIF and interlaced PNG decode whole,
   four bytes a pixel). Again when the setting changes: what is kept
   beyond it goes as the next page is kept */
long tt_free = -2;

/* br_room where there is no TT RAM: the heap's blocks free (taken from TOS
   but not in use) and the largest TOS has left */
static long room_left(void)
{
	long st = (long) Mxalloc(-1L, 0);
	return heap_tt + heap_st - heap_use + (st < 0 ? (long) Malloc(-1L) : st);
}

void mem_limits(void)
{
	static long st;
	long tt;
	if (tt_free == -2) {		/* (what was free at the start) */
		tt_free = (long) Mxalloc(-1L, 1);
		st = (long) Mxalloc(-1L, 0);
		if (st < 0) {		/* TOS 1.x has no Mxalloc: all is ST RAM */
			tt_free = 0;
			st = (long) Malloc(-1L);
		}
		if (tt_free < 0)
			tt_free = 0;
	}
	tt = tt_free;
	if (tt > 0) {
		long room = tt / 100 * (100 - opt.ttleave);
		/* the accessory: its heap, taken at boot from the same share of
		   the TT RAM (acc_boot), the room as EWEB.PRG has it; what is
		   left free after it is the others' (1.32 shared that out again:
		   half the program's room, its scripts stopped as too much on a
		   big page, the owner's iamexpat.nl of 2 Dec 2026) */
		if (is_acc && acc_heap_bytes > 0)
			room = acc_heap_bytes;
		br_keep_max = room / 2;
		img_max = room / 4;
		js_max_memory = room / 4;	/* (the page being made's quarter: its scripts') */
	} else if (st > 0) {
		br_keep_max = st / 8 < (2L << 20) ? st / 8 : (2L << 20);
		img_max = st / 16 < (1L << 20) ? st / 16 : (1L << 20);
		img_max_px = 1L << 20;
	}
	br_room = tt > 0 ? NULL : room_left;
	/* windows, each with a page laid out: eight beside TT RAM, four in 6
	   MB of ST RAM, else two (a 4 MB Falcon) */
	win_max = tt > 0 ? 8 : st >= (6L << 20) ? 4 : 2;
	log_event("memory: TT RAM %ld KB, %d%% left, pages %ld KB, pictures %ld KB, scripts %ld KB",
		  tt > 0 ? tt >> 10 : 0L, tt > 0 ? opt.ttleave : 0, br_keep_max >> 10, img_max >> 10,
		  (js_max_memory > JS_MAX_MEMORY ? js_max_memory : JS_MAX_MEMORY) >> 10);
}
#endif

/* ---------------------------------------------------------------- the settings */
/* EWEB.INF next to the program (a program without an accessory keeps its
   settings there, the guidelines' 6.1): NAME=value lines, a ';' note
   above each and an empty line after, other lines kept as they are. The file's text is read once,
   at start, and kept: a save puts the settings into it and writes it only
   when that changed it (the guidelines' 6.5) */

static const char inf_head[] = "; EWeb's settings (EWeb writes them; lines it doesn't know are kept)\r\n";
static char *inf_text;		/* EWEB.INF as it is on the disk; NULL: none */
static long inf_len;
/* the settings as they were read or last written: quitting with the same
   writes nothing, not even a file in another form (a line added by hand,
   an INF from before 0.27): the guidelines' 6.1 of 12 Nov 2026 */
static EWOPT opt_kept;

static void inf_path(char *out, int size)
{
#ifndef EW_ST
	/* in the boot drive's root, where the accessory finds it (the
	   guidelines' 6.1; FOLDER= names EWeb's folder) */
	snprintf(out, size, "%c:\\eweb.inf", 'A' + boot_drive());
#else
	path_join(out, size, opt.workdir, "eweb.inf");
#endif
}

static void settings_load(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_SETTINGS_LOAD);
	char path[256], *data, *line, *next;
	long len;
	inf_path(path, sizeof path);
	data = pf_load(path, &len);
#ifndef EW_ST
	if (data == NULL && !is_acc) {
		/* an EWEB.INF left next to EWEB.PRG by 1.27 or before: copied
		   to the root, once (6.1) */
		char old[256];
		path_join(old, sizeof old, opt.workdir, "eweb.inf");
		if (strcasecmp(old, path) && (data = pf_load(old, &len)) != NULL)
			pf_save(path, data, len);
	}
#endif
	if (data == NULL)
		return;
	inf_text = malloc(len + 1);
	if (inf_text != NULL) {
		memcpy(inf_text, data, len + 1);
		inf_len = len;
	}
	for (line = data; line && *line; line = next) {
		char *eq, *end;
		next = strchr(line, '\n');
		if (next)
			*next++ = 0;
		end = line + strlen(line);
		while (end > line && (end[-1] == '\r' || end[-1] == ' '))
			*--end = 0;
		if (*line == ';' || (eq = strchr(line, '=')) == NULL)
			continue;
		*eq++ = 0;
		if (!strcmp(line, "HOME"))
			str_copy(opt.home, eq, sizeof opt.home);
		else if (!strcmp(line, "SEARCH")) {
			str_copy(opt.search, eq, sizeof opt.search);
#ifndef EW_ST
			if (!strcmp(opt.search, FROGFIND))
				str_copy(opt.search, DDG_LITE, sizeof opt.search);	/* (the old default: the new, 27 Nov 2026) */
#endif
		}
		else if (!strcmp(line, "ZOOM"))
			opt.zoom = (short) atoi(eq);
		else if (!strcmp(line, "DSP"))
			opt.dsp = atoi(eq) != 0;
		else if (!strcmp(line, "PICTURES"))
			opt.pictures = atoi(eq) != 0;
		else if (!strcmp(line, "PICDSP"))
			opt.picdsp = atoi(eq) != 0;
		else if (!strcmp(line, "PENS"))
			opt.pens = (short) (atoi(eq) < 0 ? -1 : atoi(eq) > 0);
		else if (!strcmp(line, "PALETTE"))
			opt.palette = atoi(eq) != 0;
		else if (!strcmp(line, "NATFEATS"))
			nf_on = atoi(eq) != 0;	/* the rigs' (common's nf.S): never written, not in Settings */
		else if (!strcmp(line, "LOG"))
			opt.log = atoi(eq) != 0;
		else if (!strcmp(line, "FALCON"))
			opt.falcon = atoi(eq) != 0;
		else if (!strcmp(line, "GATE"))
			str_copy(opt.gate, eq, sizeof opt.gate);
		else if (!strcmp(line, "GATEPORT"))
			opt.gateport = (unsigned short) atoi(eq);
		else if (!strcmp(line, "SNAPSHOT"))
			opt.snapshot = atoi(eq) != 0;
		else if (!strcmp(line, "TRANSLATE"))
			opt.translate = atoi(eq) != 0;
		else if (!strcmp(line, "TRANSLATETO"))
			str_copy(opt.translate_to, eq, sizeof opt.translate_to);
		else if (!strcmp(line, "TRANSLATEPORT"))
			opt.translate_port = (unsigned short) atoi(eq);
		else if (!strcmp(line, "TRACKERS"))
			opt.trackers = atoi(eq) != 0;
		else if (!strcmp(line, "SCRIPTS"))
			str_copy(opt.scripts, eq, sizeof opt.scripts);
		else if (!strcmp(line, "RUNSCRIPTS"))
			opt.runscripts = (short) (atoi(eq) < 0 ? 0 : atoi(eq) > 2 ? 2 : atoi(eq));
		else if (!strcmp(line, "NOSCRIPTS"))
			str_copy(opt.noscripts, eq, sizeof opt.noscripts);
		else if (!strcmp(line, "CACHE"))
			opt.cache = (short) atoi(eq);
		else if (!strcmp(line, "CACHEQUIT"))
			opt.cachequit = atoi(eq) != 0;
#ifndef EW_ST
		else if (!strcmp(line, "TTLEAVE"))
			opt.ttleave = (short) (atoi(eq) < 0 ? 0 : atoi(eq) > 90 ? 90 : atoi(eq));
		else if (!strcmp(line, "NARROW"))
			opt.narrow = atoi(eq) != 0;
		else if (!strcmp(line, "SYSFSEL"))
			opt.sysfsel = atoi(eq) != 0;
		else if (!strcmp(line, "FOLDER"))
			str_copy(opt.folder, eq, sizeof opt.folder);
		else if (!strcmp(line, "WIDE"))
			str_copy(opt.wide, eq, sizeof opt.wide);
		else if (!strcmp(line, "COOKIEKB"))
			opt.cookiekb = (short) (atoi(eq) <= 0 ? 0 : atoi(eq) < 64 ? 64 : atoi(eq) > 1024 ? 1024 : atoi(eq));
		else if (!strcmp(line, "RESUME")) {
			/* "Y URL" */
			const char *u = strchr(eq, ' ');
			opt.resume_y = atol(eq) < 0 ? 0 : atol(eq);
			str_copy(opt.resume, u != NULL ? u + 1 : "", sizeof opt.resume);
		}
#endif
#ifdef AES_PROFILE
		else if (!strcmp(line, "DRAWWHOLE"))
			win_whole_only = atoi(eq) != 0;	/* (the speed rig's comparison: never saved) */
		else if (!strcmp(line, "DRAWPIECES"))
			win_whole_only = atoi(eq) == 0;
#endif
		else if (!strcmp(line, "WINDOW")) {
			short *v[4];
			char *p = eq;
			int k;
			v[0] = &opt.win_x;
			v[1] = &opt.win_y;
			v[2] = &opt.win_w;
			v[3] = &opt.win_h;
			for (k = 0; k < 4 && *p; k++) {
				*v[k] = (short) strtol(p, &p, 10);
				if (*p == ',')
					p++;
			}
		}
	}
	free(data);
	if (opt.zoom < 50 || opt.zoom > 200)
		opt.zoom = 100;
	if (opt.cache < -1 || opt.cache > CACHE_MAX_MB)
		opt.cache = -1;
	if (opt.gateport == 0)
		opt.gateport = HTTP_GATEWAY_PORT;
	if (!tls_available)
		opt.falcon = 0;		/* the ST edition: through the Gateway */
	memcpy(&opt_kept, &opt, sizeof opt);
}

/* the disk cache: CACHE next to the program, read the first time a page
   is fetched; CACHE= MB, or 32 MB (a page of 45 photos and their decoded
   pixels takes 20 or so; 2 MB on a machine without TT RAM) */
long cache_mb(void)
{
	return opt.cache >= 0 ? opt.cache : (long) Mxalloc(-1L, 1) > 0 ? 32 : 2;
}

/* the connections' log (LOG=1, Options > Write a log): EWEB.LOG next to
   the program, each line written as it comes (common's conn.c, the owner, 15
   Nov 2026: a crash or a freeze leaves the log up to its last line;
   conn_log_hold no longer holds anything); off (0): no more. 1 at the
   start, 2 from the menu */
static void log_start(int on)
{
	char line[120];
	if (on) {
		path_join(conn_logfile, sizeof conn_logfile, opt.workdir, "eweb.log");
		conn_log_hold(1);
		crash_report = conn_log_append;	/* a crash's report after what is held */
		snprintf(line, sizeof line, on == 2 ? "EWeb %s: the log started" : "EWeb %s started", EWEB_VERSION);
		conn_log("EWeb", " -- ", line, (long) strlen(line));
		/* a vector the crash catcher left to another handler or chained
		   after one (common's crash_vectors: 0.57's 11 bombs on the owner's
		   Falcon left no CRASH.LOG, vector 11 not being TOS's there) */
		{
			/* the memory TOS has for EWeb (the largest blocks): a page
			   that "doesn't fit" says why (decided 2 Nov 2026) */
			long st = (long) Mxalloc(-1L, 0), tt = (long) Mxalloc(-1L, 1);
			if (st < 0)
				st = (long) Malloc(-1L), tt = 0;
			snprintf(line, sizeof line, "memory: ST RAM %ld KB free, TT/Fast RAM %ld KB", st >> 10,
				 tt > 0 ? tt >> 10 : 0L);
			conn_log("EWeb", " -- ", line, (long) strlen(line));
		}
		if (crash_vectors()[0]) {
			snprintf(line, sizeof line, "crash: %s", crash_vectors());
			conn_log("EWeb", " -- ", line, (long) strlen(line));
		}
	} else if (conn_logfile[0]) {
		conn_log("EWeb", " -- ", "the log stopped", 15);
		conn_log_hold(0);
		crash_report = NULL;
		conn_logfile[0] = 0;
	}
}

static long ram_free(void);
static void cache_when(void);

static void cache_open(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_CACHE_OPEN);
	char dir[256];
	long mb = cache_mb();
	if (mb == 0) {
		dc_dir("", 0);		/* none: nothing read or kept */
		return;
	}
	path_join(dir, sizeof dir, opt.workdir, "cache");
	dc_dir(dir, mb << 20);
	cache_when();
}

/* when the disk cache is written (CACHEQUIT=). At quit (the owner's default
   of 3 Nov 2026: his SD card ran all the while he browsed, the cache's
   steps at idle): what comes is held in memory, as much as the cache's
   size and a quarter of the memory free, written only past that and at
   quit. Else held while a page's parts come and written a step at a time
   when EWeb is idle: a quarter of the memory free, 1 to 8 MB */
static void cache_when(void)
{
	long hold = ram_free() / 4, most = opt.cachequit ? cache_mb() << 20 : 8L << 20;
	dc_on_quit(opt.cachequit);
	dc_hold(hold > most ? most : hold);
}

/* the text ends with an empty line */
static int ends_empty(const SBUF *s)
{
	long i = s->len;
	if (i == 0 || s->s[i - 1] != '\n')
		return 0;
	if (--i > 0 && s->s[i - 1] == '\r')
		i--;
	return i == 0 || s->s[i - 1] == '\n';
}

/* one setting into the text: its line replaced, or its note and line
   added at the end; an empty line after each (the guidelines' 6.1), put
   in after a setting from an EWEB.INF before 0.27, which had none */
static void put(SBUF *s, const char *key, const char *value, const char *note)
{
	char *at = s->s, want[40];
	int n = snprintf(want, sizeof want, "%s=", key);
	while (at != NULL && *at) {
		char *eol = strchr(at, '\n');
		long ll = eol ? eol - at + 1 : (long) strlen(at);
		if (!strncmp(at, want, n)) {
			SBUF t;
			long off = at - s->s;
			sb_init(&t);
			sb_add(&t, s->s, off);
			sb_printf(&t, "%s=%s\r\n", key, value);
			if (at[ll] != '\r' && at[ll] != '\n')
				sb_adds(&t, "\r\n");
			sb_adds(&t, at + ll);
			sb_free(s);
			*s = t;
			return;
		}
		at += ll;
	}
	if (s->len > 0 && s->s[s->len - 1] != '\n')
		sb_adds(s, "\r\n");
	if (s->len > 0 && !ends_empty(s))
		sb_adds(s, "\r\n");
	sb_printf(s, "; %s\r\n%s=%s\r\n\r\n", note, key, value);
}

/* a setting EWeb has no more taken out of the INF's text: its line, the
   note above it and the empty line after (DIALOGS3D=, the guidelines'
   5.6 of 27 Oct 2026) */
static void drop(SBUF *s, const char *key)
{
	char want[40];
	int n = snprintf(want, sizeof want, "%s=", key);
	long at = 0, from = -1, note = -1;
	while (at < s->len) {
		char *eol = memchr(s->s + at, '\n', s->len - at);
		long ll = eol ? eol - (s->s + at) + 1 : s->len - at;
		if (s->s[at] == ';') {
			if (note < 0)
				note = at;
		} else if (!strncmp(s->s + at, want, n)) {
			from = note >= 0 ? note : at;
			at += ll;
			if (at < s->len && (s->s[at] == '\r' || s->s[at] == '\n'))
				at += s->s[at] == '\r' && at + 1 < s->len && s->s[at + 1] == '\n' ? 2 : 1;
			memmove(s->s + from, s->s + at, s->len - at + 1);
			s->len -= at - from;
			at = from;
			note = -1;
			continue;
		} else {
			note = -1;
		}
		at += ll;
	}
}

/* the settings to EWEB.INF, a safe save when they changed it; 0: it
   couldn't be written */
#ifndef EW_ST
/* each setting's place in EWOPT, for settings_save's merge */
#define OPT_F(f) { offsetof(EWOPT, f), sizeof(((EWOPT *) 0)->f) }
static const struct {
	unsigned short at, n;
} opt_fields[] = {
	OPT_F(falcon), OPT_F(dsp), OPT_F(home), OPT_F(search), OPT_F(zoom), OPT_F(win_x), OPT_F(win_y),
	OPT_F(win_w), OPT_F(win_h), OPT_F(pictures), OPT_F(gate), OPT_F(gateport), OPT_F(snapshot),
	OPT_F(scripts), OPT_F(cache), OPT_F(picdsp), OPT_F(pens), OPT_F(palette), OPT_F(runscripts),
	OPT_F(noscripts), OPT_F(log), OPT_F(trackers), OPT_F(cachequit), OPT_F(translate),
	OPT_F(translate_to), OPT_F(translate_port), OPT_F(ttleave), OPT_F(sysfsel), OPT_F(narrow),
	OPT_F(wide), OPT_F(folder), OPT_F(cookiekb), OPT_F(resume), OPT_F(resume_y)
};

/* EWEB.INF read again, as it is on the disk now: EWEB.PRG and EWEB.ACC
   share it (the guidelines' 6.1), and either may have written it since */
static void settings_reload(void)
{
	free(inf_text);
	inf_text = NULL;
	inf_len = 0;
	settings_load();
}

/* the settings this copy of EWeb changed since it last read or wrote
   EWEB.INF, put over the file as it is now: the program's and the
   accessory's changes both kept, neither put back by the other's older
   copy (the owner, 2 Dec 2026: "both should be aligned on how it behaves
   and settings") */
static void settings_merge(void)
{
	EWOPT mine = opt, was = opt_kept;
	unsigned i;
	short other;
	/* EWEB.PRG with no EWEB.ACC beside it is the file's only writer: no
	   read before its write (6.5's budget). The accessory, from the boot,
	   holds the AES's first id of the name, so appl_find gives the
	   program its id and not the program's own */
	other = appl_find("EWEB    ");
	if (!is_acc && (other < 0 || other == ap_id))
		return;
	settings_reload();
	for (i = 0; i < sizeof opt_fields / sizeof opt_fields[0]; i++) {
		const char *m = (const char *) &mine + opt_fields[i].at;
		if (memcmp(m, (const char *) &was + opt_fields[i].at, opt_fields[i].n))
			memcpy((char *) &opt + opt_fields[i].at, m, opt_fields[i].n);
	}
	str_copy(opt.workdir, mine.workdir, sizeof opt.workdir);
}
#endif

int settings_save(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_SETTINGS_SAVE);
	char path[256], v[40];
	SBUF s;
	int ok;
#ifndef EW_ST
	settings_merge();
#endif
	inf_path(path, sizeof path);
	sb_init(&s);
	if (inf_text != NULL) {
		long h = sizeof inf_head - 1;
		sb_add(&s, inf_text, inf_len);
		/* before 0.27 the first setting's note came straight after the
		   heading: an empty line between them */
		if (s.len > h && !strncmp(s.s, inf_head, h) && s.s[h] != '\r' && s.s[h] != '\n') {
			SBUF t;
			sb_init(&t);
			sb_add(&t, s.s, h);
			sb_adds(&t, "\r\n");
			sb_adds(&t, s.s + h);
			sb_free(&s);
			s = t;
		}
	} else {
		sb_adds(&s, inf_head);
	}
	drop(&s, "DIALOGS3D");
	put(&s, "HOME", opt.home, "the start page: an address, or nothing for EWeb's own");
#ifndef EW_ST
	put(&s, "SEARCH", opt.search, "words typed in the address go here, %s for them (DuckDuckGo Lite: " DDG_LITE
	    "; FrogFind: " FROGFIND ")");
#else
	put(&s, "SEARCH", opt.search, "words typed in the address go here, %s for them (FrogFind: " FROGFIND ")");
#endif
	snprintf(v, sizeof v, "%d", opt.zoom);
	put(&s, "ZOOM", v, "the size of the text, per cent (Larger text, Smaller text)");
	snprintf(v, sizeof v, "%d", opt.falcon);
	put(&s, "FALCON", v, "1 = Direct connection: secure pages with TLS on this Atari (68020 or better: "
	    "Falcon, TT; EWEB.PRG); 0 = through the Gateway");
	snprintf(v, sizeof v, "%d", opt.dsp);
	put(&s, "DSP", v, "Direct connection: 1 = the DSP does the secure connections' arithmetic, 0 = the 68030 does");
	snprintf(v, sizeof v, "%d", opt.pictures);
	put(&s, "PICTURES", v, "1: pages' pictures are shown, 0: only what they say instead (a slow line)");
	snprintf(v, sizeof v, "%d", opt.picdsp);
	put(&s, "PICDSP", v, "1 = the DSP decodes JPEGs and dithers pictures while the 68030 hands it the bytes "
	    "(a Falcon's EWEB.PRG), 0 = the 68030 does it all");
	snprintf(v, sizeof v, "%d", opt.palette);
	put(&s, "PALETTE", v, "in 256 colours: 1 = EWeb's own colours while it runs (pale tints for pages and "
	    "pictures; TOS's first 16 kept), 0 = the system's");
	snprintf(v, sizeof v, "%d", opt.log);
	put(&s, "LOG", v, "1 = EWEB.LOG next to EWEB.PRG: each connection and its secure handshake, step by step "
	    "(no address's query, cookie or form field), and where EWeb waited longest; 0 = none");
	snprintf(v, sizeof v, "%d", opt.pens);
	put(&s, "PENS", v, "through the Gateway, pictures made for this screen on the Gateway: 1 = always (as it "
	    "starts), -1 = only when quicker than the DSP, 0 = never (the Atari decodes them)");
	put(&s, "GATE", opt.gate, "the Gateway's address, for secure pages without a Direct connection "
	    "(aera-gateway install web)");
	snprintf(v, sizeof v, "%u", opt.gateport);
	put(&s, "GATEPORT", v, "the Gateway's port");
	snprintf(v, sizeof v, "%d", opt.snapshot);
	put(&s, "SNAPSHOT", v, "1: pages through the Gateway's browser, after their scripts ran (the Gateway's "
	    "snapshots; View menu), 0: as the servers send them");
#ifndef EW_ST
	snprintf(v, sizeof v, "%d", opt.translate);
	put(&s, "TRANSLATE", v, "1: pages translated on the Gateway (View menu), 0: as they come (no "
	    "request, no header)");
	put(&s, "TRANSLATETO", opt.translate_to, "the language pages are translated into");
	if (opt.translate_port != 8480) {
		snprintf(v, sizeof v, "%u", opt.translate_port);
		put(&s, "TRANSLATEPORT", v, "the Gateway's translation service's port (8480)");
	}
#endif
#ifndef EW_ST
	if (opt.cookiekb > 0) {
		snprintf(v, sizeof v, "%d", opt.cookiekb);
		put(&s, "COOKIEKB", v, "the cookie jar's size, KB (Settings > General; 64 to 1024, 192 as it "
		    "comes): the least used cookies go first when it is full");
	}
	snprintf(v, sizeof v, "%d", opt.ttleave);
	put(&s, "TTLEAVE", v, "per cent of the TT RAM left for other programs (Settings > General; 0 to 90): "
	    "EWeb keeps pages for Back and pictures in the rest");
	snprintf(v, sizeof v, "%d", opt.narrow);
	put(&s, "NARROW", v, "1 = pages that ask for Arial or Helvetica in narrow letters of their widths "
	    "(DejaVu Sans Condensed), 0 = in DejaVu Sans");
	snprintf(v, sizeof v, "%d", opt.sysfsel);
	put(&s, "SYSFSEL", v, "1 = files are saved through the system's file selector, 0 = through the "
	    "family's file dialog (Settings > General)");
	if (opt.wide[0])
		put(&s, "WIDE", opt.wide, "the sites laid out 1024 pixels wide, as on a desktop's screen, scrolling "
		    "sideways (View > Desktop width), their names with spaces between");
	put(&s, "FOLDER", opt.folder, "EWeb's folder, with EWEB.PRG, its fonts, cache and bookmarks "
	    "(EWEB.PRG writes it; EWEB.ACC finds its files there)");
	if (opt.resume[0]) {
		char r[540];
		snprintf(r, sizeof r, "%ld %s", opt.resume_y, opt.resume);
		put(&s, "RESUME", r, "the page EWeb was on when it ended for EPlay, and its place: opened again "
		    "when EPlay goes back to EWeb");
	}
#endif
	snprintf(v, sizeof v, "%d", opt.trackers);
	put(&s, "TRACKERS", v, "1: a page's parts from known trackers (Google Tag Manager, Google Analytics) "
	    "fetched too, 0: left out");
	snprintf(v, sizeof v, "%d", opt.runscripts);
	put(&s, "RUNSCRIPTS", v, "pages' scripts (EWEB.PRG with an FPU; Settings > Scripts): 0 = on no site, "
	    "1 = on the sites in SCRIPTS=, 2 = on every site but those in NOSCRIPTS=");
	put(&s, "SCRIPTS", opt.scripts, "the sites whose scripts run, their names with spaces between "
	    "(Options > Run this site's scripts; \"file\": pages on the disk)");
	put(&s, "NOSCRIPTS", opt.noscripts, "with RUNSCRIPTS=2, the sites whose scripts don't run (Options > "
	    "Run this site's scripts, unticked)");
	if (opt.cache >= 0) {
		snprintf(v, sizeof v, "%d", opt.cache);
		put(&s, "CACHE", v, "the disk cache (CACHE next to EWEB.PRG), MB: pages, pictures as the screen "
		    "shows them; 0: none");
	}
	put(&s, "CACHEQUIT", opt.cachequit ? "1" : "0", "when the disk cache is written: 1 = only when EWeb "
	    "quits (what comes is held in memory till then), 0 = a little at a time while EWeb is idle");
	snprintf(v, sizeof v, "%d,%d,%d,%d", opt.win_x, opt.win_y, opt.win_w, opt.win_h);
	put(&s, "WINDOW", v, "where the window was: x, y, width, height");
	if (inf_text != NULL && s.len == inf_len && !memcmp(s.s, inf_text, s.len)) {
		sb_free(&s);
		memcpy(&opt_kept, &opt, sizeof opt);
		return 1;
	}
	ok = pf_save(path, s.s, s.len) == 0;
	if (ok) {
		free(inf_text);
		inf_text = s.s;		/* what is on the disk now */
		inf_len = s.len;
		memcpy(&opt_kept, &opt, sizeof opt);
	} else {
		sb_free(&s);
	}
	return ok;
}

/* ---------------------------------------------------------------- status and loading */

/* what happened, for the Hatari rigs (tests/hatari/gui_test.py): "EWEB
   ..." lines on the emulator's console through NatFeats; nothing on a
   real Atari */
/* NatFeats (an emulator's console, where the rigs read EWeb's events):
   found once (common's nf_probe, as its nf_debug finds it); on a real
   machine there is none, and log_event formats nothing (its vsnprintf was
   1.2% of an 8 MHz ST's session) */
long nf_probe(void);
static long nf_found = -1;
#ifdef AES_PROFILE
/* the speed rig's build (never shipped): NatFeats from the first line,
   as its AESGAP lines come before EWEB.INF is read (the release's come
   only where NATFEATS=1 is in it: common's nf.S, 15 Nov 2026) */
long nf_on = 1;
#endif

static void sup_nf(void)
{
	nf_found = nf_probe();
}

void log_event(const char *fmt, ...)
{
	char buf[600];
	va_list ap;
	int n;
	if (nf_found < 0)
		Supexec(sup_nf);
	if (nf_found <= 0)
		return;
	n = snprintf(buf, sizeof buf, "EWEB ");
	va_start(ap, fmt);
	vsnprintf(buf + n, sizeof buf - n - 1, fmt, ap);
	va_end(ap);
	strcat(buf, "\n");
	nf_debug(buf);
}

static const char *gap_last;

#ifdef AES_PROFILE
/* the speed build only: each part of a stretch, as the work it does
   changes, 20 ms or more ("AESPART ms what"): a stretch's tag is only the
   last set in it (a status line drawn after a sheet was read made the
   whole "draw bars") */
static const char *part_what = "event";
static unsigned long part_t0;

static void gap_part(const char *what)
{
	unsigned long t = pf_ms();
	if (what == part_what && part_t0)
		return;
	if (part_t0 && t - part_t0 >= 20) {
		char b[64];
		snprintf(b, sizeof b, "AESPART %lu ms %s\n", t - part_t0, part_what);
		nf_debug(b);
	}
	part_what = what;
	part_t0 = t;
}
/* before each event call: the part that ends there said, and nothing
   counted while the AES waits */
extern unsigned long scr_ms_canvas, scr_ms_put, scr_ms_copy, scr_ms_slice, scr_ms_bars, scr_slice_rows, scr_bands;

static void gap_wait(void)
{
	if (scr_ms_canvas + scr_ms_put + scr_ms_copy + scr_ms_slice >= 20) {
		char b[120];
		snprintf(b, sizeof b, "AESDRAW canvas %lu ms put %lu ms copy %lu ms slices %lu ms bars %lu ms rows %lu in %lu\n",
			 scr_ms_canvas, scr_ms_put, scr_ms_copy, scr_ms_slice, scr_ms_bars, scr_slice_rows, scr_bands);
		nf_debug(b);
	}
	scr_ms_canvas = scr_ms_put = scr_ms_copy = scr_ms_slice = scr_ms_bars = scr_slice_rows = scr_bands = 0;
	gap_part("waiting");
	part_t0 = 0;
}
#define evnt_multi_(...) (gap_wait(), (evnt_multi_)(__VA_ARGS__))
#define evnt_timer_(ms) (gap_wait(), (evnt_timer_)(ms))
#else
#define gap_part(what) ((void) 0)
#endif

unsigned long ui_event_at;

void gap_event(const char *what)
{
	ui_event_at = pf_ms();
	gap_last = NULL;
	gap_part(what);
	aes_profile_tag(what);
}

void gap_tag(const char *what)
{
	gap_part(what);
	aes_profile_tag(gap_last = what);
}

void gap_stage(const char *what)
{
	gap_part(what);
	if (gap_last == NULL)
		aes_profile_tag(what);
}

extern long heap_tt, heap_st;	/* (common's libc.c) what the heap holds from TOS */

/* the memory, for the rigs' log: the heap's blocks in use, the most
   they were, and the RAM TOS has left (the largest block) */
static long ram_free(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_RAM_FREE);
	long st = (long) Mxalloc(-1L, 0), tt = (long) Mxalloc(-1L, 1);
	if (st < 0)
		return (long) Malloc(-1L);
	return st > tt ? st : tt;
}

/* a page and its pictures in: the heap's blocks all free again (the
   pages before it, their fetches and decoding) go back to TOS, the
   system's and other programs' again (the owner's 128 MB TT RAM Falcon held
   109 MB after one big page, 27 Oct 2026) */
static void trim(void)
{
	long back = heap_trim();
	log_event("trimmed %ld heap %ld taken %ld free %ld", back, heap_use, heap_tt + heap_st, ram_free());
}

/* the key for the cookies' values couldn't be made: they go into
   COOKIES.TXT as they are, and the user is told (the guidelines, 7.2) */
static void key_warn(const char *keyfile)
{
	char name[64];
	const char *b = strrchr(keyfile, '\\');
	str_copy(name, b ? b + 1 : keyfile, sizeof name);
	alert(1, "[1][EWeb can't write its key file|%s, so the cookies kept|in COOKIES.TXT aren't|encrypted.][ OK ]", name);
}

/* the page's address for the log: without its query, which may hold
   what was typed into a form or a search (7.3) */
static void log_url(char *out, int size)
{
	str_copy(out, br.url, size);
	out[strcspn(out, "?")] = 0;
}

/* the browser's own lines (a picture each) */
static void log_line(void *ud, const char *line)
{
	(void) ud;
	log_event("%s", line);
}

static char said[160];		/* what the browser said last, for the KB counter */
static long said_bytes;

/* the status bar's ribbon: each phase its stretch of the line (0..1024);
   within one, the line goes on as its bytes come (never quite to the
   end: how much will come isn't known), the pictures one by one */
static const short ph_from[] = { 0, 80, 420, 560, 660 }, ph_to[] = { 80, 420, 560, 660, 1024 };
static int ph = -1;		/* the phase now, -1 none */
static long ph_bytes;		/* conn_bytes when it began */

static void on_phase(void *ud, int p)
{
	(void) ud;
	if (p < 0 || p > BRPH_PICTURES || p < ph)
		return;
	ph = p;
	ph_bytes = conn_bytes;
	win_progress(p, ph_from[p]);
}

/* how far the bytes of this phase have taken it */
static void ph_bytes_came(void)
{
	long kb;
	if (ph == BRPH_CONNECT && conn_bytes > 0)
		on_phase(NULL, BRPH_PAGE);
	if (ph != BRPH_PAGE && ph != BRPH_STYLES)
		return;
	kb = (conn_bytes - ph_bytes) >> 10;
	win_progress(ph, ph_from[ph] + (int) ((long) (ph_to[ph] - ph_from[ph]) * kb / (kb + 48)));
}

/* the pictures: done of all */
static void ph_pictures(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_PH_PICTURES);
	int n = br.pic_n > br.pic_done ? br.pic_n : br.pic_done;
	if (!br_pictures_pending(&br)) {
		win_progress(ph >= 0 ? ph : BRPH_PICTURES, 1024);
		ph = -1;
		return;
	}
	if (ph < BRPH_PICTURES)
		on_phase(NULL, BRPH_PICTURES);
	if (n > 0)
		win_progress(BRPH_PICTURES, ph_from[BRPH_PICTURES] +
			     (int) ((long) (ph_to[BRPH_PICTURES] - ph_from[BRPH_PICTURES]) * br.pic_done / (n + 1)));
}

void status(const char *s)
{
	crash_note(s);
	win_status(s);
}

static void say(void *ud, const char *what)
{
	char a[160];
	atari_text(what, a, sizeof a);
	str_copy(said, a, sizeof said);
	said_bytes = conn_bytes;
#ifndef EW_ST
	if (dl_box_up())
		return;		/* (the download's box says it) */
#endif
	snprintf(a, sizeof a, "%s   (Esc stops)", said);
	status(a);
}

/* The Gateway's three phases while a page comes through it (the
   guidelines' 7.3: common's conn_phase, called by http.c): sending,
   the Gateway at work, receiving with its KB; drawn when the phase (or
   the KB) changed and the last draw was 100 ms ago or more, then the
   status line goes back to what the browser said */
static int gph, gph_shown;	/* the phase now and the one on the line (GATE_*), 0 none */
static long gph_bytes, gph_kb;	/* conn_bytes when receiving began; the KB shown */
static unsigned long gph_drawn;

static void gate_show(void)
{
	char a[120];
	long kb = (conn_bytes - gph_bytes) / 1024;
	if (!gph || (gph == gph_shown && (gph != GATE_RECEIVE || kb == gph_kb)) ||
	    (long) (pf_ms() - gph_drawn) < 100)
		return;
	if (gph == GATE_SEND)
		str_copy(a, "Sending to the Gateway...   (Esc stops)", sizeof a);
	else if (gph == GATE_WAIT)
		str_copy(a, xlating ? "The Gateway is translating...   (Esc stops)" :
			 "The Gateway is loading the page...   (Esc stops)", sizeof a);
	else
		snprintf(a, sizeof a, "Receiving from the Gateway... %ld KB   (Esc stops)", kb);
	status(a);
	gph_shown = gph;
	gph_kb = kb;
	gph_drawn = pf_ms();
}

static void gate_phase(int p, long bytes)
{
	char a[200];
	(void) bytes;
	/* the page itself, not its sheets or pictures; a piece translated */
	if (!xlating && (!loading || ph > BRPH_PAGE))
		p = GATE_DONE;
	if (p == GATE_DONE) {
		if (gph_shown && said[0]) {
			snprintf(a, sizeof a, "%s   (Esc stops)", said);
			status(a);
		}
		gph = gph_shown = 0;
		return;
	}
	if (p == GATE_RECEIVE)
		gph_bytes = conn_bytes;
	gph = p;
	gate_show();
}

static unsigned long esc_quiet_until;	/* after a stop: Esc held stops nothing more for a second */

static void keys_flush(void)
{
	short msg[8], n = 0;
	AEVENT ev;
	while (n++ < 32 && (evnt_multi_(MU_KEYBD | MU_TIMER, 1, 1, 1, 0, msg, &ev) & MU_KEYBD))
		;
	esc_quiet_until = pf_ms() + 1000;
}

/* ms until the page's refresh is due (0: now), -1 none; it waits while
   the address field has the keyboard, so that what is typed there stays */
static long refresh_due(void)
{
	return loading || cur->iconified || win_address_has_focus() ? -1 : br_refresh_due(&br);
}

/* Esc or Stop while the page's refresh waits: the page stays (said on
   the status line unless the pictures' end says what stopped) */
static void refresh_stop(int tell)
{
	if (br_refresh_due(&br) < 0)
		return;
	br_refresh_cancel(&br);
	log_event("refresh stopped");
	if (tell)
		status("Staying on this page.");
	win_toolbar();
}

/* a picture is stopped for what came: it is done after */
static void put_off(short which, const short *msg, const AEVENT *ev)
{
	if (nlater < LATER) {
		later[nlater].which = which;
		memcpy(later[nlater].msg, msg, sizeof later[nlater].msg);
		later[nlater].ev = *ev;
		nlater++;
	}
	conn_stop = 1;
}

#ifndef EW_ST
/* while the download's box is up: its Cancel, Esc, Undo and closer stop
   the file; its bar and KB as the file comes (four times a second); on
   TOS, where the box is over the screen, nothing else is drawn */
static void dl_idle(void)
{
	static unsigned long stepped;
	short msg[8], which;
	AEVENT ev;
	gap_stage("download");
	which = dlg_evnt(MU_MESAG | MU_KEYBD | MU_BUTTON | MU_TIMER, 1, 1, 1, pf_idle_quick ? 0 : 5, msg, &ev);
	gap_event(which & MU_KEYBD ? "key" : which & MU_BUTTON ? "click" : which & MU_MESAG ? "message" : "download");
	if (dl_box_event(which, &ev)) {
		/* (said even when a stop was asked already: the rig's check,
		   and a Stop pressed twice is still a Stop) */
		log_event("download cancelled at %ld%s", br_saved, conn_stop ? " (stop asked already)" : "");
		conn_stop = 1;
	}
	if ((which & MU_MESAG) && msg[0] == AP_TERM && !is_acc) {	/* (an accessory never ends: 2.2) */
		conn_stop = 1;
		quit = 1;
	}
	if (dlg_in_window()) {
		win_throb(1);
		win_draw_due();
	}
	if ((long) (pf_ms() - stepped) >= 250) {
		stepped = pf_ms();
		dl_box_step(br_saved);
	}
}
#endif

#ifdef EW_TEST_DL
/* build/dltest's EWEB.PRG only (never a release's): the download's box
   at start, twice, fed 40 KB a second for a 2 MB file with no network,
   for the XaAES rig (common/tests/xaaes: moved by its title bar, its
   closer and Esc as Cancel, the bar drawn again after a move; the hub,
   10 Nov 2026) */
static void test_dl(void)
{
	int round;
	for (round = 0; round < 2 && !quit; round++) {
		unsigned long t = pf_ms();
		br_saved = 0;
		conn_stop = 0;
		log_event("download test round %d", round + 1);
		dl_box("TEST.ZIP", 2097152L);
		while (!conn_stop && !quit && br_saved < 2097152L) {
			dl_idle();
			if ((long) (pf_ms() - t) >= 200) {
				t = pf_ms();
				br_saved += 8192;
			}
		}
		log_event("download box closed %d %ld of %ld", conn_stop ? 2 : 0, br_saved, 2097152L);
		dl_box_close();
		conn_stop = 0;
	}
}
#endif

/* while a page loads: the window redrawn, moved and topped; Esc, Undo
   and Stop stop the load; the menu bar waits. While its pictures come
   the window scrolls too, and what else comes stops the picture and is
   done after it (Esc and Stop: no more pictures for this page) */
static void idle(void)
{
	short msg[8], which;
	AEVENT ev;
	CODE_PAD(loading < -30000, CP_MAIN_IDLE);
#ifndef EW_ST
	if (dl_box_up()) {
		dl_idle();
		return;
	}
	if (bgicons) {
		/* a bookmark's icon, behind the scenes: no throbber, nothing
		   said; what the user does stops it at once and is done after
		   it (the request is made again at the next rest) */
		gap_stage("icons");
		if (pf_ms() - ic_at > ic_most)
			ic_most = pf_ms() - ic_at;
		which = evnt_multi_(MU_MESAG | MU_KEYBD | MU_BUTTON | MU_TIMER, 1, 1, 1, pf_idle_quick ? 0 : 5, msg,
				    &ev);
		ic_at = pf_ms();
		if ((which & (MU_KEYBD | MU_BUTTON)) && !ic_user)
			ic_user = ic_at;
		gap_event(which & MU_KEYBD ? "key" : which & MU_BUTTON ? "click" : which & MU_MESAG ? "message" :
			  "icons");
		if ((which & MU_MESAG) && notify_message(msg))
			which &= ~MU_MESAG;
		if ((which & MU_MESAG) && msg[0] == WM_REDRAW)
			win_message(msg);	/* (a window uncovered: drawn, the icon goes on) */
		else if (which & MU_MESAG)
			put_off(MU_MESAG, msg, &ev);
		if (which & MU_KEYBD)
			put_off(MU_KEYBD, msg, &ev);
		if (which & MU_BUTTON)
			put_off(MU_BUTTON, msg, &ev);
		return;
	}
#endif
	gap_stage(br_building == BRB_PARSE ? "parse" : br_building == BRB_STYLE ? "style" :
		  br_building == BRB_LAYOUT ? "layout" : br_building == BRB_SCRIPT ? "script" :
		  pics ? "pictures" : "load");
	which = evnt_multi_(MU_MESAG | MU_KEYBD | MU_BUTTON | MU_TIMER, 1, 1, 1, pf_idle_quick ? 0 : 5, msg, &ev);
	gap_event(which & MU_KEYBD ? "key" : which & MU_BUTTON ? "click" : which & MU_MESAG ? "message" :
		  br_building == BRB_PARSE ? "parse" : br_building == BRB_STYLE ? "style" :
		  br_building == BRB_LAYOUT ? "layout" : pics ? "pictures" : "load");
	win_throb(1);
	if ((which & MU_MESAG) && notify_message(msg))
		which &= ~MU_MESAG;	/* (BGEM.NG's) */
	if (pics) {
		/* the page's refresh to another page is due: the picture is
		   cut short (it is fetched again if the page stays; one of the
		   page itself counts from when its pictures are in) */
		if (refresh_due() == 0)
			conn_stop = 1;
		if (which & MU_MESAG) {
			if (msg[0] == MN_SELECTED) {
				if (mbar_command(&mb, msg[4]) == C_STOP) {
					conn_stop = 1;
					br_pictures_stop(&br);
					refresh_stop(0);
					menu_tnormal(mb.tree, msg[3], 1);
				} else {
					put_off(MU_MESAG, msg, &ev);
				}
			} else if ((msg[0] == AP_TERM && !is_acc) || msg[0] == WM_CLOSED || msg[0] == WM_SIZED ||
				   msg[0] == WM_FULLED || msg[0] == WM_UNICONIFY || msg[0] == WM_MOVED) {
				/* (the window may be the pictures'; a window sized,
				   fulled or moved to the screen's edge is laid out
				   again, which may fetch its sheets for the new width:
				   not inside the picture's fetch, with the pictures
				   every window shares; the owner's bombs, 1 Nov 2026) */
				put_off(MU_MESAG, msg, &ev);
			} else {
				win_message(msg);
			}
		}
		if (which & MU_KEYBD) {
			short scan = KEY_SCAN(ev.kreturn);
			ewin *was = cur;
			int front;
			win_front();		/* (the keys are the window in front's) */
			front = cur == was;
			if (scan == 0x01 && front) {
				conn_stop = 1;
				br_pictures_stop(&br);
				refresh_stop(0);
			} else if (scan != 0x01 && (scan == 0x48 || scan == 0x50 ||
				   (!win_address_has_focus() && (scan == 0x39 || scan == 0x47) &&
				    !key_ctrl(ev.kstate, ev.kreturn)))) {
				win_key(ev.kstate, ev.kreturn);	/* scrolling: the page stays */
			} else {
				put_off(MU_KEYBD, msg, &ev);
			}
			win_use(was);
		}
		if (which & MU_BUTTON) {
			ewin *was = cur;
			win_front();
			if (win_stop_hit(ev.mx, ev.my)) {
				/* Stop pressed: as Esc */
				conn_stop = 1;
				br_pictures_stop(&br);
				refresh_stop(0);
			} else {
				put_off(MU_BUTTON, msg, &ev);
			}
			win_use(was);
		}
		win_draw_due();	/* (a page uncovered meanwhile: a slice of it) */
		return;
	}
	if (which & MU_MESAG) {
		switch (msg[0]) {
		case MN_SELECTED:
			if (mbar_command(&mb, msg[4]) == C_STOP)
				conn_stop = 1;
			menu_tnormal(mb.tree, msg[3], 1);
			break;
		case AP_TERM:
			if (is_acc)
				break;	/* (an accessory never ends: 2.2) */
			conn_stop = 1;
			quit = 1;
			break;
		default: {
			DROP d;
			if (dd_message(msg, 0, &d) == DD_NONE)	/* a drop now is refused */
				win_message(msg);
			dd_done(&d);
		}
		}
	}
	if (which & MU_KEYBD) {
		short scan = KEY_SCAN(ev.kreturn);
		if ((scan == 0x01 || scan == 0x61) && (long) (pf_ms() - esc_quiet_until) >= 0)
			conn_stop = 1;
	}
	if ((which & MU_BUTTON) && win_stop_hit(ev.mx, ev.my))
		conn_stop = 1;
	win_draw_due();
	if (loading) {
		ph_bytes_came();
		br_preview_step(&br);	/* (once enough of the page has come) */
	}
	/* how much has come, as it comes (from the Gateway, its phases) */
	if (gph)
		gate_show();
	else if (loading && said[0] && conn_bytes - said_bytes >= 1024) {
		char a[200];
		snprintf(a, sizeof a, "%s %ld KB   (Esc stops)", said, (conn_bytes - said_bytes) / 1024);
		status(a);
	}
}

/* a quit's step, said once it is done: into EWEB.LOG at once (LOG=1:
   written out, not held), and to the rigs (the hub, 10 Nov 2026: quit
   bombs in EFTP and EMail with no CRASH.LOG; EFTP's quit_step) */
static void quit_step(const char *what)
{
	char line[200];
	snprintf(line, sizeof line, "quit step: %s", what);
	conn_log("EWeb", " -- ", line, (long) strlen(line));
	conn_log_flush();
	log_event("%s", line);
}

static unsigned long load_t0;		/* when the load started, for the log */

static void loading_on(void)
{
	load_t0 = pf_ms();
	br_scrolled(&br, win_top());
	loading = 1;
#ifndef EW_ST
	win_pic_busy(2);	/* (its memory the page's while it is made) */
#endif
	conn_stop = 0;
	conn_bytes = 0;
	said[0] = 0;
	win_progress(-1, 0);
	ph = -1;
	gph = gph_shown = 0;
	graf_mouse(BUSYBEE, 0);
	win_toolbar();
	menu_update();
}

#ifndef EW_ST
/* a file to save (guidelines 5.12, decided 25 Nov 2026): the family's file
   dialog (common's filepick_save), in the folder last saved to, with name
   proposed and the folders and files of its type, its extension added and
   a file there replaced only when the dialog's question says so; or, with
   Settings' "Use the system file selector" (SYSFSEL=1), the AES's, with the
   same question. *full the path chosen; 0: cancelled. Nothing runs
   meanwhile (a save starts only between loads: no idle) */
static int ask_save(const char *title, const char *name, char *full, int size)
{
	CODE_PAD((uintptr_t) title == 1, CP_MAIN_ASK_SAVE);
	static char dir[FP_PATH], recent[FP_RECENT][FP_PATH], ext[8];
	static DL_TYPE types[2];
	FP_SPEC spec;
	char fname[64];
	const char *dot = strrchr(name, '.');
	int n = 0;
	if (!dir[0])
		snprintf(dir, sizeof dir, "%s%s", opt.workdir,
			 opt.workdir[0] && opt.workdir[strlen(opt.workdir) - 1] == '\\' ? "" : "\\");
	/* the type its name has (HTM: web pages), then every file */
	if (dot != NULL && dot[1] && strlen(dot + 1) < sizeof ext) {
		str_copy(ext, dot + 1, sizeof ext);
		types[n].name = !strcmp(ext, "HTM") || !strcmp(ext, "HTML") ? "Web pages" : ext;
		types[n].exts = !strcmp(ext, "HTM") || !strcmp(ext, "HTML") ? "HTM HTML" : ext;
		n++;
	}
	types[n].name = "All files";
	types[n].exts = "";
	n++;
	memset(&spec, 0, sizeof spec);
	spec.title = title;
	spec.ok = "Save";
	spec.none = "No folder saved in yet";
	spec.log = "EWEB";
	spec.types = types;
	spec.ntypes = n;
	str_copy(fname, name, sizeof fname);
	/* the family's dialog everywhere again (decided 27 Nov 2026: the press
	   held after the download's box comes without it too), the AES's as set */
	filepick_system = opt.sysfsel;
	/* the Document Library as a place (decided 19 Dec 2026: ui/library.c), not in the AES's selector:
	   a file for it is written to the cache and stored after (library_finish) */
	if (!opt.sysfsel)
		library_open();
	return library_picked(filepick_save(&spec, dir, recent, fname, sizeof fname, full, size, NULL), full, size);
}
#else
/* a file to save: the file selector, in the folder last saved to, with
   name; *full the path chosen. 0: cancelled, or a file there not to be
   replaced (the ST edition, frozen: the AES's selector) */
static int ask_save(const char *title, const char *name, char *full, int size)
{
	static char path[256];
	char fname[64], *p;
	short button = 0;
	if (!path[0])
		snprintf(path, sizeof path, "%s\\*.*", opt.workdir);
	str_copy(fname, name, sizeof fname);
	if (!fsel_exinput(path, fname, &button, (char *) title) || !button || !fname[0])
		return 0;
	str_copy(full, path, size);
	p = strrchr(full, '\\');
	if (p != NULL)
		p[1] = 0;
	if ((long) (strlen(full) + strlen(fname)) >= (long) size)
		return 0;
	strcat(full, fname);
	return !pf_exists(full) ||
	       alert(2, "[2][There is a file of that name.|Replace it?][Replace|Cancel]") == 1;
}
#endif

#ifndef EW_ST
/* before the download's box: the button the file selector left let go
   (fsel_settle), and what it covered drawn again now; on TOS the box is
   over the screen and nothing is drawn under it while the file comes. A
   message that isn't a redraw is put back for the loop */
static void under_selector(void)
{
	short msg[8];
	AEVENT ev;
	int n = 0;
	fsel_settle();
	while (n++ < 16 && (evnt_multi_(MU_MESAG | MU_TIMER, 1, 1, 1, 0, msg, &ev) & MU_MESAG)) {
		if (msg[0] != WM_REDRAW) {
			appl_write(appl_id(), 16, msg);
			break;
		}
		win_message(msg);
	}
}
#endif

/* br_save_url's: where a file goes, asked once its answer has begun (its
   server may name it) */
static int save_where(void *ud, const char *name, char *path, int size)
{
	int r;
	(void) ud;
	graf_mouse(ARROW, 0);
	r = ask_save("Save the link's file", name, path, size);
	graf_mouse(BUSYBEE, 0);
#ifndef EW_ST
	if (r) {
		/* the download's box, as it comes (decided 9 Nov 2026) */
		const char *shown = library_dest() != NULL ? library_dest() : path;
		const char *f = strrchr(shown, '\\');
		under_selector();
		dl_box(f != NULL ? f + 1 : shown, br_save_total);
	}
#endif
	return r;
}

static short notified_h;		/* the window a notification's Show tops */

/* BGEM.NG's Show (4.5): the window the file came in, in front */
static void notified(short id, short button)
{
	if (button == 1 && win_of(notified_h) != NULL)
		wind_set(notified_h, WF_TOP, 0, 0, 0, 0);
}

/* said on the status line, and in the log (its size, no path); where
   another program's window is in front by then, a notification too, where
   BGEM.NG shows them (the guidelines' 4.5) */
static void saved(const char *path, long len)
{
	char t[120];
	short top, d;
	const char *name = strrchr(path, '\\');
	snprintf(t, sizeof t, "Saved %.60s (%ld KB).", name != NULL ? name + 1 : path, (len + 1023) >> 10);
	status(t);
	log_event("saved %ld", len);
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	if (win_of(top) == NULL && cur->h > 0) {
		notified_h = cur->h;
		if (notify_send("Download finished", t, "Show", 1))
			log_event("notified");
	}
}

static void save_file(const char *url, const char *given, const char *to);
#ifndef EW_ST
static void save_opened(const char *url, const char *name, const char *mime, long len);
#endif
static void to_window(const char *url, const char *name);
static void pictures_end(void);
static void page_translate_begin(void);

/* what a load came to, on the screen */
/* the page loading's preview is ready: drawn in place of the page shown */
static void previewed(void *ud)
{
	(void) ud;
	if (br.pv_p == NULL) {
		win_preview_gone();	/* (gone for the page's memory) */
		log_event("preview dropped");
		return;
	}
	win_preview();
	log_event("preview height %ld items %ld", (long) br.pv_p->height, (long) br.pv_p->nitems);
}

#ifndef EW_ST
/* a bookmark's new name, asked for by its tile's pen on about:bookmarks?edit
   (?edit&rename=I-MARK; the owner, 10 Dec 2026): the address that renames
   it, gone to once the load that asked is done */
static char renamed[1024];

void rename_asked(const char *url, int now)
{
	const char *q = strstr(url, "rename="), *was;
	char name[256], *e;
	long i;
	int k, o, fold;
	renamed[0] = 0;
	if (q == NULL)
		return;
	fold = q[7] == 'f';	/* (a folder's name: its pen, 12 Dec 2026) */
	i = strtol(q + 7 + fold, &e, 10);
	if (*e != '-' || i < 0)
		return;
	if (fold ? i >= bm_nfolders || !bm_folders[i][0] || strtoul(e + 1, NULL, 16) != bm_fmark((int) i) :
		   i >= bm_n || strtoul(e + 1, NULL, 16) != bm_mark((int) i))
		return;
	was = fold ? bm_folders[i] : bm_list[i].title;
	str_copy(name, was, sizeof name);
	if (!rename_dialog(name, sizeof name, fold) || strcmp(name, was) == 0)
		return;
	o = snprintf(renamed, sizeof renamed, "about:bookmarks?%srename=%s%ld-%08lx&name=",
		     strstr(br.url, "?edit") != NULL ? "edit&" : "", fold ? "f" : "", i,
		     fold ? bm_fmark((int) i) : bm_mark((int) i));
	for (k = 0; name[k] && o < (int) sizeof renamed - 4; k++) {
		unsigned char c = (unsigned char) name[k];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.')
			renamed[o++] = (char) c;
		else
			o += snprintf(renamed + o, sizeof renamed - o, "%%%02X", c);
	}
	renamed[o] = 0;
	if (now) {
		/* (from a tile's menu: no load under way) */
		char u[sizeof renamed];
		str_copy(u, renamed, sizeof u);
		renamed[0] = 0;
		go(u);
	}
}
#endif

static void loaded(int r)
{
	/* a new page: the load's own (BR_SHOWN), or one shown on the way to
	   what it came to (its script, as it loaded, clicked a download link
	   or sent the browser on): drawn first, then what the load came to
	   (the file selector for a file, EMail for a mail address) */
	int fresh = r == BR_SHOWN || br.shows != cur->drawn, pv = br.pv_p != NULL;
	int32_t pv_top = win_top();
	MAIN_PAD(PAD_LOADED);
	CODE_PAD(loading < -30000, CP_MAIN_LOADED);
#ifndef EW_ST
	int hold = fresh && r == BR_SHOWN && live_shown && !pv && is_live(br.url) && br_pictures_pending(&br);
#else
	int hold = 0;
#endif
	/* the load's preview goes: the page in its place, where it was
	   scrolled to (unless the page goes to an anchor), or the page shown
	   before again */
	br_preview_free(&br);
	loading = 0;
#ifndef EW_ST
	graf_mouse(hold ? BUSYBEE : ARROW, 0);
#else
	(void) hold;
	graf_mouse(ARROW, 0);
#endif
	said[0] = 0;
	if (fresh || r == BR_SAME)
		ph_pictures();		/* full, or on to the pictures */
	else {
		win_progress(-1, 0);
		ph = -1;
	}
	if (fresh) {
		unsigned long ms_drawn = pf_ms();
		char shown[440];
#ifndef EW_ST
		win_fit_width(0);	/* (View > Desktop width: before it is drawn) */
#endif
		cur->drawn = br.shows;
#ifndef EW_ST
		live_hold = hold;
		if (!hold)
			win_page_changed();
		live_shown = is_live(br.url);
#else
		win_page_changed();
#endif
		if (pv && br.scroll_to <= 0 && pv_top > 0)
			win_scroll_to(pv_top);
		ms_drawn = pf_ms() - ms_drawn;
		log_url(shown, sizeof shown);
		{
			short x, y, w, h;
			long md, mc, mk;
			win_page_area(&x, &y, &w, &h);
			br_mem(&br, &md, &mc, &mk);
			log_event("shown %.400s height %ld links %d area %d %d %d %d top %ld ms %lu "
				  "(fetch %lu, parse %lu, style %lu, layout %lu, drawn %lu) heap %ld peak %ld free %ld "
				  "(doc %ld css %ld kept %ld) title %.200s", shown,
				  br.p ? (long) br.p->height : 0L, br.p ? br.p->nlinks : 0, x, y, w, h, (long) win_top(),
				  pf_ms() - load_t0, br.ms_fetch, br.ms_parse, br.ms_style, br.ms_layout, ms_drawn,
				  heap_use, heap_peak, ram_free(), md, mc, mk, br.title);
		}
		if (br.p && br.p->deep)
			log_event("deep %.400s: nested deeper than the stack holds, the rest left out", shown);
		{
			static long short_said;
			if (font_short_n != short_said) {
				short_said = font_short_n;
				log_event("fonts short %ld: faces left without glyphs for want of memory", font_short_n);
			}
		}
		if (br.note[0]) {
			char t[96];
			/* a refresh's (or that refreshes at once were stopped) is
			   what the bar says at rest (win_status("")), so it comes
			   back after the pictures' lines and a button's or a link's */
			win_status(br_refresh_note(&br, t, sizeof t) ? "" : br.note);
			log_event("note %s", br.note);
		} else if (br.p && br.p->deep) {
			win_status("Part of this page is nested too deeply to show.");
		}
	}
	if (pv && !fresh)
		win_preview_gone();
	if (fresh && !br_pictures_pending(&br))
		trim();			/* (with pictures, once they are in) */
	if (fresh)
		page_translate_begin();	/* (Translate on: the page as it came, then translated) */
	switch (r) {
	case BR_SHOWN:
		break;
	case BR_SAME:
		log_event("same %.*s top %ld%s%ld", (int) strcspn(br.url, "?"), br.url, (long) br.scroll_to,
			  br.relaid ? " opened height " : " height ", br.p ? (long) br.p->height : 0L);
		win_address(br.url);
		if (br.relaid) {
			/* a closed details opened to show the place: the page
			   laid out again, drawn there (or, out of memory, gone:
			   its note says so) */
			win_ctl_check();
			win_page_relaid_at(br.scroll_to >= 0 ? br.scroll_to : 0);
		} else {
			win_scroll_to(br.scroll_to >= 0 ? br.scroll_to : 0);
		}
		win_status(br.note);
		if (br.note[0])
			log_event("note %s", br.note);
		win_toolbar();
		break;
	case BR_DOWNLOAD: {
		/* a file EWeb doesn't show: saved where the user says */
		char name[16], full[320];
		long len = br.dl.len;
		win_address(br.url);
		win_status("");
		win_toolbar();
		log_event("download %.60s %ld", br.dl.mime, len);
		br_file_name(br.dl.url, br.dl.name, br.dl.mime, name, sizeof name);
		if (!ask_save("Save the file", name, full, sizeof full))
			br_dl_free(&br);
		else if (br_dl_save(&br, full))
			saved(full, len);
		else
			alert(1, "[3][EWeb can't write the file:|is the disk locked or full?][ OK ]");
		break;
	}
	case BR_SAVE: {
		/* a link to save (<a download>): as it comes, as Alternate-click
		   saves one */
		char url[1024], given[256];
		str_copy(url, br.dl.url, sizeof url);
		str_copy(given, br.dl.name, sizeof given);
		win_address(br.url);
		win_status("");
		log_event("save link");
#ifndef EW_ST
		if (br.dl.mime[0]) {
			/* a file opened, its headers come: where it goes, then
			   fetched again in the download's box */
			char mime[64];
			long len = br.dl.len;
			str_copy(mime, br.dl.mime, sizeof mime);
			save_opened(url, given, mime, len);
			break;
		}
#endif
		save_file(url, given, NULL);
		break;
	}
	case BR_WINDOW:
		/* a link or a form for another window: opened below */
		win_address(br.url);
		win_status("");
		win_toolbar();
		break;
	case BR_ELSEWHERE:
#ifndef EW_ST
		if (strncmp(br.elsewhere, "about:bookmarks?", 16) == 0) {
			/* a tile's pen: its name asked for, then the grid again */
			rename_asked(br.elsewhere, 0);
			win_address(br.url);
			win_toolbar();
			break;
		}
		if (strncmp(br.elsewhere, "about:passwords", 15) == 0) {
			/* (locked: the master password asked for below) */
			win_address(br.url);
			win_toolbar();
			break;
		}
		if (strncmp(br.elsewhere, "about:play?", 11) == 0 || strncmp(br.elsewhere, "about:evideo?", 13) == 0) {
			if (br.elsewhere[6] == 'p')
				play_tracks(br.elsewhere);	/* (a Bandcamp page's Play: EPlay) */
			else
				play_video(br.elsewhere);	/* (a YouTube page's: EVideo) */
			win_address(br.url);
			win_toolbar();
			break;
		}
#endif
		/* mailto: to EMail, as the family hands each other work */
		if (!av_send("EMAIL", br.elsewhere))
			alert(1, "[1][A mail address: EWeb hands|these to EMail, which isn't|running.][ OK ]");
		win_address(br.url);
		win_status("");
		win_toolbar();
		break;
	default:
		log_event("stopped heap %ld peak %ld free %ld", heap_use, heap_peak, ram_free());
		keys_flush();
		win_address(br.url);
		win_status(conn_stop || r == BR_STOPPED ? "Stopped." : "");
		win_toolbar();
		break;
	}
	conn_stop = 0;
	bm_menu();		/* a bookmark removed on about:bookmarks */
	menu_update();
	if (r == BR_WINDOW)
		to_window(br.elsewhere, br.window);
#ifndef EW_ST
	if (renamed[0]) {
		char u[sizeof renamed];
		str_copy(u, renamed, sizeof u);
		renamed[0] = 0;
		go(u);		/* (the name given: the grid made again with it) */
	} else if (r == BR_ELSEWHERE && strcmp(br.elsewhere, "about:passwords?unlock") == 0) {
		pw_page_unlock();	/* (the master password, then the page) */
	} else {
		pw_loaded(fresh && r == BR_SHOWN);	/* (a password's offer, a login form filled) */
	}
#endif
}

#ifndef EW_ST
/* ---------------------------------------------------------------- the page's scripts */

/* a script's alert, confirm or prompt: the family's alert (its text
   wrapped, in the system font's characters), or the prompt's dialog */
static int js_ask(void *ud, int kind, const char *text, char *out, int size)
{
	char a[200], *p;
	(void) ud;
	graf_mouse(ARROW, 0);
	if (kind == JS_PROMPT)
		return dlg_prompt(text, out, size);
	atari_text(text, a, sizeof a);
	for (p = a; *p; p++)
		if (*p == '\n')
			*p = '|';
		else if (*p == '[')
			*p = '(';
		else if (*p == ']')
			*p = ')';
	log_event("script %s", kind == JS_ALERT ? "alert" : "confirm");
	if (kind == JS_ALERT) {
		alert(1, "[1][%s][ OK ]", a);
		return 1;
	}
	return alert(1, "[2][%s][OK|Cancel]", a) == 1;	/* (no padding but a lone OK: C19) */
}

/* what a script did, on the screen */
static void scripted(int r, int load)
{
	if (r == BRJ_LOAD) {
		loaded(load);
	} else if (r == BRJ_DRAWN) {
		log_event("scripted %.*s height %ld title %.100s", (int) strcspn(br.url, "?"), br.url,
			  br.p ? (long) br.p->height : 0L, br.title);
		win_ctl_check();
		win_title();
		win_page_relaid();
		menu_update();
	}
}

int page_click(int32_t x, int32_t y, int detail)
{
	CODE_PAD(loading < -30000, CP_MAIN_PAGE_CLICK);
	int cancelled = 0, load = 0, r;
	if (loading || br.d == NULL || br.d->js == NULL)
		return 0;
	r = br_js_click(&br, x, y, detail, 0, &cancelled, &load);	/* (its mousedown told at the press: page_mouse) */
	scripted(r, load);
	return cancelled || r == BRJ_LOAD;
}

/* a click on a snapshot's element that the Gateway's browser presses
   (br_press): 1 if it was one */
int page_press(int32_t x, int32_t y)
{
	CODE_PAD(loading < -30000, CP_MAIN_PAGE_PRESS);
	int load = 0, r;
	if (loading || br.d == NULL || br.d->js != NULL || !br.press[0])
		return 0;
	r = br_press(&br, x, y, &load);
	scripted(r, load);
	if (r != BRJ_LOAD)
		win_status("");		/* (its "Pressing it..." gone: the page at rest) */
	if (r == BRJ_DRAWN)
		pw_changed();		/* (a login box the press opened, filled) */
	return r != BRJ_NONE;
}

int page_mouse(const char *type, int32_t x, int32_t y, int detail)
{
	int cancelled = 0, load = 0, r;
	if (loading || br.d == NULL || br.d->js == NULL)
		return 0;
	r = br_js_mouse(&br, type, x, y, detail, &cancelled, &load);
	scripted(r, load);
	return r == BRJ_LOAD ? 2 : cancelled;
}

int page_draggable(int32_t x, int32_t y)
{
	return !loading && br_js_draggable(&br, x, y);
}

int page_hover_click(int32_t x, int32_t y)
{
	if (loading || !br_hover_click(&br, x, y))
		return 0;
	log_event("hover by a click: laid out again, height %ld", br.p ? (long) br.p->height : 0L);
	win_ctl_check();
	win_page_relaid();
	return 1;
}

void page_hover(int32_t x, int32_t y)
{
	int load = 0;
	if (loading || br.d == NULL || br.d->js == NULL)
		return;
	scripted(br_js_hover(&br, x, y, &load), load);
}

void ctl_event(struct fctl *c, const char *type)
{
	int cancelled = 0, load = 0;
	if (loading || br.d == NULL || br.d->js == NULL)
		return;
	scripted(br_js_event(&br, c, type, &cancelled, &load), load);
}

int ctl_keyev(struct fctl *c, const char *type, const char *key, long keycode, long charcode)
{
	int cancelled = 0, load = 0;
	if (loading || br.d == NULL || br.d->js == NULL)
		return 0;
	scripted(br_js_key(&br, c, type, key, keycode, charcode, &cancelled, &load), load);
	return cancelled;
}

/* the page's timers that are due */
static void js_timers(void)
{
	int load = 0, r = br_js_step(&br, &load);
	scripted(r, load);
}

#else	/* the ST edition: no scripts */
int page_click(int32_t x, int32_t y, int detail)
{
	(void) x, (void) y, (void) detail;
	return 0;
}

int page_mouse(const char *type, int32_t x, int32_t y, int detail)
{
	(void) type, (void) x, (void) y, (void) detail;
	return 0;
}

int page_press(int32_t x, int32_t y)
{
	(void) x, (void) y;
	return 0;
}

void page_hover(int32_t x, int32_t y)
{
	(void) x, (void) y;
}

int page_draggable(int32_t x, int32_t y)
{
	(void) x, (void) y;
	return 0;
}

int page_hover_click(int32_t x, int32_t y)
{
	(void) x, (void) y;
	return 0;
}

void ctl_event(struct fctl *c, const char *type)
{
	(void) c, (void) type;
}

int ctl_keyev(struct fctl *c, const char *type, const char *key, long keycode, long charcode)
{
	(void) c, (void) type, (void) key, (void) keycode, (void) charcode;
	return 0;
}
#endif

void go(const char *typed)
{
	if (loading || !*typed)
		return;
	loading_on();
	loaded(br_go(&br, typed));
}

void follow(int link)
{
	if (loading)
		return;
	loading_on();
	loaded(br_follow(&br, link));
}

/* ---------------------------------------------------------------- windows */

#ifndef EW_ST
static int scripts_ok;		/* scripts may run here at all (an FPU, EWEBJS.OVL) */
#endif
static int can_open(void *ud, const char *url);

/* a window's browser: EWeb's settings and the front end's hooks */
static void br_setup(browser *b)
{
	b->sbar = pb_width();		/* a box's bars as wide and high as the AES's (5.1) */
	b->sbar_h = pb_height();
	b->text = (int32_t) (1024L * opt.zoom / 100);
#ifndef EW_ST
	b->wide_sans = !opt.narrow;
#endif
	b->search = opt.search;
	b->pictures = opt.pictures;
	b->pens = opt.pens;
	b->say = say;
	b->phase = on_phase;
	conn_phase = gate_phase;
	b->previewed = previewed;
	b->log = log_line;
	b->can_open = can_open;
	b->save_as = save_where;
#ifndef EW_ST
	b->stream_files = 1;	/* a file a link opens saved as it comes, in the download's box */
#endif
	b->snapshot = opt.snapshot;
	b->translate = translate_to();
	b->trackers = opt.trackers;
#ifndef EW_ST
	b->scripts = scripts_ok;
	scripts_apply(b);
	b->ask = js_ask;
#endif
}

/* a new window, opened in front and made cur; NULL when there may be no
   more (win_max, by the memory), or the AES has none (cur as it was) */
static ewin *new_window(void)
{
	ewin *was = cur, *w;
	if (win_count() >= win_max || (w = win_new()) == NULL)
		return NULL;
	br_init(&w->b, 600, 819);	/* a CSS pixel is 0.8 of the screen's */
	br_setup(&w->b);
	if (!win_open()) {
		win_free(w);
		win_use(was);
		return NULL;
	}
	log_event("window %d of %d", win_count(), win_max);
	return w;
}

/* a link's or a form's page for another window (its target): the window
   of that name if there is one, else a new one (named so), else, with no
   more to be had, this one */
static void to_window(const char *url, const char *name)
{
	char u[1024], n[64];
	ewin *w = NULL;
	str_copy(u, url, sizeof u);	/* (they are the browser's, which the load changes) */
	str_copy(n, name, sizeof n);
	if (n[0])
		for (w = wins; w != NULL && strcmp(w->name, n) != 0; w = w->next)
			;
	if (w == NULL && (w = new_window()) == NULL) {
		log_event("no window for it: here");
		go(u);
		return;
	}
	str_copy(w->name, n, sizeof w->name);
	win_use(w);
	if (w->iconified) {
		short m[8] = { WM_UNICONIFY, 0, 0, 0, 0, 0, 0, 0 };
		m[3] = w->h;
		wind_get(w->h, WF_PREVXYWH, &m[4], &m[5], &m[6], &m[7]);
		win_message(m);
	}
	win_open();		/* (in front) */
	menu_update();
	go(u);
}

void follow_window(int link)
{
	char u[1024];
	if (loading)
		return;
	br_link_url(&br, link, u, sizeof u);
	if (strncmp(u, "javascript:", 11) == 0 || strncmp(u, "mailto:", 7) == 0)
		follow(link);	/* (the page's own, or EMail's) */
	else if (u[0])
		to_window(u, "");
}

/* a setting changed: each window's browser told, its page laid out
   again (relayout) or drawn again (redraw) */
static void each_window(int relayout, int redraw)
{
	ewin *was = cur, *w;
	for (w = wins; w != NULL; w = w->next) {
		win_use(w);
		br.pictures = opt.pictures;
		br.text = (int32_t) (1024L * opt.zoom / 100);
#ifndef EW_ST
		br.wide_sans = !opt.narrow;
#endif
		br.snapshot = opt.snapshot;
		br.translate = translate_to();
#ifndef EW_ST
		scripts_apply(&br);
#endif
		if (relayout && br.d != NULL) {
			graf_mouse(BUSYBEE, 0);
			br_relayout(&br, win_page_w());
			graf_mouse(ARROW, 0);
			if (!redraw)
				win_page_relaid();
			else
				win_page_clamp();
		}
		if (redraw)
			win_redraw(NULL);
	}
	win_use(was);
}

void submit(struct fctl *from, struct fctl *by, int32_t x, int32_t y)
{
	if (loading)
		return;
#ifndef EW_ST
	pw_submit(from, by);	/* (a password sent: offered to be kept once the page it goes to is in) */
#endif
	loading_on();
	loaded(br_submit(&br, from, by, x, y));
}

/* where it is: the page laid out again, the window's place kept (the
   page's scripts get its toggle event after, with their timers) */
void details(dnode *det)
{
	CODE_PAD(loading < -30000, CP_MAIN_DETAILS);
	unsigned long t = pf_ms();
	int ok;
	if (loading)
		return;
	graf_mouse(BUSYBEE, 0);		/* (1.7 s on a 1040 ST) */
	ok = br_details(&br, det);
	graf_mouse(ARROW, 0);
	if (!ok) {
		/* (the page shown went to make room: the window empty) */
		if (br.p == NULL) {
			win_ctl_check();
			win_page_relaid();
		}
		log_event("details failed");
		alert(1, "[3][EWeb hasn't the memory to lay|the page out again.][ OK ]");
		return;
	}
	t = pf_ms() - t;
	win_ctl_check();
	win_page_relaid();
	log_event("details %s height %ld top %ld ms %lu", dn_attr(det, "open") ? "opened" : "closed",
		  br.p ? (long) br.p->height : 0L, (long) win_top(), t);
}

/* the quit's step being done: where it starts in the bar, its share, the
   whole (in weights); quit_told moves the bar through its share as the
   cache tells how far its writing has got */
static long q_base, q_weight, q_total = 1;

static void quit_told(long done, long total)
{
	long part = (done >> 6) * 1000 / ((total >> 6) + 1);
	quit_bar((int) ((q_base * 1000 + q_weight * part) / q_total));
}

static void home(void)
{
	go(opt.home[0] ? opt.home : "about:start");
}

/* live view: the Gateway's browser on the screen, showing the page shown here
   (webgate's own page, http://webgate/live) */
static void live_view(void)
{
	char u[4200];
	br_live_size(br.width, br.height, br.zoom);
	br_live_url(br.cur >= 0 ? br.url : NULL, u, sizeof u);
	go(u);
}

#ifndef EW_ST
/* live view, a field of the Gateway's browser with the keyboard (its page's
   br_live_typing): what is typed goes there, straight in (the owner, 21 Nov
   2026). Letters are gathered and sent once the keys pause (LIVE_PAUSE)
   or Return comes, each send a new picture; Backspace takes back a letter
   not sent yet, else goes there, as Tab does; Esc ends it for the page */
#define LIVE_PAUSE 700		/* ms */
#define LEND_POLL 500		/* ms: the top window looked at, EWeb's colours on (5.2) */
static char live_buf[200];
static int live_n;
static unsigned long live_t;
static unsigned long live_off;	/* 1 + the page (br.shows) Esc ended it on, 0 none */

/* webgate's live view at path, then t (percent-encoded) and tail */
static void live_send(const char *path, const char *t, const char *tail)
{
	char u[700], *o = u + snprintf(u, sizeof u, "http://webgate/live/%s", path);
	const char *s;
	for (s = t; s != NULL && *s && o < u + sizeof u - 16; s++) {
		unsigned char c = (unsigned char) *s;
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
		    c == '.' || c == '~')
			*o++ = (char) c;
		else
			o += sprintf(o, "%%%02X", c);
	}
	snprintf(o, (size_t) (u + sizeof u - o), "%s", tail);
	go(u);
}

/* the letters gathered so far, sent ("Type", and Enter with Return) */
static void live_flush(int enter)
{
	char *u8;
	long n;
	MAIN_PAD(PAD_LIVE);
	if (live_n == 0 && !enter)
		return;
	u8 = atari_to_utf8(live_buf, live_n, &n);
	live_n = 0;
	live_send("type?t=", u8 != NULL ? u8 : "", enter ? "&enter=1" : "");
	free(u8);
}

/* a key for live view's field: 1 taken */
static int live_key(short kstate, short key)
{
	short scan = KEY_SCAN(key);
	unsigned char ch = (unsigned char) (key & 0xff);
	if (loading || live_hold || cur->a_focus || cur->f_focus != NULL || (kstate & (K_CTRL | K_ALT)) ||
	    live_off == br.shows + 1 || !br_live_typing(&br))
		return 0;
	if (scan == 0x01) {		/* Esc: typing there ends, for this page */
		live_n = 0;
		live_off = br.shows + 1;
		win_status("Typing into the Gateway's browser ended.");
		return 1;
	}
	if (scan == 0x1c || scan == 0x72) {	/* Return, Enter */
		live_flush(1);
		return 1;
	}
	if (scan == 0x0e) {		/* Backspace */
		if (live_n > 0)
			live_n--;
		else
			live_send("key?k=backspace", NULL, "");
		return 1;
	}
	if (scan == 0x0f) {		/* Tab: the Gateway's next field (typed as a tab, after the letters) */
		if (live_n < (int) sizeof live_buf - 1)
			live_buf[live_n++] = '\t';
		live_flush(0);
		return 1;
	}
	if (ch < 32 || ch == 127)
		return 0;
	if (live_n < (int) sizeof live_buf - 1)
		live_buf[live_n++] = (char) ch;
	live_t = pf_ms();
	{
		char s[sizeof live_buf + 40];
		live_buf[live_n] = 0;
		snprintf(s, sizeof s, "Typing into the Gateway's browser: %s", live_buf);
		win_status(s);
	}
	return 1;
}

#endif

/* the search engine's own page: the search address up to its question
   (DuckDuckGo Lite's https://lite.duckduckgo.com/lite/?q=%s:
   https://lite.duckduckgo.com/lite/) */
static void search_home(void)
{
	char u[256];
	char *q;
	str_copy(u, opt.search, sizeof u);
	q = strchr(u, '?');
	if (q == NULL)
		q = strstr(u, "%s");
	if (q != NULL)
		*q = 0;
	if (u[0])
		go(u);
}

/* every page through the Gateway (webgate) when one is set and Falcon
   mode is off: always so in the ST edition */
static void gate_apply(void)
{
	if (opt.gate[0] && !opt.falcon)
		snprintf(http_gateway, sizeof http_gateway, "%.100s:%u", opt.gate, opt.gateport);
	else
		http_gateway[0] = 0;
}

/* JPEGs decoded and pictures dithered on a Falcon's DSP
   (common/atari/dspjpeg.c) unless PICDSP=0; the 68030 does them if the DSP
   can't be had, or gets pic.c's checks wrong */
int pictures_soft;

void pictures_dsp_init(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_PICTURES_DSP_INIT);
#ifndef EW_ST
	pic_dsp = opt.picdsp && dspjpeg_present() ? &dspjpeg_port : NULL;
	/* a PNG's rows on the DSP again (the hub's PNG floor, 24 Dec 2026): 1.43
	   turned it off for the stock Falcon's speed session (some 93 M cycles at
	   the host port for 1.1 M saved); common's pic_dsp_png_min (df763fb) now
	   leaves a picture under 65536 pixels to the 68030, where the DSP's start
	   and its traffic never paid, so the DSP has the big ones only */
	/* the softer colours (IMG_SOFT; decided 22 Nov 2026) where the DSP
	   dithers, at no cost, and on a CPU that does them fast (the
	   FireBee, a 68040, 68060 or 68080); not on a 68030 alone (a TT), where
	   a photo's dither took twice as long (picbench: 5.3 s to 10 s) */
#ifdef __mcoldfire__
	pictures_soft = 1;
#else
	pictures_soft = pic_dsp != NULL || get_cookie(0x5F435055L) >= 40;	/* _CPU */
#endif
	if (img_pal != NULL)
		pic_pal_soft(img_pal, pictures_soft ? IMG_SOFT(img_pal->n) : 0);
#endif
}

int falcon_mode_set(int on)
{
	if (on) {
		if (!tls_available) {
			alert(1, "[3][This is the ST edition: a|Direct connection is in|EWEB.PRG.][ OK ]");
			return 0;
		}
		if (get_cookie(0x5F435055L) < 20) {	/* _CPU */
			alert(1, "[3][A Direct connection needs|a 68020 or better (Falcon,|TT): this Atari is too slow|for TLS.][ OK ]");
			return 0;
		}
		if (!pf_exists(conn_cacert)) {
			alert(1, "[3][A Direct connection needs the|root certificates: put|CACERT.PEM and ROOTS.DAT|next to EWEB.PRG.][ OK ]");
			return 0;
		}
	}
	opt.falcon = on;
	falcon_dsp_init();
	falcon_dsp_ec_init();
	gate_apply();
	return 1;
}

/* a secure address with neither a Direct connection nor the Gateway: said
   plainly, and the page stays (EFTP's words) */
static int can_open(void *ud, const char *url)
{
	(void) ud;
	if (strncmp(url, "https:", 6) != 0 || http_gateway[0] || opt.falcon)
		return 1;
	log_event("secure page: needs the gateway");
	if (!tls_available)
		alert(1, "[1][Secure pages need the|Gateway: aera-gateway|install web, then its|address in|Settings > Gateway.][ OK ]");
	else
		alert(1, "[1][Secure pages need a Direct|connection (Options menu) or|the Gateway|(Settings > Gateway).][ OK ]");
	return 0;
}

/* View > Encoding: the encodings EWeb offers (br_encodings) in a popup
   at the mouse, by the menu item (TOS's AES has no submenus), the one
   the page is read in ticked (popup_m's labels: the words, the tick in
   the box's margin, the UI standards' D15); the page read again
   from what came in the one chosen, until another page is loaded
   (br_encoding) */
static void encoding_menu(void)
{
	char lab[1 + 20][44];	/* (on the stack while the popup is up: not kept) */
	const char *items[2 + 20];
	short mx, my, mb, ks, r, n = 0;
	int i;
	if (br.d == NULL)
		return;
	if (br.enc[0])
		snprintf(lab[0], sizeof lab[0], "Auto");
	else
		snprintf(lab[0], sizeof lab[0], "\x08" "Auto: %.35s", br_encoding_label(br.d->charset));
	items[n++] = lab[0];
	items[n++] = "-";
	for (i = 0; i < br_nencodings && i < 20; i++) {
		snprintf(lab[1 + i], sizeof lab[1 + i], "%s%s", strcmp(br.enc, br_encodings[i].name) == 0 ? "\x08" : "",
			 br_encodings[i].label);
		items[n++] = lab[1 + i];
	}
	graf_mkstate(&mx, &my, &mb, &ks);
	r = popup_m(mx, my, items, n);
	if (r < 0 || r == 1)
		return;
	{
		const char *name = r == 0 ? "" : br_encodings[r - 2].name;
		if (strcmp(name, br.enc) == 0)
			return;		/* as it is */
		log_event("encoding %s", name[0] ? name : "auto");
		loading_on();
		loaded(br_encoding(&br, name));
	}
}

/* the text's size, per cent: only text grows or shrinks, the page's
   pictures keep their size (decoded once) and the page its width in CSS
   px (the same pictures chosen, the same media queries) */
static void set_zoom(int z)
{
	if (z < 50 || z > 200 || z == opt.zoom)
		return;
	opt.zoom = (short) z;
	settings_save();	/* a setting: on the disk at once (6.5) */
	each_window(1, 0);	/* (each window's) */
}

/* ---------------------------------------------------------------- commands */

static void open_file(void)
{
	static char path[256], name[64];
	short button = 0;
	char full[320], *p;
	if (!path[0]) {
		snprintf(path, sizeof path, "%s\\*.htm", opt.workdir);
	}
	if (!fsel_exinput(path, name, &button, "Open a page") || !button || !name[0])
		return;
	str_copy(full, path, sizeof full);
	p = strrchr(full, '\\');
	if (p != NULL)
		p[1] = 0;
	if ((long) (strlen(full) + strlen(name)) < (long) sizeof full)
		strcat(full, name);
	go(full);
}

/* File > Save page as: the page shown as it came */
static void save_page(void)
{
	char name[16], full[320];
	if (br.src == NULL)
		return;
	br_file_name(br.url, NULL, br.mime, name, sizeof name);
	if (!ask_save("Save the page", name, full, sizeof full))
		return;
	if (br_save_page(&br, full)) {
#ifndef EW_ST
		if (library_dest() != NULL) {
			char to[FP_PATH];
			str_copy(to, library_dest(), sizeof to);
			if (library_finish(1) == 1)
				saved(to, br.src_len);
			return;
		}
#endif
		saved(full, br.src_len);
	} else {
#ifndef EW_ST
		library_finish(0);
#endif
		alert(1, "[3][EWeb can't write the file:|is the disk locked or full?][ OK ]");
	}
}

#ifndef EW_ST
/* View > Page source (decided 21 Nov 2026): the page as it came, written to
   cache\source.htm and opened by the desktop (AV_STARTPROG) in the editor
   it names for it; where there is no desktop to ask, or it couldn't, shown
   in a new window of EWeb's own as its lines, where Find works: from the
   page in memory (br_source, view-source:URL; decided 22 Nov 2026), else,
   the page gone from its
   window meanwhile, the file made cache\source.txt. Not after scripts:
   the bytes the server sent. One file, written over each time */
static char source_path[320];
static int source_asked;	/* asked of the desktop, its answer not come */
static char source_enc[24];	/* the page's encoding, its text read in it */
static ewin *source_from;	/* the window whose page it is */
static unsigned long source_shows;	/* and its page then (browser.shows) */

static void source_window(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_SOURCE_WINDOW);
	char txt[320];
	size_t n = strlen(source_path);
	ewin *w, *from;
	source_asked = 0;
	for (from = wins; from != NULL && from != source_from; from = from->next)
		;
	if (from != NULL && from->b.shows == source_shows && from->b.src != NULL) {
		/* from memory: nothing written, read or fetched */
		w = new_window();
		if (w == NULL)
			log_event("no window for it: here");
		else {
			win_use(w);
			win_open();	/* (in front) */
			menu_update();
		}
		log_event("source shown here, from memory, in %s",
			  from->b.d != NULL && from->b.d->charset[0] ? from->b.d->charset : from->b.charset);
		loading_on();
		loaded(br_source(&br, &from->b));
		return;
	}
	if (n < 4)
		return;
	str_copy(txt, source_path, sizeof txt);
	strcpy(txt + n - 3, "txt");
	Fdelete(txt);
	if (pf_rename(source_path, txt) != 0) {
		alert(1, "[3][EWeb can't write the file:|is the disk locked or full?][ OK ]");
		return;
	}
	log_event("source shown here");
	to_window(txt, "");
	/* (read in the page's encoding, as View > Encoding would: a text
	   file says none, and windows-1255's Hebrew came out as Western) */
	if (source_enc[0] && strstr(br.url, "source.txt") != NULL && !loading) {
		log_event("encoding %s", source_enc);
		loading_on();
		loaded(br_encoding(&br, source_enc));
	}
}

/* the desktop's answer: "1" its editor started, "0" it couldn't */
static void source_answer(const char *s)
{
	if (!source_asked)
		return;
	log_event("source: the desktop says %s", s);
	if (s[0] == '1')
		source_asked = 0;
	else
		source_window();
}

/* the desktop gave our own file back to EWeb (an .htm's program is EWeb):
   shown as its lines, not as a page */
static int source_ours(const char *what)
{
	const char *a = what, *b = source_path;
	if (!source_path[0])
		return 0;
	if (strncmp(a, "file:///", 8) == 0)
		a += 8;
	for (; *a && *b; a++, b++)
		if (((*a | 32) != (*b | 32)) && !((*a == '/' || *a == '\\') && (*b == '/' || *b == '\\')))
			return 0;
	return *a == 0 && *b == 0;
}

static void view_source(void)
{
	CODE_PAD(loading < -30000, CP_MAIN_VIEW_SOURCE);
	char dir[256];
	if (br.src == NULL)
		return;
	source_from = cur;
	source_shows = br.shows;
	if (!av_has_server()) {
		/* no desktop to open it: no file, the page in memory (common's
		   av_has_server, the hub's 727146e) */
		log_event("source %ld", br.src_len);
		source_window();
		return;
	}
	path_join(dir, sizeof dir, opt.workdir, "cache");
	pf_mkdir(dir);
	path_join(source_path, sizeof source_path, dir, "source.htm");
	if (!br_save_page(&br, source_path)) {
		alert(1, "[3][EWeb can't write the file:|is the disk locked or full?][ OK ]");
		return;
	}
	/* (UTF-8's text is found as such: not read twice) */
	str_copy(source_enc, br.d != NULL && (br.d->charset[0] | 32) != 'u' ? br.d->charset : "", sizeof source_enc);
	log_event("source %ld", br.src_len);
	if (av_startprog(source_path, NULL) == 0)
		source_asked = 1;
	else
		source_window();
}
#endif

/* url's file saved as it comes (br_save_url), where the user says once
   the answer has begun (or to, when given); given: the name its link
   gives (<a download>), or NULL */
static void save_file(const char *url, const char *given, const char *to)
{
	char full[320], err[200];
	int r;
	str_copy(full, to != NULL ? to : "", sizeof full);
	loading_on();
	r = br_save_url(&br, url, given, full, sizeof full, err, sizeof err);
#ifndef EW_ST
	if (dl_box_up())
		log_event("download box closed %d %ld of %ld", r, br_saved, br_save_total);
	dl_box_close();
#endif
	loading = 0;
	graf_mouse(ARROW, 0);
	said[0] = 0;
	win_status("");
#ifndef EW_ST
	if (library_dest() != NULL) {
		/* the file is in the cache: stored in the Library, the dialog's place, if it came whole */
		char to[FP_PATH];
		str_copy(to, library_dest(), sizeof to);
		if (r == BRS_SAVED) {
			if (library_finish(1) == 1)
				saved(to, br_saved);
			r = -1;		/* (said) */
		} else
			library_finish(0);
	}
#endif
	if (r == BRS_SAVED) {
		saved(full, br_saved);
	} else if (r == BRS_STOPPED) {
		keys_flush();
		log_event("stopped heap %ld peak %ld free %ld", heap_use, heap_peak, ram_free());
		win_status("Stopped.");
	} else if (r == BRS_FAILED) {
		char t[220];
		char *c;
		atari_text(err, t, sizeof t);
		for (c = t; *c; c++)		/* the alert's own marks */
			if (*c == '[' || *c == ']' || *c == '|')
				*c = ' ';
		log_event("not saved");
		alert(1, "[3][EWeb couldn't save the file. %.120s][ OK ]", t);
	}
	conn_stop = 0;
	win_toolbar();
	menu_update();
}

#ifndef EW_ST
/* a file a link opened (BR_SAVE with its headers: name, mime, len -1
   unknown): where it goes asked now, the download's box up, then asked
   for again into it, so the box shows through the second request's
   connection (a second handshake on a secure site) */
static void save_opened(const char *url, const char *name, const char *mime, long len)
{
	char tos[16], full[320];
	const char *f;
	br_file_name(url, name, mime, tos, sizeof tos);
	if (!ask_save("Save the file", tos, full, sizeof full)) {
		log_event("not saved");
		win_toolbar();
		return;
	}
	f = strrchr(full, '\\');
	under_selector();
	dl_box(f != NULL ? f + 1 : full, len);
	save_file(url, NULL, full);
}
#endif

void save_link(int link)
{
	char url[2048], given[256];
	const char *g;
	if (loading)
		return;
	br_link_url(&br, link, url, sizeof url);
	if (url[0] == 0)
		return;
	/* copied: a window sized while the file comes lays the page out anew */
	g = br_link_download(&br, link);
	if (g != NULL)
		str_copy(given, g, sizeof given);
	save_file(url, g != NULL ? given : NULL, NULL);
}

void command(int cmd)
{
	CODE_PAD(cmd < -30000, CP_MAIN_COMMAND);
	if (loading && cmd != C_STOP && cmd != C_ABOUT && cmd != C_KEYS && cmd != C_HELP && cmd != C_COPY)
		return;
	/* what is due drawn first, whole: the part of the page a menu covered
	   (XaAES and MyAES draw menus over the window and ask for it back)
	   would else wait under a dialog or an alert the command opens until
	   it closed, a FireBee tester's screenshot, 13 Nov 2026 */
	if (win_due()) {
		win_sync(1);
		win_draw_due();
		win_sync(0);
	}
	switch (cmd) {
	case C_ABOUT: dlg_about(); break;
	case C_NEWWIN:
		/* the home page in a new window */
		if (new_window() != NULL) {
			menu_update();
			home();
		} else if (win_count() >= win_max) {
			alert(1, "[1][EWeb has as many windows|as this Atari's memory|takes (%d): close one|first.][ OK ]", win_max);
		} else {
			alert(1, "[3][No more windows available.][ OK ]");
		}
		break;
	case C_CLOSE:
		/* the window in front; the last: EWeb quits (the guidelines' ^U) */
		if (win_count() <= 1) {
			quit = 1;
			user_quit = 1;
			break;
		}
		log_event("window closed");
		win_free(cur);
		win_front();
		break;
	case C_NEXTWIN: win_next(); break;
	case C_OPENURL: win_address_focus(1); break;
	case C_OPENFILE: open_file(); break;
#ifndef EW_ST
	case C_IMPORT:
		if (!loading)
			cookies_import();
		break;
	case C_PWIMPORT:
		if (!loading)
			passwords_import();
		break;
	case C_PASSWORDS:
		if (!loading)
			go("about:passwords");
		break;
	case C_WIDE:
		/* a setting: on the disk at once (6.5); the page laid out again */
		if (!loading && wide_can(br.url)) {
			wide_set(br.url, !wide_site(br.url));
			settings_save();
			log_event("desktop width %s", wide_site(br.url) ? "on" : "off");
			win_fit_width(1);
			wide_of = NULL;
		}
		break;
#endif
	case C_SAVE: save_page(); break;
	case C_RELOAD:
		loading_on();
		loaded(br_reload(&br));
		break;
	case C_STOP:
		/* a load, or a picture as it comes, idle() stops; here, between
		   them, what is still to come: the pictures, the page's refresh.
		   conn_stop stays clear, as the page's scripts' requests need it */
		if (loading)
			conn_stop = 1;
		if (br_translate_pending(&br, 0, 0, 0)) {
			br_translate_stop(&br);
			win_status("Translation stopped.");
			log_event("translation stopped");
		}
		if (br_pictures_pending(&br)) {
			br_pictures_stop(&br);
			if (!loading && !br_pictures_pending(&br)) {
				pictures_end();	/* (said here: no picture's step comes after) */
				if (br_refresh_due(&br) >= 0)
					refresh_stop(0);
				break;
			}
		}
		if (br_refresh_due(&br) >= 0)
			refresh_stop(1);
		else
			win_status("");
		break;
	case C_QUIT: quit = 1; user_quit = 1; break;
	case C_CUT: win_clip(CLIP_CUT); break;
	case C_COPY: win_clip(CLIP_COPY); break;
	case C_PASTE: win_clip(CLIP_PASTE); break;
	case C_SELALL:
		/* (in the address: all of it; else the page's text) */
		if (win_address_has_focus() || br.p == NULL)
			win_address_focus(1);
		else
			win_select_all();
		break;
	case C_FIND: win_find(0); break;
	case C_FINDNEXT: win_find(1); break;
	case C_FINDPREV: win_find(-1); break;
	case C_BACK:
		if (br_can_back(&br)) {
			loading_on();
			loaded(br_back(&br));
		}
		break;
	case C_FORWARD:
		if (br_can_forward(&br)) {
			loading_on();
			loaded(br_forward(&br));
		}
		break;
	case C_HOME: home(); break;
	case C_SEARCH: search_home(); break;
	case C_LARGER: set_zoom(opt.zoom + 10); break;
	case C_SMALLER: set_zoom(opt.zoom - 10); break;
	case C_ACTUAL: set_zoom(100); break;
	case C_ENCODING: encoding_menu(); break;
#ifndef EW_ST
	case C_SOURCE: view_source(); break;
#endif
	case C_PICTURES:
		/* a setting: on the disk at once (6.5); the page laid out again
		   with its pictures or without */
		opt.pictures = (short) !opt.pictures;
		settings_save();
		each_window(1, 0);
		break;
	case C_SNAPSHOT:
		/* a setting: on the disk at once (6.5); the page shown comes again
		   the other way */
		opt.snapshot = (short) !opt.snapshot;
		each_window(0, 0);
		settings_save();
		log_event("snapshots %s", opt.snapshot ? "on" : "off");
		if (br.cur >= 0 && strncmp(br.url, "about:", 6) != 0 && strncmp(br.url, "file:", 5) != 0)
			command(C_RELOAD);
		break;
#ifndef EW_ST
	case C_TRANSLATE:
		/* a setting: on the disk at once (6.5) */
		opt.translate = (short) !opt.translate;
		each_window(0, 0);
		settings_save();
		log_event("translate %s", opt.translate ? "on" : "off");
		if (opt.translate) {
			page_translate_begin();	/* the page shown */
		} else if (br.tr_shows != 0 && br.tr_shows == br.shows) {
			/* the page shown was translated: as it came again: read from its source, as
			   View > Encoding (memory only: nothing to forget on the
			   disk) */
			br_translate_stop(&br);
			if (br.src != NULL && br.encodable && !(br.tr_gate == 1 && br.trg_shows == br.shows))
				loaded(br_encoding(&br, br.enc));
			else
				command(C_RELOAD);
		}
		break;
#endif
	case C_LIVE:
		live_view();
		break;
#ifndef EW_ST
	case C_SCRIPTS:
		/* a setting: on the disk at once (6.5); the page comes again
		   with its scripts or without */
		if (!br.scripts) {
			alert(1, "[1][JavaScript needs an FPU|(a 68881 or 68882): on|this Atari pages are|shown without their|scripts.][ OK ]");
			break;
		}
		if (opt.runscripts == 0) {
			alert(1, "[1][Pages' scripts are off|on every site: Settings >|Scripts turns them on.][ OK ]");
			break;
		}
		scripts_toggle();
		if (br.cur >= 0)
			command(C_RELOAD);
		break;
#endif
	case C_SETTINGS: {
		int pics = opt.pictures, zoom = opt.zoom, cache = opt.cache, palette = opt.palette, changed,
		    cachequit = opt.cachequit, logged = opt.log;
#ifndef EW_ST
		int narrow = opt.narrow;
#endif
#ifndef EW_ST
		int scripted = br_scripts_for(&br, br.url), translated = opt.translate;
		char to_was[sizeof opt.translate_to];
		str_copy(to_was, opt.translate_to, sizeof to_was);
#endif
		log_event("settings shown");
		changed = dlg_settings();
		log_event("settings %s", changed ? "changed" : "kept");
		if (changed) {
			gate_apply();
			if (palette != opt.palette) {
				/* the pages drawn again in the colours now on the
				   screen, their pictures dithered to them */
				scr_palette();
				bar_pens();
				win_colours();
			}
			falcon_dsp_init();
			falcon_dsp_ec_init();
			pictures_dsp_init();
			if (logged != opt.log)
				log_start(opt.log ? 2 : 0);	/* (Write a log, as the menu's) */
			settings_save();
			if (cache != opt.cache) {
				dc_close();	/* what it holds kept; made smaller at the next quit */
				cache_open();
			} else if (cachequit != opt.cachequit) {
				cache_when();	/* (what is held now: written as the new way says) */
			}
			/* each window's page laid out again or drawn again */
			each_window(pics != opt.pictures || zoom != opt.zoom
#ifndef EW_ST
				    || narrow != opt.narrow
#endif
				    , palette != opt.palette);
#ifndef EW_ST
			if (br.cur >= 0 && br_scripts_for(&br, br.url) != scripted) {
				/* the page again, with its scripts or without */
				command(C_RELOAD);
				break;
			}
			if (translated != opt.translate || strcmp(to_was, opt.translate_to) != 0) {
				/* Translate on, off, or into another language: as
				   View > Translate does */
				log_event("translate %s %s", opt.translate ? "on" : "off", opt.translate_to);
				if (br.tr_shows != 0 && br.tr_shows == br.shows) {
					br_translate_stop(&br);
					if (br.src != NULL && br.encodable && !(br.tr_gate == 1 && br.trg_shows == br.shows))
						loaded(br_encoding(&br, br.enc));	/* (as it came; translated again below) */
					else
						command(C_RELOAD);
				}
				if (opt.translate)
					page_translate_begin();
			}
#endif
		}
		break;
	}
	case C_FALCON:
		if (falcon_mode_set(!opt.falcon))
			settings_save();
		break;
	case C_LOG:
		/* on or off at once, and kept (LOG=; the family's Write a log) */
		opt.log = !opt.log;
		log_start(opt.log ? 2 : 0);
		settings_save();
		break;
	case C_SETHOME:
		if (br.cur >= 0 && strncmp(br.url, "about:", 6) != 0) {
			str_copy(opt.home, br.url, sizeof opt.home);
			if (settings_save())
				status("This page is EWeb's home page now.");
			else
				alert(1, "[3][EWeb can't write EWEB.INF:|is the disk locked or full?][ OK ]");
		}
		break;
	case C_COOKIES:
		/* what sites know of you: gone from memory and the disk at once */
		if (alert(2, "[2][Forget every site's cookies?|You will be logged out of|the sites you were logged in to.][Forget|Cancel]") == 1) {
			ck_clear();
			status("EWeb has forgotten every site's cookies.");
		}
		break;
	case C_FORGETHG:
		/* the pages shown: gone from memory at once, and from the disk at
		   quit (their links not visited from the next page on) */
		if (alert(2, "[2][Forget the history?|The pages you have opened|are no longer listed, and|their links not marked.][Forget|Cancel]") == 1) {
			hg_clear();
			status("EWeb has forgotten the pages you opened.");
			if (strncmp(br.url, "about:history", 13) == 0)
				command(C_RELOAD);	/* (the list shown, empty) */
		}
		break;
	case C_HISTORY: go("about:history"); break;
	case C_CACHE: {
		/* the pages and pictures kept on the disk: gone at once */
		long bytes, n = dc_count(&bytes);
		if (alert(2, "[2][Empty the cache?|%ld pages and pictures,|%ld KB, kept on the disk|are forgotten.][Empty|Cancel]",
			  n, (bytes + 1023) >> 10) == 1) {
			dc_clear();
			br_cache_clear();
			status("EWeb's cache is empty.");
		}
		break;
	}
	case C_HELP:
		if (help_key(opt.workdir, "eweb.hyp", 0, "Keys"))
			keys_dialog();
		break;
	case C_KEYS: keys_dialog(); break;
	case C_BMADD: {
		int r = br_bookmark(&br);
		log_event("bookmarked %d %d", r, bm_n);
		switch (r) {
		case 1:
			status("Bookmarked: it is in the Bookmarks menu.");
			bm_menu();
			break;
		case -1:
			status("This page is in your bookmarks already.");
			break;
		default:
			alert(1, "[3][EWeb can't write BOOKMARK.HTM:|is the disk locked or full?][ OK ]");
		}
		break;
	}
	case C_BMSHOW: go("about:bookmarks"); break;
	default:
		if (cmd >= C_BM && cmd < C_BM + BM_MENU && cmd - C_BM < bm_shown)
			go(bm_list[cmd - C_BM].url);
#ifndef EW_ST
		else if (cmd >= C_WIN && cmd < C_WIN + win_n && win_listed[cmd - C_WIN] != NULL &&
			 win_listed[cmd - C_WIN] != cur && win_listed[cmd - C_WIN]->h > 0) {
			log_event("window %d from the Window menu", cmd - C_WIN + 1);
			wind_set(win_listed[cmd - C_WIN]->h, WF_TOP, 0, 0, 0, 0);
			win_front();
		}
#endif
	}
	menu_update();
}

/* ---------------------------------------------------------------- keys */

/* the Hebrew keyboard is common's (hebkey.c: the family's SI-1452 table,
   key_char, set_hebrew_kbd); when it is switched, the menu's tick and the
   info line's words */
#ifndef EW_ST
static void hebkbd_changed(void)
{
	menu_update();
	win_hebrew_changed();	/* (each info line's badge) */
	dlg_hebrew_changed();	/* (and a dialog open, its title's badge) */
}
#endif

static int shortcut(short kstate, short key)
{
	short scan = KEY_SCAN(key);
	int shift = (kstate & (K_LSHIFT | K_RSHIFT)) != 0;
	unsigned char c = KEY_ASCII(key);
	if (crash_test(scan))		/* test builds only: F1-F4 crash on purpose */
		return 1;
	if (scan == 0x62) {		/* Help */
		command(C_HELP);
		return 1;
	}
#ifndef EW_ST
	if (scan == 0x44 && !key_ctrl(kstate, key)) {	/* F10: the Hebrew keyboard, as the family's */
		set_hebrew_kbd(!hebrew_kbd);
		return 1;
	}
#endif
	if (scan == 0x61) {		/* Undo: Back, with Shift Forward */
		command(shift ? C_FORWARD : C_BACK);
		return 1;
	}
	if (key_ctrl(kstate, key)) {
		int cmd = C_NONE;
		switch (scan) {
		case 0x26: cmd = C_OPENURL; break;		/* L */
		case 0x33: cmd = C_SETTINGS; break;		/* , */
		case 0x18: cmd = C_OPENFILE; break;		/* O */
		case 0x1f: cmd = C_SAVE; break;			/* S */
		case 0x20: cmd = C_BMADD; break;		/* D */
		case 0x30: cmd = C_BMSHOW; break;		/* B */
		case 0x21: cmd = C_FIND; break;			/* F */
		case 0x22: cmd = shift ? C_FINDPREV : C_FINDNEXT; break;	/* G */
		case 0x15: cmd = C_HISTORY; break;		/* Y */
		case 0x13: cmd = C_RELOAD; break;		/* R */
		case 0x10: cmd = C_QUIT; break;			/* Q */
		case 0x16: cmd = C_CLOSE; break;		/* U: the window, the last one quits */
		case 0x11: cmd = C_NEXTWIN; break;		/* W: the next window */
		case 0x31: cmd = C_NEWWIN; break;		/* N */
		case 0x2c: cmd = shift ? C_FORWARD : C_BACK; break;	/* Z */
		case 0x0b: cmd = C_ACTUAL; break;		/* 0 */
		case 0x70: cmd = C_ACTUAL; break;		/* 0 on the keypad */
		case 0x0c: case 0x4a: cmd = C_SMALLER; break;	/* - */
		case 0x0d: case 0x4e: cmd = C_LARGER; break;	/* = + */
		case 0x2e:					/* C: the page's text, with nothing chosen */
			if (!win_address_has_focus()) {
				cmd = C_COPY;
				break;
			}
			return 0;
		case 0x1e:					/* A */
			if (!win_address_has_focus()) {
				cmd = C_SELALL;
				break;
			}
			return 0;
		}
		if (c == '+')
			cmd = C_LARGER;
		if (cmd != C_NONE) {
			command(cmd);
			return 1;
		}
	}
	return 0;
}

static void av_start(const char *s);

/* while a dialog is a window (MiNT, MagiC: 3.5), the AES's requests to
   draw EWeb's own windows (WM_REDRAW), to the window each names */
static void dialog_redraw(const short *msg)
{
	win_sync(1);		/* (no slices: the main loop draws none meanwhile) */
	win_message(msg);
	win_sync(0);
}


/* a press held (common's press_track, 5.8): the throbbers turning, a
   window's redraw done at once, other messages after the press, as the
   loop would have them */
#define HELD 8
static void throb_all(void);
static short held[HELD][8];
static int nheld;

void ui_press_idle(void)
{
	throb_all();
}

void ui_press_msg(short *m)
{
	if (m[0] == WM_REDRAW)
		win_message(m);
	else if (nheld < HELD)
		memcpy(held[nheld++], m, sizeof held[0]);
}

/* an event of the main loop (or one put off while a picture came) */
static void handle(short which, short *msg, AEVENT *pev, short *hover_x, short *hover_y)
{
	AEVENT ev = *pev;
	MAIN_PAD(PAD_HANDLE);
	CODE_PAD(loading < -30000, CP_MAIN_HANDLE);
	if (win_front())
		menu_update();	/* (another window in front: its page's commands) */
	if (which & MU_M1) {
		short k;
		graf_mkstate(hover_x, hover_y, &k, &k);
		win_hover(*hover_x, *hover_y);
	}
	if ((which & MU_MESAG) && notify_message(msg))
		which &= ~MU_MESAG;	/* (BGEM.NG's: its answer, a button) */
	if (which & MU_MESAG) {
		const char *va;
		switch (msg[0]) {
		case MN_SELECTED:
			command(mbar_command(&mb, msg[4]));
			menu_tnormal(mb.tree, msg[3], 1);
			break;
		case AP_TERM:
			if (!is_acc)	/* (an accessory never ends: 2.2) */
				quit = 1;
			break;
#ifndef EW_ST
		case AC_OPEN:
			if (is_acc)
				av_start("");	/* the window to the front */
			break;
		case AC_CLOSE:
			if (is_acc) {
				/* the program in front ended: the AES closed
				   EWeb's windows (2.2); what is due written,
				   nothing shown */
				acc_closed = 1;
				win_handles_gone = 1;
				quit_box_off = 1;
				quit = 1;
			}
			break;
#endif
		default: {
			DROP dr;
			/* a file dropped is opened, as VA_START's */
			switch (dd_message(msg, DD_WANT_FILES, &dr)) {
			case DD_FILES: av_start(dr.data); break;
			case DD_NONE:
				int k = av_message(msg, &va);
				if (k == AV_START)
					av_start(va);
#ifndef EW_ST
				else if (k == AV_PROGSTARTED)
					source_answer(va);
#endif
				else
					win_message(msg);
			}
			dd_done(&dr);
		}
		}
		if (!quit && win_front())
			menu_update();
	}
	if (quit)
		return;
	if (cur->iconified)	/* an icon takes no keys or clicks */
		which &= ~(MU_KEYBD | MU_BUTTON);
	if (which & MU_KEYBD) {
		if (KEY_SCAN(ev.kreturn) == 0x01 && br_refresh_due(&br) >= 0)
			refresh_stop(1);	/* Esc: the page's refresh first */
#ifndef EW_ST
		else if (!shortcut(ev.kstate, ev.kreturn) && !live_key(ev.kstate, ev.kreturn))
			win_key(ev.kstate, ev.kreturn);
#else
		else if (!shortcut(ev.kstate, ev.kreturn))
			win_key(ev.kstate, ev.kreturn);
#endif
		menu_update();
	}
	if (which & MU_BUTTON) {
		short h = wind_find(ev.mx, ev.my), t, dd, mx, my, mbt, ks;
		wind_get(0, WF_TOP, &t, &dd, &dd, &dd);
		if (h > 0 && h != t) {	/* a click in a window behind: bring it up too */
			wind_set(h, WF_TOP, 0, 0, 0, 0);
			if (win_of(h) != NULL) {
				win_use(win_of(h));
				menu_update();
			}
		}
		if (win_mouse(ev.mx, ev.my, ev.mbutton, 1, ev.kstate))	/* (its double clicks: win.c's, click.c) */
			menu_update();
		while (nheld > 0) {
			short m[8];
			memcpy(m, held[0], sizeof m);
			memmove(held[0], held[1], --nheld * sizeof held[0]);
			handle(MU_MESAG, m, &ev, hover_x, hover_y);
		}
		do {			/* the button let go */
			graf_mkstate(&mx, &my, &mbt, &ks);
			if (mbt & 3)
				evnt_timer_(10);
		} while (mbt & 3);
	}
}

/* the page's refresh is due: on to where it goes, in its place in the
   history (its address in the log without a query, 7.3) */
static void refreshed(void)
{
	log_event("refresh %lu %.*s", br.refresh_s, (int) strcspn(br.refresh, "?"), br.refresh);
	loading_on();
	loaded(br_refresh_go(&br));
}

/* the page's pictures all in, or stopped: said, logged, the memory they
   took given back */
static void pictures_end(void)
{
	win_status(br.pic_stopped ? "Pictures stopped." : "");
	log_event("pictures %.*s %d", (int) strcspn(br.url, "?"), br.url, br.pic_done);
	log_event("translation %lu", br_translation_runs);	/* 0 with Translate off (the rigs) */
	log_event("throbber %d", win_throb_frames());
	trim();
	if (opt.log) {
		conn_log_hold(0);	/* the page's and its pictures' lines, at once */
		conn_log_hold(1);
	}
	menu_update();
}

/* ---------------------------------------------------------------- Translate */

/* the page shown, translated on the Gateway (View > Translate; xlate.c):
   as it came first, then a piece at a time from the idle loop. Not
   EWeb's own pages. Off: nothing here runs (browser.translate NULL) */
static void page_translate_begin(void)
{
	int r;
	if (br.translate == NULL || br.p == NULL || !strncmp(br.url, "about:", 6))
		return;
	if (br.tr_gate != 0 && br.trg_shows == br.shows) {
		/* (webgate translated it, found it in the language already,
		   or refused: the note says why) */
		log_event("translated on the Gateway %d", br.tr_gate);
		return;
	}
	if (!opt.gate[0]) {
		win_status("To translate, set the Gateway's address in Settings > Gateway.");
		log_event("translate: no Gateway");
		return;
	}
	r = br_translate_start(&br, opt.gate, opt.translate_port);
	log_event("translate start %d", r);
	menu_update();
}

/* one piece of the page in front's text, the screen's first: the
   Gateway's three phases on the status line (gate_phase), Esc stops */
static void page_translate_step(void)
{
	char err[160], a[220];
	int r;
	unsigned long t = pf_ms();
	xlating = pics = 1;
	conn_stop = 0;
	conn_bytes = 0;
	said[0] = 0;
	r = br_translate_step(&br, win_top(), win_page_h(), err, sizeof err);
	xlating = pics = 0;
	conn_stop = 0;
	if (r == 2) {
		log_event("translated relaid %.*s height %ld ms %lu", (int) strcspn(br.url, "?"), br.url,
			  br.p ? (long) br.p->height : 0L, pf_ms() - t);
		win_page_relaid();
		win_title();	/* (the title is translated with the screen's text) */
	}
	if (r < 0) {
		if (!strcmp(err, "stopped"))
			str_copy(a, "Translation stopped.", sizeof a);
		else
			snprintf(a, sizeof a, "Not translated: %s.", err);
		br_translate_stop(&br);
		win_status(a);
		log_event("translate failed %s", err);
	} else if (!br_translate_pending(&br, 0, 0, 0)) {
		long done, total;
		char from[TR_LANG];
		br_translate_progress(&br, &done, &total, from, sizeof from);
		win_status("");
		log_event("translated %ld of %ld from %s", done, total, from[0] ? from : "?");
	} else {
		win_status("");
	}
	menu_update();
}

/* is there translating to do in the window in front? */
static int translate_due(void)
{
	return !cur->iconified && br.xl != NULL && br_translate_pending(&br, 0, 0, 0);
}

#ifndef EW_ST
/* the accessory looks for the bookmarks' icons only while its own window
   showing them is in front: a guest takes no time from the program the
   user is in (the owner, 10 Dec 2026: the accessory's grid had no icons;
   those the program fetched are shown at any time) */
static int acc_icons_ok(void)
{
	short top, d;
	if (!is_acc)
		return 1;
	if (br.cur < 0 || strncmp(br.hist[br.cur].url, "about:bookmarks", 15) != 0)
		return 0;
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	return top > 0 && top == cur->h;
}

/* the bookmarks' icons, one request a turn at rest (bmicon.h; the owner,
   5 Dec 2026: fetched behind the scenes, not in the way of browsing);
   the bookmarks' page shown is made again once they are in */
static void icons_step(void)
{
	static int came;
	bgicons = 1;
	conn_stop = 0;
	ic_at = pf_ms();
	ic_most = ic_user = 0;
	br_icons_step(&br);
	bgicons = 0;
	conn_stop = 0;
	if (pf_ms() - ic_at > ic_most)
		ic_most = pf_ms() - ic_at;
	if (ic_user)
		log_event("icons stopped: most %lu ms, the user's event %lu ms after it came", ic_most,
			  pf_ms() - ic_user);
	else
		log_event("icons step: most %lu ms", ic_most);
	came += bmi_came();
	if (came > 0 && !br_icons_due()) {
		ewin *was = cur;
		ewin *w;
		came = 0;
		for (w = wins; w != NULL; w = w->next) {
			win_use(w);
			if (!loading && br.cur >= 0 && !strncmp(br.url, "about:bookmarks", 15)) {
				loading_on();
				loaded(br_reload(&br));
			}
		}
		win_use(was);
	}
}
#endif

/* the next of the page's pictures: fetched and decoded, then drawn */
static void pictures(void)
{
	int32_t y0, y1;
	int r;
	unsigned long t = pf_ms();
	static const ewin *ph_of;	/* the window the ribbon's phase is of */
	if (ph_of != cur) {
		ph_of = cur;
		ph = -1;
	}
	pics = 1;
	conn_stop = 0;
	conn_bytes = 0;
	said[0] = 0;
	r = br_pictures_step(&br, win_top(), win_page_h(), &y0, &y1);
	pics = 0;
#ifndef EW_ST
	if (pic_dsp_bad) {
		/* (the DSP refused to write a picture where the system hadn't
		   given memory: the CPU made it; common's dspjpeg.c, after
		   the owner's crash of 7 Nov 2026) */
		log_event("dsp: bad destination $%08lx", pic_dsp_bad);
		pic_dsp_bad = 0;
	}
#endif
#ifndef EW_ST
	switch (live_hold ? -1 : r) {
#else
	switch (r) {
#endif
	case BRP_DRAWN:
		if (y1 > y0)
			win_page_drawn(y0, y1);
		break;
	case BRP_LAYOUT:
		log_event("relaid %.*s height %ld ms %lu (layout %lu)", (int) strcspn(br.url, "?"), br.url,
			  br.p ? (long) br.p->height : 0L, pf_ms() - t, br.pic_lay_ms);
		win_page_relaid();
		break;
	case BRP_STOPPED:
		break;
	}
	conn_stop = 0;
	said[0] = 0;
#ifndef EW_ST
	if (live_hold && !br_pictures_pending(&br)) {
		live_release();	/* (its picture in, or stopped: the page in one go) */
		log_event("live shown");
	}
#endif
	ph_pictures();
	if (!br_pictures_pending(&br))
		pictures_end();
}

/* the window whose pictures come next: the one in front's first, then
   the others' (not an icon's); NULL none */
static ewin *pictures_window(void)
{
	ewin *w;
	if (!cur->iconified && br_pictures_pending(&br))
		return cur;
	for (w = wins; w != NULL; w = w->next)
		if (!w->iconified && w->h > 0 && br_pictures_pending(&w->b))
			return w;
	return NULL;
}

/* each window's throbber: moving on while its pictures come, at rest
   once they have */
static void throb_all(void)
{
	ewin *was = cur, *w;
	for (w = wins; w != NULL; w = w->next) {
		win_use(w);
		win_throb(!quit && br_pictures_pending(&br));
	}
	win_use(was);
}

/* ---------------------------------------------------------------- start and end */

/* EWeb's own folder, where its files are (EWEB.FNT, EWEB.INF, the cache
   and the rest): the folder of the command the AES started it with
   (common's app_dir, the guidelines' 6.1), not the current folder, which
   TOS 1.04 and 4.04 leave as the desktop's when another program starts
   EWeb (decided 28 Oct 2026: EWeb didn't find its fonts). Without its last
   backslash, as path_join takes it */
static void work_dir(char *out, int size)
{
	snprintf(out, size, "%s", app_dir());
	if (out[0] && out[strlen(out) - 1] == '\\')
		out[strlen(out) - 1] = 0;
}

/* EWeb crashed and CRASH.LOG is written (common/atari/crash.c): say so
   and leave GEM tidy, with the AES and VDI alone (the heap may be what
   went wrong) */
static void crash_quit(const char *what)
{
	char a[200];
	const ewin *w;
	graf_mouse(ARROW, 0);
	snprintf(a, sizeof a, "[3][EWeb has crashed|(%s).|What happened is in|CRASH.LOG, in EWeb's folder.][ Quit ]", what);
	form_alert(1, a);
	for (w = wins; w != NULL; w = w->next)
		if (w->h > 0) {
			wind_close(w->h);
			wind_delete(w->h);
		}
	menu_bar(mb.tree, 0);
	scr_exit();
	v_clsvwk(vdi_h);
	appl_exit();
}

/* the command line: an address or a file to open first, the basepage's
   or the ARGV way's (MiNT, MagiC: common's cmd_line, the guidelines' 4.3),
   without the quotes cmd_line puts round a name with a space */
/* the program to start again when the user quits (the guidelines' 4.6:
   EMail starts EWeb for a link with --back=PATH after the address, and
   comes back at the same message with --resume); "" none */
#ifndef EW_ST
static int resume_asked;	/* --resume: started again by the program EWeb started (4.6) */
static char back_path[252];	/* (with resume_asked, the 256 bytes back_path had: the
				   data after them at the last release's places) */
#else
static char back_path[256];
#endif

static void command_line(char *out, int size)
{
	const char *s = cmd_line();
	char *b;
	int len;
	snprintf(out, size, "%s", s);
#ifndef EW_ST
	if ((b = strstr(out, "--resume")) != NULL && (b == out || b[-1] == ' ') && (b[8] == 0 || b[8] == ' '))
		resume_asked = 1;
#endif
	/* --back=PATH (maybe in quotes), taken off before the address is read */
	if ((b = strstr(out, "--back=")) != NULL && (b == out || b[-1] == ' ')) {
		char *p = b + 7;
		int q = *p == '"';
		snprintf(back_path, sizeof back_path, "%s", p + q);
		if (q && strchr(back_path, '"') != NULL)
			*strchr(back_path, '"') = 0;
		str_trim(back_path);
		*b = 0;
	}
	/* any other " --" argument after the address (a later caller's): not
	   part of it (EMail 2.31's --back reached EWeb 1.26 as the address) */
	if ((b = strstr(out, " --")) != NULL)
		*b = 0;
	str_trim(out);
	len = (int) strlen(out);
	if (len >= 2 && out[0] == '"' && out[len - 1] == '"') {
		memmove(out, out + 1, len - 2);
		out[len - 2] = 0;
	}
}

/* VA_START (common/ui/av.c) from the desktop or another program: an
   address or a file to show, or nothing (the window to the front) */
static void av_start(const char *s)
{
	char what[512];
	if (cur->h > 0 && cur->iconified) {
		short m[8] = { WM_UNICONIFY, 0, 0, 0, 0, 0, 0, 0 };
		m[3] = cur->h;
		wind_get(cur->h, WF_PREVXYWH, &m[4], &m[5], &m[6], &m[7]);
		win_message(m);
	}
	win_open();
	if (av_arg(s, what, sizeof what) != 0 && what[0]) {
#ifndef EW_ST
		if (source_ours(what)) {
			source_window();
			return;
		}
#endif
		go(what);
	}
}


#ifdef EW_ST
int main(void)
#else
/* EWEB.PRG's main() is common's cpucheck.c, 68000 code: on an ST it shows
   this and goes, where the 68030 code from appl_init on would die */
#ifdef __mcoldfire__
/* (EWEBFB.PRG's main() is common's cpucheck_cf.S: the _CF_ cookie, else this) */
/* (the guidelines' 7.4, decided 22 Nov 2026: the FireBee's EWEB.PRG is in a
   package of its own, the same names inside, so each names the other) */
const char cpu_alert[] = "[3][EWEB.PRG is for the FireBee.|On an ST, a TT or a Falcon,|install EWeb's standard|package.][ Quit ]";
#else
const long cpu_need = 30;
const char cpu_alert[] = "[3][EWEB.PRG needs a Falcon or|a TT. On an ST or STE, run|EWEBST.PRG, the ST edition.][ Quit ]";
/* on a FireBee (the _CF_ cookie; FireTOS says _CPU 60) this one: the
   68030's code would stop at its first 64-bit mulu.l (the guidelines,
   Machines; the hub's FireBee stand-in, 15 Nov 2026) */
#ifdef __mc68060__
const char cpu_cf_alert[] = "[3][EWEB60.PRG is for a 68060|Falcon or TT. On the FireBee,|install EWeb's FireBee|package.][ Quit ]";
#else
const char cpu_cf_alert[] = "[3][EWEB.PRG is for the Falcon|and the TT. On the FireBee,|install EWeb's FireBee|package.][ Quit ]";
#endif
/* EWEB.ACC on the wrong machine: its Desk entry, and these when it is
   opened (common's cpucheck.c; the guidelines' 2.2: nothing said at boot) */
const char cpu_acc_name[] = "  E-Web";
const char cpu_acc_alert[] = "[3][EWEB.ACC needs a Falcon or|a TT with TT RAM.|Remove EWEB.ACC|from the boot drive.][ OK ]";
const char cpu_cf_acc_alert[] = "[3][EWEB.ACC is for the Falcon|and the TT. On the FireBee,|EWeb is a program: remove|EWEB.ACC from the boot drive.][ OK ]";
#endif

static int app_run(void);

#ifndef EW_ST
static int shrink_in_place(void *p, size_t n)
{
	return realloc(p, n) == p;
}
#endif

#if !defined(EW_ST) && !defined(__mc68060__) && !defined(__mcoldfire__)
static int cpu60_launch(void) __attribute__((noinline));
#endif

int app_main(void)
{
#if !defined(EW_ST) && !defined(__mc68060__) && !defined(__mcoldfire__)
	{
		int go = cpu60_launch();
		if (go >= 0)
			return go;
	}
#endif
	CODE_PAD(loading < -30000, CP_MAIN_APP_MAIN);
	long most = (long) Mxalloc(-1L, 3);
	long want = most >= EW_STACK_AMPLE ? EW_STACK : EW_STACK_SMALL;
	/* (an accessory's its own on plain TOS: common's acc_core) */
	char *s = most >= want + 64L * 1024 ? acc_core(want, 3) : NULL;
	if ((long) s <= 0) {
		/* none: crt0's (the cascade and the layout stop the sooner) */
		stack_size = EW_BSS_STACK;
		stack_lo = (char *)__builtin_frame_address(0) - EW_BSS_STACK + 1024 - EW_STACK_ROOM / 2;
		return app_run();
	}
	/* (its top on a 16-byte line: GEMDOS gives an even address, and
	   every long on a stack not long-aligned is two bus cycles on a
	   68030, not one, as crt0's comment has it) */
	stack_lo = (char *) (((long) s + 15) & ~15L);
	stack_size = ((long) s + want - (long) stack_lo) & ~15L;
	return on_stack(app_run, stack_lo + stack_size);
}

static int app_run(void)
#endif
{
	CODE_PAD(loading < -30000, CP_MAIN_APP_RUN);
	short work_out[57], msg[8], d;
	char path[256], first[256];
	AEVENT ev;
	short hover_x = -1, hover_y = -1;
	int tipped = 0;		/* a toolbar tip waits for the pointer to rest (D18) */
#ifndef EW_ST
	int lendpoll = 0;	/* EWeb's colours on: the top window looked at by the timer too */
#endif

	MAIN_PAD(PAD_APP_RUN);

	/* the stack (crt0's, EW_STACK bytes) ends that far below main's frame:
	   the cascade and the layout go no deeper into a page than EW_STACK_ROOM
	   above its end, room for the deepest call under them (the layout's
	   1.5 KB, and 5 KB for a picture's address resolved in it; GCC's
	   -fcallgraph-info=su) with some to spare; the cascade stops sooner
	   (src/css/select.c) */
#ifdef EW_ST
	ec_stack_floor = (char *)__builtin_frame_address(0) - EW_STACK + EW_STACK_ROOM;
#else
	ec_stack_floor = stack_lo + EW_STACK_ROOM;
#endif
	{
		extern int mem_unaligned_ok;
		mem_unaligned_ok = get_cookie(0x5F435055L) >= 20;	/* _CPU */
	}
	ap_id = appl_init();
	if (ap_id < 0)
		return 1;
	key_state_init();	/* (Shift typed during a long start kept with its key: gem.h) */
#ifndef EW_ST
	tip_init(win_tip_repaint);	/* the toolbar's tips (the UI standards' D18) */
#endif
	vdi_h = graf_handle(&gl_wchar, &gl_hchar, &d, &d);
	cw = gl_wchar;
	ch = gl_hchar;
	vdi_h = v_opnvwk_(vdi_h, work_out);
	if (vdi_h <= 0) {
		/* no workstation (the VDI out of memory, 2.1): said by the AES,
		   never drawn with */
		form_alert(1, "[3][EWeb couldn't open a VDI|workstation: too little|memory is free for it.|Quit a program or accessory|and start EWeb again.][ OK ]");
		appl_exit();
		return 1;
	}
	scr_w = work_out[0] + 1;
	scr_h = work_out[1] + 1;
	{
		short w0 = work_out[0], w1 = work_out[1];
		vq_extnd(vdi_h, 1, work_out);
		planes = work_out[4];
#ifndef EW_ST
		is_acc = _is_acc;
		if (is_acc) {
			/* the accessory: its memory now, the rest at the first
			   opening (2.2's quiet start) */
			short wo[2];
			wo[0] = w0;
			wo[1] = w1;
			acc_boot(wo);
			win_menu_button = 1;
			acc_bar = bar;		/* (the toolbar's menu: acc.c) */
			acc_mbar = &mb;
			win_menu_hook = acc_menu;
			av_twin_here = twin_answered;	/* (EWEB.PRG's late answer: 2.3) */
			acc_wait(first, sizeof first);
		}
#else
		(void) w0;
		(void) w1;
#endif
	}
	if (!screen_check("EWeb", scr_w)) {	/* not in ST low */
		v_clsvwk(vdi_h);
		appl_exit();
		return 1;
	}
	ui_pens_init();		/* the UI's colours, by their colour (5.2) */
	vst_alignment(vdi_h, 0, 5);
	text_font(vdi_h, 1, cw, ch);	/* the system font: text_n's quick way (common's text.c) */
	pb_vdi(vdi_h);	/* the scroll bars' moves by the VDI where it can (common's panebar.c, Speed) */
	wind_get(0, WF_WORKXYWH, &desk_x, &desk_y, &desk_w, &desk_h);
	graf_mouse(BUSYBEE, 0);

	pf_size_open = pf_open_size;	/* a file read: opened, not looked up first (6.5) */
#ifndef EW_ST
	if (is_acc) {
		/* the accessory: FOLDER= (acc_boot), else asked; no crash
		   catcher (the program's alone: its vectors would outlive the
		   program in front) */
		char f[256];
		path_join(f, sizeof f, opt.workdir, "eweb.fnt");
		while (!opt.workdir[0] || !pf_exists(f)) {
			graf_mouse(ARROW, 0);
			if (!acc_locate()) {
				acc_wait(first, sizeof first);
				continue;
			}
			path_join(f, sizeof f, opt.workdir, "eweb.fnt");
		}
	} else
#endif
	{
		work_dir(opt.workdir, sizeof opt.workdir);
		crash_install(opt.workdir, "EWeb", EWEB_VERSION);
		crash_cleanup = crash_quit;
	}
	gap_tag("start: help, av");
	help_init();
	av_init("EWEB");
#ifndef EW_ST
	/* EWEB.PRG beside EWEB.ACC (2.3): where the AES lists its programs
	   (MiNT, MagiC), the program hands the accessory its address and goes */
	twin_init("EWEB|EWEB60");
	if (!is_acc) {
		if (twin_handover(av_command())) {
			v_clsvwk(vdi_h);
			appl_exit();
			return 0;
		}
	}
#endif
	notify_init("EWEB    ");	/* notifications through BGEM.NG (4.5) */
	notify_clicked = notified;
	notify_ask();
	dlg_title = "EWeb";		/* dialogs' windows where the AES has them (3.5) */
	dlg_redraw_hook = dialog_redraw;
	gap_tag("start: settings");
	settings_load();
#ifndef EW_ST
	if (!is_acc) {
		str_copy(opt.folder, opt.workdir, sizeof opt.folder);	/* FOLDER=, for the accessory (6.1) */
	} else if (strcasecmp(opt.folder, opt.workdir) != 0) {
		/* the accessory: a folder the user located (acc_locate, no
		   FOLDER= or a folder gone) kept as FOLDER= at once, so it isn't
		   asked again at the next boot (6.1, as ECal's locate_folder) */
		str_copy(opt.folder, opt.workdir, sizeof opt.folder);
		settings_save();
	}
#endif
	gap_tag("start: screen");
	if (!scr_init()) {
		graf_mouse(ARROW, 0);
		alert(1, "[3][EWeb can't draw pages on this|screen: it needs 2 to 256|colours, or true colour.][ Quit ]");
		scr_exit();
		v_clsvwk(vdi_h);
		appl_exit();
		return 1;
	}
	bar_pens();		/* the progress bar's (5.9), after EWeb's 256 colours */
	gap_tag("start: fonts");
	path_join(path, sizeof path, opt.workdir, "eweb.fnt");
	if (!font_init(path)) {
		graf_mouse(ARROW, 0);
		alert(1, "[3][EWeb's fonts are missing:|put EWEB.FNT next to|EWEB.PRG.][ Quit ]");
		scr_exit();
		v_clsvwk(vdi_h);
		appl_exit();
		return 1;
	}
	/* secure connections: the certificates, the seed and the signatures
	   kept next to the program, as EWGET.TTP keeps them */
	gap_tag("start: net");
	net_init();
	/* the log's size from its open file, no look at the folder (6.5's
	   cap: common's conn.c) */
	conn_log_size = pf_open_size;
	if (opt.log)
		log_start(1);
	path_join(conn_cacert, sizeof conn_cacert, opt.workdir, "cacert.pem");
#ifndef EW_ST
	/* the TLS code, the family's TLS.OVL beside it: read at the first
	   Direct connection (never through the Gateway) */
	/* (the FireBee's package has the ColdFire's TLS.OVL as tls.ovl too:
	   the guidelines' 7.4, decided 22 Nov 2026) */
	path_join(tls_ovl_path, sizeof tls_ovl_path, opt.workdir, "tls.ovl");
#endif
	{
		/* the cookies that last: read when the first page needs them */
		char ck[256], key[256];
		path_join(ck, sizeof ck, opt.workdir, "cookies.txt");
		path_join(key, sizeof key, opt.workdir, "eweb.key");
		ck_file(ck, key);
		secret_warn = key_warn;
#ifndef EW_ST
		ck_max_bytes = (opt.cookiekb > 0 ? opt.cookiekb : CK_JAR_KB) * 1024L;
#endif
	}
	gap_tag("start: cache");
	cache_open();
	path_join(tls_roots_cache, sizeof tls_roots_cache, opt.workdir, "roots.dat");
	path_join(tls_seed_path, sizeof tls_seed_path, opt.workdir, "seed.dat");
	path_join(tls_sigs_path, sizeof tls_sigs_path, opt.workdir, "sigs.dat");
	tls_file_stamp = pf_stamp;
	tls_file_info = pf_info;	/* CACERT.PEM looked up once (6.5) */
	gap_tag("start: dsp");
	falcon_dsp_init();
	falcon_dsp_ec_init();
	pictures_dsp_init();
	pf_idle = idle;
#ifdef __mc68060__
	log_event("program 68060 code");	/* (the launch's rig: EWEB.PRG handed over to this) */
#endif
#ifdef AES_PROFILE
	br_mark = gap_tag;
	/* (where the code is: speed.py --profile names Hatari's addresses) */
	log_event("EWEB log_event at %lx", (unsigned long) log_event);
#endif
#ifndef EW_ST
	/* (in every build, not the speed rig's alone: from 0.62 to 0.70 only
	   its profiled build gave the kept page back for a page that didn't
	   fit, and the releases kept up to 16 windows of ST RAM while a big
	   page was refused for want of memory) */
	/* (the Hebrew keyboard starts off, F10 alone switches it: the owner, 8 Nov
	   2026, the guidelines' 5.3; an old HEBREW= line is left unread) */
	hebrew_kbd_hook = hebkbd_changed;
	br_shed = win_pic_drop;
	br_relaying = win_relaying;
	/* (a machine of ST RAM alone and little of it, the stock 4 MB Falcon:
	   the CSS arenas grow by 16 KB at most, not 64. A page's styles a few
	   KB more had them take a 64 KB piece more, and the kept page then
	   found room for 2 windows, not 3: a line scrolled 55 ms, a page 95,
	   against 35 and 50) */
	if ((long) Mxalloc(-1L, 1) <= 0 && (long) Mxalloc(-1L, 0) < (6L << 20))
		ec_chunk_max = 16384;
	/* a page's document and CSS arenas cut to what they hold once it is
	   parsed and styled (common's realloc shrinks a block in place) */
	ec_shrink = shrink_in_place;
#endif
#ifdef EW_ST
	snprintf(http_user_agent, sizeof http_user_agent, "EWeb/%s (Atari ST)", EWEB_VERSION);
#else
	snprintf(http_user_agent, sizeof http_user_agent, "EWeb/%s (Atari Falcon030)", EWEB_VERSION);
#endif
	gate_apply();

	{
		/* the bookmarks: read once a start (6.5), for their menu */
		gap_tag("start: bookmarks");
		char bm[256];
		path_join(bm, sizeof bm, opt.workdir, "bookmark.htm");
		bm_file(bm);
		bm_items();
#ifndef EW_ST
		/* their sites' icons, for about:bookmarks' grid: looked for
		   at rest (icons_step; the accessory, a guest, only while its
		   bookmarks are in front: acc_icons_ok) */
		path_join(bm, sizeof bm, opt.workdir, "bmicons");
		bmi_dir(bm);
		user_t = pf_ms();
#endif
		/* the pages shown: read when a page's links are first marked */
		path_join(bm, sizeof bm, opt.workdir, "history.txt");
		hg_file(bm);
	}
	gap_tag("start: menus");
#ifndef EW_ST
	win_items();
#endif
	if (mbar_build(&mb, bar, gl_wchar, gl_hchar, scr_w, scr_h)) {
		form_alert(1, "[3][EWeb: not enough memory.][ Quit ]");
		scr_exit();
		v_clsvwk(vdi_h);
		appl_exit();
		return 1;
	}
#ifndef EW_ST
	if (!is_acc)		/* (the accessory's commands are its toolbar's menu: 3.1) */
#endif
	menu_bar(mb.tree, 1);
	graf_mouse(ARROW, 0);

#ifdef EW_ST
	{
		/* pages kept for Back and Forward (the heap takes TT RAM first):
		   a quarter of the free TT RAM up to 24 MB, else an eighth of
		   the free ST RAM up to 2 MB, shared by the windows */
		long tt = (long) Mxalloc(-1L, 1), st = (long) Mxalloc(-1L, 0);
		if (st < 0) {		/* TOS 1.x has no Mxalloc: all is ST RAM */
			tt = 0;
			st = (long) Malloc(-1L);
		}
		if (tt > 0)
			br_keep_max = tt / 4 < (24L << 20) ? tt / 4 : (24L << 20);
		else if (st > 0)
			br_keep_max = st / 8 < (2L << 20) ? st / 8 : (2L << 20);
		/* and pictures (their files and decoded pixels): an eighth of
		   the TT RAM up to 16 MB, else a sixteenth of the ST RAM up to
		   1 MB, a file of a million pixels at most (GIF and interlaced
		   PNG decode whole, four bytes a pixel) */
		if (tt > 0) {
			img_max = tt / 8 < (16L << 20) ? tt / 8 : (16L << 20);
		} else if (st > 0) {
			img_max = st / 16 < (1L << 20) ? st / 16 : (1L << 20);
			img_max_px = 1L << 20;
		}
		/* windows, each with a page laid out: eight beside TT RAM, four
		   in 6 MB of ST RAM, else two (a 4 MB Falcon, a 1040 ST) */
		win_max = tt > 0 ? 8 : st >= (6L << 20) ? 4 : 2;
	}
#else
	mem_limits();
#endif
	/* scripts: EWEB.PRG with an FPU (the _FPU cookie), on the sites chosen;
	   QuickJS is EWEBJS.OVL next to the program, loaded when first needed */
#if defined(__mcoldfire__)
	/* (the FireBee's EWEB.PRG: its own, ColdFire code, named as the
	   standard package's in the FireBee's (the guidelines' 7.4); the
	   MCF5474's FPU is always there) */
	path_join(path, sizeof path, opt.workdir, "ewebjs.ovl");
	js_ovl_at(path);
	scripts_ok = js_built;
#elif !defined(EW_ST)
	/* (a 68060: its own build, EWEBJS60.OVL, with EWEBJS.OVL where it
	   isn't there; DESIGN.md, Scripts on the 68060. Not on a Vampire's
	   68080, whatever _CPU says: it does the 64-bit mulu.l and divu.l
	   the 060 build avoids, so the 68030's is the faster there; nor on a
	   FireBee: the family's rule, 15 Dec 2026, common's cpu_is_080) */
	path_join(path, sizeof path, opt.workdir, "ewebjs.ovl");
	if (get_cookie(0x5F435055L) >= 60 && !get_cookie(0x5F43465FL) && !cpu_is_080()) {	/* _CPU, _CF_ */
		js_ovl_else(path);
		path_join(path, sizeof path, opt.workdir, "ewebjs60.ovl");
	}
	js_ovl_at(path);
	scripts_ok = js_built && (get_cookie(0x5F465055L) >> 16) != 0;
#endif
#ifndef EW_ST
	/* Tailwind's utilities: EWEBTW.OVL next to the program, loaded the
	   first time a page made with Tailwind needs them (tw_ovl.h) */
	path_join(path, sizeof path, opt.workdir, "ewebtw.ovl");
	tw_ovl_at(path);
	/* the bookmarks' grid and icons: EWEBBM.OVL, loaded when first
	   needed (bm_ovl.h) */
	path_join(path, sizeof path, opt.workdir, "ewebbm.ovl");
	bm_ovl_at(path);
#endif
	gap_tag("start: window");
#ifndef EW_ST
acc_session:
#endif
	if (new_window() == NULL) {
		graf_mouse(ARROW, 0);
#ifndef EW_ST
		if (is_acc) {
			alert(1, "[3][EWeb can't open its window:|the AES has no more, or|memory is short.][ OK ]");
			scr_exit();
			goto acc_closed_now;
		}
#endif
		alert(1, "[3][EWeb can't open its window:|the AES has no more, or|memory is short.][ Quit ]");
		menu_bar(mb.tree, 0);
		scr_exit();
		v_clsvwk(vdi_h);
		appl_exit();
		return 1;
	}
	menu_update();
	crash_offer("EWeb", "in EWeb's folder");
	if (strcmp(net_stack(), "none") == 0)
		status("No network: load STinG to reach web sites (files can be opened).");

	log_event("ready %s %dx%d buf %d heap %ld free %ld", scr_mode(), scr_w, scr_h, scr_band_rows(), heap_use,
		  ram_free());
	log_event("box bars %d wide, arrows %d, across %d high", pb_width(), pb_arrow_h(), pb_height());	/* (for the rigs) */
	{
		/* the window drawn whole before the first page is read: its
		   redraw handled now, not when the page's making first lets
		   GEM in (on a stock Falcon the desktop showed in it for 8 s,
		   the owner, 26 Oct 2026) */
		short msg[8];
		AEVENT ev;
		int n = 0;
		while (n++ < 8 && (evnt_multi_(MU_MESAG | MU_TIMER, 1, 1, 1, 0, msg, &ev) & MU_MESAG))
			handle(MU_MESAG, msg, &ev, &hover_x, &hover_y);
		log_event("window drawn");	/* (the start's end: the speed rig) */
	}
#ifdef EW_TEST_DL
	test_dl();
#endif
	if (!is_acc)
		command_line(first, sizeof first);	/* (the accessory's: VA_START's, acc_wait) */
#ifndef EW_ST
	if (resume_asked && opt.resume[0] && !first[0]) {
		/* back from EPlay (4.6): the page EWeb ended on, at its place */
		int32_t y = (int32_t) opt.resume_y;
		int r;
		log_event("resume %.*s top %ld", (int) strcspn(opt.resume, "?"), opt.resume, (long) y);
		loading_on();
		r = br_go(&br, opt.resume);
		if (r == BR_SHOWN && y > 0)
			br.scroll_to = y;
		loaded(r);
	} else
#endif
	if (first[0])
		go(first);
	else
		home();
#ifndef EW_ST
	if (opt.resume[0]) {
		opt.resume[0] = 0;	/* (once; the line goes at EWEB.INF's next save,
					   and only EPlay, told --back= after it was
					   written, sends --resume) */
		opt.resume_y = 0;
	}
#endif
	evnt_set_m1(1, 0, 0, 1, 1);

	while (!quit) {
		short which;
		int xl = !loading && translate_due();
		int more = (!loading && pictures_window() != NULL) || xl;
		long due = loading || cur->iconified ? -1 : br_js_due(&br);
		long rdue = refresh_due();
		int rib, drew, wr, ahead = 0;
#ifndef EW_ST
		int icons = 0;
		short iwait = 0;
#endif
		short wait;
		if (rdue >= 0 && (due < 0 || rdue < due))
			due = rdue;	/* the page's refresh comes before its scripts' next timer */
#ifndef EW_ST
		if (translate_job_on && (due < 0 || due > 1000))
			due = 1000;	/* (a language install followed: a look each second) */
#endif
		/* the ribbon, full: gone a moment later, whatever else is waited for */
		rib = !more && win_progress_shown();
		/* a page being drawn in slices: a moment's wait between them, so
		   that the AES's screen manager has its turn too (a menu dropped,
		   a click on the window's arrows or track; with none it seldom
		   got the screen while the slices went on) */
		/* the cache's answers, written a step at a time when nothing
		   else is under way (not while a page or its pictures come) */
		wr = !more && !loading && dc_write_due();
#ifndef EW_ST
		win_pic_busy(loading ? 2 : more ? 1 : 0);
		/* the page around the window kept off the screen, made at rest
		   (before the cache's writing: a scroll waits on it) */
		ahead = !more && !loading && !win_due() && win_ahead();
		/* the bookmarks' icons, once the user has been still a moment
		   (not while anything else is under way) */
		icons = !more && !loading && !wr && !ahead && !win_due() && !cur->iconified && !nlater &&
			!translate_job_on && live_n == 0 && acc_icons_ok() && br_icons_due();
		if (icons) {
			unsigned long still = pf_ms() - user_t;
			iwait = still >= ICONS_REST ? 1 : (short) (ICONS_REST - still);
		}
#endif
		/* (a page's draw in pieces: the next at once, the AES only asked
		   for what is waiting: a 1 ms wait was a timer tick of the AES's,
		   20 ms an ST's piece, a third of the pieces' cost over whole) */
		wait = more || win_due() ? 0 : wr || ahead ? 1 : due >= 0 && due < 1000 ? (short) due : 1000;
		if (rib && wait > 200)
			wait = 200;
#ifndef EW_ST
		{
			/* a toolbar tip due (D18): the timer for it, if sooner */
			unsigned long tw = tip_wait(60000UL);
			if (tw < 30000UL) {
				tipped = 1;
				if (!(more || due >= 0 || rib || wait <= 1) || (long) tw < wait)
					wait = (short) tw;
			} else {
				tipped = 0;
			}
		}
#endif
#ifndef EW_ST
		if (live_n > 0) {
			/* live view's letters typed: sent once the keys pause */
			unsigned long gone = pf_ms() - live_t;
			short lw = gone >= LIVE_PAUSE ? 0 : (short) (LIVE_PAUSE - gone);
			if (!(more || due >= 0 || rib || wait <= 1 || tipped) || lw < wait)
				wait = lw;
		}
		/* EWeb's own 256 colours on: whose window is on top looked at
		   twice a second too (an accessory's window opened from the Desk
		   menu sends EWeb nothing: 5.2, below) */
		if (icons && !(more || due >= 0 || rib || wait <= 1 || tipped || live_n > 0)) {
			wait = iwait;
		} else if (icons && iwait < wait) {
			wait = iwait;
		}
		lendpoll = scr_lending();
		if (lendpoll && (!(more || due >= 0 || rib || wait <= 1 || tipped || live_n > 0) || wait > LEND_POLL))
			wait = LEND_POLL;
		which = evnt_multi_(MU_MESAG | MU_KEYBD | MU_BUTTON | MU_M1 |
				    (more || due >= 0 || rib || wait <= 1 || tipped || live_n > 0 || lendpoll || icons ?
				     MU_TIMER : 0),
#else
		which = evnt_multi_(MU_MESAG | MU_KEYBD | MU_BUTTON | MU_M1 |
				    (more || due >= 0 || rib || wait <= 1 || tipped ? MU_TIMER : 0),
#endif
				    0x101, 3, 0, wait, msg, &ev);	/* (one click, pressed: 5.8, common's click.c) */
		gap_event(which & MU_KEYBD ? "key" : which & MU_BUTTON ? "click" : which & MU_MESAG ? "message" :
			  which & MU_M1 ? "mouse" : "timer");
#ifndef EW_ST
		/* before the event's work: a key, a click or a message takes the
		   tip away first (a dialog it opens is drawn without it) */
		if (which & MU_M1) {
			short k;
			graf_mkstate(&hover_x, &hover_y, &k, &k);
		}
		tip_tick(which, hover_x, hover_y, win_tip);
#endif
#ifndef EW_ST
		if (which & (MU_MESAG | MU_KEYBD | MU_BUTTON))
			user_t = pf_ms();
#endif
		handle(which & ~MU_TIMER, msg, &ev, &hover_x, &hover_y);
#ifndef EW_ST
		if (scr_lending() && (which & (MU_MESAG | MU_BUTTON | MU_M1 | MU_TIMER))) {
			/* whose window is on top: EWeb's colours only while it
			   is one of EWeb's (5.2); the desktop's (no window) EWeb's */
			short top, d;
			wind_get(0, WF_TOP, &top, &d, &d, &d);
			scr_top(top <= 0 || win_of(top) != NULL);
		}
#endif
		win_page_colours();	/* (a new page in front: its own colours, 256 colours) */
		/* keys already waiting (an arrow held: the AES's repeats came
		   while the last step was drawn) taken before drawing, so that
		   one drawing shows them all and the page stops where the key
		   was let go */
		if (which & MU_KEYBD) {
			short n = 0, w2;
			AEVENT ev2;
			win_scroll_batch(1);	/* (their scrolls made as one) */
			while (!quit && n++ < 16 &&
			       ((w2 = evnt_multi_(MU_KEYBD | MU_TIMER, 0x101, 3, 0, 0, msg, &ev2)) & MU_KEYBD))
				handle(MU_KEYBD, msg, &ev2, &hover_x, &hover_y);
			win_scroll_batch(0);
		}
		/* what is due drawn whole, now (decided 4 Nov 2026: drawing is not
		   a job sliced between turns; the guidelines' Speed) */
		drew = !quit && win_due();
		if (drew)
			win_draw_due();	/* the page's rows, the bars, the sliders (win.c); the
					   pictures' and the scripts' steps at the next turn */
#ifdef AES_PROFILE
		{
			/* the speed build: a scroll's window whole, from its event
			   (what the user sees; tests/hatari/speed.py) */
			long ms;
			int32_t top;
			if (win_scroll_whole(&ms, &top)) {
				char b[64];
				snprintf(b, sizeof b, "AESSCROLL %ld ms top %ld\n", ms, (long) top);
				nf_debug(b);
			}
			if (win_whole(&ms)) {
				char b[48];
				snprintf(b, sizeof b, "AESWHOLE %ld ms\n", ms);
				nf_debug(b);
			}
		}
#endif
#ifndef EW_ST
		if ((which & MU_TIMER) && !quit && translate_job_on && !loading) {
			int js = langs_job_step(&translate_job, pf_ms());
			if (js)
				win_status(translate_job.text);
			if (js == 2) {
				translate_job_on = 0;
				log_event("languages job %d state %d", translate_job.id, translate_job.state);
			}
		}
#endif
#ifndef EW_ST
		if ((which & MU_TIMER) && !quit && live_n > 0 && !loading && pf_ms() - live_t >= LIVE_PAUSE)
			live_flush(0);	/* (live view: the keys paused, what was typed sent) */
#endif
		if ((which & MU_TIMER) && !quit && rdue >= 0) {
			if (refresh_due() == 0) {
				refreshed();	/* before the page's pictures: it is going */
				continue;
			}
			win_status_again();	/* the time left, on the status bar at rest */
		}
#ifndef EW_ST
		if ((which & MU_TIMER) && !quit && !drew && !loading && br_js_due(&br) == 0)
			js_timers();
#endif
#ifndef EW_ST
		if ((which & MU_TIMER) && !quit && !drew && ahead && !win_due() && !loading)
			win_draw_ahead();
		else
#endif
		if ((which & MU_TIMER) && !quit && !drew && wr && !win_due() && !loading)
			dc_write_step();
#ifndef EW_ST
		else if ((which & MU_TIMER) && !quit && !drew && icons && pf_ms() - user_t >= ICONS_REST) {
			icons_step();
			if (nlater > 0) {
				/* what the user did meanwhile, now */
				int n = nlater, i;
				memcpy(later_now, later, n * sizeof later[0]);
				nlater = 0;
				for (i = 0; i < n && !quit; i++)
					handle(later_now[i].which, later_now[i].msg, &later_now[i].ev, &hover_x, &hover_y);
			}
		}
#endif
		if ((which & MU_TIMER) && !quit && !drew && more) {
			/* the screen's text translated before the pictures, the
			   rest of it after them */
			if (xl && translate_due() &&
			    (pictures_window() == NULL || br_translate_pending(&br, win_top(), win_page_h(), 1))) {
				page_translate_step();
			} else if (pictures_window() != NULL) {
				ewin *was = cur;
				win_use(pictures_window());
				pictures();
				win_use(was);
			}
			if (nlater > 0) {
				/* (copied first: what one does may put off more) */
				int n = nlater, i;
				memcpy(later_now, later, n * sizeof later[0]);
				nlater = 0;
				for (i = 0; i < n && !quit; i++)
					handle(later_now[i].which, later_now[i].msg, &later_now[i].ev, &hover_x, &hover_y);
			}
		}
		/* moving on while the pictures come; at rest once they have (not
		   between a long draw's pieces: a frame of it was 20 ms of an ST's
		   turn, a third of what the pieces cost over drawing whole) */
		if (!win_due())
			throb_all();
	}

	log_event("translation %lu", br_translation_runs);
	log_event("quit");
	{
		/* where this machine waited longest (gem.c keeps the four
		   longest stretches between event calls; the guidelines' Speed) */
		const char *slow = aes_slowest();
		char line[200];
		snprintf(line, sizeof line, "the slowest: %s", slow[0] ? slow : "none");
		conn_log("EWeb", " -- ", line, (long) strlen(line));
		log_event("%s", line);
	}
	graf_mouse(BUSYBEE, 0);
	{
		/* each step timed, for the log (the owner's quit was slow on his
		   real disk, 27 Oct 2026) */
		unsigned long t0 = pf_ms(), tw, ts, tc, th, tf, td;
		char line[200];
		/* the quit's box (decided 29 Oct 2026): each step said as it
		   starts, the bar by what each has to write (a file's few
		   disk commands; the cache's answers by their size) */
		long pend, answers, total, done = 0;
		int wck = ck_unsaved() ? 3 : 0, whg = hg_unsaved() ? 3 : 0, wfl, wix;
		dc_unsaved(&pend, &answers);
		wfl = pend > 0 ? 2 + (int) (pend >> 15) : 0;
		wix = answers > 0 ? 3 + (int) (answers / 400) : 0;	/* (12 bytes an answer) */
		total = 2 + wck + whg + wfl + wix;
#define QUIT_STEP(words, weight) (quit_box(words, (int) (done * 1000 / total)), \
					  q_base = done, q_weight = (weight), done += (weight))
		q_total = total;
		QUIT_STEP("Closing connections and windows...", 1);
		http_close_all();
		{
			/* the window in front last: its place is kept (WINDOW=) */
			ewin *front = cur, *w;
			for (w = wins; w != NULL; w = w->next)
				if (w != front) {
					win_use(w);
					win_close();
				}
			win_use(front);
			win_close();
		}
		quit_step("connections closed, windows closed");
		tw = pf_ms();
		QUIT_STEP("Saving the settings...", 1);
		if (memcmp(&opt, &opt_kept, sizeof opt))
			settings_save();	/* only a setting changed (6.1) */
		quit_step("settings written");
		ts = pf_ms();
		if (wck)
			QUIT_STEP("Saving the cookies...", wck);
		ck_save();	/* the cookies that last, once, if they changed */
		quit_step("cookies written");
		tc = pf_ms();
		if (whg)
			QUIT_STEP("Saving the history...", whg);
		hg_save();	/* the pages shown, once, if they changed */
#ifndef EW_ST
		bmi_save();	/* the bookmarks' icons looked for, if that changed */
#endif
		quit_step("history written");
		th = pf_ms();
		/* the bar moving as the cache's writes go on, not only between
		   the steps (decided 30 Oct 2026: it stood still the whole save) */
		dc_progress = quit_told;
		if (wfl)
			QUIT_STEP("Storing the cache's pages and pictures...", wfl);
		dc_flush();	/* the cache's answers still in memory */
		tf = pf_ms();
		if (wix)
			QUIT_STEP("Saving the cache's list...", wix);
		dc_close();	/* its index, once */
		dc_progress = NULL;
		quit_step("the cache written");
		td = pf_ms();
#undef QUIT_STEP
		quit_box("Done.", 1000);
		if (td - t0 > 500)
			evnt_timer_(300);	/* the full bar seen after a long quit */
		quit_box_close();
		snprintf(line, sizeof line, "quit: connections and windows %lu ms, settings %lu, cookies %lu, "
			 "history %lu, the cache's last answers %lu, its index %lu", tw - t0, ts - tw, tc - ts, th - tc,
			 tf - th, td - tf);
		conn_log("EWeb", " -- ", line, (long) strlen(line));
		log_event("%s", line);
	}
	if (opt.log)
		conn_log_hold(0);	/* the rest of the log, once */
#ifndef EW_ST
	if (is_acc) {
		/* the accessory stays: its windows gone, its colours given back,
		   its memory kept; the next opening starts a session again */
		ewin *w;
		win_pic_drop();		/* (the kept page's ST RAM: the next session's bands) */
		while ((w = wins) != NULL)
			win_free(w);
		if (scr_exit())
			log_event("colours given back");
acc_closed_now:
		win_handles_gone = 0;
		quit_box_off = 0;
		acc_closed = 0;
		quit = 0;
		user_quit = 0;
		log_event("accessory closed");
		conn_log_flush();
#ifndef EW_ST
		pw_session_end();	/* (the key forgotten: asked again next session, passwords.dat read again) */
#endif
		/* the arrow back: the quit's steps ran under the busy bee, and
		   no program's end puts it back for an accessory (the owner, 1 Dec
		   2026: the bee stayed after the window closed) */
		graf_mouse(ARROW, 0);
		acc_wait(first, sizeof first);
		/* the settings as EWEB.PRG may have left them since (6.1): read
		   again, and what is made from them at the start made again */
		settings_reload();
		gate_apply();
		{
			/* the icons EWEB.PRG fetched since: its icons.txt read again */
			char ic[256];
			path_join(ic, sizeof ic, opt.workdir, "bmicons");
			bmi_dir(ic);
		}
		ck_max_bytes = (opt.cookiekb > 0 ? opt.cookiekb : CK_JAR_KB) * 1024L;
		mem_limits();
		scr_init();
		bar_pens();
		goto acc_session;
	}
#endif
	menu_bar(mb.tree, 0);
	av_exit();
	font_free();
	if (scr_exit())
		log_event("colours given back");
	v_clsvwk(vdi_h);
	quit_step("colours, menu bar and VDI given back");
	crash_remove();
	{
		char line[160];
		const char *o = crash_over();
		snprintf(line, sizeof line, "crash catcher off; hooked over it: %s", o[0] ? o : "none");
		quit_step(line);
	}
	/* the caller started again (4.6): on the user's quit, on a single-
	   tasking AES (where EWeb took its place), if it is still there */
	if (user_quit && back_path[0] && aes_count() == 1 && !get_cookie(0x4D616758L) && pf_exists(back_path)) {
		static const char tail[] = "\011 --resume";	/* (its length first: 9) */
		shel_write(1, 1, 0, back_path, (char *) tail);
		quit_step("the caller started again");
	}
	appl_exit();
	quit_step("out of the AES");
	return 0;
}

#ifndef EW_ST
/* ---------------------------------------------------------------- the accessory */

#endif

/* a turn of the event loop while EWeb is busy with a task of its own (File >
   Import cookies...): redraws and the windows' messages taken, the rest
   put off; 1 when Esc, Undo or Stop asked it to stop, or EWeb is to quit.
   Last in the file: what comes before it keeps its place (codepads.h) */
int busy_turn(void)
{
	idle();
	return quit || conn_stop;
}

/* EWeb ends for a program started in its place (play.c: EPlay on a
   single-tasking AES, the guidelines' 4.6): as the user's Quit, but the
   program that started EWeb isn't started again over it */
void quit_for_other(void)
{
#ifndef EW_ST
	/* where the user was, for EPlay's --resume (4.6) */
	str_copy(opt.resume, br.url, sizeof opt.resume);
	opt.resume_y = (long) win_top();
	settings_save();
#endif
	back_path[0] = 0;
	user_quit = 1;
	quit = 1;
}

/* (after everything else in this file, so that the code before it stays where it was: the pads) */
#if !defined(EW_ST) && !defined(__mc68060__) && !defined(__mcoldfire__)
/* EWEB.PRG on a 68060 (a CT60's): the one program every Atari starts (the
   guidelines' 7.4, 12 Dec 2026), which hands over to EWEB60.PRG, its
   68060 build, in the same folder: the 68030's code has 64-bit multiplies
   and divides the 68060 has no instruction for. This runs first of
   everything in EWEB.PRG and has none of those itself: a few calls, the
   path and Pexec. The accessory stays the 68030's (a program for the
   Desk menu can't hand over its session; the 060's support package does
   the 64-bit forms there, slowly), the FireBee's own program is another,
   a Vampire's 68080 keeps the 68030's (it has the forms: the family's
   cpu_is_080). Without EWEB60.PRG, an alert says which file to copy, and
   EWEB.PRG goes (never the 68030's code on a 060 without a word). Returns
   -1 where this is no 060 or not for it, else the exit code to leave with. */
/* (in the code's own section, at its end: as strings in the block the linker merges
   them into, or among main.o's read-only data, they moved every string and table
   after them, the pads' fits for the 68030's caches; 1.48) */
static const char prg60_name[] __attribute__((section(".text.cpu60_alerts"))) = "eweb60.prg";
static const char alert_missing[] __attribute__((section(".text.cpu60_alerts"))) =
	"[3][EWEB60.PRG is missing.|Copy it from EWeb's package|(eweb-x.y.zip) next to|EWEB.PRG, and start again.][ Quit ]";
static const char alert_failed[] __attribute__((section(".text.cpu60_alerts"))) =
	"[3][EWEB60.PRG couldn't be|started: too little memory,|or the file isn't whole.][ Quit ]";

static int __attribute__((noinline)) cpu60_launch(void)
{
	char path[300];
	DTA dta;
	long cpu = get_cookie(0x5F435055L);	/* _CPU */
	const char *dir;
	char *tail = (char *) ((const char *) _BasePage + 0x80);	/* the basepage's command line: length, then text */
	long r;
	int i;
	CODE_PAD((uintptr_t) tail == 1, CP_MAIN_CPU60_LAUNCH);
	if (_is_acc || cpu < 60 || get_cookie(0x5F43465FL) || cpu_is_080())	/* _CF_ */
		return -1;
	ap_id = appl_init();
	if (ap_id < 0)
		return -1;
	dir = app_dir();
	for (i = 0; dir[i] && i < (int) sizeof path - 16; i++)
		path[i] = dir[i];
	{
		int k;
		for (k = 0; prg60_name[k]; k++)
			path[i + k] = prg60_name[k];
		path[i + k] = 0;
	}
	Fsetdta(&dta);
	if (Fsfirst(path, 0) < 0) {
		/* (a file name's case: the file system may keep it as EWEB60.PRG) */
		for (i = 0; path[i]; i++)
			if (path[i] >= 'a' && path[i] <= 'z')
				path[i] = (char) (path[i] - 32);
		if (Fsfirst(path, 0) < 0) {
			form_alert(1, alert_missing);
			appl_exit();
			return 1;
		}
	}
	appl_exit();
	r = trap1_wwlll(0x4b, 0, (long) path, (long) tail, 0L);	/* Pexec, mode 0: load and go; its environment ours */
	if (r < 0) {
		/* (too little memory for it, or a file TOS can't load: said by the AES) */
		ap_id = appl_init();
		if (ap_id >= 0) {
			form_alert(1, alert_failed);
			appl_exit();
		}
		return 1;
	}
	return (int) (r & 0xFFFF);
}
#endif
