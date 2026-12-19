/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * ui.h - EWeb's GEM layer: one window, as a browser has it, with a
 * toolbar (Back, Forward, Reload or Stop, Home and the address) over the
 * page, the status on the window's info line, and the family's menu bar.
 * The settings say too whether the DSP may do the handshake's arithmetic
 * (common/ui/dsp.c and dsp_ec.c, which EWGET.TTP uses as well).
 */
#ifndef UI_H
#define UI_H

typedef struct {
	int falcon;			/* FALCON=: a Direct connection, TLS on this Atari (never in the ST edition) */
	int dsp;			/* RSA and elliptic curves on the DSP when there is one */
	/* EWEB.INF (the program's): */
	char home[512];			/* HOME=: the start page; "" EWeb's own */
	char search[256];		/* SEARCH=: an address with %s for the words typed */
	short zoom;			/* ZOOM=: the page's size, per cent of 80 (the Falcon's pixels to CSS's) */
	short win_x, win_y, win_w, win_h;	/* WINDOW=: where the window was */
	char workdir[200];		/* where EWEB.PRG is: EWEB.FNT, EWEB.INF, the certificates */
	short pictures;			/* PICTURES=: shown (1), or only their alt text (0) */
	char gate[64];			/* GATE=: the Gateway (AERA-Gateway's webgate), "" none */
	unsigned short gateport;	/* GATEPORT=: its port, 8280 */
	short snapshot;			/* SNAPSHOT=: pages through the Gateway's browser (webgate's snapshots) */
	char scripts[512];		/* SCRIPTS=: the sites whose scripts run, host names ("" none) */
	short cache;			/* CACHE=: the disk cache's size, MB (0 none; -1: 8 with TT RAM, else 2) */
	short picdsp;			/* PICDSP=: JPEGs and the dither on the DSP (EWEB.PRG) */
	short pens;			/* PENS=: pictures as the Gateway's pens: 1 always (as it starts), -1 when quicker, 0 never */
	short palette;			/* PALETTE=: in 256 colours, EWeb's own (1) or the system's (0) */
	short runscripts;		/* RUNSCRIPTS=: pages' scripts run on no site (0), the sites in
					   SCRIPTS= (1), every site but those in NOSCRIPTS= (2) */
	char noscripts[512];		/* NOSCRIPTS=: the sites left out when every site's run */
	short log;			/* LOG=: EWEB.LOG next to the program, the connections' log (1), none (0) */
	short trackers;			/* TRACKERS=1: known trackers' parts fetched too (0: left out, the owner's default of 1 Nov 2026) */
	short cachequit;		/* CACHEQUIT=: the disk cache written only at quit (1, the owner's default of
					   3 Nov 2026), or a step at a time while EWeb is idle (0) */
	short translate;		/* TRANSLATE=: pages translated (1; View > Translate), as
					   they come (0); decided 8 Nov 2026 (AERA-Atari's
					   standards/TRANSLATION-SERVICE.md) */
	char translate_to[8];		/* TRANSLATETO=: into which language ("en") */
	unsigned short translate_port;	/* TRANSLATEPORT=: translategate's port on the Gateway (8480;
					   written only when another, as for the rigs) */
#ifndef EW_ST
	short ttleave;			/* TTLEAVE=: per cent of the TT RAM left for other programs
					   (decided 4 Nov 2026: 50; 0 to 90) */
	short sysfsel;			/* SYSFSEL=: saving through the AES's file selector (1), not
					   the family's file dialog (0, the default; guidelines 5.12,
					   decided 25 Nov 2026) */
	short narrow;			/* NARROW=: pages that ask for Arial's kind in DejaVu Sans
					   Condensed (1, 13 Nov 2026's way), or in DejaVu Sans (0):
					   some testers didn't like the narrow letters (the owner, 16 Nov
					   2026) */
	char wide[256];			/* WIDE=: the sites laid out 1024 CSS px wide (View >
					   Desktop width, decided 27 Nov 2026; wide.c) */
	char folder[200];		/* FOLDER=: EWeb's folder, written by EWEB.PRG, where EWEB.ACC
					   finds its files (the guidelines' 6.1: EWEB.INF in the boot
					   drive's root) */
	short cookiekb;			/* COOKIEKB=: the cookie jar's size, KB, 64 to 2048 (0: CK_JAR_KB,
					   192; decided 28 Nov 2026; written only when changed) */
	char resume[508];		/* RESUME=: the page EWeb was on when it ended for EPlay, opened
					   again when EPlay starts it with --resume (the guidelines'
					   4.6); "" none */
	long resume_y;			/* its place, device px from the top (with resume, 512
					   bytes: EWOPT, held twice, a whole number of 256
					   bytes bigger, the data after it where it was) */
#endif
} EWOPT;
#ifndef EW_ST
extern int win_menu_button;	/* win.c: the toolbar has the accessory's menu */
extern void (*win_menu_hook)(short x, short y);
#endif
#ifndef EW_ST
void acc_boot(short *work_out);			/* acc.c: EWEB.ACC */
void acc_wait(char *first, int size);
int acc_locate(void);
void acc_menu(short x, short y);	/* the toolbar's menu (3.1) */
void cookies_import(void);		/* ckimport.c: File > Import cookies... */
int busy_turn(void);			/* main.c: a turn of the event loop while busy; 1 when asked to stop */
void play_tracks(const char *about);	/* play.c: a Bandcamp page's Play, to EPlay */
void play_video(const char *about);	/* play.c: a YouTube page's Play in EVideo */
void quit_for_other(void);		/* main.c: EWeb ends, another program started in its place */
int wide_site(const char *url);		/* wide.c: url's site laid out 1024 CSS px wide */
int wide_can(const char *url);		/* an http or https address (a site to tick) */
void wide_set(const char *url, int on);
void win_fit_width(int draw);		/* win.c: the page laid out at its site's width */
#endif
extern int win_handles_gone;	/* win.c: the AES closed the windows (AC_CLOSE) */
#ifndef EW_ST
void mem_limits(void);		/* the kept pages' and pictures' room, from TTLEAVE= (main.c) */
extern long tt_free;		/* the TT RAM free at the start (0: none; mem_limits) */
#endif
extern EWOPT opt;
/* the Hebrew keyboard (F10 alone, as the family's apps; no menu item:
   The owner, 7 Nov 2026): common's hebkey (hebrew_kbd, set_hebrew_kbd, key_char) */
