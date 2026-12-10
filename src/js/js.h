/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * js.h - a little JavaScript (the design's part 2): QuickJS running a
 * page's scripts on a lean DOM made of EWeb's own document nodes
 * (doc.h), with a hard budget. Each document whose scripts run has its
 * own runtime, kept with it (doc.js) and let go by doc_free, so a page
 * kept for Back keeps its scripts' state.
 *
 * The scripts run once the page is parsed, in document order (as if
 * each were deferred); then DOMContentLoaded and load. What they ask of
 * the browser (files, cookies, a new address, an alert) goes through
 * js_host. After a script, an event or a timer, js_changed says whether
 * the document must be styled and laid out again.
 *
 * Only EWEB.PRG has it, and only with an FPU: QuickJS is built for the
 * 68881 (DESIGN.md). The ST edition and the hosts without it get
 * js_none.c's stubs.
 */
#ifndef EW_JS_H
#define EW_JS_H

#include "doc.h"

typedef struct js_host {
	/* a file a script asks for (a <script src>, fetch, XMLHttpRequest):
	   1 and *data (malloc'd, the caller frees it), *len, *status and
	   mime; 0 if it couldn't be had. site: the page asking (its address);
	   method "GET" or "POST" (body, its ctype). */
	int (*fetch)(void *ud, const char *site, const char *url, const char *method, const char *body, long blen,
		     const char *ctype, char **data, long *len, int *status, char *mime, int msize);
	/* href made absolute against base ("" when it can't be), its query
	   in the page's encoding (HTML's "encoding-parsing a URL"), or in
	   UTF-8 when utf8 (fetch(), whose Request parses it so) */
	void (*resolve)(void *ud, const char *base, const char *href, char *out, int size, int utf8);
	/* document.cookie: the cookies a script may see for url (no
	   HttpOnly ones), and one it sets */
	void (*cookie_get)(void *ud, const char *url, char *out, int size);
	void (*cookie_set)(void *ud, const char *url, const char *line);
	/* alert, confirm and prompt (out: the answer, NULL for alert and
	   confirm): 1 OK, 0 Cancel */
	int (*ask)(void *ud, int kind, const char *text, char *out, int size);
	/* a line for the log (a script's error, the budget); NULL: none */
	void (*log)(void *ud, const char *line);
	/* what console.log writes (NULL: nowhere; EWEB.PRG's log never has
	   it: a page may log what was typed, 7.3) */
	void (*console)(void *ud, const char *line);
	/* a <script src>'s file (as fetch), asked of the Gateway compiled for
	   QuickJS's bytecode tag when it goes through the Gateway: its compiled
	   code then, mime JS_CODE_MIME (only as the Gateway sends it: src/browse
	   gives no other answer that type); NULL: fetch */
	int (*fetch_script)(void *ud, const char *site, const char *url, const char *tag, char **data, long *len,
			    int *status, char *mime, int msize);
	/* a script's compiled code kept (the disk cache) under key, and
	   read back: 1 and *data (malloc'd), *len; 0 none. NULL: not kept */
	int (*code_get)(void *ud, const char *key, char **data, long *len);
	void (*code_put)(void *ud, const char *key, const char *data, long len);
	/* the page d styled and laid out again now, for a script that reads
	   where its boxes are after changing them (offsetHeight,
	   getBoundingClientRect: a date picker placed under its field);
	   js_set_page is given the new page. 1 done; NULL or 0: not here */
	int (*relayout)(void *ud, doc *d);
	void *ud;
} js_host;

enum { JS_ALERT, JS_CONFIRM, JS_PROMPT };

/* a script compiled by the Gateway (webgate's aerajsc): the only answer whose
   bytecode is run */
#define JS_CODE_MIME "application/x-eweb-qjs"

/* the budget (the design: a few seconds a page; Erez, 26 Oct 2026: the
   scripts of a page of jQuery and its friends, kept compiled) */
#ifndef JS_MAX_SOURCE
#define JS_MAX_SOURCE	(1024L * 1024)	/* bytes of script (or of its code) a page may bring */
#endif
#define JS_KEEP_MIN	4096		/* a script this long is kept compiled (js_host.code_put) */
#define JS_PAGE_MS	30000		/* its scripts, DOMContentLoaded and load (not compiling them:
					   jQuery UI's own start is 6 s of the DFB1's; 30 s the owner's,
					   6 Dec 2026: a phpBB forum's were 24 s of it) */
#define JS_EVENT_MS	2000		/* each event, timer or promise job after */
#define JS_MAX_MEMORY	(8L << 20)	/* the runtime's heap, at least */
/* the runtime's heap: JS_MAX_MEMORY, or more where there is the memory
   (a quarter of what EWeb takes of the TT RAM: ui/main.c's mem_limits;
   a page's scripts' time is the clock's, so a faster CPU does more in it
   already; DESIGN.md, Scripts on the 68060 and the FireBee) */
extern long js_max_memory;

/* what js_page came to */
enum {
	JS_NONE,	/* the page has no scripts: nothing was made */
	JS_DONE,	/* they ran (some may have failed: the log says) */
	JS_TOO_MUCH,	/* over the budget: show the page without scripts */
	JS_NO_MEMORY
};

/* is there JavaScript in this build (0: js_none.c) */
extern const int js_built;
/* can scripts run now: in EWEB.PRG, EWEBJS.OVL is loaded the first time
   this is asked (atari/js_ovl.c); if not, js_problem says why */
int js_available(void);
const char *js_problem(void);

/* the page's scripts run: url is its address, base what its links are
   resolved against. The document's js is set (JS_DONE). */
int js_page(doc *d, const char *url, const char *base, const js_host *h);
/* the document changed (since the last call): 1 style and lay it out
   again (doc_refresh first); 2 already laid out as it is (js_host's
   relayout, for a script that read its boxes), to be shown */
int js_changed(doc *d);
/* where a script sent the browser (location, form.submit's address),
   or NULL; its method and body for a form sent with POST (NULL: GET) */
const char *js_navigation(doc *d, const char **post, long *len, const char **ctype);
/* when that is a link a script clicked (a.click()) that has a download
   attribute: its value ("" for no name), else NULL */
const char *js_navigation_download(doc *d);
/* when it is window.open's (from a click or key of the user's): the
   window's name ("" a new one), and what the script wrote into it with
   document.write (NULL none: the window shows the address); else NULL */
const char *js_navigation_window(doc *d, const char **html, long *len);
void js_navigation_done(doc *d);
/* ms until the next timer is due (0: now), -1 for none */
long js_due(doc *d);
/* the timers that are due, and the promise jobs waiting, run */
void js_run_timers(doc *d);
/* an event at n ("click", "input", "change", "submit", "focus",
   "blur"), from the user: 1 if a listener cancelled its default action */
int js_event(doc *d, dnode *n, const char *type);
/* a key typed at n: "keydown", "keypress" or "keyup", with its key
   ("a", "Enter", "Backspace"), keyCode and charCode (which: the one of
   them that type has); 1 if a listener cancelled its default action */
int js_key(doc *d, dnode *n, const char *type, const char *key, long keycode, long charcode);
/* the mouse at n: "mousedown", "mouseup", "click", "dblclick", "mousemove"
   (detail 1 while its button is held: a drag), "mouseover", "mouseout",
   "mouseenter", "mouseleave" (related: where it came from or went to),
   at x, y on the page, button 0 the left, 2 the right, detail the
   clicks' count; 1 if a listener cancelled its default action */
int js_mouse(doc *d, dnode *n, const char *type, long x, long y, int button, int detail, dnode *related);
/* whether the page's scripts listen for the mouse moving over it */
int js_moves(doc *d);
/* a javascript: address followed: its code run */
void js_run(doc *d, const char *code);
/* a details element opened or closed by the user (a click on its
   summary): its toggle event queued, fired with the timers (js_due 0) */
void js_toggled(doc *d, dnode *n);
/* where elements are, for getBoundingClientRect and the like: the
   front end's page (layout.h) as it is now, or NULL */
struct page;
void js_set_page(doc *d, const struct page *p);
/* the time the page's scripts took (ms) and their bytes, for the log */
void js_stats(doc *d, unsigned long *ms, long *bytes);

#endif