#include "hebkey.h"
void dlg_hebrew_changed(void);	/* the open dialog's badge again (dialogs.c) */
#define CACHE_MAX_MB	512	/* the most CACHE= may ask for (64 until 0.51: the owner wanted more, 29 Oct 2026) */
long cache_mb(void);		/* the disk cache's size now, MB */

/* common/ui/dsp.c, common/ui/dsp_ec.c */
void falcon_dsp_init(void);
const char *falcon_dsp_state(void);	/* "DSP" or "68030" */
void falcon_dsp_ec_init(void);
const char *falcon_dsp_ec_state(void);
void pictures_dsp_init(void);		/* main.c: pic_dsp, from PICDSP=, and pictures_soft */
extern int pictures_soft;		/* main.c: the pictures' softer dither (IMG_SOFT) used */

#ifdef EW_GEM
/* ---------------------------------------------------------------- the GEM program, EWEB.PRG */

#include "tos.h"
#include "gem.h"
#include "browse.h"

typedef struct { short x, y, w, h; } GRECT;

/* the screen and the system font */
extern short vdi_h, cw, ch, scr_w, scr_h, desk_x, desk_y, desk_w, desk_h, planes;
extern short gl_wchar, gl_hchar;
extern short ap_id;
/* a window: its page and history (the browser), and what win.c keeps of
   it (its parts, where it is scrolled to, the address typed, the control
   with the keyboard, the selection); one loads at a time */
#define WIN_BUTTONS 6		/* win.c's: Back, Forward, Reload, Home, Search, Stop */
typedef struct ewin {
	browser b;
	struct ewin *next;
	short h;			/* the AES's handle, -1 when closed */
	short iconified;
	char name[64];			/* the name a page opened it by (a link's target), "" none */
	unsigned long drawn;		/* b.shows when it last drew a new page (main.c) */
	GRECT work, r_tool, r_page, r_addr, r_thr, r_stat;
	int32_t top;			/* the page's row at r_page's top */
	uint8_t went_up;		/* its last scroll was up: the page made ahead upwards (win.c) */
	unsigned long due_since;	/* when its page's due was first met undrawn (the speed build's AESWHOLE) */
	int32_t left;			/* its column at r_page's left (a page wider than the window) */
	char info[160];			/* the status bar's text as set (Atari text) */
	char title[160];
	GRECT but[WIN_BUTTONS];
#ifndef EW_ST
	GRECT r_menu;			/* the accessory's toolbar menu, w 0: none (main.c's acc_menu) */
#endif
	int hot, sunk;			/* the button under the mouse, the one held down; -1 none */
	int pressed;			/* the page's link held down (1 + its index), 0 none (5.8) */
	/* the address field: Atari text (a URL is ASCII), the cursor, the
	   first character shown, and whether it is all chosen */
	char addr[1024];
	int a_focus, a_cur, a_first, a_all;
	int thr_frame;			/* the throbber's frame shown: 0 at rest */
	int stopper;			/* something coming that Stop and Esc stop (a load, its
					   pictures): win_throb's busy, the Stop button lit */
	int rib_on;			/* the progress bar shown (the guidelines' 5.9) */
	short rib_at;			/* how far it has come, 0 to PB_FULL */
	short rib_drawn;		/* how far it is drawn on the screen */
	unsigned long rib_full;		/* when it filled (ms), 0: not full */
	int at_rest;			/* the status bar says what the page says */
	struct fctl *f_focus;		/* the control the keyboard is in, NULL none */
	int typed;			/* it was typed in: change when it goes */
	/* the text selected (win.c's sel_*) */
	struct {
		int on, found;
		long ix[2];
		unsigned long shows, serial;
		pg_pos at[2];
		pg_range r;
	} sel;
	int32_t pv_top, pv_left;	/* the page's place while its next one's preview shows */
	int link_shown;			/* the link whose address the status bar shows, -1 none */
	int hov_page;			/* the mouse was over the page (its scripts told: page_hover) */
	/* the page's part still to be drawn (win.c draws it in slices, GEM's
	   turns between: the guidelines' Speed), from r_page's corner; w 0 none */
	GRECT due;
	int due_big;			/* due came over half the window: drawn in SLICE_BIG slices till done */
	int due_scroll;			/* due has a scroll's rows: never drawn whole (DUE_WHOLE) */
	int due_bars;			/* drawn at the next turns: 8 the title, 1 the status bar, 2 all the bars, 4 the sliders,
					   16 the sliders once the page's rows due are drawn (a scroll's) */
	short sl[4], sl_set;		/* the sliders as last set (sl_set 0: not yet) */
} ewin;
#ifndef EW_NO_CUR	/* (common's click.c has a cur of its own: the Makefile) */
extern ewin *cur;		/* the window worked on: the one in front, or the one a page loads in */
#define br (cur->b)		/* its page shown, its history */
#endif
extern int loading;		/* a page is on its way: Esc and Stop stop it */
extern int live_hold;		/* live view's next page made, the one before still shown
				   until its picture is in (main.c): the page takes no clicks */
/* what happened, for the Hatari rigs (main.c): an "EWEB ..." line through NatFeats */
void log_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* the speed rig's names for the stretches between event calls (main.c;
   the profile build's AESGAP lines, make build/prof/EWEB.PRG): each
   stretch is named after the event that began it (gap_event), unless it
   drew the window (gap_tag) or a page's making went on in it (gap_stage) */
void gap_event(const char *what);
void gap_tag(const char *what);
void gap_stage(const char *what);
extern unsigned long ui_event_at;	/* when the last event came (ms): a slice's time counts from it */

/* drawing (draw.c): the window's parts, menus and dialogs, in the system
   font (what common/ui's About box, alerts and pop-ups take, gemui.h) */
#define TX_BOLD     1		/* (common's About box, its titles) */
#define TX_INVERSE  2		/* white text */
#define TX_RIGHT    4		/* right-to-left text against the right edge */
#define TX_LTR     16		/* left to right even when it starts in Hebrew */
#define TX_DIM    128		/* what can't be used: dark grey, else light (common's popups) */
#define TX_WHITE  256		/* on a ground of pen 0: plain text may go by text_plain (Speed) */
void fill(GRECT *r, short color);
void frame(GRECT *r, short color);
void hline(short x1, short x2, short y);
void line_col(short x1, short y1, short x2, short y2, short color);
void text_at(short x, short y, const char *s, long n, short cols, short flags);
void clip_on(GRECT *r);
void clip_off(void);
void font_sys_push(void);
void font_sys_pop(void);
void *st_ram(long n);		/* a bitmap for the blitter (the About box's icon), n <= 512 */
int rect_and(GRECT *a, const GRECT *b);	/* a = a & b; 0 when nothing is left */
int rect_hit(const GRECT *r, short x, short y);
short grey_pen(void);		/* light grey where there is one, else 0 */
short dark_pen(void);		/* dark grey where there is one, else 1 */
void bar_pens(void);		/* the progress bar's pens found (5.9): at start, after the palette changes */
void ui_pens_init(void);	/* those found among the first 16 (5.2), at start */
/* UTF-8 to the Atari character set, Hebrew laid out for the screen: for
   the window's title and info line, which GEM draws as they are */
void atari_text(const char *utf8, char *out, int size);
#ifndef EW_ST
/* the Document Library as a place in the save dialogs (ui/library.c, EWEBLIB.OVL) */
void library_open(void);
int library_picked(int r, char *full, int size);
const char *library_dest(void);
int library_finish(int ok);
#endif

/* the page on the screen (screen.c): the display list drawn into memory
   (src/gfx) and copied to the screen through ST RAM, in every mode from
   monochrome to the Falcon's true colour */
int scr_init(void);			/* 0: a screen EWeb can't draw on */
void scr_palette(void);			/* PALETTE= changed: EWeb's colours set or TOS's back */
void scr_top(int ours);			/* whose window is on top: EWeb's colours given back or set again */
int scr_lending(void);			/* EWeb's colours are on: scr_top has work */
/* the page's own colours on EWeb's last pens (pagecol.h; 256 colours,
   EWeb's): 1 if they changed (what was drawn in them is to be drawn
   again) */
int scr_page_colours(const struct page *p);
/* the page in front's colours on the screen, its windows drawn again
   when they changed (each turn of the main loop: only a new page asks) */
void win_page_colours(void);
int scr_exit(void);			/* TOS's colours back (at the end): 1 if EWeb's were on */
/* the screen's form as it shows pure red, green and blue (ui/deep.c):
   vq_scrninfo's words of it in info; 0 if they made none */
int scr_seen_form(short *info);
const char *scr_mode(void);		/* "16 colours", "true colour", for the log */
int scr_planar(void);			/* 1: planes (a palette), 0: true colour */
int scr_band_rows(void);			/* rows drawn at a time: the screen's, else 32 */
/* the page's part that falls on area (on the screen), the page's point
   (px, py) at area's top left; area must be within the clip set */
void scr_page(const page *p, const GRECT *area, int32_t px, int32_t py);
#ifndef EW_ST
/* the page kept off the screen (win.c's pic): n rows of w pixels in the
   screen's own form in ST RAM (0 n frees them): 1 if taken; n rows of
   the page from (px, py) made into its rows from at; n of its rows from
   at, w of them from column sx, put on the screen at x, y (not clipped:
   within the window's rectangle) */
int scr_store(short w, short n);
int scr_store_ample(short w, short n);	/* the same where ST RAM stays half free */
int scr_store_heap(void);		/* the kept rows the heap's */
void scr_store_draw(const page *p, int32_t px, int32_t py, short at, short n);
/* the same for a band of n rows (the buffers' rows at most) in parts, at
   GEM's turns: drawn until stop(ud) says, then on from there at the next
   call for the same rows; 1 once it is kept. A band drawn whole over it,
   or scr_store_part_drop, starts it again. */
int scr_store_draw_part(const page *p, int32_t px, int32_t py, short at, short n, int (*stop)(void *), void *ud);
void scr_store_part_drop(void);
void scr_store_put(short at, short n, short sx, short w, short x, short y);
#endif
/* a picture of w x h, each pixel a byte into col (0xRRGGBB, ncol of them),
   at at; the part of it on part (within at and the clip set) */
/* the nearest to rgb of the pens whose colours stay with EWeb's colours
   on (pixel values 0 to EW_PIC_PENS - 1), pal the screen's colours
   (ui/fixpen.c) */
unsigned char scr_fixed_pen(unsigned long rgb, const unsigned char (*pal)[3]);
void scr_rgb(const unsigned char *pix, const unsigned long *col, short ncol, short w, short h, const GRECT *at,
	     const GRECT *part);
/* the same made once into the screen's own form (dev: scr_dev_size bytes
   of ST RAM from scr_dev_alloc), then put on the screen from there */
long scr_dev_size(short w, short h);
void *scr_dev_alloc(long n);
void scr_dev_free(void *p);
int scr_rgb_dev(const unsigned char *pix, const unsigned long *col, short ncol, short w, short h, void *dev);
void scr_blit_dev(void *dev, short w, short h, const GRECT *at, const GRECT *part);
/* a picture with holes (its colour 0: what is under it shows), drawn the
   same ways: scr_holes, or made once with its mask (dev: twice
   scr_dev_size) and drawn from there */
void scr_holes(const unsigned char *pix, const unsigned long *col, short n, short w, short h, const GRECT *at,
	       const GRECT *part);
int scr_holes_dev(const unsigned char *pix, const unsigned long *col, short n, short w, short h, void *dev);
void scr_blit_holes(void *dev, short w, short h, const GRECT *at, const GRECT *part);
/* a toolbar button whole, made in the screen's own form at dev
   (scr_dev_size(w, h)): its ground in VDI colour bg, its frame's lines
   (each straight across or down, in a VDI colour, drawn in order), its
   picture (pw x ph, colour 0 a hole showing the ground) at ix, iy; put
   on the screen with scr_blit_dev, in one go */
typedef struct {
	short x0, y0, x1, y1, col;
} SCR_LINE;
int scr_button_dev(short w, short h, short bg, const SCR_LINE *ln, short nl, const unsigned char *pix,
		   const unsigned long *col, short n, short pw, short ph, short ix, short iy, void *dev);

/* the windows (win.c): each function works on cur */
extern ewin *wins;			/* all of them, the newest first */
extern int win_max;			/* how many there may be (main.c, by the memory) */
ewin *win_new(void);			/* a window's state, made cur (not opened yet); NULL no memory */
void win_free(ewin *w);			/* closed, its browser freed, gone (cur another, or NULL) */
void win_use(ewin *w);			/* cur = w */
ewin *win_of(short h);			/* EWeb's window of that handle, NULL none */
int bar_later(int changed, int acc);	/* front.c: the menu bar left for later */
int win_front(void);			/* cur = the one in front, if it is EWeb's: 1 if cur changed */
int win_count(void);
void win_next(void);			/* ^W: EWeb's next window topped, in turn (3.2) */
int  win_open(void);			/* cur's, in front; 0 the AES has no more */
void win_close(void);
void win_message(const short *msg);	/* WM_*: to the window it names */
void win_redraw(const GRECT *area);	/* NULL: all of it */
void win_redraw_page(void);
/* the windows' pages still to be drawn: win_due says whether any is, and
   win_draw_due draws the next slice of each (the main loop, between its
   events, and the idle loop while a page loads) */
int win_due(void);
void win_draw_due(void);
#ifndef EW_ST
/* the page kept off the screen made at rest (a machine with TT or Fast
   RAM): win_ahead 1 while the front window has bands to make, and
   win_draw_ahead makes a slice of them (the main loop, idle) */
int win_ahead(void);
void win_draw_ahead(void);
void win_pic_busy(int busy);	/* a page or its pictures loading (the main loop) */
void win_pic_drop(void);	/* its ST RAM given back (a page that doesn't fit: br_shed) */
#endif
/* (1, then 0) what is drawn meanwhile drawn whole, not in slices: a
   dialog's loop, which has no turns of the main loop's */
void win_sync(int on);
void win_preview(void);			/* the page loading's preview (br.pv_p): drawn from its top */
void win_preview_gone(void);		/* and gone, the load stopped: the page as it was */
void win_page_changed(void);		/* a new page: title, scroll, toolbar, everything drawn */
void win_page_drawn(int32_t y0, int32_t y1);	/* a picture came: that part of the page drawn */
void win_page_relaid(void);		/* laid out again for its pictures: the same place, drawn */
void win_page_relaid_at(int32_t y);	/* laid out again: at y on it, drawn */
void win_relaying(browser *b, const page *old);	/* br_relaying: what the window shows of old noted */
int win_whole(long *ms);	/* a page's due drawn to its end since the last ask: 1, its ms */
extern int win_whole_only;	/* every draw whole, however long (1; the speed build's DRAWPIECES=1: 0) */
void win_page_clamp(void);		/* laid out again where it is: the place kept within it */
void win_title(void);
/* the status bar's text; "" for what the page says: its refresh while
   that waits (the time left), or that it stopped refreshes at once,
   else its security. Each change is logged ("status ...") */
void win_status(const char *s);
void win_status_again(void);		/* what the page says, again if the bar says it (the time left) */
void win_hebrew_changed(void);		/* the Hebrew keyboard switched: each info line's badge again */
/* the status bar's ribbon: a load has come so far (0..1024) in a phase
   (BRPH_*: its colour); phase -1 clears it */
void win_progress(int phase, int at);
int win_progress_shown(void);		/* a window's is shown (each gone a moment after it filled) */
void win_toolbar(void);			/* the buttons again (loading started or ended) */
void win_colours(void);			/* the screen's colours changed: the toolbar's pictures made again */
void win_throb(int busy);		/* the throbber's next frame while busy (each 110 ms), else at rest */
int  win_throb_frames(void);		/* frames drawn since the last call, for the log */
int  win_mouse(short mx, short my, short button, short clicks, short kstate);	/* 1: ours */
void ui_press_idle(void);	/* a press held (common's press_track): main.c's work meanwhile */
void ui_press_msg(short *m);	/* and a message that comes meanwhile */
void win_tip_repaint(const GRECT *r);	/* under a tip gone */
int  win_tip(short mx, short my, char *out, int size);	/* a toolbar button's tip (D18; common's tooltip.c) */
void win_hover(short mx, short my);	/* a link's address on the info line, the pointing hand */
int  win_key(short kstate, short key);	/* 1: taken (the address field, scrolling) */
void win_scroll_to(int32_t y);
void win_scroll_by(int32_t dy);
/* on: the scrolls that follow only move the window's place; off: one
   scroll made from where it was to where they left it (keys already
   waiting, taken together) */
void win_scroll_batch(int on);
/* the last scroll's window whole (its rows and sliders drawn): 1 once,
   with the ms since its event and where the page is (the speed build's
   AESSCROLL lines) */
int  win_scroll_whole(long *ms, int32_t *top);
int32_t win_top(void);
int32_t win_page_w(void);		/* the page's width, for the layout */
void win_page_area(short *x, short *y, short *w, short *h);	/* where the page is on the screen */
int32_t win_page_h(void);
void win_address(const char *url);	/* the address field shows this */
void win_address_focus(int all);	/* ^L: the keyboard to the address, all of it chosen */
int  win_address_has_focus(void);
int  win_stop_hit(short mx, short my);	/* on Stop, while loading */
void win_clip(int what);		/* CLIP_COPY...: the address field, or the page's text */
void win_find(int how);			/* Edit > Find (0), Find next (1), Find previous (-1) */
int  win_mark(pg_range *r, uint32_t *rgb);	/* the selection, to mark (screen.c): 1, where and its colour */
int  win_pressed(void);		/* the link held down (1 + its index), for screen.c; 0 none */
void win_select_all(void);		/* Edit > Select all, on the page */

/* main.c */
enum {
	C_NONE, C_ABOUT,
	C_NEWWIN, C_CLOSE, C_NEXTWIN, C_OPENURL, C_OPENFILE, C_SAVE, C_RELOAD, C_STOP, C_QUIT,
	C_CUT, C_COPY, C_PASTE, C_SELALL,
	C_BACK, C_FORWARD, C_HOME, C_SEARCH, C_SNAPSHOT, C_LIVE, C_LARGER, C_SMALLER, C_ACTUAL, C_ENCODING,
	C_PICTURES, C_TRANSLATE,
	C_SETTINGS, C_FALCON, C_SCRIPTS, C_LOG, C_SETHOME, C_COOKIES, C_CACHE, C_HISTORY, C_FORGETHG,
	C_HELP, C_KEYS,
	C_BMADD, C_BMSHOW, C_FIND, C_FINDNEXT, C_FINDPREV, C_SOURCE, C_IMPORT, C_WIDE, C_PWIMPORT, C_PASSWORDS,
	C_BM			/* C_BM + i: the Bookmarks menu's ith bookmark (BM_MENU of them) */
};
void command(int cmd);
#ifndef EW_ST
/* a language install the Gateway runs after Settings > Translate >
   Languages... (common's langs.h): followed on the status line */
extern int translate_job_on;
#endif
int  falcon_mode_set(int on);		/* 0 (and an alert why) when it can't */

/* dialogs.c */
int  dlg_settings(void);		/* 1: changed (in opt) */
/* the quit's box (decided 29 Oct 2026): what EWeb is saving and how far it
   is (permille), opened by its first call; quit_box_close at the end */
void quit_box(const char *what, int permille);
void quit_box_close(void);
/* the bar alone, further on within a step (drawn only when it grows) */
void quit_bar(int permille);
/* the download's box (decided 9 Nov 2026): the file's name, total its size
   (-1 unknown); dl_box_step with what has come; dl_box_event 1 when its
   Cancel (or Esc, Undo, its closer) was used */
void dl_box(const char *name, long total);
int  dl_box_up(void);
void dl_box_step(long got);
int  dl_box_event(short which, const AEVENT *ev);
void dl_box_close(void);
/* a page's prompt(): its question (UTF-8), the answer in answer (UTF-8,
   the page's suggestion first); 1 OK, 0 Cancel */
int  dlg_prompt(const char *text, char *answer, int size);
/* Edit > Find: the words to find (UTF-8, the last ones first); 1 OK */
int  find_dialog(char *words, int size);
int  rename_dialog(char *name, int size, int folder);
void rename_asked(const char *url, int now);
/* saved passwords (pwui.c; not in the ST edition) */
void pw_submit(struct fctl *from, struct fctl *by);
void pw_loaded(int shown);
void pw_changed(void);
/* the page's menu (win.c's context_menu, n items): Fill saved login...
   added under a login form's field and done here, then xl_popup */
#ifdef EW_ST
#define pw_popup popup_m
#else
short pw_popup(short x, short y, const char **items, short n);
/* the same menu with Translate... at its end over a selection, the words
   translated (xlwords.c; the owner, 13 Dec 2026); -1 when it was that */
short xl_popup(short x, short y, const char **items, short n);
#endif
void pw_page_unlock(void);
void pw_session_end(void);
void passwords_import(void);
void win_ctl_filled(const struct fctl *c);
short win_ctl_list(const struct fctl *c, const char *const *items, short n);
void go(const char *typed);		/* an address typed, a file dropped */
void follow(int link);			/* a link clicked */
void follow_window(int link);		/* its page in a new window (Control-click, the link's menu) */
void save_link(int link);		/* its file saved (Alternate-click, the link's menu) */
struct fctl;
/* a form sent (form.h): by the button by, or from the field from with
   Return; (x, y) on a picture button */
void submit(struct fctl *from, struct fctl *by, int32_t x, int32_t y);
void details(dnode *det);		/* a details' summary clicked: opened or closed */
void menu_update(void);
void status(const char *s);
/* the page's scripts (src/js): a click at (x, y) on the page, before
   its default (1: done, a script said no or loaded a page; detail 2 the
   second press of a double click: its dblclick too); a mouse's event
   there ("mousedown" at a press, "mousemove", "mouseup": 1 if cancelled);
   the mouse over (x, y) (-1: off the page), for mouseover and the rest;
   an event at a form control ("input", "change") */
int  page_click(int32_t x, int32_t y, int detail);
int  page_mouse(const char *type, int32_t x, int32_t y, int detail);
int  page_draggable(int32_t x, int32_t y);	/* a press on a draggable="true" element (br_js_draggable) */
void page_hover(int32_t x, int32_t y);
/* a click at (x, y) (-1: off the page) as the page's hover (br_hover_click):
   1 if it was laid out again for it */
int  page_hover_click(int32_t x, int32_t y);
int  page_press(int32_t x, int32_t y);
void win_ctl_check(void);		/* after a script: the control with the keyboard may be gone */
void ctl_event(struct fctl *c, const char *type);
/* a key typed into c told to the page's scripts: 1 if one cancelled it */
int ctl_keyev(struct fctl *c, const char *type, const char *key, long keycode, long charcode);
int  settings_save(void);

/* about.c */
void dlg_about(void);
void keys_dialog(void);
void icon_window(const GRECT *area);	/* the iconified window (area NULL: all) */

#include "alert.h"
#include "popup.h"

#define KEY_SCAN(k)  (((unsigned short) (k)) >> 8)
#define KEY_ASCII(k) ((unsigned char) ((k) & 0xff))
#endif

#endif
