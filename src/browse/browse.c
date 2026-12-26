/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * browse.c - EWeb's browsing (browse.h): an address to a page laid out,
 * through the network (src/net), the document (src/doc), the CSS engine
 * (src/css) and the layout (src/layout).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "browse.h"
#include "bookmark.h"
#include "codepad.h"
#include "bmicon.h"
#include "bmgrid.h"
#ifndef EW_ST
#include "pwpage.h"
#endif
#include "history.h"
#include "visited.h"
#include "form.h"
#include "html.h"
#include "img.h"
#include "svg.h"
#include "js.h"
#include "font.h"
#include "pic.h"
#include "http.h"
#include "inflate.h"
#include "conn.h"
#include "cookie.h"
#include "dcache.h"
#include "tls.h"
#include "plat.h"
#include "util.h"
#include "tw.h"
#include "share.h"
#include "press.h"
#include "bandcamp.h"

#ifndef EWEB_VERSION
#define EWEB_VERSION ""
#endif

long br_cache_max = 4L << 20;

/* NAV_REPLACE: a new page in place of the one shown in the history (a
   refresh: the HTML Standard's historyHandling "replace"); NAV_REFRESH:
   the page shown again for its refresh, fetched anew as Reload does but
   its stylesheets as any page's (Chrome's "reload": the page validated,
   not what it uses) */
enum { NAV_NEW, NAV_HISTORY, NAV_RELOAD, NAV_REPLACE, NAV_REFRESH };

/* the load's phase, for the front end's ribbon */
static void phase(browser *b, int ph)
{
	if (b->phase != NULL)
		b->phase(b->ud, ph);
}

static void say(browser *b, const char *fmt, const char *arg)
{
	char buf[200];
	if (b->say == NULL)
		return;
	snprintf(buf, sizeof buf, fmt, arg);
	b->say(b->ud, buf);
}

/* ---------------------------------------------------------------- the cache */
/* pages and stylesheets as they came, newest first, for Back and Forward
   and for the next page of a site (its stylesheets again) */

typedef struct centry centry;
struct centry {
	centry *next;
	char *key;		/* the address asked for */
	char *url;		/* where it came from, after redirects */
	char *data;
	long len;
	char mime[64], charset[40], security[96];
};

static centry *cache;
static long cache_used;

static void centry_free(centry *e)
{
	free(e->key);
	free(e->url);
	free(e->data);
	free(e);
}

void br_cache_clear(void)
{
	while (cache != NULL) {
		centry *e = cache;
		cache = e->next;
		centry_free(e);
	}
	cache_used = 0;
}

static centry *cache_get(const char *key)
{
	centry *e, *prev = NULL;
	for (e = cache; e != NULL; prev = e, e = e->next)
		if (strcmp(e->key, key) == 0) {
			if (prev != NULL) {	/* to the front: used last */
				prev->next = e->next;
				e->next = cache;
				cache = e;
			}
			return e;
		}
	return NULL;
}

static void cache_put(const char *key, const char *url, const char *data, long len, const char *mime,
		      const char *charset, const char *security)
{
	centry *e, **pp;
	long size = len + (long) strlen(key) + (long) strlen(url) + (long) sizeof *e;
	if (size > br_cache_max / 4)
		return;
	for (pp = &cache; *pp != NULL; pp = &(*pp)->next)
		if (strcmp((*pp)->key, key) == 0) {
			e = *pp;
			*pp = e->next;
			cache_used -= e->len + (long) strlen(e->key) + (long) strlen(e->url) + (long) sizeof *e;
			centry_free(e);
			break;
		}
	e = calloc(1, sizeof *e);
	if (e == NULL)
		return;
	e->key = str_ndup(key, (long) strlen(key));
	e->url = str_ndup(url, (long) strlen(url));
	e->data = malloc(len + 1);
	if (e->key == NULL || e->url == NULL || e->data == NULL) {
		centry_free(e);
		return;
	}
	memcpy(e->data, data, len);
	e->data[len] = 0;
	e->len = len;
	str_copy(e->mime, mime, sizeof e->mime);
	str_copy(e->charset, charset, sizeof e->charset);
	str_copy(e->security, security, sizeof e->security);
	e->next = cache;
	cache = e;
	cache_used += size;
	/* the oldest go */
	while (cache_used > br_cache_max) {
		centry *last = cache, *before = NULL;
		while (last->next != NULL) {
			before = last;
			last = last->next;
		}
		if (before == NULL)
			break;
		before->next = NULL;
		cache_used -= last->len + (long) strlen(last->key) + (long) strlen(last->url) + (long) sizeof *last;
		centry_free(last);
	}
}

/* ---------------------------------------------------------------- addresses */

static int is_alpha(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int has_scheme(const char *s, const char *scheme)
{
	size_t n = strlen(scheme);
	size_t i;
	for (i = 0; i < n; i++)
		if ((s[i] | 0x20) != scheme[i])
			return 0;
	return s[n] == ':';
}

/* a scheme before ':' (letters, digits, + - .), not a drive letter */
static int scheme_len(const char *s)
{
	CODE_PAD((uintptr_t) s == 1, CP_BROWSE_SCHEME_LEN);
	int i = 0;
	if (!is_alpha(s[0]))
		return 0;
	while (is_alpha(s[i]) || (s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '-' || s[i] == '.')
		i++;
	return s[i] == ':' && i > 1 ? i : 0;
}

/* file:///C:/DIR/PAGE.HTM -> C:\DIR\PAGE.HTM (on the Atari), percent
   escapes undone */
static void file_path(const char *url, char *out, int size)
{
	const char *p = url + 5;
	int o = 0;
	if (p[0] == '/' && p[1] == '/')
		p += 2;
	if (p[0] == '/' && is_alpha(p[1]) && (p[2] == ':' || p[2] == '|'))
		p++;		/* /C:/... */
	for (; *p && *p != '#' && *p != '?' && o < size - 1; p++) {
		char c = *p;
		if (c == '%' && p[1] && p[2]) {
			char h[3] = { p[1], p[2], 0 };
			c = (char) strtol(h, NULL, 16);
			p += 2;
		} else if (c == '|' && o == 1) {
			c = ':';
		}
#ifdef EW_TOS
		if (c == '/')
			c = '\\';
#endif
		out[o++] = c;
	}
	out[o] = 0;
}

/* a link on a file: page, made absolute (the URL parser takes http and
   https only) */
static void file_resolve(const char *base, const char *href, char *out, int size)
{
	char *q, *s;
	if (scheme_len(href) > 0) {
		str_copy(out, href, size);
		return;
	}
	if (href[0] == '#') {
		str_copy(out, base, size);
		q = strchr(out, '#');
		if (q != NULL)
			*q = 0;
		if ((long) strlen(out) + (long) strlen(href) < size)
			strcat(out, href);
		return;
	}
	if (href[0] == '/' && href[1] == '/') {
		snprintf(out, size, "file:%s", href);
		return;
	}
	str_copy(out, base, size);
	q = strpbrk(out + 5, "?#");
	if (q != NULL)
		*q = 0;
	if (href[0] == '/') {
		/* from the root: file:///C:/ keeps its drive */
		char *r = out + 7;
		if (r[0] == '/' && is_alpha(r[1]) && r[2] == ':')
			r[3] = 0;
		else
			*r = 0;
	} else {
		q = strrchr(out, '/');
		if (q != NULL)
			q[1] = 0;
	}
	if ((long) strlen(out) + (long) strlen(href) >= size)
		return;
	strcat(out, href);
	/* "x/../" and "./" worked out */
	s = out + 8;
	while ((q = strstr(s, "/./")) != NULL)
		memmove(q, q + 2, strlen(q + 2) + 1);
	while ((q = strstr(s, "/../")) != NULL) {
		char *p = q;
		while (p > s && p[-1] != '/')
			p--;
		if (p <= s) {
			memmove(q, q + 3, strlen(q + 3) + 1);
			continue;
		}
		memmove(p, q + 4, strlen(q + 4) + 1);
	}
}

/* href resolved against base (a page's address, or its <base>), its
   query in enc, the page's encoding (the HTML Standard's "encoding-parsing
   a URL", 2.4.2: NULL UTF-8, as a stylesheet's url()s are) */
static int resolve_enc(const char *base, const char *href, char *out, int size, const URL_ENC *enc)
{
	URL *u, *bu;
	CODE_PAD(size < -30000, CP_BROWSE_RESOLVE_ENC);
	int ok = 0;
	while (*href == ' ' || *href == '\t' || *href == '\n' || *href == '\r')
		href++;
	if (has_scheme(base, "file") || (scheme_len(href) > 0 && has_scheme(href, "file"))) {
		file_resolve(base, href, out, size);
		return 1;
	}
	if (scheme_len(href) > 0 && !has_scheme(href, "http") && !has_scheme(href, "https")) {
		str_copy(out, href, size);
		return 1;
	}
	u = malloc(sizeof *u);
	bu = malloc(sizeof *bu);
	if (u != NULL && bu != NULL) {
		if (url_parse(bu, base, NULL))
			ok = url_parse_enc(u, href, bu, enc);
		else
			ok = url_parse_enc(u, href, NULL, enc);
		if (ok)
			str_copy(out, u->href, size);
	}
	free(u);
	free(bu);
	return ok;
}

static int resolve(const char *base, const char *href, char *out, int size)
{
	return resolve_enc(base, href, out, size, NULL);
}

/* the encoding a document's addresses put their query in: its own, NULL
   for UTF-8 (and UTF-16, whose output encoding that is). One table is
   kept (from the first page in one: none for UTF-8 alone), made again
   when a page in another comes. */
static const URL_ENC *doc_enc(const doc *d)
{
	static char name[sizeof ((doc *) 0)->charset];
	static URL_ENC *tab;
	static int have;
	if (d == NULL || d->charset[0] == 0 || strcmp(d->charset, "UTF-8") == 0)
		return NULL;
	if (strcmp(name, d->charset) != 0) {
		if (tab == NULL && (tab = malloc(sizeof *tab)) == NULL)
			return NULL;
		str_copy(name, d->charset, sizeof name);
		have = html_enc_table(name, tab->hi);
	}
	return have ? tab : NULL;
}

/* the page's address without its fragment, and the fragment ("" none) */
static const char *fragment(const char *url)
{
	const char *h = strchr(url, '#');
	return h ? h + 1 : "";
}

static int same_but_fragment(const char *a, const char *b)
{
	size_t na = strcspn(a, "#"), nb = strcspn(b, "#");
	return na == nb && memcmp(a, b, na) == 0;
}

/* the search engine's address for these words */
static void search_url(const browser *b, const char *words, char *out, int size)
{
	char q[1024];
	const char *pc = strstr(b->search, "%s");
	int o = 0, i;
	for (i = 0; words[i] && o < (int) sizeof q - 4; i++) {
		unsigned char c = (unsigned char) words[i];
		if (c == ' ') {
			q[o++] = '+';
		} else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
			   c == '-' || c == '_' || c == '.' || c == '~') {
			q[o++] = (char) c;
		} else {
			sprintf(q + o, "%%%02X", c);
			o += 3;
		}
	}
	q[o] = 0;
	if (pc != NULL)
		snprintf(out, size, "%.*s%s%s", (int) (pc - b->search), b->search, q, pc + 2);
	else
		snprintf(out, size, "%s%s", b->search, q);
}

/* what was typed, as an address */
static void typed_url(const browser *b, const char *t, char *out, int size)
{
	char buf[1024];
	size_t n;
	int i;
	while (*t == ' ')
		t++;
	str_copy(buf, t, sizeof buf);
	n = strlen(buf);
	while (n > 0 && buf[n - 1] == ' ')
		buf[--n] = 0;
	/* a file: C:\DIR\PAGE.HTM, or /home/... on this computer */
	if (is_alpha(buf[0]) && buf[1] == ':' && (buf[2] == '\\' || buf[2] == '/' || buf[2] == 0)) {
		int o = snprintf(out, size, "file:///");
		for (i = 0; buf[i] && o < size - 1; i++)
			out[o++] = buf[i] == '\\' ? '/' : buf[i];
		out[o] = 0;
		return;
	}
	if (buf[0] == '/') {
		snprintf(out, size, "file://%s", buf);
		return;
	}
	if (strstr(buf, "://") != NULL || has_scheme(buf, "about") || has_scheme(buf, "mailto") ||
	    has_scheme(buf, "file") || has_scheme(buf, "javascript") || has_scheme(buf, "data")) {
		str_copy(out, buf, size);
		return;
	}
	/* words: a search, where there is a search engine */
	if (b->search != NULL && b->search[0] &&
	    (strchr(buf, ' ') != NULL || (strchr(buf, '.') == NULL && strncmp(buf, "localhost", 9) != 0 &&
					   strchr(buf, ':') == NULL))) {
		search_url(b, buf, out, size);
		return;
	}
	snprintf(out, size, "http://%s", buf);
}

/* ---------------------------------------------------------------- EWeb's own pages */

static void esc(SBUF *s, const char *t)
{
	for (; *t; t++) {
		switch (*t) {
		case '&': sb_adds(s, "&amp;"); break;
		case '<': sb_adds(s, "&lt;"); break;
		case '>': sb_adds(s, "&gt;"); break;
		case '"': sb_adds(s, "&quot;"); break;
		default: sb_addc(s, *t);
		}
	}
}

static const char own_style[] =
	"<style>body{font-family:\"DejaVu Sans\",sans-serif;margin:24px 32px;color:#222;background:#fff}"
	"h1{font-size:22px;margin:0 0 12px}p{margin:8px 0}.addr{color:#555}"
	"ul{margin:8px 0}li{margin:3px 0}.small{font-size:13px;color:#555}</style>";

static void host_of(const char *url, char *out, int size);

/* about:bookmarks: each with its address's host and a Remove link (the ST
   edition's; EWEB.PRG's when EWEBBM.OVL can't be loaded) */
static void bookmarks_page(SBUF *s)
{
	int i;
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>Bookmarks</title>");
	sb_adds(s, own_style);
	sb_adds(s, "<style>.rm{font-size:13px;color:#a00}</style></head><body><h1>Bookmarks</h1>");
	if (bm_n == 0)
		sb_adds(s, "<p>None yet: Bookmarks &gt; Add bookmark (^D) keeps the page shown here, and in "
			   "the Bookmarks menu.</p>");
	else
		sb_adds(s, "<ul>");
	for (i = 0; i < bm_n; i++) {
		char host[128], mark[96];
		host_of(bm_list[i].url, host, sizeof host);
		sb_adds(s, "<li><a href=\"");
		esc(s, bm_list[i].url);
		sb_adds(s, "\">");
		esc(s, bm_list[i].title[0] ? bm_list[i].title : bm_list[i].url);
		sb_adds(s, "</a> <span class=small>");
		esc(s, host);
		snprintf(mark, sizeof mark, "</span> <a class=rm href=\"about:bookmarks?remove=%d-%08lx\">", i, bm_mark(i));
		sb_adds(s, mark);
		sb_adds(s, "Remove</a></li>");
	}
	if (bm_n > 0)
		sb_adds(s, "</ul>");
	sb_adds(s, "<p class=small>They are kept in BOOKMARK.HTM, next to EWEB.PRG: a file other browsers "
		   "import and export.</p></body></html>");
}

/* about:history: the pages shown, newest first, under the day each was
   last shown (the clock's), HG_PAGE a page (about:history?page=N), so
   that a long history fits a small machine */
#define HG_PAGE 100

static void hg_day(long long t, int *y, int *m, int *d)
{
	CODE_PAD(t == 1, CP_BROWSE_HG_DAY);
	/* the days since 1970 as a date (H. Hinnant's civil_from_days) */
	long long z = (t >= 0 ? t : t - 86399) / 86400 + 719468;
	long long era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned long doe = (unsigned long) (z - (long long) era * 146097);
	unsigned long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	unsigned long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
	*d = (int) (doy - (153 * mp + 2) / 5 + 1);
	*m = (int) (mp < 10 ? mp + 3 : mp - 9);
	*y = (int) ((long long) yoe + era * 400 + (*m <= 2));
}

static const char *const mon[] = { "January", "February", "March", "April", "May", "June", "July",
				   "August", "September", "October", "November", "December" };

static void history_page(SBUF *s, int pg)
{
	long long off = tls_tz_minutes * 60LL, today = (ck_now() + off) / 86400, day = -1;
	int n = hg_count(), pages = (n + HG_PAGE - 1) / HG_PAGE, i, k;
	char line[160];
	if (pg >= pages)
		pg = pages - 1;
	if (pg < 0)
		pg = 0;
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>History</title>");
	sb_adds(s, own_style);
	sb_adds(s, "<style>h2{font-size:16px;margin:16px 0 4px}.t{font-size:13px;color:#555}"
		   "ul{list-style:none;padding-left:8px}</style></head><body><h1>History</h1>");
	if (n == 0)
		sb_adds(s, "<p>None yet: the pages you open are listed here, newest first.</p>");
	/* newest first: the list is oldest first */
	for (k = pg * HG_PAGE; k < n && k < (pg + 1) * HG_PAGE; k++) {
		const HG *e = hg_get(n - 1 - k);
		long long t = e->when + off;
		char host[128];
		if (t / 86400 != day) {
			int y, m, d;
			if (day != -1)
				sb_adds(s, "</ul>");
			day = t / 86400;
			hg_day(t, &y, &m, &d);
			if (day == today)
				snprintf(line, sizeof line, "<h2>Today</h2>");
			else if (day == today - 1)
				snprintf(line, sizeof line, "<h2>Yesterday</h2>");
			else
				snprintf(line, sizeof line, "<h2>%d %s %d</h2>", d, mon[m - 1], y);
			sb_adds(s, line);
			sb_adds(s, "<ul>");
		}
		i = (int) (t % 86400 >= 0 ? t % 86400 : t % 86400 + 86400);
		snprintf(line, sizeof line, "<li><span class=t>%02d:%02d</span> <a href=\"", i / 3600, i / 60 % 60);
		sb_adds(s, line);
		esc(s, e->url);
		sb_adds(s, "\">");
		esc(s, e->title[0] ? e->title : e->url);
		host_of(e->url, host, sizeof host);
		sb_adds(s, "</a> <span class=small>");
		esc(s, host);
		sb_adds(s, "</span></li>");
	}
	if (day != -1)
		sb_adds(s, "</ul>");
	if (pages > 1) {
		sb_adds(s, "<p>");
		if (pg > 0) {
			snprintf(line, sizeof line, "<a href=\"about:history?page=%d\">Newer</a> ", pg - 1);
			sb_adds(s, line);
		}
		snprintf(line, sizeof line, "<span class=small>Page %d of %d</span>", pg + 1, pages);
		sb_adds(s, line);
		if (pg + 1 < pages) {
			snprintf(line, sizeof line, " <a href=\"about:history?page=%d\">Older</a>", pg + 1);
			sb_adds(s, line);
		}
		sb_adds(s, "</p>");
	}
	sb_adds(s, "<p class=small>They are kept in HISTORY.TXT, next to EWEB.PRG, the newest 1000; "
		   "Options &gt; Forget history forgets them.</p></body></html>");
}

/* ---------------------------------------------------------------- the home page */

#include "home.h"		/* (build/gen, tools/mkhome.py from home.html) */

/* the tip of the day */
static const char *const tips[] = {
	"<b>^F</b> finds words on the page, and <b>^G</b> the next of them.",
	"<b>Esc</b> stops a page that is loading, even while it is being laid out.",
	"Drag across text to choose it, and <b>^C</b> copies it. A double click chooses a word.",
	"Words typed in the address are searched for.",
	"<b>^D</b> adds the page shown to the bookmarks, and <b>^B</b> shows them.",
	"<b>Undo</b> goes back a page, and <b>Shift-Undo</b> forward again.",
	"<b>Alternate</b>-click a link to save its file on the disk.",
	"<b>^+</b> and <b>^-</b> make the text larger and smaller, and <b>^0</b> puts it back.",
	"<b>^Y</b> shows the pages you have opened, newest first.",
	"<b>^S</b> saves the page shown, to read later without the network.",
	"<b>Help</b> opens EWeb's guide.",
};

/* the greeting and the date by the clock (none when it isn't set) */
static void home_hello(SBUF *s, long long t)
{
	static const char *const day[] = { "Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday",
					   "Wednesday" };	/* (1 January 1970 was a Thursday) */
	char line[160];
	int y, m, d, h = (int) ((t % 86400 + 86400) % 86400 / 3600);
	hg_day(t, &y, &m, &d);
	if (y < 2020)
		return;
	snprintf(line, sizeof line, "<p class=hello>%s <span>%s %d %s %d</span></p>",
		 h < 5 ? "Hello." : h < 12 ? "Good morning." : h < 18 ? "Good afternoon." : "Good evening.",
		 day[((t >= 0 ? t : t - 86399) / 86400 % 7 + 7) % 7], d, mon[m - 1], y);
	sb_adds(s, line);
}

/* a page in a row of them: its title (else its host), cut at 32
   characters; d: a dot before it */
static void home_link(SBUF *s, const char *url, const char *title, int d)
{
	char host[128], cut[160];
	const char *t;
	int n = 0, i = 0;
	host_of(url, host, sizeof host);
	t = title[0] ? title : host[0] ? host : url;
	/* (UTF-8: a character is its first byte and those that follow) */
	while (t[i] && i < (int) sizeof cut - 4 && !(n == 32 && (t[i] & 0xC0) != 0x80)) {
		if ((t[i] & 0xC0) != 0x80)
			n++;
		cut[i] = t[i];
		i++;
	}
	cut[i] = 0;
	if (t[i])
		strcat(cut, "\xE2\x80\xA6");		/* ... */
	sb_adds(s, d ? "<span class=d> &middot; </span><a href=\"" : "<a href=\"");
	esc(s, url);
	sb_adds(s, "\">");
	esc(s, cut);
	sb_adds(s, "</a>");
}

/* the pages opened last and the first bookmarks, where there are some */
static void home_yours(SBUF *s)
{
	int n = hg_count(), i;
	if (n > 0) {
		sb_adds(s, "<div class=row><div class=lab>// Lately</div><div class=links>");
		for (i = 0; i < n && i < 5; i++) {
			const HG *e = hg_get(n - 1 - i);
			home_link(s, e->url, e->title, i > 0);
		}
		sb_adds(s, "</div></div>");
	}
	if (bm_n > 0) {
		sb_adds(s, "<div class=row><div class=lab>// Bookmarks</div><div class=links>");
		for (i = 0; i < bm_n && i < 6; i++)
			home_link(s, bm_list[i].url, bm_list[i].title, i > 0);
		if (bm_n > 6)
			sb_adds(s, "<span class=d> &middot; </span><a href=\"about:bookmarks\">All of them</a>");
		sb_adds(s, "</div></div>");
	}
}

/* EWeb's home page: home.html, with what EWeb knows put in */
void (*br_shed)(void);
void (*br_relaying)(browser *b, const page *old);
void (*br_mark)(const char *what);	/* the speed build's names for a page's steps (main.c's gap_tag) */
#define MARK(what) (br_mark != NULL ? br_mark(what) : (void) 0)

static void home_page(const browser *b, SBUF *s)
{
	MARK("home page made");
	long long t = ck_now() + tls_tz_minutes * 60LL;
	size_t i;
	for (i = 0; i < sizeof home_parts / sizeof home_parts[0]; i++) {
		sb_adds(s, home_parts[i].text);
		switch (home_parts[i].then) {
		case HOME_VERSION:
			sb_adds(s, EWEB_VERSION);
			break;
		case HOME_HELLO:
			home_hello(s, t);
			break;
		case HOME_SEARCH:
			/* (about:search: the words to the search engine, load_post) */
			if (b->search != NULL && b->search[0])
				sb_adds(s, "<form action=\"about:search\"><input type=text name=q size=32>"
					   "<input type=submit value=Search></form>");
			break;
		case HOME_YOURS:
			home_yours(s);
			break;
		case HOME_TIP:
			sb_adds(s, "<p class=tip>Tip: ");
			sb_adds(s, tips[(t >= 0 ? t / 86400 : 0) % (long long) (sizeof tips / sizeof tips[0])]);
			sb_adds(s, "</p>");
			break;
		}
	}
}

static void error_page(SBUF *s, const char *url, const char *what, const char *why, const char *todo)
{
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>");
	esc(s, what);
	sb_adds(s, "</title>");
	sb_adds(s, own_style);
	sb_adds(s, "</head><body><h1>");
	esc(s, what);
	sb_adds(s, "</h1><p class=addr>");
	esc(s, url);
	sb_adds(s, "</p><p>");
	esc(s, why);
	sb_adds(s, "</p>");
	if (todo != NULL && *todo) {
		sb_adds(s, "<p>");
		esc(s, todo);
		sb_adds(s, "</p>");
	}
	sb_adds(s, "</body></html>");
}

/* ---------------------------------------------------------------- fetching */

typedef struct {
	char *data;		/* malloc'ed, NUL-terminated */
	long len;
	char url[4096];		/* where it came from */
	char mime[64], charset[40], security[96];
	int status;		/* 0: a file or the cache */
	char err[200];		/* when nothing came */
	int nomem;		/* and that for want of memory */
	int stale;		/* from the cache, out of date: the server couldn't be reached */
	char refresh[2048];	/* a page's Refresh header, "" none */
	int challenge;		/* Cloudflare's check, as its cf-mitigated header says */
	int check;		/* and the Gateway's browser met it too (X-Gateway-Check): 1 it
				   didn't get through in time, 2 it wants a click */
	/* a page's Content-Disposition (RFC 6266): the caches would lose
	   what it says (so it isn't kept: they keep no headers), it says
	   attachment (to save, not to show), and the file name it gives
	   (UTF-8, "" none) */
	int disposed, attach;
	char name[256];
	int packed;		/* data as it came, gzip (1) or zlib's deflate (2): asked
				   for with fetch_packed (a big sheet, unpacked as it is read) */
	/* through the Gateway with Translate on (fetch_xl): 1 webgate
	   translated it (X-Translate-From), 2 it was already in the
	   language (X-Translate-Same), 3 refused (X-Translate-Refused:
	   tr_why), 0 none of these; tr_part X-Translate-Partial ("64K") */
	int tr;
	char tr_why[160], tr_part[16];
	int gwxl;		/* the answer says webgate translates (X-Gateway-Translate: 1) */
	char press[24];		/* a snapshot's X-Gateway-Press-Page: its presses' page (br_press), "" none */
	int to_save;		/* a file to save, cut off at its headers (page_stream):
				   url where it came from, mime its type, name its
				   Content-Disposition's, save_len its Content-Length
				   (-1 none), for br_save_url */
	long save_len;
} FETCH;

/* a page drawn while it loads (its preview, below): the page's body as it
   comes and its answer (set while fetch asks for a page); its sheets only
   from the caches, and how many weren't there */
static SBUF *pv_body;
static HTTPRESP *pv_rs;
static unsigned long pv_t0;
static int pv_offline, pv_missing, pv_building;
#define PV_AFTER 1000		/* ms into a page's request before its preview */
#define PV_BYTES 6144		/* of its text come, at least */
#define PV_TAKE 24576		/* the most of it a preview is made from */
#define PV_BIG 49152		/* a page this long: a preview before it is styled and laid out */
static int pv_room(long len);
static void preview_drop(browser *b);

#ifndef EW_ST
static void js_host_of(browser *b, js_host *h);
/* the document whose scripts run as it is built (b->d is the page
   before it then), NULL: the page shown's */
static const doc *js_doc;
#endif
static int js_after(browser *b, int *load_r);
/* what a script wrote into a window it opened (window.open), for that
   window's about:blank */
static char *opened_html;
static long opened_len;
/* and the address of the page that opened it: the written page's site
   (its scripts run where the opener's do) and the base of its links, as
   browsers give an about:blank its opener's origin and base */
static char opened_from[1024];
static const char *build_opener;	/* set for the build of that page */
static int load_post(browser *b, const char *url, int mode, const FSUBMIT *post);
static int load(browser *b, const char *url, int mode);

static int hexval(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void host_of(const char *url, char *out, int size)
{
	const char *h = strstr(url, "://");
	size_t n;
	h = h ? h + 3 : url;
	n = strcspn(h, "/?#");
	if ((int) n >= size)
		n = size - 1;
	memcpy(out, h, n);
	out[n] = 0;
}

/* ------------------------------------------------- Google's JavaScript wall */

/* a query's parameter (as it is, %-encoded) into out, "" if none */
static int query_param(const char *url, const char *name, char *out, int size)
{
	const char *q = strchr(url, '?'), *e;
	size_t n = strlen(name);
	out[0] = 0;
	if (q == NULL)
		return 0;
	e = q + strcspn(q, "#");
	for (q++; q < e;) {
		const char *amp = q + strcspn(q, "&#");
		if ((size_t) (amp - q) > n && strncmp(q, name, n) == 0 && q[n] == '=') {
			size_t v = (size_t) (amp - q) - n - 1;
			if (v >= (size_t) size)
				return 0;
			memcpy(out, q + n + 1, v);
			out[v] = 0;
			return 1;
		}
		q = *amp == '&' ? amp + 1 : e;
	}
	return 0;
}

/* %-decoded, '+' a space when plus */
static void unescape(const char *s, char *out, int size, int plus)
{
	int o = 0;
	for (; *s && o < size - 1; s++) {
		if (*s == '%' && hexval(s[1]) >= 0 && hexval(s[2]) >= 0) {
			out[o++] = (char) (hexval(s[1]) * 16 + hexval(s[2]));
			s += 2;
		} else {
			out[o++] = plus && *s == '+' ? ' ' : *s;
		}
	}
	out[o] = 0;
}

/* a Google search's address: google.TLD (www. or not; co.TLD, com.TLD) */
static int google_host(const char *url)
{
	char h[128], *t;
	int i;
	host_of(url, h, sizeof h);
	h[strcspn(h, ":")] = 0;
	for (i = 0; h[i]; i++)
		if (h[i] >= 'A' && h[i] <= 'Z')
			h[i] = (char) (h[i] + 32);
	t = strncmp(h, "www.", 4) == 0 ? h + 4 : h;
	if (strncmp(t, "google.", 7) != 0)
		return 0;
	t += 7;
	if (strncmp(t, "co.", 3) == 0)
		t += 3;
	else if (strncmp(t, "com.", 4) == 0)
		t += 4;
	return *t && strchr(t, '.') == NULL;
}

/* the path of an address ("" for none) */
static const char *url_path(const char *url)
{
	const char *h = strstr(url, "://");
	h = h ? h + 3 : url;
	return h + strcspn(h, "/?#");
}

#ifndef EW_ST
/* where w is in s's n bytes; NULL */
static const char *find_text(const char *s, long n, const char *w)
{
	CODE_PAD(n < -30000, CP_BROWSE_FIND_TEXT);
	size_t wl = strlen(w);
	const char *e = s + n - (long) wl + 1;
	for (; s < e; s++) {
		s = memchr(s, w[0], (size_t) (e - s));
		if (s == NULL)
			return NULL;
		if (memcmp(s, w, wl) == 0)
			return s;
	}
	return NULL;
}
#endif

static int has_text(const char *s, long n, const char *w)
{
	size_t wl = strlen(w);
	const char *e = s + n - (long) wl + 1;
	for (; s < e; s++) {
		s = memchr(s, w[0], (size_t) (e - s));
		if (s == NULL)
			return 0;
		if (memcmp(s, w, wl) == 0)
			return 1;
	}
	return 0;
}

/* Google's search shows its results (since January 2025) only to a browser
   that runs its check first, a script written for the big browsers, which
   EWeb's little JavaScript doesn't pass; without it, a /search's
   <noscript> sends it to /httpservice/retry/enablejs ("turn on JavaScript
   to keep searching"), and /sorry/ is its CAPTCHA. On those EWeb shows a
   page of its own in their place, with the same words on the search
   engine set (SEARCH=), which needs no JavaScript and no Gateway. q: the words
   (%-encoded, as in the address), "" when they aren't known */
static int google_wall(const browser *b, const FETCH *f, char *q, int qsize)
{
	const char *path;
	q[0] = 0;
	if (!google_host(f->url))
		return 0;
	path = url_path(f->url);
	if (strncmp(path, "/search", 7) == 0 && (path[7] == 0 || path[7] == '?' || path[7] == '#')) {
		if (!has_text(f->data, f->len, "/httpservice/retry/enablejs"))
			return 0;	/* (results: the check passed elsewhere, or no wall yet) */
		query_param(f->url, "q", q, qsize);
		return 1;
	}
	if (strncmp(path, "/httpservice/retry/enablejs", 27) == 0) {
		/* the page it came from, a /search refreshed to this */
		if (b->cur >= 0 && google_host(b->hist[b->cur].url) &&
		    strncmp(url_path(b->hist[b->cur].url), "/search", 7) == 0)
			query_param(b->hist[b->cur].url, "q", q, qsize);
		return 1;
	}
	if (strncmp(path, "/sorry/", 7) == 0) {
		/* the search it stopped: its continue=, an address %-encoded */
		char c[1024], u[1024];
		if (query_param(f->url, "continue", c, sizeof c)) {
			unescape(c, u, sizeof u, 0);
			query_param(u, "q", q, qsize);
		}
		return 1;
	}
	return 0;
}

static void wall_page(const browser *b, SBUF *s, const char *url, const char *q)
{
	static const char what[] = "Google wants JavaScript that EWeb doesn't run";
	char words[512], to[1536], host[128];
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>");
	sb_adds(s, what);
	sb_adds(s, "</title>");
	sb_adds(s, own_style);
	sb_adds(s, "</head><body><h1>");
	sb_adds(s, what);
	sb_adds(s, "</h1><p class=addr>");
	esc(s, url);
	sb_adds(s, "</p><p>Google shows its results only to a browser that first runs a check of its "
		   "own, a script written for today's big browsers. EWeb runs a little JavaScript, "
		   "and not that one.</p>");
	if (b->search != NULL && b->search[0]) {
		const char *pc = strstr(b->search, "%s");
		unescape(q, words, sizeof words, 1);
		if (q[0] && pc != NULL)
			snprintf(to, sizeof to, "%.*s%s%s", (int) (pc - b->search), b->search, q, pc + 2);
		else if (q[0])
			snprintf(to, sizeof to, "%s%s", b->search, q);
		else	/* (no words: the search engine's own page, its address up to its query) */
			snprintf(to, sizeof to, "%.*s", (int) strcspn(b->search, "?"), b->search);
		host_of(to, host, sizeof host);
		sb_adds(s, "<p><a href=\"");
		esc(s, to);
		sb_adds(s, "\">");
		if (words[0]) {
			sb_adds(s, "Search for \xe2\x80\x9c");
			esc(s, words);
			sb_adds(s, "\xe2\x80\x9d with ");
		} else {
			sb_adds(s, "Search with ");
		}
		esc(s, host);
		sb_adds(s, "</a>, the search engine in Settings, which needs no JavaScript (words typed "
			   "in the address go there too).</p>");
	} else {
		sb_adds(s, "<p>A search engine set in Settings (General), such as DuckDuckGo Lite, needs no "
			   "JavaScript: words typed in the address go there.</p>");
	}
	if (http_gateway[0])
		sb_adds(s, "<p class=small>Google's own page can be shown through the Gateway's browser "
			   "(View &gt; Through the Gateway's browser).</p>");
	sb_adds(s, "</body></html>");
}

/* the window's page area in CSS px, for live view's picture
   (br_live_size): the Gateway lays the page out at the width EWeb would, and
   the picture is drawn as EWeb draws a page, a CSS pixel 0.8 of the
   screen's at 100%, so it fills the window */
static int32_t live_w, live_h;

void br_live_size(int32_t width, int32_t height, int32_t zoom)
{
	if (zoom <= 0)
		zoom = 1024;
	live_w = (int32_t) ((int64_t) width * 1024 / zoom);
	live_h = (int32_t) ((int64_t) height * 1024 / zoom);
}

#ifndef EW_ST	/* (live view's typing: not in the frozen ST edition) */
int br_live_typing(const browser *b)
{
	const dnode *h, *m;
	const char *v;
#ifdef BR_LIVE_PAD	/* (never: the Makefile's, browse.o's code after it at the last release's places) */
	if (b == (const browser *) 1)
		__asm__ __volatile__(".skip " BR_LIVE_PAD);
#endif
	if (b->p == NULL || b->p->d == NULL || b->p->d->html == NULL || strncmp(b->url, "http://webgate/live", 19) != 0)
		return 0;
	for (h = b->p->d->html->first; h != NULL; h = h->next)
		if (h->type == DN_ELEMENT && h->tag == T_HEAD)
			for (m = h->first; m != NULL; m = m->next)
				if (m->type == DN_ELEMENT && m->tag == T_META && (v = dn_attr(m, "name")) != NULL &&
				    strcmp(v, "aera-live") == 0 && (v = dn_attr(m, "content")) != NULL &&
				    strcmp(v, "typing") == 0)
					return 1;
	return 0;
}

#endif

void br_live_url(const char *url, char *out, int size)
{
	static const char hex[] = "0123456789ABCDEF";
#if !defined EW_ST && defined BR_URL_PAD
	if (size < -30000)	/* (never: BR_URL_PAD, the Makefile) */
		__asm__ __volatile__(".skip " BR_URL_PAD);
#endif
	int n = snprintf(out, size, "http://webgate/live");
#ifndef EW_ST
	char wh[40];
#else
	char wh[32];			/* (1.23's: the ST edition's code as it was) */
#endif
	/* the picture as wide as the window, three of its screens tall: the
	   Gateway's browser lays the page out at that width (decided 30 Oct 2026);
	   pic=1: the page made with its picture, its links over it and whether
	   a field there has the keyboard (webgate's live_shot; decided 21 Nov 2026) */
#ifndef EW_ST
	if (live_w > 0 && live_h > 0)
		snprintf(wh, sizeof wh, "w=%ld&h=%ld&pic=1", (long) live_w, (long) live_h);
	else
		snprintf(wh, sizeof wh, "pic=1");
#else
	wh[0] = 0;
	if (live_w > 0 && live_h > 0)
		snprintf(wh, sizeof wh, "w=%ld&h=%ld", (long) live_w, (long) live_h);
#endif
#ifndef EW_ST
	int room = (int) strlen(wh) + 2;	/* (the size kept when the address is cut) */
#else
	int room = 32;
#endif
	if (url == NULL || (!has_scheme(url, "http") && !has_scheme(url, "https")) || n + 6 + room >= size) {
		if (wh[0] && n + 1 + (int) strlen(wh) < size)
			snprintf(out + n, size - n, "?%s", wh);
		return;
	}
	n += snprintf(out + n, size - n, "?url=");
	for (; *url && *url != '#' && n < size - 4 - room; url++) {
		unsigned char c = (unsigned char) *url;
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		    c == '-' || c == '.' || c == '_' || c == '~') {
			out[n++] = (char) c;
		} else {
			out[n++] = '%';
			out[n++] = hex[c >> 4];
			out[n++] = hex[c & 15];
		}
	}
	out[n] = 0;
	if (wh[0])
		snprintf(out + n, size - n, "&%s", wh);
}

/* Cloudflare's check ("Just a moment...", its managed challenge): a page
   whose script, written for the big browsers, must pass before the site
   gives the cookie that lets a browser in. EWeb's little JavaScript
   doesn't pass it, and without it the page's <noscript> says "Enable
   JavaScript and cookies to continue" and its <meta> refresh brings the
   check back every few minutes, for ever. Cloudflare says so in a
   cf-mitigated: challenge header; one that comes without it (through a
   proxy that drops it) by the check's options, _cf_chl_opt, on a 403 or a
   503; or, asked of the Gateway's browser, its X-Gateway-Check (a 504
   with "failed": the browser didn't get through in time). On it EWeb
   shows a page of its own, which goes nowhere */
static int cf_wall(const FETCH *f)
{
	return f->challenge || f->check || ((f->status == 403 || f->status == 503) &&
					    has_text(f->data, f->len, "_cf_chl_opt"));
}

/* Imperva's (Incapsula's) check, the same kind (the owner, 2 Dec 2026:
   immobilienscout24.de's "Ich bin kein Roboter"): a 401, 403 or 429 whose
   page is Imperva's, by its resource path, its incident line or, as a
   site's own page for it, its files under /imperva/. The same page of
   EWeb's in its place, naming Imperva */
static int imperva_wall(const FETCH *f)
{
	return (f->status == 401 || f->status == 403 || f->status == 429) && f->data != NULL &&
	       (has_text(f->data, f->len, "_Incapsula_Resource") || has_text(f->data, f->len, "Incapsula incident ID") ||
		has_text(f->data, f->len, "/imperva/"));
}

#ifndef EW_ST	/* (the ST edition stays as 1.0 has it: bug fixes only) */
/* the text from v to t into out, the five entities a page writes a
   name with undone */
static void copy_ent(const char *v, const char *t, char *out, int size)
{
	CODE_PAD((uintptr_t) v == 1, CP_BROWSE_COPY_ENT);
	static const char *const ent[][2] = { { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" },
					      { "&quot;", "\"" }, { "&#39;", "'" } };
	int o = 0;
	while (v < t && o < size - 1) {
		size_t j;
		for (j = 0; j < sizeof ent / sizeof ent[0]; j++)
			if ((size_t) (t - v) >= strlen(ent[j][0]) && !memcmp(v, ent[j][0], strlen(ent[j][0])))
				break;
		if (j < sizeof ent / sizeof ent[0]) {
			out[o++] = ent[j][1][0];
			v += strlen(ent[j][0]);
		} else {
			out[o++] = *v++;
		}
	}
	out[o] = 0;
}

/* a Google Drive file's page (drive.google.com/file/d/ID/...): all it
   shows is made by a script of 4.6 MB, far past what EWeb runs. 1, its
   ID and the file's name (its og:title, else its title less " - Google
   Drive"; entities undone), or 0 */
static int drive_file(const FETCH *f, char *id, int idsize, char *name, int nsize)
{
	static const char at[] = "https://drive.google.com/file/d/";
	const char *u = f->url + sizeof at - 1, *t, *e, *v;
	int k = 0;
	if (strncmp(f->url, at, sizeof at - 1) != 0 || f->status != 200 || f->data == NULL)
		return 0;
	while (((*u >= '0' && *u <= '9') || ((*u | 32) >= 'a' && (*u | 32) <= 'z') || *u == '-' || *u == '_') &&
	       k < idsize - 1)
		id[k++] = *u++;
	id[k] = 0;
	if (k < 10 || (*u != 0 && *u != '/' && *u != '?'))
		return 0;
	name[0] = 0;
	e = f->data + f->len;
	if ((t = find_text(f->data, f->len, "<meta property=\"og:title\" content=\"")) != NULL) {
		v = t + 35;
		t = memchr(v, '"', (size_t) (e - v));
	} else if ((t = find_text(f->data, f->len, "<title>")) != NULL) {
		v = t + 7;
		t = find_text(v, (long) (e - v), " - Google Drive</title>");
	}
	if (t != NULL && t > v)
		copy_ent(v, t, name, nsize);
	return 1;
}

/* EWeb's own page for a Drive file (decided 24 Nov 2026; its look 26 Nov
   2026: share.c): its name and a link to Google's plain download of it,
   which needs no script (a big file comes first to Google's "can't scan
   it for viruses" page, a form EWeb sends) */
static void box_size(char *out, int size, const char *p);
static void drive_dates(const FETCH *f, share *sh) __attribute__((noinline));

static void drive_page(SBUF *s, const FETCH *f, const char *id, const char *name)
{
	const char *url = f->url, *v;
	share *sh = calloc(1, sizeof *sh);
	share_item *it;
	if (sh == NULL)
		return;		/* (an empty page: out of memory) */
	sh->service = "Google Drive";
	str_copy(sh->host, "drive.google.com", sizeof sh->host);
	str_copy(sh->title, name[0] ? name : "A Google Drive file", sizeof sh->title);
	str_copy(sh->page, url, sizeof sh->page);
	sh->n = 1;
	it = &sh->it[0];
	str_copy(it->name, name[0] ? name : "The file", sizeof it->name);
	share_type(it->type, sizeof it->type, it->name);
	snprintf(it->url, sizeof it->url, "https://drive.usercontent.google.com/download?id=%s&export=download", id);
	/* its size, as the page's settings give it (the original file's
	   bytes); Drive's file page has no date */
	if ((v = find_text(f->data, f->len, "\"docs-oifsb\":")) != NULL)
		box_size(it->size, sizeof it->size, v + 13);
	sh->note = "A very big file first asks whether to download it without Google's virus check; "
		   "one that isn't shared with everyone asks to sign in.";
	share_page(s, sh, http_gateway[0] != 0);
	free(sh);
}

static int fetch(browser *b, const char *url, const char *site, int fresh, const char *accept, long maxbody,
		 int keep, const FSUBMIT *post, FETCH *f);

/* an ID as Google writes them (letters, digits, - and _) at u: its length */
static int g_id(const char *u, char *id, int size)
{
	int k = 0;
	while (((*u >= '0' && *u <= '9') || ((*u | 32) >= 'a' && (*u | 32) <= 'z') || *u == '-' || *u == '_') &&
	       k < size - 1)
		id[k++] = *u++;
	id[k] = 0;
	return k;
}

/* the page's <title> between pre and post (either "" for none),
   entities undone, into out ("" if it isn't so) */
static void title_part(const FETCH *f, const char *pre, const char *post, char *out, int size)
{
	const char *t = find_text(f->data, f->len, "<title>"), *e, *v;
	out[0] = 0;
	if (t == NULL)
		return;
	v = t + 7;
	if ((e = find_text(v, (long) (f->data + f->len - v), "</title>")) == NULL)
		return;
	if (pre[0] && (e - v < (long) strlen(pre) || strncmp(v, pre, strlen(pre)) != 0))
		return;
	v += strlen(pre);
	if (post[0]) {
		long n = (long) strlen(post);
		if (e - v < n || strncmp(e - n, post, (size_t) n) != 0)
			return;
		e -= n;
	}
	if (e > v)
		copy_ent(v, e, out, size);
}

/* a Google Drive folder's page (drive.google.com/drive/folders/ID, or
   /drive/u/N/folders/ID): 1 and its ID */
static int drive_folder_id(const FETCH *f, char *id, int size)
{
	static const char at[] = "https://drive.google.com/drive/";
	const char *u = f->url + sizeof at - 1;
	int k;
	if (strncmp(f->url, at, sizeof at - 1) != 0 || f->status != 200 || f->data == NULL)
		return 0;
	if (u[0] == 'u' && u[1] == '/') {	/* (u/0/folders/ID: a signed-in account's) */
		for (u += 2; *u >= '0' && *u <= '9'; u++)
			;
		if (*u++ != '/')
			return 0;
	}
	if (strncmp(u, "folders/", 8) != 0)
		return 0;
	k = g_id(u + 8, id, size);
	return k >= 10 && (u[8 + k] == 0 || u[8 + k] == '/' || u[8 + k] == '?');
}

/* a Drive folder's files (DESIGN.md, Shared files): its page is a
   script's, but Google's embedded view of the folder
   (drive.google.com/embeddedfolderview?id=ID) is a plain page of it: each
   entry's ID, address, name and date. A folder opens as a folder (this
   page again), a file downloads from drive.usercontent.google.com, a
   Google document as Word's, Excel's or PowerPoint's file */
static int drive_folder(browser *b, const FETCH *f, const char *id, share *sh)
{
	char url[256];
	FETCH *g = malloc(sizeof *g);
	const char *p, *e;
	if (g == NULL)
		return 0;
	sh->service = "Google Drive";
	str_copy(sh->host, "drive.google.com", sizeof sh->host);
	str_copy(sh->page, f->url, sizeof sh->page);
	title_part(f, "", " - Google Drive", sh->title, sizeof sh->title);
	snprintf(url, sizeof url, "https://drive.google.com/embeddedfolderview?id=%s", id);
	if (!fetch(b, url, f->url, 0, "text/html,*/*;q=0.1", 1L << 20, 1, NULL, g) || g->status != 200 ||
	    g->data == NULL) {
		free(g->data);
		free(g);
		return 0;
	}
	if (!sh->title[0])
		title_part(g, "", "", sh->title, sizeof sh->title);
	p = g->data;
	e = g->data + g->len;
	while (sh->n < SHARE_MAX && (p = find_text(p, (long) (e - p), "<div class=\"flip-entry\" id=\"entry-")) != NULL) {
		share_item *it = &sh->it[sh->n];
		char eid[96], href[512];
		const char *h, *q, *t, *next;
		p += 34;	/* (the ID's first letter: 35 lost it before 1.40, every file's
				   Download went to an ID that isn't there) */
		g_id(p, eid, sizeof eid);
		next = find_text(p, (long) (e - p), "<div class=\"flip-entry\" id=\"entry-");
		if (next == NULL)
			next = e;
		if ((h = find_text(p, (long) (next - p), "<a href=\"")) == NULL ||
		    (q = memchr(h + 9, '"', (size_t) (next - h - 9))) == NULL)
			continue;
		copy_ent(h + 9, q, href, sizeof href);
		if ((t = find_text(q, (long) (next - q), "flip-entry-title\">")) == NULL ||
		    (q = memchr(t + 18, '<', (size_t) (next - t - 18))) == NULL)
			continue;
		copy_ent(t + 18, q, it->name, sizeof it->name);
		if ((t = find_text(q, (long) (next - q), "flip-entry-last-modified\"><div>")) != NULL &&
		    (q = memchr(t + 31, '<', (size_t) (next - t - 31))) != NULL)
			copy_ent(t + 31, q, it->date, sizeof it->date);	/* (as Drive writes it) */
		if (strstr(href, "drive.google.com/drive/folders/") != NULL) {
			it->folder = 1;
			str_copy(it->url, href, sizeof it->url);
		} else if (strstr(href, "drive.google.com/file/d/") != NULL) {
			share_type(it->type, sizeof it->type, it->name);
			snprintf(it->url, sizeof it->url,
				 "https://drive.usercontent.google.com/download?id=%s&export=download", eid);
		} else if (strstr(href, "docs.google.com/") != NULL) {
			const char *kind = strstr(href, "/document/") ? "document" :
					   strstr(href, "/spreadsheets/") ? "spreadsheets" :
					   strstr(href, "/presentation/") ? "presentation" : NULL;
			const char *fmt = kind == NULL ? NULL : kind[0] == 'd' ? "docx" : kind[0] == 's' ? "xlsx" : "pptx";
			if (kind != NULL) {
				snprintf(it->url, sizeof it->url, "https://docs.google.com/%s/d/%s/export?format=%s", kind,
					 eid, fmt);
				share_type(it->type, sizeof it->type, it->name);
				if (!it->type[0])
					str_copy(it->type, fmt[0] == 'd' ? "DOCX" : fmt[0] == 'x' ? "XLSX" : "PPTX",
						 sizeof it->type);
			} else {
				str_copy(it->url, href, sizeof it->url);
			}
		} else {
			str_copy(it->url, href, sizeof it->url);
		}
		sh->n++;
		p = next;
	}
	free(g->data);
	free(g);
	drive_dates(f, sh);
	return 1;
}

/* a Dropbox shared link (www.dropbox.com/scl/fi/... or /s/... a file,
   /scl/fo/... or /sh/... a folder): its page is a script's, and lists
   nothing without it; its name is in the page's title ("Dropbox - NAME -
   Simplify your life"), and the same address with dl=1 is the file, or
   the folder's files in one zip (Dropbox's own help: "force a download") */
static int dropbox_share(const FETCH *f, share *sh)
{
	static const char at[] = "https://www.dropbox.com/";
	const char *u = f->url + sizeof at - 1, *q;
	int folder;
	size_t n;
	share_item *it;
	if (strncmp(f->url, at, sizeof at - 1) != 0 || f->status != 200 || f->data == NULL)
		return 0;
	if (!strncmp(u, "scl/fi/", 7) || !strncmp(u, "s/", 2))
		folder = 0;
	else if (!strncmp(u, "scl/fo/", 7) || !strncmp(u, "sh/", 3))
		folder = 1;
	else
		return 0;
	sh->service = "Dropbox";
	str_copy(sh->host, "www.dropbox.com", sizeof sh->host);
	str_copy(sh->page, f->url, sizeof sh->page);
	title_part(f, "Dropbox - ", " - Simplify your life", sh->title, sizeof sh->title);
	/* the address with dl=1 in place of dl=0, or added */
	{
		char dl[4200];
		q = strstr(f->url, "dl=0");
		if (q != NULL && (q[-1] == '?' || q[-1] == '&') && (q[4] == 0 || q[4] == '&')) {
			n = (size_t) (q - f->url);
			snprintf(dl, sizeof dl, "%.*sdl=1%s", (int) n, f->url, q + 4);
		} else {
			snprintf(dl, sizeof dl, "%s%sdl=1", f->url, strchr(f->url, '?') ? "&" : "?");
		}
		if (folder) {
			str_copy(sh->all, dl, sizeof sh->all);
			sh->empty = "Dropbox lists a folder's files only to its own scripts. Download all brings every "
				    "file in it, as one ZIP file.";
			return 1;
		}
		it = &sh->it[0];
		str_copy(it->name, sh->title[0] ? sh->title : "The file", sizeof it->name);
		share_type(it->type, sizeof it->type, it->name);
		str_copy(it->url, dl, sizeof it->url);
		sh->n = 1;
	}
	return 1;
}

/* an iCloud Drive shared link (www.icloud.com/iclouddrive/ID, which
   comes to drive.icloud.com/shared/ID): its page has the item's name
   (og:title) and nothing else; the file itself is given only to iCloud's
   own scripts, through Apple's services, so EWeb says so (and names the
   Gateway's browser, where the page itself works) */
static int icloud_share(const FETCH *f, share *sh)
{
	const char *t, *v, *e;
	if (strncmp(f->url, "https://drive.icloud.com/shared/", 32) != 0 &&
	    strncmp(f->url, "https://www.icloud.com/iclouddrive/", 35) != 0)
		return 0;
	if (f->status != 200 || f->data == NULL)
		return 0;
	sh->service = "iCloud Drive";
	str_copy(sh->host, "icloud.com", sizeof sh->host);
	str_copy(sh->page, f->url, sizeof sh->page);
	e = f->data + f->len;
	if ((t = find_text(f->data, f->len, "<meta property=\"og:title\" content=\"")) != NULL &&
	    (v = t + 35, (t = memchr(v, '"', (size_t) (e - v))) != NULL) && t > v)
		copy_ent(v, t, sh->title, sizeof sh->title);
	sh->empty = "iCloud gives a shared file only to its own page's scripts, through Apple's services, so "
		    "EWeb can't download it here.";
	return 1;
}

/* Box's shared links: at the file's end (a function added in the middle
   moves every one after it, which no pad between objects puts back) */
static int box_url(const char *url) __attribute__((noinline));
static int box_share(browser *b, const FETCH *f, share *sh) __attribute__((noinline));

/* a page's <meta property="og:NAME" content="..."> into out ("" if it
   has none) */
static void og_meta(const FETCH *f, const char *name, char *out, int size)
{
	CODE_PAD((uintptr_t) f == 1, CP_BROWSE_OG_META);
	char key[48];
	const char *t, *v, *e = f->data + f->len;
	snprintf(key, sizeof key, "<meta property=\"og:%s\" content=\"", name);
	out[0] = 0;
	if ((t = find_text(f->data, f->len, key)) != NULL) {
		v = t + strlen(key);
		if ((t = memchr(v, '"', (size_t) (e - v))) != NULL)
			copy_ent(v, t, out, size);
	}
}

/* a YouTube video's page (www.youtube.com/watch?v=ID, m.youtube.com's,
   /shorts/ID): made by scripts far past EWeb's, and a video EWeb can't
   play. 1 and its ID (11 letters), or 0 */
static int yt_video(const FETCH *f, char *id)
{
	CODE_PAD((uintptr_t) f == 1, CP_BROWSE_YT_VIDEO);
	static const char *const at[] = { "https://www.youtube.com/", "https://m.youtube.com/",
					   "https://youtube.com/" };
	const char *u = NULL, *v;
	size_t i;
	int k = 0;
	if (f->status != 200 || f->data == NULL)
		return 0;
	for (i = 0; i < sizeof at / sizeof at[0] && u == NULL; i++)
		if (strncmp(f->url, at[i], strlen(at[i])) == 0)
			u = f->url + strlen(at[i]);
	if (u == NULL)
		return 0;
	if (strncmp(u, "shorts/", 7) == 0)
		v = u + 7;
	else if (strncmp(u, "watch?", 6) == 0 && ((v = strstr(u, "?v=")) != NULL || (v = strstr(u, "&v=")) != NULL))
		v += 3;
	else
		return 0;
	while (((*v >= '0' && *v <= '9') || ((*v | 32) >= 'a' && (*v | 32) <= 'z') || *v == '-' || *v == '_') &&
	       k < 11)
		id[k++] = *v++;
	id[k] = 0;
	return k == 11 && (*v == 0 || *v == '&' || *v == '?' || *v == '#' || *v == '/');
}

/* EWeb's own page for a YouTube video (decided 25 Nov 2026): its title,
   its picture and what it says of itself (the page's og: tags), and
   with the Gateway its live view, where the Gateway's browser plays it */
static void yt_page(SBUF *s, const FETCH *f, const char *id)
{
	CODE_PAD((uintptr_t) s == 1, CP_BROWSE_YT_PAGE);
	char title[256], what[600];
	og_meta(f, "title", title, sizeof title);
	og_meta(f, "description", what, sizeof what);
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>");
	esc(s, title[0] ? title : "A YouTube video");
	sb_adds(s, "</title>");
	sb_adds(s, own_style);
	sb_adds(s, "</head><body><h1>");
	esc(s, title[0] ? title : "A YouTube video");
	sb_adds(s, "</h1><p class=addr>");
	esc(s, f->url);
	sb_adds(s, "</p><p><img src=\"https://i.ytimg.com/vi/");
	esc(s, id);
	sb_adds(s, "/hqdefault.jpg\" width=480 height=360 alt=\"\"></p>");
	if (what[0]) {
		sb_adds(s, "<p>");
		esc(s, what);
		sb_adds(s, "</p>");
	}
	/* EVideo plays it (the owner, 10 Dec 2026, his words): the front end
	   hands it the video's address (ui/play.c, play_video) */
	sb_adds(s, "<p><a href=\"about:evideo?v=");
	esc(s, id);
	sb_adds(s, "\">Play in EVideo</a><br>EVideo plays it on this Atari, through the Gateway's video "
		   "service.</p>");
	if (http_gateway[0]) {
		char live[4200];
		br_live_url(f->url, live, sizeof live);
		sb_adds(s, "<p><a href=\"");
		esc(s, live);
		sb_adds(s, "\">Watch it in live view</a>: the Gateway's browser plays it, and live view shows "
			   "its screen.</p>");
	} else {
		sb_adds(s, "<p class=small>EWeb can't play a video. With the Gateway (Settings &gt; Gateway), "
			   "live view shows the Gateway's browser playing it.</p>");
	}
	sb_adds(s, "<p class=small>YouTube's own page for a video is made by scripts far bigger than EWeb "
		   "runs; this page of EWeb's stands in for it.</p></body></html>");
}
#endif

/* EWeb's page in place of the check (its words the owner's, 29 Nov 2026:
   the Gateway's browser opens a page only when asked, View > Through the
   Gateway's browser, never by itself; this page names it) */
static void cf_page(SBUF *s, const char *url, int check, const char *who, int ticked, int form)
{
	/* its words the owner's (2 Dec 2026: "say what to do and why"; the
	   ones of 29 Nov only repeated the menu item's name) */
	char host[128];
	host_of(url, host, sizeof host);
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>");
	esc(s, host);
	sb_adds(s, " is protected by ");
	sb_adds(s, who);
	sb_adds(s, "</title>");
	sb_adds(s, own_style);
	sb_adds(s, "</head><body><h1>");
	esc(s, host);
	sb_adds(s, " is protected by ");
	sb_adds(s, who);
	sb_adds(s, "</h1><p class=addr>");
	esc(s, url);
	sb_adds(s, "</p>");
	if (check) {
		/* (asked for through the Gateway's browser, which didn't pass it: its
		   screen, the address opened, to tick the box) */
		char live[4200];
		br_live_url(url, live, sizeof live);
		sb_adds(s, check == 2 ? "<p>The Gateway's browser met the check too, and it wants a click: <a href=\"" :
			   "<p>The Gateway's browser didn't get through the check in time: <a href=\"");
		esc(s, live);
		sb_adds(s, check == 2 ? "\">Live view</a> shows the Gateway's screen to check it; then load this page "
					"again (^R).</p>" :
			   "\">Live view</a> shows what it shows; then load this page again (^R).</p>");
	} else if (http_gateway[0] && ticked && form) {
		/* (a form sent while the Gateway's browser opens the pages: until
		   forms go through it, sent the plain way and stopped) */
		char live[4200];
		br_live_url(url, live, sizeof live);
		sb_adds(s, "<p>");
		sb_adds(s, who);
		sb_adds(s, " stopped a form EWeb sent. Log in through <a href=\"");
		esc(s, live);
		sb_adds(s, "\">View &gt; Live view</a>, on the Gateway's browser's own screen.</p>");
	} else if (http_gateway[0]) {
		sb_adds(s, "<p>");
		sb_adds(s, who);
		sb_adds(s, " lets in only big browsers such as Chrome and Safari. Check View &gt; Through the "
			   "Gateway's browser: the Gateway's browser then opens this site's pages for EWeb.</p>");
	} else {
		sb_adds(s, "<p>");
		sb_adds(s, who);
		sb_adds(s, " lets in only big browsers such as Chrome and Safari. Through the Gateway (Settings "
			   "&gt; Gateway), the Gateway's browser can open this site's pages for EWeb.</p>");
	}
	if (strcmp(host, "web.archive.org") != 0) {
		/* (the Wayback Machine's newest copy of the address, if any) */
		sb_adds(s, "<p class=small><a href=\"https://web.archive.org/web/");
		esc(s, url);
		sb_adds(s, "\">The Internet Archive's copy of this page</a>, if it has one, needs no check; "
			   "it may be older.</p>");
	}
	sb_adds(s, "</body></html>");
}

/* the next request behind the scenes (a bookmark's icon): no cookie sent
   or taken, nothing looked for in the disk cache or kept there */
#ifndef EW_ST
static int fetch_bare, no_cookies;
#else
#define no_cookies 0	/* (none in the frozen ST edition: no icons fetched) */
#endif

/* cookie.c's for the HTTP client's requests */
static void cookie_in(const HTTPREQ *rq, const URL *u, const char *method, const char *value)
{
	CODE_PAD((uintptr_t) rq == 1, CP_BROWSE_COOKIE_IN);
	CKCTX x;
	if (no_cookies)
		return;
	x.top = rq->top;
	x.safe = !strcmp(method, "GET") || !strcmp(method, "HEAD");
	x.site = rq->site;
	x.script = 0;
	ck_set(u, value, &x);
}

static void cookie_out(const HTTPREQ *rq, const URL *u, const char *method, SBUF *req)
{
	CODE_PAD((uintptr_t) rq == 1, CP_BROWSE_COOKIE_OUT);
	CKCTX x;
	SBUF v;
	if (no_cookies)
		return;
	x.top = rq->top;
	x.safe = !strcmp(method, "GET") || !strcmp(method, "HEAD");
	x.site = rq->site;
	x.script = 0;
	sb_init(&v);
	if (ck_get(u, &x, &v) && v.s != NULL) {
		sb_adds(req, "Cookie: ");
		sb_adds(req, v.s);	/* not sb_printf: it cuts long lines */
		sb_adds(req, "\r\n");
	}
	sb_free(&v);
}

/* 1: f->data has what came (a page, or a server's error page); 0: none,
   f->err says why (conn_stop: stopped). accept NULL: a page, else a
   stylesheet or a picture of the page site (its address; a page's: the
   page it was found on, NULL when typed, for cookies and Referer). post:
   a form sent with POST (its answer isn't kept in the cache), else NULL */
/* for the next fetch only: more header lines (each with CRLF), and the
   types whose answer isn't wanted (HTTPREQ.refuse); NULL: none */
static const char *fetch_more, *fetch_refuse;
/* the page's own request through the Gateway with Translate on:
   "X-Gateway-Translate: to=CODE\r\n" (load), NULL otherwise */
static const char *fetch_xl;
/* for the disk cache: the request's variant (the pens asked for), after
   the address, or NULL */
static const char *fetch_variant;
/* for the next fetch only: a picture's record (img.c) taken from the disk
   cache as its answer (fetch_picture's; any other fetch of that address,
   a page or a file saved, has its file), or the file fetched whole, not
   looked for in the disk cache (a record's picture at a size not kept) */
static int fetch_record_ok, fetch_whole;
/* requests under way: GEM's messages come meanwhile (pf_idle), and a
   window sized then doesn't fetch the page's sheets inside one
   (br_relayout) */
static int net_busy;

/* does name (s to e: a file's, or an address's path) end in ending */
static int ends_in(const char *s, const char *e, const char *ending)
{
	size_t n = strlen(ending);
	return (size_t) (e - s) >= n && strncasecmp(e - n, ending, n) == 0;
}

/* is an answer a gzip file, to be saved as it came rather than unpacked
   (what browsers do): Content-Encoding gzip with a gzip type, or with a
   name (name: Content-Disposition's, else the address's) ending in .gz
   or .tgz */
static int gzip_file(const HTTPRESP *rs, const char *name)
{
	static const char *const types[] = { "application/gzip", "application/x-gzip", "application/x-tar+gzip" };
	const char *s = name, *e;
	size_t i;
	if (rs->encoding != 1)
		return 0;
	for (i = 0; i < sizeof types / sizeof types[0]; i++)
		if (strcmp(rs->mime, types[i]) == 0)
			return 1;
	if (*s)
		e = s + strlen(s);
	else {
		s = rs->url.href + rs->url.path;
		e = rs->url.href + rs->url.query;
	}
	return ends_in(s, e, ".gz") || ends_in(s, e, ".tgz");
}

/* the page load's fetch only (load, browser.stream_files): a file to save
   that comes (one its server says to save, or of a type EWeb shows
   neither as a page nor as a picture) is cut off at its headers and saved
   as it comes by br_save_url (BR_SAVE), with no limit to its size, not
   gathered in memory first (decided 9 Nov 2026: the download dialog) */
static int page_stream;

/* fetch's HTTPREQ.head for a page: its Content-Disposition, and a gzip
   file that is to be saved (one it says to, or of a type EWeb doesn't
   show) kept as it came */
static int page_head(void *ud, HTTPRESP *rs)
{
	FETCH *f = ud;
	const char *v = http_header_at(rs, "Content-Disposition");
	int t = v != NULL ? http_disposition(v, f->name, sizeof f->name) : -1;
	/* shown as a page whatever its name (a picture may yet be saved:
	   one EWeb can't decode) */
	int page = rs->mime[0] == 0 || strncmp(rs->mime, "text/", 5) == 0 ||
		   strcmp(rs->mime, "application/xhtml+xml") == 0;
	f->attach = t == 1;
	/* not kept when the caches, which keep no headers, would lose what
	   it says: attachment, or the name of a file to be saved ("inline"
	   on a page is kept, as without the header) */
	f->disposed = f->attach || (t == 0 && f->name[0] && !page);
	/* one that says it is bigger than a page or a picture may be in
	   memory saved as it comes too, whatever its type (a 40 MB text
	   file, a disk image sent as text/plain: "too big" before 1.40) */
	const char *cl = http_header_at(rs, "Content-Length");
	int big = cl != NULL && strtol(cl, NULL, 10) > HTTP_MAXBODY;
	if (page_stream && (f->attach || big || !(page || strncmp(rs->mime, "image/", 6) == 0)) &&
	    strlen(rs->url.href) < sizeof ((browser *) 0)->dl.url) {
		f->to_save = 1;
		str_copy(f->url, rs->url.href, sizeof f->url);
		str_copy(f->mime, rs->mime[0] ? rs->mime : "application/octet-stream", sizeof f->mime);
		f->save_len = cl != NULL && rs->encoding == 0 ? strtol(cl, NULL, 10) : -1;
		if (f->save_len < 0)
			f->save_len = -1;
		return 0;
	}
	if ((f->attach || !(page || strncmp(rs->mime, "image/", 6) == 0)) && gzip_file(rs, f->name))
		rs->packed = 1;
	return 1;
}

/* the gateway asked whether it compiles scripts, and its answer
   (gate_compiles) */
static char js_gate[300];
static int js_gate_ok;
/* does the Gateway translate pages (X-Gateway-Translate: 1 on its
   GET http://webgate/): asked once a gateway, only with Translate on (an
   older webgate passes the header on to the server, so it is never sent
   to one that hasn't said so) */
#ifndef EW_ST
static char xl_gate[300];
static int xl_gate_ok;
#endif

/* for the next fetch only: an answer sent packed is kept so, its data
   as it came (FETCH.packed), in the caches too, its type saying how
   (PACKED_TAG): a stylesheet, unpacked as it is read (sheet_cb). Taken
   from a cache by any other fetch, it is unpacked there */
static int fetch_packed;
#define PACKED_TAG " packed="

static int packed_head(void *ud, HTTPRESP *rs)
{
	CODE_PAD((uintptr_t) rs == 1, CP_BROWSE_PACKED_HEAD);
	(void) ud;
	if (rs->encoding == 1 || rs->encoding == 2)
		rs->packed = 1;
	return 1;
}

static int fetch_raw(browser *b, const char *url, const char *site, int fresh, const char *accept, long maxbody,
		     int keep, const FSUBMIT *post, FETCH *f);
static int gem_turn(void);
#ifndef EW_ST
static int gate_translates(browser *b);
#endif

/* fetch_raw, and an answer kept packed (its type says so) given as the
   caller asked: packed (fetch_packed), else unpacked, up to maxbody */
static int fetch(browser *b, const char *url, const char *site, int fresh, const char *accept, long maxbody,
		 int keep, const FSUBMIT *post, FETCH *f)
{
	int want = fetch_packed, r;
	char *tag;
	r = fetch_raw(b, url, site, fresh, accept, maxbody, keep, post, f);
	f->packed = 0;
	if (!r || (tag = strstr(f->mime, PACKED_TAG)) == NULL)
		return r;
	f->packed = tag[sizeof PACKED_TAG - 1] == 'z' ? 2 : 1;
	*tag = 0;
	if (!want) {
		SBUF plain;
		int good;
		sb_init(&plain);
		good = http_unpack((const unsigned char *) f->data, f->len, f->packed, &plain,
				   maxbody > 0 ? maxbody : HTTP_MAXBODY);
		if (good == -3 && http_room != NULL) {
			/* (no room: given back where it can be, and once more from
			   what came, not fetched again) */
			sb_free(&plain);
			sb_init(&plain);
			if (http_room())
				good = http_unpack((const unsigned char *) f->data, f->len, f->packed, &plain,
						   maxbody > 0 ? maxbody : HTTP_MAXBODY);
		}
		free(f->data);
		f->data = NULL;
		f->packed = 0;
		if (good <= 0 || (f->data = sb_steal(&plain)) == NULL) {
			sb_free(&plain);
			snprintf(f->err, sizeof f->err, good == -2 ? "stopped" : good == -3 ? "There isn't the memory to unpack it." :
				 good < 0 ? "Too big." : "Damaged.");
			return 0;
		}
		f->len = plain.len;
	}
	return 1;
}

static int gem_turn(void);

/* a file read a piece at a time, GEM's turn between (the guidelines'
   Speed: the news page's 84 KB and its 75 KB sheet were each one stretch,
   1.2 s on a stock Falcon, 31 Oct 2026): malloc'ed and NUL-terminated,
   NULL when it can't be read, there isn't the memory or Esc stopped it */
static char *load_file(const char *path, long *len)
{
	int h = pf_open(path, PF_READ);
	long size, got = 0, n;
	char *d;
	*len = 0;
	if (h < 0)
		return NULL;
	size = pf_open_size(h);
	d = size >= 0 ? malloc((size_t) size + 1) : NULL;
	while (d != NULL && got < size) {
		n = size - got > 16384 ? 16384 : size - got;
		if (pf_read(h, d + got, n) != n || !gem_turn()) {
			free(d);
			d = NULL;
			break;
		}
		got += n;
	}
	pf_close(h);
	if (d != NULL) {
		d[size] = 0;
		*len = size;
	}
	return d;
}

/* a file a form sends (form.h's form_file_load): FORM_FILE_MAX at most,
   as the whole body is held to be sent */
static char *upload_file(const char *path, long *len)
{
	long size = pf_size(path);
	*len = 0;
	if (size < 0 || size > FORM_FILE_MAX)
		return NULL;
	return load_file(path, len);
}

/* known trackers' hosts (decided 1 Nov 2026: left out by default), each
   with the names under it */
static const char *const tracker_hosts[] = {
	"googletagmanager.com", "google-analytics.com", "analytics.google.com"
};

int br_tracker(const char *url)
{
	char host[256];
	size_t n, k, i;
	if (!has_scheme(url, "http") && !has_scheme(url, "https"))
		return 0;
	host_of(url, host, sizeof host);
	n = strlen(host);
	for (i = 0; i < sizeof tracker_hosts / sizeof tracker_hosts[0]; i++) {
		k = strlen(tracker_hosts[i]);
		if (n >= k && !strcmp(host + n - k, tracker_hosts[i]) && (n == k || host[n - k - 1] == '.'))
			return 1;
	}
	return 0;
}

static int fetch_nav;	/* the page itself being fetched (not one of its parts) */

static int fetch_raw(browser *b, const char *url, const char *site, int fresh, const char *accept, long maxbody,
		     int keep, const FSUBMIT *post, FETCH *f)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_FETCH_RAW);
#ifndef EW_ST
	int packed = fetch_packed, record_ok = fetch_record_ok, whole = fetch_whole, bare = fetch_bare;
	fetch_packed = fetch_record_ok = fetch_whole = fetch_bare = 0;
#else
	int packed = fetch_packed, record_ok = fetch_record_ok, whole = fetch_whole;
	enum { bare = 0 };
	fetch_packed = fetch_record_ok = fetch_whole = 0;
#endif
	memset(f, 0, sizeof *f);
	str_copy(f->url, url, sizeof f->url);
	if (!fetch_nav && !b->trackers && br_tracker(url)) {
		/* a page's part from a known tracker: not asked for (no
		   connection, no cookie sent); what wanted it goes without */
		snprintf(f->err, sizeof f->err, "A tracker's: left out.");
		if (b->log != NULL) {
			char host[200], line[240];
			host_of(url, host, sizeof host);
			snprintf(line, sizeof line, "a tracker's left out: %s", host);	/* (its host: no query, 7.3) */
			b->log(b->ud, line);
		}
		return 0;
	}
	if (has_scheme(url, "file")) {
		char path[512];
		file_path(url, path, sizeof path);
		f->data = load_file(path, &f->len);
		if (f->data == NULL && conn_stop) {
			snprintf(f->err, sizeof f->err, "Stopped.");
			return 0;
		}
		if (f->data == NULL) {
			/* there, and as much memory couldn't be had: short of it
			   (not a file that can't be read) */
			long size = pf_size(path);
			void *room = size >= 0 ? malloc((size_t) size + 1) : NULL;
			f->nomem = size >= 0 && room == NULL;
			free(room);
			snprintf(f->err, sizeof f->err, f->nomem ? "There isn't the memory to read %.150s." :
				 "There is no file %.150s, or it can't be read.", path);
			return 0;
		}
		/* a text file by its name, as a server would say: the rest are
		   read as pages ("") */
		{
			size_t n = strlen(path);
			if (n > 4 && path[n - 4] == '.' && (path[n - 3] | 32) == 't' && (path[n - 2] | 32) == 'x' &&
			    (path[n - 1] | 32) == 't')
				str_copy(f->mime, "text/plain", sizeof f->mime);
		}
		return 1;
	}
	if (!has_scheme(url, "http") && !has_scheme(url, "https")) {
		snprintf(f->err, sizeof f->err, "EWeb opens http and https addresses, and files.");
		return 0;
	}
	if (post != NULL) {
		fresh = 1;
		keep = 0;
	}
	if (fetch_variant != NULL)
		keep = 0;	/* (the memory's pages are by address alone) */
	if (fresh != 1 && fetch_variant == NULL) {
		centry *e = cache_get(url);
		if (e != NULL) {
			f->data = malloc(e->len + 1);
			if (f->data != NULL) {
				memcpy(f->data, e->data, e->len + 1);
				f->len = e->len;
				str_copy(f->url, e->url, sizeof f->url);
				str_copy(f->mime, e->mime, sizeof f->mime);
				str_copy(f->charset, e->charset, sizeof f->charset);
				str_copy(f->security, e->security, sizeof f->security);
				f->status = 200;
				return 1;
			}
		}
	}
	{
		HTTPREQ rq;
		HTTPRESP *rs;
		SBUF body;
		DC_GOT got;
		char key[4096], *both = NULL;
		int ok, have = 0, cached = 0;
		/* the disk cache (dcache.h), by the address without its fragment:
		   fresh, or any age for Back and Forward, it is used as it is;
		   else the server is asked whether it changed */
		str_copy(key, url, sizeof key);
		key[strcspn(key, "#")] = 0;
		if (fetch_variant != NULL && strlen(key) + strlen(fetch_variant) + 2 < sizeof key) {
			strcat(key, "#");	/* no address has one: the fragment is cut off */
			strcat(key, fetch_variant);
		}
		/* a page through the Gateway's browser: a snapshot of it as it is now,
		   never kept (webgate says no-store), so not looked for either; a
		   form typed in it (URL-encoded) sent by the Gateway's browser too (the
		   owner, 2 Dec 2026: his AtariAge login, stopped by Cloudflare
		   when sent the plain way; a webgate before it sends it the plain
		   way still) */
		int snap = b->snapshot && accept == NULL && http_gateway[0] &&
			   (post == NULL || !strncmp(post->ctype, "application/x-www-form-urlencoded", 33));
		int in_dc = post == NULL && !snap && !whole && !bare && dc_get(key, &got);
		if (in_dc && !record_ok && img_is_record(got.data, got.len)) {
			free(got.data);	/* a picture's record, not its file: fetched */
			in_dc = 0;
		}
		if (in_dc) {
			/* fresh (immutable: even for Reload, RFC 8246), or any age
			   for Back and Forward */
			/* (a part of a page, a sheet or a picture, that was asked
			   about within the minute and isn't must-revalidate: not
			   again at once, the press in a snapshot that goes to
			   another page of the site has all its sheets already, and
			   asked one after another through the Pi each was a round
			   trip; the owner's 8 to 10 s a press, 14 Dec 2026) */
			if ((fresh != 1 && (got.fresh || fresh == 2 || (accept != NULL && got.recent && got.stale_ok))) ||
			    (fresh == 1 && got.fresh && got.immutable)) {
				f->data = got.data;
				f->len = got.len;
				str_copy(f->url, got.url, sizeof f->url);
				str_copy(f->mime, got.mime, sizeof f->mime);
				str_copy(f->charset, got.charset, sizeof f->charset);
				str_copy(f->security, got.security, sizeof f->security);
				f->status = 200;
				if (keep)
					cache_put(url, f->url, f->data, f->len, f->mime, f->charset, f->security);
				return 1;
			}
			cached = 1;	/* kept for when the server can't be reached */
			if (got.validate[0])
				have = 1;
		}
		if (pv_offline) {
			/* a preview's sheet: only those EWeb has */
			if (cached)
				free(got.data);
			pv_missing++;
			snprintf(f->err, sizeof f->err, "Not kept.");
			return 0;
		}
		rs = malloc(sizeof *rs);
		if (rs == NULL) {
			if (cached)
				free(got.data);
			snprintf(f->err, sizeof f->err, "Out of memory.");
			f->nomem = 1;
			return 0;
		}
		memset(&rq, 0, sizeof rq);
		rq.url = url;
		rq.headers = have ? got.validate : snap ? "X-Gateway-Snapshot: 1\r\n" : NULL;
		if (fetch_xl != NULL && accept == NULL && post == NULL && !snap && http_gateway[0])
			rq.headers = fetch_xl;	/* (webgate asks the server whole: no validators) */
		if (fetch_more != NULL) {
			both = malloc(strlen(rq.headers ? rq.headers : "") + strlen(fetch_more) + 1);
			if (both != NULL) {
				strcpy(both, rq.headers ? rq.headers : "");
				strcat(both, fetch_more);
				rq.headers = both;
			}
		}
		rq.refuse = fetch_refuse;
		rq.accept = accept;
		if (accept == NULL) {
			rq.head = page_head;
			rq.ud = f;
		} else if (packed) {
			rq.head = packed_head;
		}
		if (post != NULL) {
			rq.method = "POST";
			rq.body = post->body;
			rq.bodylen = post->len;
			rq.ctype = post->ctype;
		}
		rq.maxbody = maxbody;
		rq.top = accept == NULL;
		rq.site = site != NULL && (has_scheme(site, "http") || has_scheme(site, "https")) ? site : NULL;
		rq.referrer = rq.site;
		sb_init(&body);
		{
			unsigned long t0 = pf_ms(), ms;
			net_busy++;
			if (accept == NULL) {
				/* a page: what comes of it, for its preview */
				pv_body = &body;
				pv_rs = rs;
				pv_t0 = t0;
			}
#ifndef EW_ST
			no_cookies = bare;
#endif
			ok = http_request(&rq, rs, &body, f->err, sizeof f->err);
#ifndef EW_ST
			no_cookies = 0;
#endif
			pv_body = NULL;
			pv_rs = NULL;
			net_busy--;
			f->nomem = !ok && strstr(f->err, "memory") != NULL;
			if (!ok && page_stream && rs->too_big && !f->to_save && rs->status >= 200 && rs->status < 300 &&
			    strlen(rs->url.href) < sizeof b->dl.url &&
			    (rs->too_big == 2 || !(rs->mime[0] == 0 || !strcmp(rs->mime, "text/html") ||
						   !strcmp(rs->mime, "application/xhtml+xml")))) {
				/* it said no length (or a packed one) and came to more
				   than memory keeps: saved instead, fetched again as it
				   comes by br_save_url (a page that hadn't the room is
				   tried again once the kept pages go, load_post) */
				f->to_save = 1;
				f->nomem = 0;
				str_copy(f->url, rs->url.href, sizeof f->url);
				str_copy(f->mime, rs->mime[0] ? rs->mime : "application/octet-stream", sizeof f->mime);
				f->save_len = -1;
			}
			ms = pf_ms() - t0;
			/* how fast answers come, from one big enough to tell */
			if (ok && body.len >= 8192 && ms > 0)
				b->rate = (long) ((int64_t) body.len * 1000 / (int64_t) ms);
		}
		free(both);
		if (ok && have && rs->status == 304) {
			/* unchanged: what is kept, fresh again */
			dc_fresh(key, rs->headers.s ? rs->headers.s : "");
			sb_free(&body);
			f->data = got.data;
			f->len = got.len;
			str_copy(f->url, got.url, sizeof f->url);
			str_copy(f->mime, got.mime, sizeof f->mime);
			str_copy(f->charset, got.charset, sizeof f->charset);
			str_copy(f->security, got.security, sizeof f->security);
			f->status = 200;
			if (keep)
				cache_put(url, f->url, f->data, f->len, f->mime, f->charset, f->security);
			http_resp_free(rs);
			free(rs);
			return 1;
		}
		if (!ok && cached && got.stale_ok && !conn_stop && post == NULL && !f->to_save) {
			/* no answer: what is kept, said to be out of date (RFC 9111,
			   4.2.4: a cache may when it is cut off) */
			sb_free(&body);
			f->data = got.data;
			f->len = got.len;
			str_copy(f->url, got.url, sizeof f->url);
			str_copy(f->mime, got.mime, sizeof f->mime);
			str_copy(f->charset, got.charset, sizeof f->charset);
			str_copy(f->security, got.security, sizeof f->security);
			f->status = 200;
			f->stale = 1;
			http_resp_free(rs);
			free(rs);
			return 1;
		}
		if (cached)
			free(got.data);
		if (ok && post != NULL && rs->status < 400)
			dc_drop(key);	/* what was kept for it has changed (RFC 9111, 4.4) */
		if (ok) {
			f->status = rs->status;
			str_copy(f->url, rs->url.href, sizeof f->url);
			str_copy(f->mime, rs->mime, sizeof f->mime);
			/* a script's compiled code is run only as the Gateway sends it,
			   asked for (webgate drops the servers' own X-Gateway-
			   headers): anything else that says it is, isn't (src/js) */
			if (strcmp(f->mime, JS_CODE_MIME) == 0) {
				char v[80];
				if (!http_gateway[0] || !js_gate_ok || strcmp(js_gate, http_gateway) != 0 ||
				    fetch_variant == NULL || strncmp(fetch_variant, "qjs:", 4) != 0 ||
				    http_header(rs, "X-Gateway-Script", v, sizeof v) == NULL ||
				    strcmp(v, fetch_variant + 4) != 0)
					str_copy(f->mime, "application/octet-stream", sizeof f->mime);
			}
			if (rs->packed && accept != NULL)	/* (packed_head's) */
				snprintf(f->mime + strlen(f->mime), sizeof f->mime - strlen(f->mime), "%s%s",
					 PACKED_TAG, rs->encoding == 2 ? "zlib" : "gzip");
			str_copy(f->charset, rs->charset, sizeof f->charset);
			str_copy(f->security, rs->security, sizeof f->security);
			f->len = body.len;
			f->data = sb_steal(&body);
			if (f->data == NULL) {
				f->data = malloc(1);
				if (f->data != NULL)
					f->data[0] = 0;
				f->len = 0;
			}
			/* a page's Refresh header (one too long for the buffer is
			   dropped: its address cut short would be another) */
			if (accept == NULL && http_header(rs, "Refresh", f->refresh, sizeof f->refresh) != NULL &&
			    strlen(f->refresh) == sizeof f->refresh - 1)
				f->refresh[0] = 0;
			{
				char cf[16];
				f->challenge = http_header(rs, "cf-mitigated", cf, sizeof cf) != NULL &&
					       strcmp(cf, "challenge") == 0;
				if (http_gateway[0] && http_header(rs, "X-Gateway-Check", cf, sizeof cf) != NULL)
					f->check = strcmp(cf, "click") == 0 ? 2 : 1;
				if (http_gateway[0] && http_header(rs, "X-Gateway-Translate", cf, sizeof cf) != NULL)
					f->gwxl = cf[0] == '1';
				if (!http_gateway[0] || http_header(rs, "X-Gateway-Press-Page", f->press, sizeof f->press) == NULL)
					f->press[0] = 0;
				else {	/* hex digits and dashes only (a loop: strspn would be
					   newly linked, moving libc's code after it) */
					const char *q;
					for (q = f->press; *q; q++)
						if (!(*q == '-' || (*q >= '0' && *q <= '9') ||
						      ((*q | 32) >= 'a' && (*q | 32) <= 'f')))
							break;
					if (*q)
						f->press[0] = 0;
				}
				if (http_gateway[0] && fetch_xl != NULL && accept == NULL) {
					if (http_header(rs, "X-Translate-Refused", f->tr_why, sizeof f->tr_why) != NULL)
						f->tr = 3;
					else if (http_header(rs, "X-Translate-Same", cf, sizeof cf) != NULL && cf[0] == '1')
						f->tr = 2;
					else if (http_header(rs, "X-Translate-From", cf, sizeof cf) != NULL)
						f->tr = 1;
					http_header(rs, "X-Translate-Partial", f->tr_part, sizeof f->tr_part);
				}
			}
			/* an answer whose Content-Disposition says attachment, or
			   names a file to save, isn't kept, here or on the disk:
			   from the cache it would have neither its name nor
			   "attachment" */
			if (f->tr == 1) {
				/* a translation: memory only, never the disk, and
				   not kept as the page (Back asks again) */
			} else if (f->status == 200 && post == NULL && !f->disposed && !bare)
				dc_put(key, f->url, rs->headers.s ? rs->headers.s : "", f->mime, f->charset, f->security,
				       f->data, f->len);
			else if (f->disposed)
				dc_drop(key);
			/* a page with a Refresh header isn't kept, here or on the disk
			   (dc_put): from the cache it wouldn't go on */
			if (f->status == 200 && keep && !f->refresh[0] && !f->disposed && f->tr != 1) {
				cache_put(url, f->url, f->data, f->len, f->mime, f->charset, f->security);
				/* after a redirect, under where it came from too: the
				   history keeps that address, and Back asks for it */
				if (strcmp(url, f->url) != 0)
					cache_put(f->url, f->url, f->data, f->len, f->mime, f->charset, f->security);
			}
		}
		sb_free(&body);
		http_resp_free(rs);
		free(rs);
		return ok && f->data != NULL;
	}
}

/* ---------------------------------------------------------------- building the page */

typedef struct {
	browser *b;
	doc *d;
	const char *base;
	int fresh;
	int n;
	int quiet;		/* not a load: nothing said on the status line */
} SHEETS;

/* a packed answer's data, for inflate_read: what is left of it */
typedef struct {
	const unsigned char *p, *end;
} PACKSRC;

static int pack_get(void *u, unsigned char *buf, long n)
{
	CODE_PAD((uintptr_t) u == 1, CP_BROWSE_PACK_GET);
	PACKSRC *s = u;
	long k = (long) (s->end - s->p);
	if (k > n)
		k = n;
	memcpy(buf, s->p, (size_t) k);
	s->p += k;
	return (int) k;
}

/* where the DEFLATE data starts in a gzip (kind 1) or zlib (2) body, as
   inflate_gzip and inflate_zlib find it; NULL if it isn't one */
static const unsigned char *deflate_at(const unsigned char *p, long n, int kind)
{
	const unsigned char *end = p + n;
	int flg;
	if (kind == 2)
		return n > 6 && (p[0] & 0x0f) == 8 && ((p[0] << 8) | p[1]) % 31 == 0 ? p + 2 : p;
	if (n < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8)
		return NULL;
	flg = p[3];
	p += 10;
	if (flg & 4) {				/* FEXTRA */
		p += 2 + (p[0] | (p[1] << 8));
		if (p > end)
			return NULL;
	}
	if (flg & 8)				/* FNAME */
		while (p < end && *p++)
			;
	if (flg & 16)				/* FCOMMENT */
		while (p < end && *p++)
			;
	if (flg & 2)				/* FHCRC */
		p += 2;
	return p < end ? p : NULL;
}

/* the most a sheet unpacks to (its rules for the page are what stays) */
#define SHEET_MAX (8L << 20)

/* a sheet that came packed, unpacked a piece at a time into the CSS
   engine as it is read (ec_sheet_feed): none of it whole in memory
   (ynet.co.il's: 3.36 MB, 974 KB packed; 0.43 ran out of memory over
   it on a 14 MB Falcon), a turn for GEM between pieces */
#define PIECE 16384

static void sheet_stream(SHEETS *sh, const FETCH *f, const char *url)
{
	/* (taken while it is read, not kept: in the program's BSS, its 16 KB
	   were what a stock 4 MB Falcon under NVDI then lacked for the
	   speed rig's news page, 0.44) */
	unsigned char *piece;
	PACKSRC src;
	INFLATE *z;
	ec_stream *s;
	long k, total = 0;
	src.p = deflate_at((const unsigned char *) f->data, f->len, f->packed);
	src.end = (const unsigned char *) f->data + f->len;
	if (src.p == NULL || (piece = malloc(PIECE)) == NULL)
		return;
	z = inflate_open(pack_get, &src);
	s = z != NULL ? ec_sheet_begin(sh->d->css, EC_ORIGIN_AUTHOR, url) : NULL;
	while (s != NULL && (k = inflate_read(z, piece, PIECE)) > 0 && (total += k) <= SHEET_MAX &&
	       ec_sheet_feed(s, (const char *) piece, (size_t) k) == 0 && (ec_poll == NULL || ec_poll()) &&
	       !conn_stop)
		;
	ec_sheet_end(s);
	inflate_close(z);
	free(piece);
}

/* a sheet as it is (a file's, the memory's), fed to the engine a few KB
   at a time with GEM's turn between (one 75 KB sheet was a stretch of a
   second on a stock Falcon) */
static void sheet_pieces(SHEETS *sh, const char *data, long len, const char *url)
{
	ec_stream *s = ec_sheet_begin(sh->d->css, EC_ORIGIN_AUTHOR, url);
	long at = 0, k;
	while (s != NULL && at < len && !conn_stop) {
		k = len - at > DOC_SHEET_PIECE ? DOC_SHEET_PIECE : len - at;
		if (ec_sheet_feed(s, data + at, (size_t) k) != 0 || (ec_poll != NULL && !ec_poll()))
			break;
		at += k;
	}
	ec_sheet_end(s);
}

/* build()'s last try: the page without its own sheets (a page that
   doesn't fit with them, on a 4 MB Falcon: shown plain, the note says so,
   rather than not at all) */
static int build_plain_css;
static int build_last;		/* build()'s second try, its last */

static void sheet_cb(void *ud, int is_link, const char *s, size_t len)
{
	SHEETS *sh = ud;
	char href[1024], url[2048];
	FETCH *f;
	if (build_plain_css)
		return;
	if (!is_link) {
		ec_sheet(sh->d->css, s, len, EC_ORIGIN_AUTHOR);
		return;
	}
	if (conn_stop || len >= sizeof href)
		return;
	memcpy(href, s, len);
	href[len] = 0;
	if (!resolve_enc(sh->base, href, url, sizeof url, doc_enc(sh->d)))
		return;
	f = malloc(sizeof *f);
	if (f == NULL)
		return;
	sh->n++;
	if (!sh->quiet) {
		char host[128], msg[200];
		host_of(url, host, sizeof host);
		if (host[0])
			snprintf(msg, sizeof msg, "%s: stylesheet %d...", host, sh->n);
		else
			snprintf(msg, sizeof msg, "Stylesheet %d...", sh->n);	/* (a file's) */
		phase(sh->b, BRPH_STYLES);
		say(sh->b, "%s", msg);
	}
	fetch_packed = 1;	/* (2 MB as it comes) */
	if (fetch(sh->b, url, sh->base, sh->fresh, "text/css,*/*;q=0.1", 2L << 20, 1, NULL, f) &&
	    (f->status == 0 || (f->status >= 200 && f->status < 300))) {
		/* its url()s from where it came */
		if (f->packed)
			sheet_stream(sh, f, f->url[0] ? f->url : url);
		else
			sheet_pieces(sh, f->data, f->len, f->url[0] ? f->url : url);
	}
	free(f->data);
	free(f);
}

/* a sheet an @import names (the CSS engine's importer): fetched as a
   <link>'s is, its address made absolute against the importing sheet's
   (base) or the page's */
static int import_cb(void *ud, const char *base, const char *href, char **data, size_t *len, char *final,
		     int fsize)
{
	SHEETS *sh = ud;
	char url[2048];
	FETCH *f;
	int ok = 0;
	if (conn_stop || !resolve_enc(base != NULL ? base : sh->base, href, url, sizeof url, doc_enc(sh->d)))
		return 0;
	f = malloc(sizeof *f);
	if (f == NULL)
		return 0;
	sh->n++;
	if (!sh->quiet) {
		char host[128], msg[200];
		host_of(url, host, sizeof host);
		if (host[0])
			snprintf(msg, sizeof msg, "%s: stylesheet %d...", host, sh->n);
		else
			snprintf(msg, sizeof msg, "Stylesheet %d...", sh->n);	/* (a file's) */
		phase(sh->b, BRPH_STYLES);
		say(sh->b, "%s", msg);
	}
	if (fetch(sh->b, url, sh->base, sh->fresh, "text/css,*/*;q=0.1", 2L << 20, 1, NULL, f) &&
	    (f->status == 0 || (f->status >= 200 && f->status < 300)) && f->data != NULL) {
		*data = f->data;
		*len = (size_t) f->len;
		snprintf(final, fsize, "%s", f->url[0] ? f->url : url);
		ok = 1;
	} else {
		free(f->data);
	}
	free(f);
	return ok;
}

static ec_media media_of(const browser *b)
{
	ec_media m;
	m.width = (int32_t) ((int64_t) b->width * 1024 / b->zoom);
	/* the window's page area (vh, a media query's height), in CSS px as
	   the width is: 100vh the window's height (webdriveruniversity.com's
	   footer at the foot of a min-height of calc(100vh - 84px)); 400
	   device px before the window is known */
	m.height = (int32_t) ((int64_t) (b->height > 0 ? b->height : 400) * 1024 / b->zoom);
	m.font_size = 16;
	return m;
}

#ifndef EW_ST
/* a page that loads Tailwind's in-browser compiler (which EWeb leaves
   out: src/js): the sheet it would have written, made by EWeb from the
   page's classes, those its elements have and those an Alpine.js
   :class names in quotes (tw.c; DESIGN.md, Tailwind's utilities made by
   EWeb). After the page's own sheets, as the compiler adds its <style>
   to the end of the head */
static void tw_add(doc *d)
{
	dnode *n = d->root;
	tw_name *v = NULL;
	int k = 0, cap = 0, has = 0;
	char *css;
	size_t len;
	/* its <script> in the head, where Tailwind says to put it: only the
	   head's children looked at, so that every other page costs nothing */
	if (d->html != NULL)
		for (n = d->html->first; n != NULL && !has; n = n->next)
			if (n->type == DN_ELEMENT && n->tag == T_HEAD) {
				dnode *h;
				const char *src;
				for (h = n->first; h != NULL && !has; h = h->next)
					has = h->type == DN_ELEMENT && h->tag == T_SCRIPT &&
					      (src = dn_attr(h, "src")) != NULL && tw_script(src);
			}
	if (!has)
		return;
	n = d->root;
	while (n != NULL) {
		if (n->type == DN_ELEMENT) {
			const char *a;
			int i;
			for (i = 0; i < n->ncls + 2; i++) {
				const char *s;
				size_t l;
				if (i < n->ncls) {
					s = ec_atom_text(n->cls[i], &l);
					if (k == cap) {
						tw_name *p = realloc(v, sizeof *v * (size_t) (cap = cap ? cap * 2 : 512));
						if (p == NULL)
							goto out;
						v = p;
					}
					v[k].s = s;
					v[k++].len = l;
					continue;
				}
				/* :class="{'rotate-90': open}": the words in quotes */
				if ((a = dn_attr(n, i == n->ncls ? ":class" : "x-bind:class")) == NULL)
					continue;
				while ((a = strpbrk(a, "'`")) != NULL) {
					char q = *a++;
					const char *e = strchr(a, q);
					if (e == NULL)
						break;
					while (a < e) {
						const char *w;
						while (a < e && *a == ' ')
							a++;
						w = a;
						while (a < e && *a != ' ')
							a++;
						if (a > w) {
							if (k == cap) {
								tw_name *p = realloc(v, sizeof *v * (size_t) (cap = cap ? cap * 2 : 512));
								if (p == NULL)
									goto out;
								v = p;
							}
							v[k].s = w;
							v[k++].len = (size_t) (a - w);
						}
					}
					a = e + 1;
				}
			}
		}
		if (n->first != NULL) {
			n = n->first;
		} else {
			while (n != NULL && n->next == NULL)
				n = n->parent;
			if (n != NULL)
				n = n->next;
		}
	}
	if ((css = tw_sheet(v, k, &len)) != NULL) {
		ec_sheet(d->css, css, len, EC_ORIGIN_AUTHOR);
		free(css);
	}
out:
	free(v);
}
#endif

/* the page's sheets into its CSS context, in the cascade's order: the
   UA's (when it isn't on the base), the one that hides <noscript> when
   scripts run, the page's in document order (doc_sheets: a <link>'s
   fetched, fresh as fetch() takes it) and the user's (extra_css). What
   they hang on is kept with the document: the widths their media queries
   hold at as they did (at another, br_relayout adds them again) and, with
   scripts, which they were (doc_sheets_key: a script that changes them,
   they are added again) */
static void add_sheets(browser *b, doc *d, const char *base, int fresh, int quiet)
{
	SHEETS sh;
	int stop = conn_stop;
	doc_add_ua(d);
	if (d->scripting)
		ec_sheet(d->css, "noscript { display: none !important }", 37, EC_ORIGIN_UA);
	sh.b = b;
	sh.d = d;
	sh.base = base;
	sh.fresh = fresh;
	sh.n = 0;
	sh.quiet = quiet;
	ec_set_importer(d->css, import_cb, &sh);
	/* a page whose scripts don't run stays as it was parsed: its sheets'
	   rules for names it hasn't are left out (ec_prune) */
	ec_prune(d->css, !d->scripting);
	doc_sheets(d, sheet_cb, &sh);
	ec_set_importer(d->css, NULL, NULL);	/* (sh goes) */
#ifndef EW_ST
	if (!build_plain_css)
		tw_add(d);
#endif
	if (b->extra_css != NULL)
		ec_sheet(d->css, b->extra_css, strlen(b->extra_css), EC_ORIGIN_AUTHOR);
	ec_media_span(d->css, &d->span_lo, &d->span_hi);
	if (conn_stop && !stop) {
		/* stopped while its sheets came: at any other width they are
		   taken again */
		ec_media m = media_of(b);
		d->span_lo = d->span_hi = m.width;
	}
}

/* the page's sheets being added again: its styles are gone meanwhile,
   and a window sized as a sheet comes (GEM's messages come in pf_idle)
   isn't laid out then (br_relayout) */
static int resheeting;

static int unkeep_all(browser *b);

/* the page's sheets added again: for the screen as it is now (another
   width), or as a script changed them. Those fetched before come from
   the cache, those that hold now for the first time over the network.
   What they took is given back first (ec_drop_sheets), so they take what
   they took; when they don't fit even so (a small machine), the pages kept for
   Back go and they are added once more. by_script: a script changed
   them, else the window was sized; the log says which */
static void readd_sheets(browser *b, doc *d, const char *base, int fresh, int quiet, int by_script)
{
	ec_media m = media_of(b);
	int tries;
	resheeting++;
	for (tries = 0; tries < 2; tries++) {
		ec_drop_sheets(d->css);
		ec_set_media(d->css, &m);
		add_sheets(b, d, base, fresh, quiet);
		if (!ec_sheets_short(d->css) || conn_stop || tries > 0 || !unkeep_all(b))
			break;
	}
	if (b->log != NULL) {
		char line[100];
		if (by_script)
			snprintf(line, sizeof line, "sheets added again: a script changed them");
		else
			snprintf(line, sizeof line, "sheets added again: the window %ld CSS px wide", (long) m.width);
		if (ec_sheets_short(d->css))
			str_copy(line + strlen(line), ", short of memory", (long) (sizeof line - strlen(line)));
		b->log(b->ud, line);
	}
	resheeting--;
}

/* ---------------------------------------------------------------- pictures in the layout */

/* the address the page's pictures are resolved against, while it is
   laid out, and the page (its encoding, for their queries) */
static const char *lay_base;
static const doc *lay_doc;
/* the page is fetched anew for its refresh (NAV_REFRESH): its pictures
   are asked for again, as their HTTP freshness says, as browsers do for
   a document made anew (a camera's, a weather map, sent no-store) */
static int lay_recheck;

/* (a url() of the page's CSS: its query in UTF-8, as an external
   sheet's, which the CSS engine has made absolute already; an <img>'s in
   the page's encoding) */
static char *data_url(const char *url, long *len);

static void *image_cb(void *ud, const char *src, int css, int32_t *w, int32_t *h)
{
	browser *b = ud;
	char url[4096];
	ew_img *im;
	if (!b->pictures || lay_base == NULL ||
	    !resolve_enc(lay_base, src, url, sizeof url, css ? NULL : doc_enc(lay_doc)))
		return NULL;
	if (!has_scheme(url, "http") && !has_scheme(url, "https") && !has_scheme(url, "file") &&
	    !has_scheme(url, "data"))
		return NULL;
	im = img_get(url);
	if (im == NULL)
		return NULL;
	if (lay_recheck)
		img_recheck(im);
	if (has_scheme(url, "data") && img_state(im) != IMG_HERE && img_state(im) != IMG_FAILED) {
		/* its bytes are in its address: here now, so that the page is
		   laid out with its size (not laid out again when it comes) */
		long len = 0;
		char *data = data_url(url, &len);
		if (data != NULL)
			img_set_file(im, data, len);
	}
	img_size(im, w, h);
	if (img_ratio(im)) {
		*w = -*w;	/* (proportions alone: LAYOUT_OPT.image) */
		*h = -*h;
	}
	return im;
}

/* a page's inline <svg>: written out as an SVG file (svg_markup) and
   kept as a picture under an address of its own made from it, so that
   it is sized, drawn, kept and dithered as an <img>'s SVG is (and the
   same icon a page shows many times is one picture) */
static void *svg_cb(void *ud, dnode *n, uint32_t color, int32_t *w, int32_t *h)
{
	CODE_PAD((uintptr_t) w == 1, CP_BROWSE_SVG_CB);
	browser *b = ud;
	char key[64];
	size_t len;
	char *m;
	ew_img *im;
	if (!b->pictures || (m = svg_markup(n, color, lay_doc != NULL ? lay_doc->css : NULL, &len)) == NULL)
		return NULL;
	/* (data:, so that the disk cache keeps none of it) */
	snprintf(key, sizeof key, "data:image/svg+xml;eweb=%08lx-%lu", str_hash(m) & 0xffffffffUL, (unsigned long) len);
	im = img_get(key);
	if (im == NULL) {
		free(m);
		return NULL;
	}
	if (img_state(im) != IMG_WAITING) {
		free(m);
		if (img_state(im) == IMG_FAILED)
			return NULL;
	} else if (!img_set_file(im, m, (long) len)) {
		return NULL;
	}
	img_size(im, w, h);
#ifndef EW_ST	/* (the ST edition, frozen) */
	if (img_ratio(im)) {
		*w = -*w;	/* (proportions alone, as image_cb's: LAYOUT_OPT.svg) */
		*h = -*h;
	}
#endif
	return im;
}

static unsigned long ref_serial;

/* each picture a page shows, once: d +1 when it is laid out, -1 when it
   goes */
static void page_imgs(page *p, int d)
{
	long i;
	ew_img *last = NULL;
	if (p == NULL)
		return;
	ref_serial++;
	for (i = 0; i < p->nitems; i++) {
		dl_item *it = &p->items[i];
		long k;
		if (it->type != DL_IMAGE || it->img == last)
			continue;
		/* once a page: earlier items with the same picture */
		for (k = 0; k < i; k++)
			if (p->items[k].type == DL_IMAGE && p->items[k].img == it->img)
				break;
		if (k < i)
			continue;
		last = it->img;
		img_ref(it->img, d);
	}
}

static void pg_free(page *p)
{
	page_imgs(p, -1);
	page_free(p);
}

/* the browsers there are (EWEB.PRG's windows): what each shows is kept */
#define BR_ALL 16
static browser *br_all[BR_ALL];
static int br_n;

static void br_register(browser *b, int on)
{
	int i;
	for (i = 0; i < br_n && br_all[i] != b; i++)
		;
	if (on && i == br_n && br_n < BR_ALL)
		br_all[br_n++] = b;
	else if (!on && i < br_n)
		br_all[i] = br_all[--br_n];
}

static void page_shown_imgs(const page *p)
{
	long i;
	if (p == NULL)
		return;
	for (i = 0; i < p->nitems; i++)
		if (p->items[i].type == DL_IMAGE)
			img_current(p->items[i].img);
}

/* img_size_shown: a page shown (a window's) shows im at w x h */
static int size_shown(const ew_img *im, int32_t w, int32_t h)
{
	CODE_PAD((uintptr_t) im == 1, CP_BROWSE_SIZE_SHOWN);
	int k;
	long i;
	for (k = 0; k < br_n; k++) {
		const page *p = br_all[k]->p;
		for (i = 0; p != NULL && i < p->nitems; i++) {
			const dl_item *d = &p->items[i];
			if (d->type == DL_IMAGE && d->img == im && DL_PIC_W(d) == w && DL_PIC_H(d) == h)
				return 1;
		}
	}
	return 0;
}

/* the pages shown's pictures (b's, and every window's) are those the
   trimming keeps */
static void shown_imgs(const browser *b)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_SHOWN_IMGS);
	int i;
	img_current(NULL);
	page_shown_imgs(b->p);
	for (i = 0; i < br_n; i++)
		if (br_all[i] != b)
			page_shown_imgs(br_all[i]->p);
}

/* ---------------------------------------------------------------- frames */

/* the frames and iframes the page shown has, its own and those in them
   (the top document's: doc.frames), each a document of its own fetched
   after the page as its pictures are (br_pictures_step), not run (a
   frame's scripts don't); laid out in its box by the layout (frame_cb,
   frame_page_cb), which splices its page in (LAYOUT_OPT.frame) */
#ifdef EW_ST
#define FR_MAX 12		/* frames a page has at most */
#else
#define FR_MAX 32
#endif
#define FR_DEPTH 4		/* frames in frames, at most */

enum { FR_NEW, FR_HERE, FR_FAILED };

typedef struct {
	dnode *el;		/* its frame or iframe element; NULL: gone (the frame
				   it was in shows another document) */
	int parent;		/* the frame it is in (an index), -1 the page */
	doc *d;			/* its document, NULL until it has come (or about:blank) */
	char *url;		/* what it shows (after redirects), and what the page */
	char *src;		/* gave it */
	char path[40];		/* which it is, the same each time the page is laid out:
				   its place among its document's frames, in that of the
				   frame it is in ("2", "2.1") */
	char name[64];
	uint8_t state;
	int32_t w, h;		/* its size when last laid out (device px) */
} br_frame;

typedef struct {
	int n;
	br_frame f[FR_MAX];
	doc *dead[FR_MAX];	/* the documents of frames gone, until the page that
				   showed them goes (frames_bury) */
	int ndead;
} br_frames;

static void frames_free(void *x)
{
	br_frames *fs = x;
	int i;
	if (fs == NULL)
		return;
	for (i = 0; i < fs->n; i++) {
		doc_free(fs->f[i].d);
		free(fs->f[i].url);
		free(fs->f[i].src);
	}
	for (i = 0; i < fs->ndead; i++)
		doc_free(fs->dead[i]);
	free(fs);
}

static br_frames *frames_of(doc *d)
{
	if (d->frames == NULL && (d->frames = calloc(1, sizeof(br_frames))) != NULL)
		d->frames_free = frames_free;
	return d->frames;
}

/* while a page is laid out (lay): its frames, the frame whose document is
   being laid out (-1 the page's own), the options, and the frames'
   addresses wanted (a history entry's, BR_ENTRY.frames; NULL as the page
   has them) */
static br_frames *lay_fr;
static doc *lay_top;		/* (whose frames: made when the first is met) */
static int lay_in = -1;
static const LAYOUT_OPT *lay_o;
static const char *fr_want;

static void base_of(const browser *b, const doc *d, const char *url, char *out, int size);

/* the url line PATH has in a history entry's frames, into out: 0 none */
static int frames_lookup(const char *state, const char *path, char *out, int size)
{
	size_t pl = strlen(path);
	const char *s = state;
	while (s != NULL && *s) {
		const char *e = strchr(s, '\n');
		size_t n = e != NULL ? (size_t) (e - s) : strlen(s);
		if (n > pl && memcmp(s, path, pl) == 0 && s[pl] == ' ') {
			size_t u = n - pl - 1;
			if (u >= (size_t) size)
				return 0;
			memcpy(out, s + pl + 1, u);
			out[u] = 0;
			return 1;
		}
		s = e != NULL ? e + 1 : NULL;
	}
	return 0;
}

/* the frames' addresses now, for a history entry: NULL none (or out of memory) */
static char *frames_state(const doc *d)
{
	const br_frames *fs = d != NULL ? d->frames : NULL;
	SBUF s;
	int i;
	if (fs == NULL || fs->n == 0)
		return NULL;
	sb_init(&s);
	for (i = 0; i < fs->n; i++)
		if (fs->f[i].el != NULL && fs->f[i].url != NULL) {
			sb_adds(&s, fs->f[i].path);
			sb_adds(&s, " ");
			sb_adds(&s, fs->f[i].url);
			sb_adds(&s, "\n");
		}
	return s.len > 0 ? sb_steal(&s) : (sb_free(&s), (char *) NULL);
}

/* a frame or iframe of the document being laid out: its record (made the
   first time: its address from src, srcdoc, or the history entry's) */
static int frame_cb(void *ud, dnode *n)
{
	br_frames *fs = lay_fr;
	br_frame *f;
	const dnode *top = n;
	dnode *k;
	int i, depth = 0, ord = 0;
	char url[4096];
	const char *v;
	if (fs == NULL && lay_top != NULL)
		fs = lay_fr = frames_of(lay_top);
	if (fs == NULL)
		return 0;
	for (i = 0; i < fs->n; i++)
		if (fs->f[i].el == n)
			return i + 1;
	for (i = lay_in; i >= 0; i = fs->f[i].parent)
		depth++;
	if (depth >= FR_DEPTH || fs->n >= FR_MAX)
		return 0;
	/* its place among its document's frames, in tree order */
	while (top->parent != NULL)
		top = top->parent;
	for (k = (dnode *) top; k != NULL && k != n;) {
		if (k->type == DN_ELEMENT && (k->tag == T_FRAME || k->tag == T_IFRAME) && k->ns == DN_NS_HTML)
			ord++;
		if (k->first != NULL) {
			k = k->first;
		} else {
			while (k != NULL && k->next == NULL)
				k = k->parent;
			if (k != NULL)
				k = k->next;
		}
	}
	f = &fs->f[fs->n];
	memset(f, 0, sizeof *f);
	f->el = n;
	f->parent = lay_in;
	if (lay_in >= 0) {
		char up[sizeof f->path];
		str_copy(up, fs->f[lay_in].path, sizeof up);
		snprintf(f->path, sizeof f->path, "%.30s.%d", up, ord);
	} else
		snprintf(f->path, sizeof f->path, "%d", ord);
	if ((v = dn_attr(n, "name")) != NULL)
		str_copy(f->name, v, sizeof f->name);
	if (n->tag == T_IFRAME && dn_attr(n, "srcdoc") != NULL)
		str_copy(url, "about:srcdoc", sizeof url);
	else if ((v = dn_attr(n, "src")) == NULL || *v == 0 || lay_base == NULL ||
		 !resolve_enc(lay_base, v, url, sizeof url, doc_enc(lay_doc)))
		str_copy(url, "about:blank", sizeof url);
	f->src = str_ndup(url, (long) strlen(url));
	if (fr_want != NULL)
		frames_lookup(fr_want, f->path, url, sizeof url);
	/* not the page itself again, nor a frame it is in (a page in a frame
	   of itself, without end) */
	for (i = lay_in; i >= 0; i = fs->f[i].parent)
		if (fs->f[i].url != NULL && same_but_fragment(fs->f[i].url, url))
			str_copy(url, "about:blank", sizeof url);
	if (lay_in < 0 && lay_base != NULL && same_but_fragment(lay_base, url))
		str_copy(url, "about:blank", sizeof url);
	f->url = str_ndup(url, (long) strlen(url));
	if (f->url == NULL || f->src == NULL) {
		free(f->url);
		free(f->src);
		return 0;
	}
	f->state = strcmp(url, "about:blank") == 0 ? FR_HERE : FR_NEW;
	return ++fs->n;
}

/* frame id's document laid out w x h (its links made absolute: the page's
   are resolved against the page's address, a frame's against its own) */
static page *frame_page_cb(void *ud, int id, int32_t w, int32_t h)
{
	browser *b = ud;
	br_frames *fs = lay_fr;
	br_frame *f;
	LAYOUT_OPT o;
	page *p;
	char base[4096], url[4096];
	const char *sb = lay_base;
	const doc *sd = lay_doc;
	int si = lay_in, i;
	if (fs == NULL || id < 1 || id > fs->n || lay_o == NULL)
		return NULL;
	f = &fs->f[id - 1];
	f->w = w;
	f->h = h;
	if (f->d == NULL)
		return NULL;
	base_of(b, f->d, f->url, base, sizeof base);
	o = *lay_o;
	o.width = w;
	o.height = h;
	o.was = NULL;		/* (its boxes' scrolling: the page's, which has them) */
	o.share_text = 0;	/* (its document may go before the page it is spliced into) */
	lay_base = base;
	lay_doc = f->d;
	lay_in = id - 1;
	p = layout_page(f->d, &o);
	lay_base = sb;
	lay_doc = sd;
	lay_in = si;
	for (i = 0; p != NULL && i < p->nlinks; i++)
		if (resolve_enc(base, p->links[i], url, sizeof url, doc_enc(f->d)))
			page_set_link(p, i, url);
	return p;
}

/* the document laid out at the browser's width and zoom, its pictures
   resolved against base */
static page *lay(browser *b, doc *d, const char *base)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_LAY);
	LAYOUT_OPT o;
	page *p;
	font_retry();	/* (a face short of memory at the last page's peak) */
	memset(&o, 0, sizeof o);
	o.width = b->width;
	o.zoom = b->zoom;
	o.text = b->text;
#ifndef EW_ST
	o.wide_sans = (uint8_t) (b->wide_sans != 0);
#endif
	o.sbar = b->sbar;
	o.sbar_h = b->sbar_h;
	o.height = b->height;
	o.image = image_cb;
	o.svg = svg_cb;
	o.frame = frame_cb;
	o.frame_page = frame_page_cb;
	o.ud = b;
	o.was = b->p;		/* (the page shown: its boxes scrolled, when it is d's) */
#ifndef EW_ST
	o.share_text = 1;	/* (the page goes with its document: pg_free, then doc_free) */
#endif
	lay_base = base;
	lay_doc = d;
	lay_fr = d->frames;
	lay_top = d;
	lay_in = -1;
	lay_o = &o;
	p = layout_page(d, &o);
	lay_base = NULL;
	lay_doc = NULL;
	lay_fr = NULL;
	lay_top = NULL;
	lay_o = NULL;
	page_imgs(p, 1);
	return p;
}

/* the address a document's links and pictures are resolved against */
static void base_of(const browser *b, const doc *d, const char *url, char *out, int size)
{
	if (d == NULL || d->base[0] == 0 || !resolve_enc(url, d->base, out, size, doc_enc(d)))
		str_copy(out, url, size);
}

static void unkeep(BR_ENTRY *e);

/* the pages kept for Back given back: 1 when there was one */
static int unkeep_all(browser *b)
{
	int i, freed = 0;
	for (i = 0; i < b->nhist; i++)
		if (b->hist[i].p != NULL) {
			unkeep(&b->hist[i]);
			freed = 1;
		}
	return freed;
}

/* all that, and the pictures not in use and the fonts' glyphs (read
   again when drawn), but not the page shown; 1 when a kept page went */
static int shed(browser *b)
{
	int freed = unkeep_all(b);
	img_clear();
	font_drop();
	if (br_shed != NULL)
		br_shed();
	return freed;
}

/* memory for a page that didn't fit (a small machine): the load's
   preview, the pages kept for Back and the one shown go, its source with
   it (a page loaded again had it twice), and the pictures not in use; 1
   when something was given back */
static int make_room(browser *b)
{
	int freed = 0;
	if (b->pv_p != NULL) {
		preview_drop(b);
		freed = 1;
	}
	if (b->p != NULL) {
		pg_free(b->p);
		doc_free(b->d);
		b->p = NULL;
		b->d = NULL;
		freed = 1;
	}
	if (b->src != NULL) {
		free(b->src);
		b->src = NULL;
		b->src_len = 0;
		freed = 1;
	}
	return shed(b) || freed;
}

/* font_room: a face short of memory as a page is laid out or drawn: the
   pages kept for Back in every window and the pictures not in use given
   back (not the fonts' glyphs or the kept screen: in use as it draws) */
static int font_room_cb(void)
{
	int i, freed = 0;
	for (i = 0; i < br_n; i++)
		freed |= unkeep_all(br_all[i]);
	img_clear();
	return freed;
}

/* http_room while a page is opened: room made in its browser (the page
   shown goes too, as for one that didn't fit), and said so for the
   load's end (room_gone) */
static browser *room_b;
static int room_gone;

static int room_cb(void)
{
	if (room_b == NULL || !make_room(room_b))
		return 0;
	room_gone = 1;
	return 1;
}

/* ---------------------------------------------------------------- visited links */

/* d's links marked visited or not (visited.c) before it is styled, when
   the history has changed since: how many changed (dry: only counted).
   Not on a page whose scripts run, which could read it (CSS Selectors 4,
   8.2): its links stay as if not visited; nor on EWeb's own pages */
static long mark_links(doc *d, const char *base, int dry)
{
	long k;
	if (has_scheme(base, "about") || d->marked == hg_changes + 1 ||
	    (d->marked == 0 && (d->js != NULL || hg_count() == 0)))
		return 0;
	k = d->js != NULL ? doc_mark_links(d, NULL, NULL, dry) : vis_mark(d, base, doc_enc(d), file_resolve, dry);
	if (k < 0)
		return 0;	/* (out of memory: as they were) */
	if (!dry)
		d->marked = hg_changes + 1;
	return k;
}

static int select_doc(doc *d, const char *base)
{
	mark_links(d, base, 0);
	return doc_select(d);
}

static int build1(browser *b, const char *data, long len, const char *charset, const char *url, int fresh,
		  doc **dout, page **pout);
static void preview(browser *b, const char *data, long len, long whole, const char *charset, const char *url);

/* the next build is a text file's (text/plain): its bytes are the text */
static int build_plain;
#ifndef EW_ST
static int as_source;	/* load_post: a view-source: address, the answer shown as its text */
#else
#define as_source 0
#endif

int br_building;
unsigned long br_translation_runs;

/* the source made into a page (doc styled and laid out): 1, or 0 when
   out of memory or stopped while fetching its sheets. Out of memory, the
   pages kept go and it is tried once more. charset: the encoding chosen
   by hand, else the HTTP answer's, else NULL (the page's own) */
static int gem_turn(void);
static int build_turn(int what);
static int turn_now;		/* gem_turn's next call a turn, however soon */

/* the source build may give back once it is parsed (a fetched page's,
   f->data, its caller's), and whether it did: on the second try, when the
   page didn't fit, the page gives its source back once it can't be parsed
   again, for the styling and the layout (BIG.HTM's 131 KB on a stock 4 MB
   Falcon under NVDI); Save page as and Encoding are then greyed for it, as
   for any page without its source */
static const char *build_may_free;
static int build_freed, build_dropping;
static long cost(long src_len);
static int make_room(browser *b);

static int build(browser *b, const char *data, long len, const char *charset, const char *url, int fresh,
		 doc **dout, page **pout)
{
	int r;
#if !defined EW_ST && defined BR_BUILD_PAD
	if (len < -30000)	/* (never: BR_BUILD_PAD, the Makefile) */
		__asm__ __volatile__(".skip " BR_BUILD_PAD);
#endif
	build_freed = 0;
	/* (a long page: the window kept alive meanwhile, and Esc stops it) */
	doc_poll = build_turn;
	ec_poll = gem_turn;
	font_poll = gem_turn;
#ifndef EW_ST
	/* a page that won't fit beside the one shown, by its cost, in all the
	   ST RAM free at the start (8 x br_keep_max where there is no TT
	   RAM): the room made before the first try, not after it failed (a
	   stock 4 MB Falcon reloading BIG.HTM made it twice, 6 s more); and
	   one bigger than all of it gives its source back on that try, which
	   is then the only one (BIG.HTM under NVDI was laid out twice, 12 s) */
	/* nor one whose room beside the page shown, which won't be kept for
	   Back anyway, is less than twice its cost (the heap's and TOS's free
	   blocks, br_room): whether it fitted was the blocks' chance, the
	   sample page after the news page on a 4 MB Falcon under NVDI made
	   once in one run and twice in the next, 465 ms or 910 (1.40) */
	if (data != NULL && data == build_may_free &&
	    (cost(len) + (b->d != NULL ? 2 * doc_mem(b->d) : 0) > 8 * br_keep_max ||
	     (b->d != NULL && br_room != NULL && cost(b->src_len) > br_keep_max / (br_n > 1 ? br_n : 1) &&
	      br_room() < 2 * cost(len)))) {
		/* (as big a display list as the page shown's taken in its place,
		   for this one's: BIG.HTM loaded again found none in one block
		   once the parse had cut into it) */
		long kept = b->p != NULL ? b->p->cap : 0;
		make_room(b);
		layout_keep_list(kept);
		build_dropping = cost(len) > 8 * br_keep_max;
	}
#endif
	r = build1(b, data, len, charset, url, fresh, dout, pout);
	build_dropping = 0;
	if (!r && !conn_stop && !build_freed) {
		/* (a turn before and after what is given back: a page that
		   didn't fit on a 4 MB Falcon under NVDI was 300 ms in one,
		   its layout's freeing and this; the hub, 2 Nov 2026) */
		turn_now = 1;
		gem_turn();
#ifndef EW_ST
		layout_fit_list(0);
#endif
		/* (a second try too where nothing else went but the source
		   can: the first page of a start, nothing shown before it) */
#ifdef EW_ST
		if (make_room(b)) {
#else
		if (make_room(b) | (data != NULL && data == build_may_free)) {
#endif
			turn_now = 1;
			gem_turn();
#ifndef EW_ST
			build_dropping = data == build_may_free;
#endif
			build_last = 1;
			r = build1(b, data, len, charset, url, fresh, dout, pout);
			build_last = 0;
			build_dropping = 0;
		}
	}
	build_may_free = NULL;
#ifndef EW_ST
	layout_fit_list(0);
#endif
	doc_poll = NULL;
	ec_poll = NULL;
	font_poll = NULL;
	br_building = 0;
	return r;
}

/* a page's relayout for a picture or a frame come (br_pictures_step):
   GEM's turn meanwhile, as when a page is made, so that the window is
   alive and Esc or a key stops it (it is done again after); demozoo.org
   and the news page on a stock Falcon took 3.5 and 7.6 s without, the
   news page 39 s on an ST, 27 Oct 2026 */
static int pic_turns;
int br_pic_again;

static page *lay_turns(browser *b, doc *d, const char *base)
{
	page *p;
	if (!pic_turns)
		return lay(b, d, base);
	doc_poll = build_turn;
	ec_poll = gem_turn;
	font_poll = gem_turn;
	p = lay(b, d, base);
	doc_poll = NULL;
	ec_poll = NULL;
	font_poll = NULL;
	return p;
}

#ifndef EW_ST
/* a page made without its scripts that looks as though it needs them:
   hardly any text shown (a page its scripts write), or its text says so
   ("enable JavaScript", "JavaScript is required", a <noscript>'s) */
static int wants_scripts(const page *p)
{
	static const char *const asks[] = { "enabl", "requir", "need", "turn on", "activat", "allow", "switch on" };
	long i, shown = 0;
	for (i = 0; i < p->nitems; i++) {
		const dl_item *it = &p->items[i];
		uint32_t k;
		if (it->type != DL_TEXT || it->text == NULL)
			continue;
		shown += it->len;
		for (k = 0; k + 10 <= it->len; k++) {
			size_t j;
			if ((it->text[k] | 0x20) != 'j' || strncasecmp(it->text + k, "javascript", 10) != 0)
				continue;
			/* a word asking for it in the same run */
			for (j = 0; j < sizeof asks / sizeof asks[0]; j++) {
				size_t al = strlen(asks[j]);
				uint32_t m;
				for (m = 0; m + al <= it->len; m++)
					if (strncasecmp(it->text + m, asks[j], al) == 0)
						return 1;
			}
		}
	}
	return shown < 200;
}
#endif

static int build1(browser *b, const char *data, long len, const char *charset, const char *url, int fresh,
		  doc **dout, page **pout)
{
	ec_media m = media_of(b);
	doc *d;
	page *p;
	char base[4096];

	unsigned long t = pf_ms(), t_sheets;
	/* (a page a script opened and wrote: its opener's site) */
	const char *site = build_opener != NULL && !strcmp(url, "about:blank") ? build_opener : url;
	int scripts = br_scripts_for(b, site), again = 0;
	html_opts o;

	b->note[0] = 0;
	b->needs_scripts = 0;
	if (b->pv_p != NULL && !pv_room(len))
		preview_drop(b);	/* (made as it came: the whole page wouldn't fit beside it) */
#ifndef EW_ST
parse:
#endif
	phase(b, BRPH_BUILD);
	say(b, "%s", "Reading the page...");
	br_building = BRB_PARSE;
	turn_now = 1;		/* (what came before, the fetch or EWeb's own page made, one stretch with the parse's start: a turn between) */
	gem_turn();
	MARK("page: parse");
	memset(&o, 0, sizeof o);
	o.charset = charset && *charset ? charset : NULL;
	o.fallback = br_fallback(url);
	o.plaintext = build_plain;
	o.scripting = scripts;
	o.drop_scripts = !scripts;
	d = doc_parse_opts(data, (size_t) len, &o, &m);
	if (d == NULL)
		return 0;
	ec_set_resolver(d->css, resolve);
	b->ms_parse = pf_ms() - t;
	if (d->base[0] == 0 || !resolve_enc(site, d->base, base, sizeof base, doc_enc(d)))
		str_copy(base, site, sizeof base);
	turn_now = 1;		/* (the parse's end and the sheets' start were one stretch: 115 ms of a stock Falcon for the news page) */
	gem_turn();
	t_sheets = pf_ms();
	MARK("page: sheets");
	/* <noscript> is shown when scripts aren't run (the HTML Standard's
	   rendering: hidden only with scripting): d->scripting */
	add_sheets(b, d, base, again ? 0 : fresh, 0);
	if (ec_sheets_short(d->css) && !conn_stop && make_room(b)) {
		/* (rules of its sheets left out for want of memory: room made
		   as for a page that didn't fit, the page shown, the pages
		   kept for Back, the pictures not in use and the fonts' glyphs
		   given back (only the first two, 1.16: the news page under
		   NVDI on a stock 4 MB Falcon came with its sheet short), and
		   the sheets added once more, as readd_sheets does; from the
		   cache) */
		ec_drop_sheets(d->css);
		add_sheets(b, d, base, 0, 1);
	}
	if (ec_sheets_short(d->css))
		snprintf(b->note, sizeof b->note, "%s", "Not enough memory for all of this page's styles.");
	t = pf_ms();
	b->ms_fetch += t - t_sheets;		/* the stylesheets came meanwhile */
	/* a long page: its start shown while the whole is styled and laid out */
	if (len > PV_BIG && !scripts && !build_plain && !conn_stop)
		preview(b, data, len, len, charset, url);
#ifndef EW_ST
	if (scripts && !conn_stop && doc_has_scripts(d) && !js_available()) {
		/* EWEBJS.OVL couldn't be loaded (only a page with scripts has it
		   loaded): the page as with its scripts off, and the note says why */
		snprintf(b->note, sizeof b->note, "Its scripts didn't run: %s %s",
#ifdef __mcoldfire__
			 "EWEBJSFB.OVL",
#else
			 "EWEBJS.OVL",
#endif
			 js_problem());
		doc_free(d);
		scripts = 0;
		again = 1;
		t = pf_ms();
		goto parse;
	}
	if (scripts && !conn_stop) {
		js_host h;
		int r;
		unsigned long ms;
		long bytes;
		say(b, "%s", "Running the page's scripts...");
		js_host_of(b, &h);
		js_doc = d;
		br_building = BRB_SCRIPT;
		r = js_page(d, url, base, &h);
		br_building = BRB_PARSE;
		js_doc = NULL;
		js_stats(d, &ms, &bytes);
		if (conn_stop) {
			/* Esc (while a big script was compiled): stopped, as a
			   page stopped while it is read */
			doc_free(d);
			return 0;
		}
		if (r == JS_TOO_MUCH || r == JS_NO_MEMORY) {
			/* over the budget: the page as it is without them (and,
			   on every site, the site's next pages without them) */
			if (r == JS_TOO_MUCH && b->script_mode == 2) {
				br_scripts_too_much(b, url);
				snprintf(b->note, sizeof b->note, "%s",
					 "Its scripts were too much for EWeb: this site is shown without them.");
			} else {
				snprintf(b->note, sizeof b->note, "%s",
					 r == JS_TOO_MUCH ? "Its scripts were too much for EWeb: shown without them." :
					 "No memory for its scripts: shown without them.");
			}
			if (b->log != NULL) {
				char line[120];
				snprintf(line, sizeof line, "scripts too much ms %lu bytes %ld", ms, bytes);
				b->log(b->ud, line);
			}
			doc_free(d);
			scripts = 0;
			again = 1;
			t = pf_ms();
			goto parse;
		}
		if (r == JS_DONE) {
			if (b->log != NULL) {
				char line[120];
				snprintf(line, sizeof line, "scripts ran ms %lu bytes %ld", ms, bytes);
				b->log(b->ud, line);
			}
			doc_refresh(d);
			js_changed(d);
			/* its scripts changed its sheets (a handler that made a
			   <link>'s media all or its rel stylesheet as it loaded,
			   a <style> added): taken again, those fetched from the
			   cache */
			if (doc_sheets_key(d) != d->sheets_key)
				readd_sheets(b, d, base, fresh == 2 ? 2 : 0, 0, 1);
		}
		t = pf_ms();
	}
#endif
	if (build_dropping) {
		/* parsed for the last time (a page is parsed again only above,
		   for its scripts): its source given back for the styling and
		   the layout (build_may_free: the caller's to forget) */
		free((char *) data);
		data = NULL;
		build_freed = 1;
		build_dropping = 0;
	}
#ifndef EW_ST
	layout_fit_list((long) d->elements);
#endif
	phase(b, BRPH_BUILD);
	say(b, "%s", "Laying the page out...");
	br_building = BRB_STYLE;
	turn_now = 1;		/* (the parse's end and the styling's start were one stretch: 120 ms of a stock Falcon for the news page) */
	gem_turn();
	MARK("page: style");
	p = NULL;
	for (;;) {
		int styled = select_doc(d, base) >= 0;
		b->ms_style = pf_ms() - t;
		t = pf_ms();
		br_building = BRB_LAYOUT;
		MARK("page: layout");
		p = styled ? lay(b, d, base) : NULL;
		while (p != NULL && p->opt.width != b->width && !conn_stop) {
			/* (the window sized meanwhile: br_relayout left it for this) */
			pg_free(p);
			p = lay(b, d, base);
		}
		b->ms_layout = pf_ms() - t;
		if (p != NULL || conn_stop || !build_last || build_plain_css)
			break;
		/* out of memory styling or laying it out with its sheets, on the
		   last try (the news page on a 4 MB Falcon under NVDI at 256
		   colours): styled again without them, a plain page and the note
		   (as decided), never "EWeb can't show this page" for a page
		   that fits so; parsed once, its source may be gone */
		build_plain_css = 1;
		ec_drop_sheets(d->css);
		add_sheets(b, d, base, 0, 1);
		snprintf(b->note, sizeof b->note, "%s", "Not enough memory for all of this page's styles.");
		br_building = BRB_STYLE;
		MARK("page: style, plain");
		t = pf_ms();
	}
	build_plain_css = 0;
	if (p == NULL) {
		/* out of memory styling it or laying it out (a small machine):
		   not a page with no styles, which lays out to nothing */
		doc_free(d);
		return 0;
	}
	/* a turn before it is shown, whenever the last was: the layout's end
	   and the page's showing (its title, bars, sliders) were one stretch,
	   0.2 to 0.28 s of a stock Falcon (the guidelines' Speed) */
	turn_now = 1;
	gem_turn();
	MARK("page: made");
	js_set_page(d, p);
#ifndef EW_ST
	if (!scripts && b->scripts && !build_plain && doc_has_scripts(d) && wants_scripts(p)) {
		b->needs_scripts = 1;
		if (b->note[0] == 0)
			snprintf(b->note, sizeof b->note, "%s", BR_SCRIPTS_NOTE);
	}
#endif
	*dout = d;
	*pout = p;
	return 1;
}

/* ---------------------------------------------------------------- a frame's document */

static int picture_page(SBUF *s, FETCH *f, int anew);

/* a frame's source made a document, styled for the frame's width: no
   scripts (a frame's don't run), its sheets fetched as a page's are */
static doc *frame_doc(browser *b, const br_frame *f, const char *data, long len, const char *charset,
		      const char *url, int plain)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_FRAME_DOC);
	int32_t w = b->width;
	html_opts o;
	ec_media m;
	doc *d;
	char base[4096];
	if (f->w > 0)
		b->width = f->w;	/* (its media queries: the frame's width) */
	m = media_of(b);
	memset(&o, 0, sizeof o);
	o.charset = charset && *charset ? charset : NULL;
	o.fallback = br_fallback(url);
	o.plaintext = plain;
	o.drop_scripts = 1;		/* (a frame's run none) */
#ifndef EW_ST
	/* one with no script of its own, where its site's scripts would
	   run: as a page whose scripts ran, its <noscript>s hidden (nothing
	   is lost, as it has none to run: docs.dev-docs.org's main frame,
	   "This site requires JavaScript!") */
	if (!plain && br_scripts_for(b, url)) {
		long k;
		for (k = 0; k + 7 <= len; k++)
			if (data[k] == '<' && (data[k + 1] | 32) == 's' && (data[k + 2] | 32) == 'c' &&
			    (data[k + 3] | 32) == 'r' && (data[k + 4] | 32) == 'i' && (data[k + 5] | 32) == 'p' &&
			    (data[k + 6] | 32) == 't')
				break;
		o.scripting = k + 7 > len;
	}
#endif
	br_building = BRB_PARSE;
	doc_poll = build_turn;
	ec_poll = gem_turn;
	font_poll = gem_turn;
	d = doc_parse_opts(data, (size_t) len, &o, &m);
	if (d != NULL) {
		ec_set_resolver(d->css, resolve);
		if (d->base[0] == 0 || !resolve_enc(url, d->base, base, sizeof base, doc_enc(d)))
			str_copy(base, url, sizeof base);
		add_sheets(b, d, base, 0, 1);
		br_building = BRB_STYLE;
		if (conn_stop || select_doc(d, base) < 0) {
			doc_free(d);
			d = NULL;
		}
	}
	doc_poll = NULL;
	ec_poll = NULL;
	font_poll = NULL;
	br_building = 0;
	b->width = w;
	return d;
}

/* frame k of the page shown's frames given another document (NULL none):
   the frames in it are gone, and its old document and theirs kept until
   the page that shows them goes (frames_bury) */
static void frame_set(br_frames *fs, int k, doc *d)
{
	int i, j;
	if (fs->f[k].d != NULL && fs->ndead < FR_MAX)
		fs->dead[fs->ndead++] = fs->f[k].d;
	else
		doc_free(fs->f[k].d);	/* (as many as can be: the page shown is laid out at once) */
	fs->f[k].d = d;
	for (i = 0; i < fs->n; i++) {
		for (j = fs->f[i].parent; j >= 0 && j != k; j = fs->f[j].parent)
			;
		if (j == k && fs->f[i].el != NULL) {
			fs->f[i].el = NULL;
			if (fs->f[i].d != NULL && fs->ndead < FR_MAX)
				fs->dead[fs->ndead++] = fs->f[i].d;
			else
				doc_free(fs->f[i].d);
			fs->f[i].d = NULL;
		}
	}
}

/* the page shown laid out again without them: the old documents go */
static void frames_bury(br_frames *fs)
{
	while (fs != NULL && fs->ndead > 0)
		doc_free(fs->dead[--fs->ndead]);
}

/* frame k of the page shown (b->d's) fetched and made a document: what
   its address brings (a page, a text file, a picture; else EWeb's own
   page saying why), a form sent to it (post), fresh as fetch() takes it.
   1 done (b->p is to be laid out again), 0 stopped (Esc): as it was */
static int frame_load(browser *b, int k, const FSUBMIT *post, int fresh)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_FRAME_LOAD);
	br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	br_frame *f;
	FETCH *fe;
	SBUF src;
	doc *d = NULL;
	char host[128];
	int r, own = 0;
	unsigned long t0 = pf_ms();
	if (fs == NULL || k < 0 || k >= fs->n || fs->f[k].el == NULL)
		return 0;
	f = &fs->f[k];
	sb_init(&src);
	if (strcmp(f->url, "about:srcdoc") == 0) {
		const char *t = dn_attr(f->el, "srcdoc");
		sb_adds(&src, t != NULL ? t : "");
		d = frame_doc(b, f, src.s != NULL ? src.s : "", src.len, "utf-8", f->url, 0);
	} else if (has_scheme(f->url, "about") || has_scheme(f->url, "javascript") || has_scheme(f->url, "data") ||
		   has_scheme(f->url, "mailto")) {
		/* (not can_open, whose alert is for a page: a secure frame
		   without TLS or the gateway says so in its box) */
		f->state = FR_HERE;	/* (nothing to show) */
		frame_set(fs, k, NULL);
		sb_free(&src);
		return 1;
	} else {
		if ((fe = malloc(sizeof *fe)) == NULL)
			return 0;
		host_of(f->url, host, sizeof host);
		say(b, "Opening %s...", host);
		conn_stop = 0;
		r = fetch(b, f->url, b->url, fresh, NULL, 0, 1, post, fe);
		if (!r && conn_stop) {
			free(fe);
			return 0;
		}
		if (!r) {
			error_page(&src, f->url, "EWeb can't open this frame", fe->err, NULL);
			own = 1;
		} else if (fe->mime[0] == 0 || strcmp(fe->mime, "text/html") == 0 ||
			   strcmp(fe->mime, "application/xhtml+xml") == 0) {
			char *u = str_ndup(fe->url, (long) strlen(fe->url));
			if (u != NULL) {
				free(f->url);
				f->url = u;
			}
			d = frame_doc(b, f, fe->data, fe->len, fe->charset, f->url, 0);
			hg_add(f->url, d != NULL ? d->title : "", ck_now());
		} else if (strncmp(fe->mime, "text/", 5) == 0) {
			d = frame_doc(b, f, fe->data, fe->len, fe->charset, fe->url, 1);
		} else if (b->pictures && picture_page(&src, fe, 0)) {
			own = 1;
		} else {
			char why[200];
			snprintf(why, sizeof why, "This is %s (%ld bytes): EWeb shows web pages, text and pictures in a frame.",
				 fe->mime, fe->len);
			error_page(&src, fe->url, "EWeb can't show this in a frame", why, NULL);
			own = 1;
		}
		if (own && !conn_stop)
			d = frame_doc(b, f, src.s != NULL ? src.s : "", src.len, "utf-8", fe->url, 0);
		free(fe->data);
		free(fe);
	}
	sb_free(&src);
	if (d == NULL && conn_stop)
		return 0;
	f->state = d != NULL ? FR_HERE : FR_FAILED;
	frame_set(fs, k, d);
	if (b->log != NULL) {
		/* (its address without its query: the log has none, 7.3) */
		char line[200];
		snprintf(line, sizeof line, "frame %.*s %s ms %lu", (int) (strcspn(f->url, "?") < 150 ? strcspn(f->url, "?") : 150),
			 f->url, d != NULL ? "shown" : "failed", pf_ms() - t0);
		b->log(b->ud, line);
	}
	return 1;
}

/* ---------------------------------------------------------------- pages kept for Back */

long br_keep_max = 16L << 20;
long (*br_room)(void);
#ifndef EW_ST
long js_max_memory = JS_MAX_MEMORY;	/* (js.h: set by ui/main.c's mem_limits) */
#endif

static void unkeep(BR_ENTRY *e)
{
	if (e->p != NULL)
		pg_free(e->p);
	if (e->d != NULL)
		doc_free(e->d);
	free(e->security);
	free(e->charset);
	free(e->src);
	e->p = NULL;
	e->d = NULL;
	e->security = NULL;
	e->charset = NULL;
	e->src = NULL;
	e->src_len = 0;
}

/* what a page laid out keeps, roughly: its tree, styles and display list
   (about eight times its source, on the page set), and the source */
static long cost(long src_len)
{
	return 9 * src_len + 65536L;
}

/* the kept pages within br_keep_max: those farthest from the one shown go
   first */
static void keep_trim(browser *b)
{
	for (;;) {
		long total = 0;
		int i, far = -1, fd = -1;
		for (i = 0; i < b->nhist; i++) {
			if (b->hist[i].p == NULL)
				continue;
			total += cost(b->hist[i].src_len);
			if ((i > b->cur ? i - b->cur : b->cur - i) > fd) {
				fd = i > b->cur ? i - b->cur : b->cur - i;
				far = i;
			}
		}
		if (total <= br_keep_max / (br_n > 1 ? br_n : 1) || far < 0)
			return;		/* (each window's history its share) */
		unkeep(&b->hist[far]);
	}
}

/* the page shown goes to its history entry, to come back at once */
static void keep_shown(browser *b)
{
	BR_ENTRY *e;
	/* (EWeb's own pages are made again, as they are then: the history
	   or the bookmarks may have changed) */
	if (b->p == NULL || b->at < 0 || b->at >= b->nhist || cost(b->src_len) > br_keep_max ||
	    has_scheme(b->url, "about")) {
		if (b->p != NULL)
			pg_free(b->p);
		if (b->d != NULL)
			doc_free(b->d);
		free(b->src);
	} else {
		e = &b->hist[b->at];
		unkeep(e);
		e->d = b->d;
		e->p = b->p;
		e->src = b->src;
		e->src_len = b->src_len;
		str_copy(e->mime, b->mime, sizeof e->mime);
		e->status = b->status;
		e->security = str_ndup(b->security, (long) strlen(b->security));
		e->charset = b->charset[0] ? str_ndup(b->charset, (long) strlen(b->charset)) : NULL;
	}
	b->d = NULL;
	b->p = NULL;
	b->src = NULL;
	b->at = -1;
}

/* keep: the page shown stays in its history entry (a new page, or one
   from the history); else it goes (a reload) */
static void show(browser *b, doc *d, page *p, const char *url, const char *security, int status, int keep)
{
	if (keep) {
		keep_shown(b);
	} else {
		if (b->p != NULL)
			pg_free(b->p);
		if (b->d != NULL)
			doc_free(b->d);
		free(b->src);
		b->src = NULL;
	}
	b->d = d;
	b->p = p;
	b->shows++;
	js_set_page(d, p);
	b->pic_stopped = 0;
	b->pic_relayout = b->relink = 0;
	b->pic_laid = b->pic_lay_ms = 0;
	b->pic_n = b->pic_done = 0;
	shown_imgs(b);
	img_trim();
	str_copy(b->url, url, sizeof b->url);
	str_copy(b->title, d->title, sizeof b->title);
	str_copy(b->security, security ? security : "", sizeof b->security);
	b->status = status;
}

static void hist_push(browser *b, const char *url)
{
	int i;
	char *u = str_ndup(url, (long) strlen(url));
	if (u == NULL)
		return;
	/* what was ahead goes */
	for (i = b->cur + 1; i < b->nhist; i++) {
		free(b->hist[i].url);
		free(b->hist[i].frames);
		unkeep(&b->hist[i]);
	}
	b->nhist = b->cur + 1;
	if (b->nhist == BR_HISTORY) {
		free(b->hist[0].url);
		free(b->hist[0].frames);
		unkeep(&b->hist[0]);
		memmove(b->hist, b->hist + 1, (BR_HISTORY - 1) * sizeof b->hist[0]);
		b->nhist--;
		b->cur--;
	}
	memset(&b->hist[b->nhist], 0, sizeof b->hist[0]);
	b->hist[b->nhist].url = u;
	b->cur = b->nhist++;
}

static void hist_set_url(browser *b, const char *url)
{
	char *u;
	if (b->cur < 0 || strcmp(b->hist[b->cur].url, url) == 0)
		return;
	u = str_ndup(url, (long) strlen(url));
	if (u == NULL)
		return;
	free(b->hist[b->cur].url);
	b->hist[b->cur].url = u;
}

/* the page shown's encoding (browse.h): the HTTP answer's charset, the
   one chosen by hand, whether it may be read in another; kept in its
   history entry too, where Reload, Back and Forward find the choice */
static void enc_set(browser *b, const char *charset, const char *enc, int encodable)
{
	char cs[sizeof b->charset];
	int i = 0;
	str_copy(cs, charset, sizeof cs);	/* (either may be b's own) */
	if (encodable)
		for (i = br_nencodings; i > 0 && strcmp(br_encodings[i - 1].name, enc) != 0; i--)
			;
	memcpy(b->charset, cs, sizeof cs);
	str_copy(b->enc, i ? br_encodings[i - 1].name : "", sizeof b->enc);
	b->encodable = encodable;
	if (b->cur >= 0 && b->cur < b->nhist) {
		b->hist[b->cur].enc = (uint8_t) i;
		b->hist[b->cur].encodable = (uint8_t) encodable;
	}
}

static void toggled(void *ud, dnode *k);
static int relay(browser *b);

/* where url's #fragment is on the page shown, or -1 (the top). A closed
   details it is in is opened first and the page laid out again (b->relaid
   then): the HTML Standard's scroll to the fragment (7.4.6.4), its
   ancestor details revealing algorithm (4.11.1). Out of memory even
   without the page shown (relay), that is gone (b->relaid, and a note) */
static int32_t anchor_y(browser *b, const char *url)
{
	const char *fr = fragment(url);
	dnode *n;
	if (b->p == NULL || *fr == 0)
		return -1;
	n = page_anchor_node(b->p, fr);
	if (n != NULL && dn_folded(n) && dn_reveal(b->d, n, toggled, b) > 0) {
		b->relaid = 1;
		if (!relay(b)) {
			snprintf(b->note, sizeof b->note, "%s", "EWeb hasn't the memory to lay the page out again.");
			return -1;
		}
	}
	return page_anchor(b->p, fr);
}

/* a page of EWeb's own, shown in place of url */
/* ---------------------------------------------------------------- a page drawn while it loads */

/* the preview: the start of data as it would be shown, without scripts,
   with only the stylesheets EWeb has (from the caches, of any age); one
   that would have to be fetched, none, rather than a page shown unstyled
   for a moment. Once a load, and only where it fits beside the page
   (whole: its length as far as it is known) */
static void preview(browser *b, const char *data, long len, long whole, const char *charset, const char *url)
{
	ec_media m = media_of(b);
	html_opts o;
	doc *d;
	page *p = NULL;
	char base[4096];
	int stop = conn_stop;

	if (b->pv_tried || pv_building || len < PV_BYTES)
		return;
	b->pv_tried = 1;
	if (!pv_room(whole))
		return;
	if (len > PV_TAKE) {
		/* cut where a tag begins, not inside one */
		long k = PV_TAKE;
		while (k > PV_TAKE / 2 && data[k] != '<')
			k--;
		len = k > PV_TAKE / 2 ? k : PV_TAKE;
	}
	pv_building = 1;
	memset(&o, 0, sizeof o);
	o.charset = charset && *charset ? charset : NULL;
	o.fallback = br_fallback(url);
	o.drop_scripts = 1;		/* (a preview runs none) */
	d = doc_parse_opts(data, (size_t) len, &o, &m);
	if (d != NULL) {
		ec_set_resolver(d->css, resolve);
		if (d->base[0] == 0 || !resolve_enc(url, d->base, base, sizeof base, doc_enc(d)))
			str_copy(base, url, sizeof base);
		pv_offline = 1;
		pv_missing = 0;
		add_sheets(b, d, base, 2, 1);
		pv_offline = 0;
		if (pv_missing == 0 && conn_stop == stop && select_doc(d, base) >= 0)
			p = lay(b, d, base);
		if (p != NULL) {
			b->pv_d = d;
			b->pv_p = p;
			if (b->previewed != NULL)
				b->previewed(b->ud);
		} else {
			doc_free(d);
		}
	}
	pv_building = 0;
}

void br_preview_step(browser *b)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_BR_PREVIEW_STEP);
	const HTTPRESP *rs = pv_rs;
	SBUF plain;
	if (pv_body == NULL || rs == NULL || b->pv_tried || pv_building || br_building || conn_stop ||
	    pf_ms() - pv_t0 < PV_AFTER || rs->status < 200 || rs->status >= 300 || rs->packed ||
	    !(rs->mime[0] == 0 || strcmp(rs->mime, "text/html") == 0 ||
	      strcmp(rs->mime, "application/xhtml+xml") == 0) || pv_body->len < 32)
		return;
	/* (how long the page is isn't known yet: as long as a big one at least) */
	if (rs->encoding == 0) {
		if (pv_body->len >= PV_BYTES)
			preview(b, pv_body->s, pv_body->len, pv_body->len > PV_BIG ? pv_body->len : PV_BIG,
				rs->charset, rs->url.href);
		return;
	}
	/* packed: as much as has come, unpacked as far as it goes */
	sb_init(&plain);
	if (rs->encoding == 1)
		inflate_gzip((const unsigned char *) pv_body->s, pv_body->len, &plain, PV_TAKE + 4096);
	else
		inflate_zlib((const unsigned char *) pv_body->s, pv_body->len, &plain, PV_TAKE + 4096);
	if (plain.s != NULL && plain.len >= PV_BYTES)
		preview(b, plain.s, plain.len, PV_BIG > 4 * pv_body->len ? PV_BIG : 4 * pv_body->len, rs->charset,
			rs->url.href);
	sb_free(&plain);
}

/* a preview beside a page of len bytes: within half the RAM a machine of
   ST RAM alone has free (br_keep_max is an eighth of it), as with TT RAM
   any page is; not beside the stock Falcon's big page, which takes most
   of its memory */
static int pv_room(long len)
{
#ifdef EW_ST
	/* the ST edition makes none: on an 8 MHz ST a preview is styled and
	   laid out again with the page (its sheets read twice too), the news
	   page's 31.7 s of 89.6 (28 Oct 2026). It used to have no room for
	   one; the 4 MB ST, its floor since 23 Oct, had */
	(void) len;
	return 0;
#else
	return cost(len) + cost(PV_TAKE) <= 4 * br_keep_max;
#endif
}

/* the preview gone before the page came (for its memory): the page shown
   drawn again */
static void preview_drop(browser *b)
{
	br_preview_free(b);
	if (b->previewed != NULL)
		b->previewed(b->ud);
}

void br_preview_free(browser *b)
{
	if (b->pv_p != NULL)
		pg_free(b->pv_p);
	if (b->pv_d != NULL)
		doc_free(b->pv_d);
	b->pv_p = NULL;
	b->pv_d = NULL;
}

static int own_page(browser *b, const char *url, SBUF *src, int mode)
{
	doc *d;
	page *p;
	if (!build(b, src->s, src->len, "utf-8", url, 0, &d, &p))
		return BR_STOPPED;
	show(b, d, p, url, "", 0, mode == NAV_NEW || mode == NAV_HISTORY);
	b->src_len = src->len;
	b->src = sb_steal(src);
	str_copy(b->mime, "text/html", sizeof b->mime);
	if (mode == NAV_NEW)
		hist_push(b, url);
	else if (mode == NAV_REPLACE)
		hist_set_url(b, url);
	b->at = b->cur;
	enc_set(b, "", "", 0);
	keep_trim(b);
	b->scroll_to = mode == NAV_NEW || mode == NAV_REPLACE ? -1 : b->hist[b->cur].y;
	return BR_SHOWN;
}

/* WebP: EWEB.PRG decodes it (common's pic.c with libwebp), the ST edition
   doesn't */
#ifdef EW_ST
#define WEBP_SHOWN 0
#else
#define WEBP_SHOWN 1
#endif

/* a picture opened on its own: kept as the page's picture, and a page
   that shows it, its name and size the title. anew: the page fetched
   anew for its refresh (a camera's picture with a Refresh header), so
   what came is the picture, changed or not */
static int picture_page(SBUF *s, FETCH *f, int anew)
{
	ew_img *im = img_get(f->url);
	const char *name = strrchr(f->url, '/');
	char t[160];
	long w, h;
	if (im == NULL || !pic_size((const unsigned char *) f->data, f->len, &w, &h))
		return 0;
	if (anew)
		img_recheck(im);	/* (unchanged: as it was decoded) */
	if (img_state(im) != IMG_HERE || img_stale(im)) {
		char *copy = malloc((size_t) f->len);
		if (copy == NULL)
			return 0;
		memcpy(copy, f->data, (size_t) f->len);
		if (!img_set_file(im, copy, f->len))
			return 0;
	}
	snprintf(t, sizeof t, "%.100s (%s, %ld x %ld)", name && name[1] ? name + 1 : f->url,
		 pic_kind_name(pic_kind((const unsigned char *) f->data, f->len)), w, h);
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>");
	esc(s, t);
	sb_adds(s, "</title><style>body{margin:8px;background:#fff}img{max-width:100%}</style></head><body><img src=\"");
	esc(s, f->url);
	sb_adds(s, "\" alt=\"\"></body></html>");
	return 1;
}

/* ---------------------------------------------------------------- refresh */
/* the HTML Standard's shared declarative refresh steps (4.2.5.3): the
   Refresh header's value, else the content of the first <meta
   http-equiv=refresh> the parser put in, parsed by doc_refresh_parse */

static int refreshing;		/* the load is a refresh's (br_refresh_go) */

/* what the status line says at rest once refreshes at once in a row
   are stopped (refresh_arm), until the next load */
static const char loop_note[] = "This page sends EWeb on at once again and again: it stays here.";

void br_refresh_cancel(browser *b)
{
	if (b->refresh != NULL && b->refresh_s > 0)
		b->note[0] = 0;		/* its "Going on to ..." */
	free(b->refresh);
	b->refresh = NULL;
	b->refresh_pics = 0;
	b->refresh_loop = 0;
}

long br_refresh_due(const browser *b)
{
	long ms;
	if (b->refresh == NULL)
		return -1;
	if (b->refresh_pics)	/* not counting yet: its pictures come */
		return b->refresh_s > 0 ? (long) b->refresh_s * 1000 : 1;
	ms = (long) (b->refresh_at - pf_ms());
	return ms > 0 ? ms : 0;
}

/* the page's pictures are in (br_pictures_pending): a refresh of the
   page itself counts its seconds from now */
static void refresh_count(browser *b)
{
	if (b->refresh_pics) {
		b->refresh_pics = 0;
		b->refresh_at = pf_ms() + b->refresh_s * 1000;
	}
}

int br_refresh_note(const browser *b, char *out, int size)
{
	long ms = br_refresh_due(b);
	unsigned long s;
	char in[24];
	if (b->refresh_loop) {
		snprintf(out, size, "%s", loop_note);
		return 1;
	}
	if (ms < 0 || b->refresh_s == 0)
		return 0;	/* none, or at once: nothing to say */
	s = b->refresh_pics ? b->refresh_s : ((unsigned long) ms + 999) / 1000;
	if (s >= 120)
		snprintf(in, sizeof in, "%lu min", (s + 30) / 60);
	else
		snprintf(in, sizeof in, "%lu s", s);
	if (same_but_fragment(b->refresh, b->url)) {
		if (*fragment(b->refresh))
			snprintf(out, size, "This page goes to #%.24s in %s: Esc stops it.", fragment(b->refresh), in);
		else
			snprintf(out, size, "This page loads again in %s: Esc stops it.", in);
	} else {
		char host[128];
		const char *name = strrchr(b->refresh, '/');
		if (has_scheme(b->refresh, "file") && name != NULL)
			str_copy(host, name + 1, sizeof host);
		else
			host_of(b->refresh, host, sizeof host);
		snprintf(out, size, "Going on to %.48s in %.10s: Esc stays here.", host, in);
	}
	return 1;
}

/* one refresh (the header's value, a meta's content) for the page
   shown, its address resolved against base: 0 when it isn't one (its
   address doesn't parse, or is javascript:), so the next may be. (This
   and refresh_arm are kept out of load_post: inlined, their 8 KB of
   addresses sat on the stack under the whole load, and the ST edition's
   48 KB ran out under a stylesheet fetched through the gateway.) */
static __attribute__((noinline)) int refresh_set(browser *b, const char *value, const char *base)
{
	unsigned long secs;
	const char *u;
	size_t n;
	char to[4096];
	if (value == NULL || !doc_refresh_parse(value, &secs, &u, &n))
		return 0;
	if (u == NULL) {
		str_copy(to, b->url, sizeof to);	/* the page itself */
	} else {
		char *href = str_ndup(u, (long) n);
		int ok = href != NULL && resolve_enc(base, href, to, sizeof to, doc_enc(b->d));
		free(href);
		if (!ok || has_scheme(to, "javascript"))
			return 0;
	}
	/* one EWeb doesn't follow on its own (mailto:, data:, a file from a
	   page on the web): the page stays, as the standard lets it ("do
	   nothing") */
	if (!has_scheme(to, "http") && !has_scheme(to, "https") &&
	    !(has_scheme(to, "file") && has_scheme(b->url, "file")))
		return 1;
	b->refresh = str_ndup(to, (long) strlen(to));
	b->refresh_s = secs;
	b->refresh_at = pf_ms() + secs * 1000;
	/* another page: its seconds count from now, the pictures of the
	   page left not waited for (one that goes on at once fetches none);
	   the page itself, or a place on it: from when its pictures are in,
	   as the standard says ("completely loaded"), so that a page that
	   refreshes itself shows them each time */
	b->refresh_pics = b->refresh != NULL && same_but_fragment(to, b->url);
	return 1;
}

/* after a page is shown: its refresh, if it has one; hdr its Refresh
   header ("" none), which the document is made with, before any meta */
static __attribute__((noinline)) void refresh_arm(browser *b, const char *hdr)
{
	char base[4096];
	doc *d = b->d;
	const drefresh *m;
	int found = hdr[0] && refresh_set(b, hdr, b->url);
	for (m = d != NULL ? d->refresh : NULL; !found && m != NULL; m = m->next) {
		/* as the parser put it in, against the base the page had then */
		if (m->based)
			base_of(b, d, b->url, base, sizeof base);
		else
			str_copy(base, b->url, sizeof base);
		found = refresh_set(b, m->content, base);
	}
	if (b->refresh == NULL)
		return;
	if (b->refresh_s == 0 && b->refresh_run >= BR_REFRESH_RUN) {
		/* at once, again and again (a page that refreshes itself, two
		   that send each other on): browsers go on for ever. Said at
		   rest, so it comes back after the pictures' lines */
		br_refresh_cancel(b);
		b->refresh_loop = 1;
		snprintf(b->note, sizeof b->note, "%s", loop_note);
		return;
	}
	br_refresh_note(b, b->note, sizeof b->note);
}

int br_refresh_go(browser *b)
{
	char *to = b->refresh;
	int r;
	if (to == NULL)
		return BR_STOPPED;
	b->refresh = NULL;
	b->refresh_pics = 0;
	if (b->refresh_s > 0)
		b->note[0] = 0;		/* its "Going on to ..." */
	b->refresh_run = b->refresh_s == 0 ? b->refresh_run + 1 : 0;
	if (*fragment(to) && same_but_fragment(to, b->url)) {
		/* a place on the page: scrolled to, the page staying, its
		   address in the history changed (the standard's navigation to
		   a fragment, "replace"; Chrome's too) */
		hist_set_url(b, to);
		str_copy(b->url, to, sizeof b->url);
		b->scroll_to = anchor_y(b, to);
		free(to);
		return BR_SAME;
	}
	refreshing = 1;
	/* the page itself is asked for anew (NAV_REFRESH: as Chrome does, a
	   page that refreshes itself is there for that), its stylesheets
	   as any page's; another takes its place in the history */
	r = load(b, to, same_but_fragment(to, b->url) ? NAV_REFRESH : NAV_REPLACE);
	refreshing = 0;
	free(to);
	return r;
}

/* a file to save (BR_DOWNLOAD): what came, kept in b->dl; f goes */
static int download(browser *b, FETCH *f)
{
	br_dl_free(b);
	b->dl.data = f->data;
	b->dl.len = f->len;
	str_copy(b->dl.url, f->url, sizeof b->dl.url);
	str_copy(b->dl.mime, f->mime, sizeof b->dl.mime);
	str_copy(b->dl.name, f->name, sizeof b->dl.name);
	free(f);
	return BR_DOWNLOAD;
}

/* post: a form sent with POST to url, else NULL */
/* the address a page is shown at: where it came from (furl, after
   redirects), with the #fragment asked for (url's) */
static void shown_at(const char *furl, const char *url, char *shown, int size)
{
	const char *fr = fragment(url);
	str_copy(shown, furl, size);
	if (*fr && strchr(shown, '#') == NULL && (long) (strlen(shown) + strlen(fr) + 2) < (long) size) {
		strcat(shown, "#");
		strcat(shown, fr);
	}
}

/* a page about to be built put in the history first, so that its links
   to itself are visited as it is styled (its title once it is shown) */
static void as_seen(const char *furl, const char *url)
{
	char shown[4096];
	shown_at(furl, url, shown, sizeof shown);
	hg_add(shown, "", ck_now());
}

static int load_post(browser *b, const char *url, int mode, const FSUBMIT *post)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_LOAD_POST);
	FETCH *f;
	SBUF src;
	doc *d;
	page *p;
	int r, encodable = 0, gone = 0;
	char host[128], enc[sizeof b->enc];

	conn_stop = 0;
	b->elsewhere[0] = 0;
	br_preview_free(b);		/* (a load's own preview, once) */
	b->pv_tried = 0;
	br_refresh_cancel(b);		/* any load: the page shown's refresh goes */
	if (!refreshing)
		b->refresh_run = 0;
	if (has_scheme(url, "javascript") || has_scheme(url, "data"))
		return BR_STOPPED;	/* nothing EWeb can do with it */
#ifndef EW_ST
	if (strncmp(url, "view-source:", 12) == 0 && !as_source && post == NULL &&
	    (has_scheme(url + 12, "http") || has_scheme(url + 12, "https") || has_scheme(url + 12, "file"))) {
		/* View > Page source's, come again (br_source): the page
		   fetched as Back, Forward or Reload would, shown as its text */
		as_source = 1;
		r = load_post(b, url + 12, mode, NULL);
		as_source = 0;
		return r;
	}
#endif
	if (strncmp(url, "about:search?", 13) == 0 && b->search != NULL && b->search[0]) {
		/* the home page's search box: its words to the search engine */
		char raw[1024], words[1024], to[4096];
		const char *q = strstr(url, "q=");
		str_copy(raw, q != NULL ? q + 2 : "", sizeof raw);
		raw[strcspn(raw, "&#")] = 0;
		unescape(raw, words, sizeof words, 1);
		if (words[0] == 0)
			return BR_STOPPED;
		search_url(b, words, to, sizeof to);
		return load_post(b, to, mode, post);
	}
	if (has_scheme(url, "mailto")) {
		str_copy(b->elsewhere, url, sizeof b->elsewhere);
		return BR_ELSEWHERE;
	}
#ifndef EW_ST
	if (strncmp(url, "about:play?", 11) == 0 || strncmp(url, "about:evideo?", 13) == 0) {
		/* a Bandcamp page's Play: EPlay gets the tracks; a YouTube
		   page's Play in EVideo: EVideo the video (the front end) */
		str_copy(b->elsewhere, url, sizeof b->elsewhere);
		return BR_ELSEWHERE;
	}
#endif
	if (b->can_open != NULL && !b->can_open(b->ud, url))
		return BR_STOPPED;	/* the page shown stays */
	/* the encoding chosen by hand for the page (View > Encoding): kept
	   when it comes again (Reload, a refresh of itself, Back, Forward),
	   not for another */
	str_copy(enc, mode == NAV_NEW || mode == NAV_REPLACE || b->cur < 0 || b->hist[b->cur].enc == 0 ? "" :
		 br_encodings[b->hist[b->cur].enc - 1].name, sizeof enc);
	/* a place on the page shown */
	if (mode == NAV_NEW && post == NULL && b->p != NULL && fragment(url)[0] && same_but_fragment(url, b->url)) {
		hist_push(b, url);
		enc_set(b, b->charset, b->enc, b->encodable);	/* the same page */
		str_copy(b->url, url, sizeof b->url);
		b->relaid = 0;
		b->note[0] = 0;
		b->scroll_to = anchor_y(b, url);
		if (!has_scheme(url, "about")) {
			/* in the history too, and the link to it visited: the
			   page styled again for it when idle, as after Back */
			char base[4096];
			hg_add(url, b->title, ck_now());
			base_of(b, b->d, url, base, sizeof base);
			if (mark_links(b->d, base, 1) > 0)
				b->relink = b->pic_relayout = 1;
		}
		return BR_SAME;
	}
	sb_init(&src);
	if (has_scheme(url, "about")) {
		if (strcmp(url + 6, "blank") == 0 && opened_html != NULL && mode == NAV_NEW) {
			/* a window a script opened and wrote (window.open's
			   document.write): its page, once */
			sb_add(&src, opened_html, opened_len);
			free(opened_html);
			opened_html = NULL;
			build_opener = opened_from;
			r = own_page(b, url, &src, mode);
			build_opener = NULL;
			sb_free(&src);
			return r;
		} else if (strcmp(url + 6, "blank") == 0) {
			sb_adds(&src, "<html><head><title></title></head><body></body></html>");
		} else if (strncmp(url + 6, "bookmarks", 9) == 0) {
			/* ?remove=I-MARK: that one gone, the list shown again in
			   its place (Back doesn't remove it twice); ?edit: the
			   grid with a Remove under each (?edit&remove=...). These
			   are done only from about:bookmarks itself (or as the first
			   page, given): a link on another page (a site's) shows the
			   bookmarks, changing none */
			int own = b->cur < 0 || strncmp(b->hist[b->cur].url, "about:bookmarks", 15) == 0;
#ifndef EW_ST
			const char *q = strstr(url, "remove=");
			int edit = strncmp(url + 15, "?edit", 5) == 0 && (url[20] == 0 || url[20] == '&');
			if (own && q != NULL && (q[-1] == '?' || q[-1] == '&')) {
				char *e;
				long i = strtol(q + 7, &e, 10);
#else
			const char *q = strstr(url, "?remove=");
			if (own && q != NULL) {
				char *e;
				long i = strtol(q + 8, &e, 10);
#endif
				if (*e == '-' && i >= 0 && i < bm_n && strtoul(e + 1, NULL, 16) == bm_mark((int) i))
					bm_remove((int) i);
				if (b->cur >= 0 && strncmp(b->hist[b->cur].url, "about:bookmarks", 15) == 0)
					mode = NAV_RELOAD;
			}
#ifndef EW_ST
			/* a tile dragged (ui/win.c): ?move=I-MARK&to=J-MARK before
			   bookmark J, or &to=fK at the end of folder K's */
			if (own && (q = strstr(url, "move=")) != NULL && (q[-1] == '?' || q[-1] == '&')) {
				char *e;
				long i = strtol(q + 5, &e, 10), j;
				const char *to = strstr(url, "&to=");
				if (*e == '-' && i >= 0 && i < bm_n && strtoul(e + 1, NULL, 16) == bm_mark((int) i) &&
				    to != NULL) {
					if (to[4] == 'f') {
						j = strtol(to + 5, &e, 10);
						if (e != to + 5 && j >= 0 && j < bm_nfolders)
							bm_move((int) i, -1, (int) j);
					} else {
						j = strtol(to + 4, &e, 10);
						if (*e == '-' && j >= 0 && j < bm_n &&
						    strtoul(e + 1, NULL, 16) == bm_mark((int) j))
							bm_move((int) i, (int) j, 0);
					}
				}
				if (b->cur >= 0 && strncmp(b->hist[b->cur].url, "about:bookmarks", 15) == 0)
					mode = NAV_RELOAD;
			}
			/* a tile's pen (the owner, 10 Dec 2026): ?edit&rename=I-MARK
			   asks the front end for the name (BR_ELSEWHERE), which comes
			   back as ?edit&rename=I-MARK&name=NAME (percent-encoded) */
			if (own && (q = strstr(url, "rename=")) != NULL && (q[-1] == '?' || q[-1] == '&')) {
				char *e;
				const char *nm = strstr(url, "&name=");
				int fold = q[7] == 'f';	/* (a folder's pen: rename=fK-MARK, 12 Dec 2026) */
				long i = strtol(q + 7 + fold, &e, 10);
				if (*e == '-' && i >= 0 && (fold ? i < bm_nfolders && bm_folders[i][0] &&
							 strtoul(e + 1, NULL, 16) == bm_fmark((int) i) :
							 i < bm_n && strtoul(e + 1, NULL, 16) == bm_mark((int) i))) {
					if (nm == NULL) {
						str_copy(b->elsewhere, url, sizeof b->elsewhere);
						sb_free(&src);
						return BR_ELSEWHERE;
					}
					{
						char enc[768], name[256];
						int k = (int) strcspn(nm + 6, "&");
						snprintf(enc, sizeof enc, "%.*s", k, nm + 6);
						unescape(enc, name, sizeof name, 1);
						if (fold)
							bm_rename_folder((int) i, name);
						else
							bm_rename((int) i, name);
					}
				}
				if (b->cur >= 0 && strncmp(b->hist[b->cur].url, "about:bookmarks", 15) == 0)
					mode = NAV_RELOAD;
			}
			url = edit ? "about:bookmarks?edit" : "about:bookmarks";
			if (!bmg_page(&src, edit, own_style)) {
				sb_free(&src);
				sb_init(&src);
				bookmarks_page(&src);
			}
#else
			url = "about:bookmarks";
			bookmarks_page(&src);
#endif
#ifndef EW_ST
		} else if (strncmp(url + 6, "passwords", 9) == 0 && (url[15] == 0 || url[15] == '?')) {
			/* the saved passwords (pwpage.c): the master password asked
			   for first by the front end (BR_ELSEWHERE) */
			int own = b->cur < 0 || strncmp(b->hist[b->cur].url, "about:passwords", 15) == 0;
			if (pw_page(&src, url, own, own_style)) {
				str_copy(b->elsewhere, "about:passwords?unlock", sizeof b->elsewhere);
				sb_free(&src);
				return BR_ELSEWHERE;
			}
			if (own && b->cur >= 0 && strncmp(b->hist[b->cur].url, "about:passwords", 15) == 0)
				mode = NAV_RELOAD;
			url = strstr(url, "?locked") ? "about:passwords?locked" : "about:passwords";
#endif
		} else if (strncmp(url + 6, "history", 7) == 0 && (url[13] == 0 || url[13] == '?')) {
			const char *q = strstr(url, "?page=");
			history_page(&src, q != NULL ? atoi(q + 6) : 0);
		} else {
			home_page(b, &src);
		}
		r = own_page(b, url, &src, mode);
		sb_free(&src);
		return r;
	}
	f = malloc(sizeof *f);
	if (f == NULL)
		return BR_STOPPED;
	host_of(url, host, sizeof host);
	phase(b, BRPH_CONNECT);
	if (has_scheme(url, "file"))
		say(b, "%s", "Reading the file...");
	else
		say(b, "Opening %s...", host);
	b->ms_fetch = pf_ms();
	{
		/* Translate on, through the Gateway: the page asked for
		   translated (webgate, X-Gateway-Translate) where webgate
		   takes it; else it comes as it is and is translated Direct
		   (xlate.c, the front end) */
		fetch_xl = NULL;
#ifndef EW_ST
		static char xlh[48];
		if (b->translate != NULL && http_gateway[0] && post == NULL && !b->snapshot &&
		    !has_scheme(url, "file") && gate_translates(b)) {
			snprintf(xlh, sizeof xlh, "X-Gateway-Translate: to=%s\r\n", b->translate);
			fetch_xl = xlh;
			br_translation_runs++;
		}
#endif
	}
	fetch_nav = 1;	/* (a page opened is fetched whatever its host) */
	room_b = b;
	room_gone = 0;
	page_stream = b->stream_files && post == NULL && !b->snapshot && !has_scheme(url, "file");
	r = fetch(b, url, b->typed ? NULL : b->url,
		  mode == NAV_RELOAD || mode == NAV_REFRESH ? 1 : mode == NAV_HISTORY ? 2 : 0, NULL, 0, 1, post, f);
	room_b = NULL;
	if (room_gone)
		gone = b->p == NULL;
	if (!r && f->nomem && !f->to_save && !room_gone && !conn_stop && post == NULL && make_room(b)) {
		/* it didn't fit beside the pages kept and the one shown (a page
		   loaded again on a small machine): they go, and once more (not
		   a form sent, which the server may have had; nor one whose room
		   was made already, unpacking it: it came, and fetched again it
		   comes the same, iamexpat.de's 772 KB twice on the owner's 0.69) */
		gone = b->p == NULL;
		r = fetch(b, url, b->typed ? NULL : b->url,
			  mode == NAV_RELOAD || mode == NAV_REFRESH ? 1 : mode == NAV_HISTORY ? 2 : 0, NULL, 0, 1, post, f);
	}
	fetch_nav = 0;
	fetch_xl = NULL;
	page_stream = 0;
	b->ms_fetch = pf_ms() - b->ms_fetch;
	if (!r && f->to_save) {
		/* a file to save: fetched again by br_save_url, as it comes;
		   what its headers said kept for the front end, which asks
		   where it goes before asking for it again (its box up through
		   that request's connection) */
		br_dl_free(b);
		str_copy(b->dl.url, f->url, sizeof b->dl.url);
		str_copy(b->dl.mime, f->mime, sizeof b->dl.mime);
		str_copy(b->dl.name, f->name, sizeof b->dl.name);
		b->dl.len = f->save_len;
		free(f);
		return BR_SAVE;
	}
	if (!r) {
		if (conn_stop && !gone) {
			conn_stop = 0;
			free(f);
			return BR_STOPPED;
		}
		if (conn_stop) {
			/* stopped once the page shown had gone for the memory: it
			   can't stay, so this says so in its place */
			conn_stop = 0;
			snprintf(f->err, sizeof f->err, "%s", "Stopped.");
		}
		error_page(&src, url, "EWeb can't open this page", f->err,
			   has_scheme(url, "file") ? NULL :
			   "Check the address and the network (STinG), then try again (^R).");
		free(f);
		r = own_page(b, url, &src, mode);
		sb_free(&src);
		return r;
	}
	/* what it is: a file its server says to save (RFC 6266, 4.2: not on
	   an error's page, which is shown, as tc2231 has it), else by its type */
	if (f->attach && f->status >= 200 && f->status < 300) {
		sb_free(&src);
		return download(b, f);
	} else if (!as_source &&
		   (f->mime[0] == 0 || strcmp(f->mime, "text/html") == 0 || strcmp(f->mime, "application/xhtml+xml") == 0)) {
		char q[512];
		int google = google_wall(b, f, q, sizeof q), drive = 0;
#ifndef EW_ST
		char did[80], dname[256];
		share *sh = NULL;
		drive = !google && drive_file(f, did, sizeof did, dname, sizeof dname);
		bc_album *bca = NULL;
		if (!google && !drive && yt_video(f, did))
			drive = 2;
		/* a page's audio (au_find: Bandcamp's, a schema.org album,
		   og:audio, <audio>, links to audio files): an album EWeb's own
		   page, its tracks for EPlay (decided 27 Nov 2026), else a line
		   at the page's top to play it in EPlay (1.30; the owner, 28 Nov
		   2026: "something that is generic"); a page on the disk's too,
		   which has no status (its links to audio files on the disk:
		   the owner, 7 Dec 2026) */
		if (!google && !drive && (f->status == 200 || (f->status == 0 && has_scheme(f->url, "file"))) &&
		    f->data != NULL && !as_source &&
		    (bca = au_find(f->url, f->data, f->len)) != NULL && bca->album)
			drive = 4;
		if (bca != NULL && !bca->cover[0]) {
			/* its cover for EPlay's list (#EXTIMG): the page's og:image,
			   Bandcamp's album's too (EPlay's decision of 29 Nov 2026) */
			char cover[1024];
			og_meta(f, "image", cover, sizeof cover);
			if ((!strncmp(cover, "http://", 7) || !strncmp(cover, "https://", 8)) &&
			    strlen(cover) < sizeof bca->cover)
				str_copy(bca->cover, cover, sizeof bca->cover);
		}
		/* a Drive folder, a Dropbox, Box or iCloud Drive link: EWeb's
		   shared-files page */
		if (!google && !drive &&
		    (drive_folder_id(f, did, sizeof did) || !strncmp(f->url, "https://www.dropbox.com/", 24) ||
		     box_url(f->url) || !strncmp(f->url, "https://drive.icloud.com/shared/", 32) ||
		     !strncmp(f->url, "https://www.icloud.com/iclouddrive/", 35)) &&
		    (sh = calloc(1, sizeof *sh)) != NULL) {
			if ((!strncmp(f->url, "https://drive.google.com/", 25) && drive_folder(b, f, did, sh)) ||
			    (!strncmp(f->url, "https://www.dropbox.com/", 24) && dropbox_share(f, sh)) ||
			    box_share(b, f, sh) || icloud_share(f, sh))
				drive = 3;
			else {
				free(sh);
				sh = NULL;
			}
		}
#endif
		if (google || drive || cf_wall(f) || imperva_wall(f)) {
			/* EWeb's own page in its place, which goes nowhere (and
			   runs no script) */
			if (google)
				wall_page(b, &src, f->url, q);
#ifndef EW_ST
			else if (drive == 3) {
				share_page(&src, sh, http_gateway[0] != 0);
				free(sh);
				sh = NULL;
			} else if (drive == 2)
				yt_page(&src, f, did);
			else if (drive == 4) {
				char cover[1024];
				og_meta(f, "image", cover, sizeof cover);
				bc_html(&src, bca, cover, own_style);
			}
			else if (drive)
				drive_page(&src, f, did, dname);
#endif
			else
				cf_page(&src, f->url, f->check, cf_wall(f) ? "Cloudflare" : "Imperva", b->snapshot,
					post != NULL);
			f->refresh[0] = 0;
			r = build(b, src.s, src.len, "utf-8", f->url, 0, &d, &p);
		} else {
#ifndef EW_ST
			SBUF bar;
			sb_init(&bar);
			if (bca != NULL && strncasecmp(enc[0] ? enc : f->charset, "utf-16", 6) != 0 &&
			    au_bar(&bar, bca, f->data, f->len)) {
				/* (the page with the line: the page's own source kept
				   as it came, for View > Page source and the cache) */
				lay_recheck = mode == NAV_REFRESH;
				as_seen(f->url, url);
				r = build(b, bar.s, bar.len, enc[0] ? enc : f->charset, f->url, mode == NAV_RELOAD, &d, &p);
				sb_free(&bar);
				lay_recheck = 0;
				encodable = 1;
			} else
#endif
			{
			lay_recheck = mode == NAV_REFRESH;
			as_seen(f->url, url);
			build_may_free = f->data;
			r = build(b, f->data, f->len, enc[0] ? enc : f->charset, f->url, mode == NAV_RELOAD, &d, &p);
			if (build_freed) {
				f->data = NULL;		/* (given back once parsed: build) */
				f->len = 0;
			}
			lay_recheck = 0;
			encodable = 1;
			}
		}
	} else if (as_source || strncmp(f->mime, "text/", 5) == 0) {
		/* a text file: sniffed as a page is, but for a <meta>; and a
		   page's source (view-source:) */
		build_plain = 1;
		as_seen(f->url, url);
		r = build(b, f->data, f->len, enc[0] ? enc : f->charset, f->url, 0, &d, &p);
		build_plain = 0;
		encodable = 1;
	} else if (b->pictures && (pic_kind((const unsigned char *) f->data, f->len) == PIC_JPEG ||
				   pic_kind((const unsigned char *) f->data, f->len) == PIC_PNG ||
				   pic_kind((const unsigned char *) f->data, f->len) == PIC_GIF ||
				   (WEBP_SHOWN && pic_kind((const unsigned char *) f->data, f->len) == PIC_WEBP)) &&
		   picture_page(&src, f, mode == NAV_REFRESH)) {
		/* a picture on its own: a page that shows it */
		as_seen(f->url, url);
		r = build(b, src.s, src.len, "utf-8", f->url, 0, &d, &p);
	} else if (!has_scheme(f->url, "file") && f->status >= 200 && f->status < 300) {
		/* a file to save: the page shown stays */
		sb_free(&src);
		return download(b, f);
	} else {
		char why[200];
		snprintf(why, sizeof why, "This is %s (%ld bytes): EWeb shows web pages, text and "
			 "%s pictures; other files it saves.", f->mime, f->len,
			 WEBP_SHOWN ? "JPEG, PNG, GIF and WebP" : "JPEG, PNG and GIF");
		error_page(&src, f->url, "EWeb can't show this", why, NULL);
		f->refresh[0] = 0;	/* EWeb's own page in its place goes nowhere */
		r = build(b, src.s, src.len, "utf-8", f->url, 0, &d, &p);
	}
	sb_free(&src);
	if (!r && !conn_stop) {
		/* no memory for it, even with the kept pages gone: said on a
		   page of EWeb's own, which is small */
		free(f->data);
		free(f);
		error_page(&src, url, "EWeb can't show this page",
			   "There isn't enough memory for it on this Atari.", NULL);
		r = own_page(b, url, &src, mode);
		sb_free(&src);
		return r;
	}
	if (!r || conn_stop) {
		if (r) {
			pg_free(p);
			doc_free(d);
		}
		conn_stop = 0;
		free(f->data);
		free(f);
		if (b->p == NULL && b->d == NULL) {
			/* stopped once the page shown had gone for the memory
			   (build): it can't stay, so this says so in its place */
			error_page(&src, url, "EWeb can't open this page", "Stopped.", NULL);
			r = own_page(b, url, &src, mode);
			sb_free(&src);
			return r;
		}
		return BR_STOPPED;
	}
	{
		char shown[4096];
		shown_at(f->url, url, shown, sizeof shown);
#ifndef EW_ST
		if (as_source) {
			char inner[sizeof shown];
			str_copy(inner, shown, sizeof inner);
			strcpy(shown, "view-source:");
			str_copy(shown + 12, inner, sizeof shown - 12);
			str_copy(f->mime, "text/plain", sizeof f->mime);
		}
#endif
		show(b, d, p, shown, f->security, f->status, mode == NAV_NEW || mode == NAV_HISTORY);
		if (f->stale && b->note[0] == 0)
			snprintf(b->note, sizeof b->note, "%s",
				 "From the cache: the server couldn't be reached, so it may be out of date.");
		b->src_len = f->len;
		b->src = f->data;
		f->data = NULL;
		str_copy(b->mime, f->mime, sizeof b->mime);
		if (mode == NAV_NEW)
			hist_push(b, shown);
		else
			hist_set_url(b, shown);
		if (!as_source)
			hg_add(shown, d->title, ck_now());	/* (its title: it is there already, as_seen) */
		b->at = b->cur;
		enc_set(b, f->charset, enc, encodable);
		/* translated by webgate: the page shown is the translation (memory
		   only; the front end translates nothing more), else why not */
		b->tr_gate = f->tr;
		b->trg_shows = b->shows;
		/* a snapshot whose presses are the Gateway's browser's (br_press) */
		str_copy(b->press, f->press, sizeof b->press);
		b->press_shows = b->shows;
		if (f->tr == 1) {
			b->tr_shows = b->shows;
			if (f->tr_part[0] && !b->note[0])
				snprintf(b->note, sizeof b->note, "Translated on the Gateway: the first %s of its text.",
					 f->tr_part);
		} else if (f->tr == 3 && !b->note[0]) {
			const char *why = strchr(f->tr_why, ' ');
			snprintf(b->note, sizeof b->note, "Not translated: %.78s", why != NULL ? why + 1 : f->tr_why);
		}
		keep_trim(b);
		/* a page loaded anew: its refresh. Back and Forward leave it be,
		   as the standard lets them (a page that goes on at once would
		   otherwise make Back go nowhere) */
		if (mode != NAV_HISTORY)
			refresh_arm(b, f->refresh);
	}
	if (mode == NAV_NEW || mode == NAV_REPLACE)
		b->scroll_to = anchor_y(b, b->url);
	else
		b->scroll_to = b->hist[b->cur].y;
	free(f->data);
	free(f);
	if (b->d != NULL && b->d->js != NULL && js_navigation(b->d, NULL, NULL, NULL) != NULL) {
		/* its scripts sent the browser on (location = ...) */
		int lr;
		if (js_after(b, &lr) == BRJ_LOAD)
			return lr;
	}
	return BR_SHOWN;
}

static int load(browser *b, const char *url, int mode)
{
	int r = load_post(b, url, mode, NULL);
	dc_job_end();		/* the page and its stylesheets: into the pack */
	return r;
}

/* ---------------------------------------------------------------- encodings */

/* ISO-8859-1 and ISO-8859-9 are the Encoding Standard's labels of
   windows-1252 and windows-1254, which are theirs with more letters */
const BR_ENC br_encodings[] = {
	{ "Unicode (UTF-8)", "UTF-8" },
	{ "Western (Windows-1252, ISO-8859-1)", "windows-1252" },
	{ "Western (ISO-8859-15)", "ISO-8859-15" },
	{ "Hebrew (Windows-1255)", "windows-1255" },
	{ "Hebrew, logical (ISO-8859-8-I)", "ISO-8859-8-I" },
	{ "Hebrew, visual (ISO-8859-8)", "ISO-8859-8" },
	{ "Central European (Windows-1250)", "windows-1250" },
	{ "Central European (ISO-8859-2)", "ISO-8859-2" },
	{ "Turkish (Windows-1254, ISO-8859-9)", "windows-1254" },
	{ "Cyrillic (Windows-1251)", "windows-1251" },
	{ "Cyrillic (ISO-8859-5)", "ISO-8859-5" },
	{ "Greek (Windows-1253)", "windows-1253" },
	{ "Greek (ISO-8859-7)", "ISO-8859-7" },
	{ "Baltic (Windows-1257)", "windows-1257" },
	{ "Baltic (ISO-8859-13)", "ISO-8859-13" },
	{ "Baltic (ISO-8859-4)", "ISO-8859-4" },
	{ "Nordic (ISO-8859-10)", "ISO-8859-10" },
	{ "South European (ISO-8859-3)", "ISO-8859-3" }
};
const int br_nencodings = (int) (sizeof br_encodings / sizeof br_encodings[0]);

const char *br_encoding_label(const char *name)
{
	int i;
	for (i = 0; i < br_nencodings; i++)
		if (strcmp(br_encodings[i].name, name) == 0)
			return br_encodings[i].label;
	return name;
}

const char *br_fallback(const char *url)
{
	char host[256], *h;
	size_t n;
	if (!has_scheme(url, "http") && !has_scheme(url, "https"))
		return "windows-1252";
	host_of(url, host, sizeof host);
	h = strrchr(host, '@');		/* user:password@ */
	h = h != NULL ? h + 1 : host;
	if (*h != '[')
		h[strcspn(h, ":")] = 0;	/* the port */
	n = strlen(h);
	if (n > 0 && h[n - 1] == '.')	/* "example.co.il." is example.co.il */
		h[--n] = 0;
	/* Firefox's for the top-level domains whose letters EWEB.FNT has
	   (domainsfallbacks.properties): Hebrew, Cyrillic, Greek (not
	   Arabic's, which it hasn't got) */
	{
		static const char *const tld[][2] = {
			{ "il", "windows-1255" }, { "ru", "windows-1251" }, { "ua", "windows-1251" },
			{ "by", "windows-1251" }, { "bg", "windows-1251" }, { "kz", "windows-1251" },
			{ "kg", "windows-1251" }, { "mk", "windows-1251" }, { "rs", "windows-1251" },
			{ "su", "windows-1251" }, { "tj", "windows-1251" }, { "mn", "windows-1251" },
			{ "xn--p1ai", "windows-1251" }, { "xn--j1amh", "windows-1251" },
			{ "xn--90ais", "windows-1251" }, { "xn--90a3ac", "windows-1251" },
			{ "xn--d1alf", "windows-1251" }, { "xn--80ao21a", "windows-1251" },
			{ "gr", "ISO-8859-7" }, { "cy", "ISO-8859-7" }, { "xn--qxam", "ISO-8859-7" }
		};
		const char *dot = strrchr(h, '.');
		size_t i;
		if (dot != NULL && dot > h && dot[1])
			for (i = 0; i < sizeof tld / sizeof tld[0]; i++)
				if (strcasecmp(dot + 1, tld[i][0]) == 0)
					return tld[i][1];
	}
	return "windows-1252";
}

#ifndef EW_ST
/* View > Page source in a window of EWeb's own, from the page in memory
   (decided 22 Nov 2026): from's bytes as they came, read
   in the encoding its page was read in, made b's page as a text file is
   (build_plain), nothing written, read or fetched. Its address is
   view-source:URL, which load_post loads again as the text of URL's answer
   (Back, Forward: the cache's of any age; Reload: anew) */
int br_source(browser *b, const browser *from)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_BR_SOURCE);
	char url[sizeof b->url], cs[sizeof b->charset];
	char *copy;
	long len = from->src_len;
	doc *d;
	page *p;
	int r;
	if (from->src == NULL || len <= 0)
		return BR_STOPPED;
	strcpy(url, "view-source:");
	str_copy(url + 12, from->url, sizeof url - 12);
	str_copy(cs, from->d != NULL && from->d->charset[0] ? from->d->charset : from->charset, sizeof cs);
	if ((copy = malloc((size_t) len)) == NULL)
		return BR_STOPPED;
	memcpy(copy, from->src, (size_t) len);	/* (from may be b, whose page goes) */
	conn_stop = 0;
	b->ms_fetch = 0;
	build_plain = 1;
	r = build(b, copy, len, cs, url, 0, &d, &p);
	build_plain = 0;
	if (r && conn_stop) {
		pg_free(p);
		doc_free(d);
		r = 0;
	}
	if (!r) {
		conn_stop = 0;
		free(copy);
		return BR_STOPPED;
	}
	show(b, d, p, url, "", 200, 1);
	b->src = copy;
	b->src_len = len;
	str_copy(b->mime, "text/plain", sizeof b->mime);
	hist_push(b, url);
	b->at = b->cur;
	enc_set(b, cs, "", 1);	/* (View > Encoding reads it again in another) */
	keep_trim(b);
	b->scroll_to = -1;
	return BR_SHOWN;
}
#endif

int br_encoding(browser *b, const char *name)
{
	char security[96], *src = b->src, *url;
	const char *canon = name[0] ? html_encoding(name) : "";
	long len = b->src_len;
	doc *d;
	page *p;
	int r;
	if (canon != NULL && canon[0] && strcmp(br_encoding_label(canon), canon) == 0)
		canon = NULL;		/* not one of br_encodings */
	if (!b->encodable || src == NULL || b->p == NULL || b->cur < 0 || canon == NULL)
		return BR_STOPPED;
	/* (the address on the heap: not on the stack under the whole build,
	   which the ST edition's 48 KB must hold) */
	if ((url = str_ndup(b->url, (long) strlen(b->url))) == NULL)
		return BR_STOPPED;
	conn_stop = 0;
	str_copy(security, b->security, sizeof security);
	b->ms_fetch = 0;
	b->src = NULL;		/* show() lets the page shown go: this is its source */
	/* read again from what came, its stylesheets from the cache of any
	   age (as Back takes them): nothing is fetched anew */
	build_plain = strncmp(b->mime, "text/", 5) == 0 && strcmp(b->mime, "text/html") != 0;
	fr_want = b->cur >= 0 ? b->hist[b->cur].frames : NULL;	/* (its frames as they are) */
	r = build(b, src, len, canon[0] ? canon : b->charset, url, 2, &d, &p);
	fr_want = NULL;
	build_plain = 0;
	if (r && conn_stop) {
		pg_free(p);
		doc_free(d);
		r = 0;
	}
	if (!r) {
		conn_stop = 0;
		if (b->p != NULL) {	/* stopped: the page stays as it was */
			b->src = src;
			free(url);
			return BR_STOPPED;
		}
		/* no memory for it, even with the kept pages gone (the page
		   shown went too): said on a page of EWeb's own */
		free(src);
		{
			SBUF s;
			sb_init(&s);
			error_page(&s, url, "EWeb can't show this page", "There isn't enough memory for it on this Atari.",
				   NULL);
			r = own_page(b, url, &s, NAV_RELOAD);
			sb_free(&s);
		}
		free(url);
		return r;
	}
	show(b, d, p, url, security, b->status, 0);
	free(url);
	b->src = src;
	b->src_len = len;
	enc_set(b, b->charset, canon, 1);
	b->scroll_to = b->hist[b->cur].y;
	if (b->d->js != NULL && js_navigation(b->d, NULL, NULL, NULL) != NULL) {
		/* its scripts sent the browser on (location = ...) */
		int lr;
		if (js_after(b, &lr) == BRJ_LOAD)
			return lr;
	}
	return BR_SHOWN;
}

/* ---------------------------------------------------------------- what the front end asks */

/* a long decode keeps the window alive, and Esc stops it: GEM's turn
   ten times a second, and then without waiting for its timer (each
   turn waited a clock tick, 20 ms; a progressive JPEG on the ST polled
   hundreds of times, most of its 13.7 s); so does a long page being
   made (build: doc_poll, ec_poll) */
unsigned long br_poll_ms = 60;

static int in_turn;		/* GEM's turn under way (br_relayout waits till after it) */

static int gem_turn(void)
{
	static unsigned long last;
	unsigned long now = pf_ms();
	if (pf_idle && (now - last >= br_poll_ms || turn_now)) {
		turn_now = 0;
		last = now;
		pf_idle_quick = 1;
		in_turn = 1;
		pf_idle();
		in_turn = 0;
		pf_idle_quick = 0;
	}
	return !conn_stop;
}

static int build_turn(int what)
{
	(void) what;
	return gem_turn();
}

void br_init(browser *b, int32_t width, int32_t zoom)
{
	pic_poll = gem_turn;
	form_file_load = upload_file;	/* (a file a form sends: read here, GEM's turn between) */
	form_file_size = pf_size;	/* (a script's File.size) */
	/* (a turn asked at every row the scaler takes: gem_turn keeps its own
	   time; at every 16 an 800-pixel PNG's turns were 120 to 180 ms of a
	   16 MHz 68030's, the speed rig's Falcon:16) */
	pic_scale_poll_rows = 1;
	http_cookie_in = cookie_in;
	http_cookie_out = cookie_out;
	http_room = room_cb;
	font_room = font_room_cb;
	img_svg_size = svg_size;	/* SVG pictures: src/svg's */
	img_svg_late = svg_late;
	img_svg_decode = svg_decode;
	img_size_shown = size_shown;
	memset(b, 0, sizeof *b);
	b->width = width;
	b->zoom = zoom > 0 ? zoom : 1024;
	b->text = 1024;
	b->cur = -1;
	b->at = -1;
	b->scroll_to = -1;
	b->search = "";
	b->pictures = 1;
	b->pens = -1;
	b->script_mode = 1;	/* the sites chosen */
	br_register(b, 1);
}

void br_free(browser *b)
{
	int i;
	br_preview_free(b);
	br_translate_stop(b);
	if (b->p != NULL)
		pg_free(b->p);
	if (b->d != NULL)
		doc_free(b->d);
	free(b->src);
	br_dl_free(b);
	br_refresh_cancel(b);
	free(b->pix);
	b->pix = NULL;
	b->pix_p = NULL;
	b->p = NULL;
	b->d = NULL;
	b->src = NULL;
	for (i = 0; i < b->nhist; i++) {
		free(b->hist[i].url);
		free(b->hist[i].frames);
		unkeep(&b->hist[i]);
	}
	b->nhist = 0;
	b->cur = -1;
	b->at = -1;
	br_register(b, 0);
}

int br_go(browser *b, const char *typed)
{
	char url[4096];
	int r;
	typed_url(b, typed, url, sizeof url);
	if (url[0] == 0)
		return BR_STOPPED;
	b->typed = 1;		/* from no page: no Referer, a site's own cookies */
	r = load(b, url, NAV_NEW);
	b->typed = 0;
	return r;
}

void br_link_url(const browser *b, int link, char *out, int size)
{
	char base[4096];
	out[0] = 0;
	if (b->p == NULL || link < 0 || link >= b->p->nlinks)
		return;
	base_of(b, b->d, b->url, base, sizeof base);
	if (!resolve_enc(base, b->p->links[link], out, size, doc_enc(b->d)))
		str_copy(out, b->p->links[link], size);
}

const char *br_link_download(const browser *b, int link)
{
	if (b->p == NULL || link < 0 || link >= b->p->nlinks)
		return NULL;
	return page_link_download(b->p, link);
}

/* are two addresses of the same origin (the HTML Standard's: scheme,
   host and port; http and https only, the rest have none to share) */
static int same_origin(const char *a, const char *c)
{
	CODE_PAD((uintptr_t) a == 1, CP_BROWSE_SAME_ORIGIN);
	URL *u = malloc(2 * sizeof *u);
	int r = u != NULL && url_parse(&u[0], a, NULL) && url_parse(&u[1], c, NULL) && u[0].special &&
		u[1].special && u[0].tls == u[1].tls && u[0].port == u[1].port && u[0].hostlen == u[1].hostlen &&
		memcmp(u[0].href + u[0].host, u[1].href + u[1].host, u[0].hostlen) == 0;
	free(u);
	return r;
}

/* a link to url with a download attribute (dl, NULL none): the HTML
   Standard's "download the hyperlink" (4.6.5) in place of following it,
   for a link to the page's own site: 1, and b->dl says what to save
   (BR_SAVE). One to another site is followed as a link, as browsers do
   (its server may still say attachment), and so is one too long for dl */
static int link_to_save(browser *b, const char *url, const char *dl)
{
	if (dl == NULL || strlen(url) >= sizeof b->dl.url || !same_origin(url, b->url))
		return 0;
	br_dl_free(b);
	str_copy(b->dl.url, url, sizeof b->dl.url);
	str_copy(b->dl.name, dl, sizeof b->dl.name);
	return 1;
}

/* where a link or a form in frame fr (0: the page's own) whose target is
   t (NULL or "": its document's <base target>) goes: a frame (its index
   among the page's frames), -1 the window, or -2 another window: _blank
   (win "") or the one of a name no frame has (win that name, which the
   front end looks for among its windows) */
static int frame_target(const browser *b, int fr, const char *t, char *win, int size)
{
	const br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	int i;
	if (fs == NULL || fr < 0 || fr > fs->n)
		fr = 0;
	if ((t == NULL || *t == 0) && fr > 0 && fs->f[fr - 1].d != NULL)
		t = fs->f[fr - 1].d->target;
	else if ((t == NULL || *t == 0) && b->d != NULL)
		t = b->d->target;
	if (t == NULL || *t == 0 || strcasecmp(t, "_self") == 0)
		return fr - 1;
	if (strcasecmp(t, "_parent") == 0)
		return fr > 0 ? fs->f[fr - 1].parent : -1;
	if (strcasecmp(t, "_top") == 0)
		return -1;
	for (i = 0; fs != NULL && i < fs->n; i++)
		if (fs->f[i].el != NULL && strcmp(fs->f[i].name, t) == 0)
			return i;
	str_copy(win, strcasecmp(t, "_blank") == 0 ? "" : t, size);
	return -2;
}

/* the frame (1 + its index) whose document n is in, 0 the page's own */
static int frame_of(const browser *b, const dnode *n)
{
	const br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	int i;
	if (n == NULL || fs == NULL)
		return 0;
	while (n->parent != NULL)
		n = n->parent;
	for (i = 0; i < fs->n; i++)
		if (fs->f[i].d != NULL && fs->f[i].d->root == n)
			return i + 1;
	return 0;
}

doc *br_doc(const browser *b, int i)
{
	const br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	int k;
	if (i == 0 || b->d == NULL)
		return i == 0 ? b->d : NULL;
	for (k = 0; fs != NULL && k < fs->n; k++)
		if (fs->f[k].el != NULL && fs->f[k].d != NULL && --i == 0)
			return fs->f[k].d;
	return NULL;
}

doc *br_ctl_doc(const browser *b, const fctl *c)
{
	int fr = c != NULL ? frame_of(b, c->n) : 0;
	return fr > 0 ? ((br_frames *) b->d->frames)->f[fr - 1].d : b->d;
}

/* the page shown laid out again for its frames (one came, or went):
   their old documents go once it is. BR_SHOWN, its place kept */
static int frames_relaid(browser *b)
{
	if (!br_relayout(b, b->width))
		return BR_STOPPED;
	MARK("relayout: old frames freed");
	frames_bury(b->d->frames);
	b->scroll_to = b->cur >= 0 ? b->hist[b->cur].y : -1;
	return BR_SHOWN;
}

/* frame k of the page shown goes to url (a form sent to it: post): an
   entry of its own in the history, with the page's address and the
   frames' addresses as they are then (Back shows them as they were) */
static int frame_go(browser *b, int k, const char *url, const FSUBMIT *post)
{
	br_frames *fs = b->d->frames;
	char *u = str_ndup(url, (long) strlen(url)), *old;
	int32_t y = b->cur >= 0 ? b->hist[b->cur].y : 0;
	if (u == NULL)
		return BR_STOPPED;
	old = fs->f[k].url;
	fs->f[k].url = u;
	if (!frame_load(b, k, post, 0)) {
		free(fs->f[k].url);
		fs->f[k].url = old;
		conn_stop = 0;
		return BR_STOPPED;
	}
	free(old);
	dc_job_end();
	hist_push(b, b->url);
	b->at = b->cur;
	b->hist[b->cur].y = y;
	b->hist[b->cur].frames = frames_state(b->d);
	enc_set(b, b->charset, b->enc, b->encodable);	/* (the page's, as it is) */
	return frames_relaid(b);
}

/* the history entry i of the page shown (its address the page's): its
   frames shown as they were then, each loaded again that shows another
   (from the cache, as Back has them). 1 when one changed */
static int frames_apply(browser *b, int i)
{
	br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	int k, changed = 0;
	char want[4096];
	if (fs == NULL)
		return 0;
	for (k = 0; k < fs->n; k++) {
		br_frame *f = &fs->f[k];
		char *u;
		if (f->el == NULL || f->src == NULL)
			continue;
		if (!frames_lookup(b->hist[i].frames, f->path, want, sizeof want))
			str_copy(want, f->src, sizeof want);
		if (f->url != NULL && strcmp(f->url, want) == 0)
			continue;
		if ((u = str_ndup(want, (long) strlen(want))) == NULL)
			continue;
		free(f->url);
		f->url = u;
		if (!frame_load(b, k, NULL, 2)) {
			conn_stop = 0;
			f->state = FR_NEW;	/* (fetched with the pictures, then) */
			frame_set(fs, k, NULL);
		}
		changed = 1;
	}
	dc_job_end();
	return changed;
}

int br_follow(browser *b, int link)
{
	char url[4096];
	int fr, k;
	br_link_url(b, link, url, sizeof url);
	if (url[0] == 0)
		return BR_STOPPED;
	if (link_to_save(b, url, br_link_download(b, link)))
		return BR_SAVE;
	fr = page_link_frame(b->p, link);
	if (has_scheme(url, "javascript") && fr > 0)
		return BR_STOPPED;	/* (a frame's scripts don't run) */
	k = frame_target(b, fr, page_link_target(b->p, link), b->window, sizeof b->window);
	if (k >= 0 && !has_scheme(url, "mailto") && !has_scheme(url, "javascript"))
		return frame_go(b, k, url, NULL);
	if (k == -2 && !has_scheme(url, "mailto") && !has_scheme(url, "javascript") && strlen(url) < sizeof b->elsewhere) {
		str_copy(b->elsewhere, url, sizeof b->elsewhere);
		return BR_WINDOW;
	}
	if (has_scheme(url, "javascript")) {
		int lr, r = br_js_url(b, url, &lr);
		if (r == BRJ_LOAD)
			return lr;
		if (r == BRJ_DRAWN) {
			b->scroll_to = b->cur >= 0 ? b->hist[b->cur].y : -1;
			return BR_SHOWN;
		}
		return BR_STOPPED;
	}
	return load(b, url, NAV_NEW);
}

int br_submit(browser *b, fctl *from, fctl *submitter, int32_t x, int32_t y)
{
	FSUBMIT s;
	char base[4096], url[4096];
	int r, fr, k;
	doc *d;
	const char *in;
	if (b->d == NULL)
		return BR_STOPPED;
	/* the document it is in: the page's, or a frame's (whose address it is
	   sent from, to its target: the frame itself by default) */
	fr = frame_of(b, (submitter ? submitter : from) != NULL ? (submitter ? submitter : from)->n : NULL);
	d = fr > 0 ? ((br_frames *) b->d->frames)->f[fr - 1].d : b->d;
	in = fr > 0 ? ((br_frames *) b->d->frames)->f[fr - 1].url : b->url;
	{
		/* the form's submit event: a script may send it itself, or not */
		fctl *c = submitter ? submitter : from;
		if (fr == 0 && c != NULL && c->form != NULL && b->d->js != NULL && js_event(b->d, c->form, "submit")) {
			int load;
			if (js_after(b, &load) == BRJ_LOAD)
				return load;
			return BR_STOPPED;
		}
	}
	if (!form_submit(d, from, submitter, x, y, &s)) {
		if (s.err[0]) {
			/* (a file it can't send: said, the page as it was) */
			snprintf(b->note, sizeof b->note, "%s", s.err);
			if (b->say != NULL)
				b->say(b->ud, s.err);
		}
		return BR_STOPPED;
	}
	base_of(b, d, in, base, sizeof base);
	/* no action: the page's own address, without its fragment */
	if (s.action[0] == 0) {
		str_copy(url, base, sizeof url);
		url[strcspn(url, "#")] = 0;
	} else if (!resolve_enc(base, s.action, url, sizeof url, doc_enc(d))) {
		form_submit_free(&s);
		return BR_STOPPED;
	}
	{
		/* its target: the submitter's formtarget, else the form's target */
		const dnode *by = submitter != NULL ? submitter->n : NULL;
		const dnode *form = (submitter ? submitter : from) != NULL ? (submitter ? submitter : from)->form : NULL;
		const char *t = by != NULL ? dn_attr(by, "formtarget") : NULL;
		if (t == NULL && form != NULL)
			t = dn_attr(form, "target");
		k = frame_target(b, fr, t, b->window, sizeof b->window);
	}
	if (!s.post || !(has_scheme(url, "http") || has_scheme(url, "https"))) {
		/* the entries as the address's query, its fragment kept */
		char frag[1024], *h = strchr(url, '#');
		size_t q;
		frag[0] = 0;
		if (h != NULL) {
			str_copy(frag, h, sizeof frag);
			*h = 0;
		}
		url[strcspn(url, "?")] = 0;
		q = strlen(url);
		if (q + 1 + (size_t) s.len + strlen(frag) + 1 > sizeof url) {
			form_submit_free(&s);
			return BR_STOPPED;	/* too long for an address */
		}
		url[q] = '?';
		memcpy(url + q + 1, s.body, (size_t) s.len);
		strcpy(url + q + 1 + s.len, frag);
		if (k == -2 && strlen(url) < sizeof b->elsewhere) {
			/* (a form sent to another window: its address there; one
			   that posts is answered in this one) */
			str_copy(b->elsewhere, url, sizeof b->elsewhere);
			r = BR_WINDOW;
		} else {
			r = k >= 0 ? frame_go(b, k, url, NULL) : load(b, url, NAV_NEW);
		}
	} else if (k >= 0) {
		r = frame_go(b, k, url, &s);
	} else {
		r = load_post(b, url, NAV_NEW, &s);
		dc_job_end();
	}
	form_submit_free(&s);
	return r;
}

#ifndef EW_ST
/* ---------------------------------------------------------------- scripts */

/* the site a url is of, as the lists name it ("file" for the disk): 0 none */
static int script_site(const char *url, char *host, int size)
{
	if (has_scheme(url, "file"))
		str_copy(host, "file", size);
	else if (has_scheme(url, "http") || has_scheme(url, "https"))
		host_of(url, host, size);
	else
		return 0;
	host[strcspn(host, ":")] = 0;
	return host[0] != 0;
}

/* host in a list of sites ("*": all of them) */
static int site_listed(const char *list, const char *host)
{
	const char *s;
	size_t hl = strlen(host);
	for (s = list != NULL ? list : ""; *s;) {
		const char *w;
		size_t i;
		while (*s == ' ' || *s == ',')
			s++;
		w = s;
		while (*s && *s != ' ' && *s != ',')
			s++;
		if (s - w == 1 && *w == '*')
			return 1;
		if ((size_t) (s - w) != hl)
			continue;
		for (i = 0; i < hl; i++)
			if (((w[i] >= 'A' && w[i] <= 'Z') ? w[i] + 32 : w[i]) !=
			    ((host[i] >= 'A' && host[i] <= 'Z') ? host[i] + 32 : host[i]))
				break;
		if (i == hl)
			return 1;
	}
	return 0;
}

/* on every site: the sites whose scripts were too much for EWeb (over
   the budget) since it started, left out until it quits, so that their
   pages aren't made twice each time; the oldest dropped */
#define TOO_MUCH_N 16
static char too_much[TOO_MUCH_N][64];
static int too_much_next;

static int too_much_at(const char *host)
{
	int i;
	for (i = 0; i < TOO_MUCH_N; i++)
		if (too_much[i][0] && strcasecmp(too_much[i], host) == 0)
			return i;
	return -1;
}

int br_scripts_site(const browser *b, const char *url)
{
	char host[128];
	if (!script_site(url, host, sizeof host))
		return 0;
	if (b->script_mode == 2)
		return !site_listed(b->noscript_sites, host) && too_much_at(host) < 0;
	return b->script_mode == 1 && site_listed(b->script_sites, host);
}

int br_scripts_for(const browser *b, const char *url)
{
	return b->scripts && js_built && br_scripts_site(b, url);
}

void br_scripts_retry(browser *b, const char *url)
{
	char host[128];
	int i;
	(void) b;
	if (script_site(url, host, sizeof host) && (i = too_much_at(host)) >= 0)
		too_much[i][0] = 0;
}

void br_scripts_too_much(const browser *b, const char *url)
{
	char host[128];
	if (b->script_mode != 2 || !script_site(url, host, sizeof host) || too_much_at(host) >= 0)
		return;
	str_copy(too_much[too_much_next], host, sizeof too_much[0]);
	too_much_next = (too_much_next + 1) % TOO_MUCH_N;
}

static int jh_fetch(void *ud, const char *site, const char *url, const char *method, const char *body, long blen,
		    const char *ctype, char **data, long *len, int *status, char *mime, int msize)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_JH_FETCH);
	browser *b = ud;
	FETCH *f;
	FSUBMIT post;
	int r;
	if (has_scheme(url, "data")) {
		/* its bytes are in its address (Facebook's scripts): the
		   type before its ; or , */
		const char *t = url + 5, *e = t + strcspn(t, ";,");
		if ((*data = data_url(url, len)) == NULL)
			return 0;
		*status = 200;
		if (e - t >= msize)
			e = t + msize - 1;
		memcpy(mime, t, (size_t) (e - t));
		mime[e - t] = 0;
		return 1;
	}
	if ((f = malloc(sizeof *f)) == NULL)
		return 0;
	memset(&post, 0, sizeof post);
	if (strcmp(method, "POST") == 0) {
		post.post = 1;
		post.body = (char *) body;
		post.len = blen;
		str_copy(post.ctype, ctype ? ctype : "text/plain", sizeof post.ctype);
	}
	r = fetch(b, url, site, 0, "*/*", 2L << 20, !post.post, post.post ? &post : NULL, f);
	if (r) {
		*data = f->data;
		*len = f->len;
		*status = f->status;
		str_copy(mime, f->mime, msize);
	} else {
		free(f->data);
	}
	free(f);
	return r;
}

/* does the Gateway compile scripts for this build: asked once a gateway, at
   http://webgate/scripts, which only a webgate that compiles them answers
   ("aerajsc TAG"), one that drops the servers' own X-Gateway- headers. An
   older webgate passes them on, so a server could say through it that its
   bytes are compiled code: it is never asked for any, nor believed
   (js_gate, js_gate_ok: the gateway asked, and its answer) */

static int gate_compiles(browser *b, const char *tag)
{
	FETCH *f;
	if (strcmp(js_gate, http_gateway) == 0)
		return js_gate_ok;
	str_copy(js_gate, http_gateway, sizeof js_gate);
	js_gate_ok = 0;
	if ((f = malloc(sizeof *f)) == NULL)
		return 0;
	if (fetch(b, "http://webgate/scripts", NULL, 1, "*/*", 4096, 0, NULL, f) && f->status == 200 &&
	    f->data != NULL) {
		char want[96];
		snprintf(want, sizeof want, "aerajsc %s\n", tag);
		js_gate_ok = strncmp(f->data, want, strlen(want)) == 0;
	}
	free(f->data);
	free(f);
	return js_gate_ok;
}

static int gate_translates(browser *b)
{
	FETCH *f;
	if (strcmp(xl_gate, http_gateway) == 0)
		return xl_gate_ok;
	str_copy(xl_gate, http_gateway, sizeof xl_gate);
	xl_gate_ok = 0;
	if ((f = malloc(sizeof *f)) == NULL)
		return 0;
	xl_gate_ok = fetch(b, "http://webgate/", NULL, 1, "*/*", 4096, 0, NULL, f) && f->status == 200 && f->gwxl;
	free(f->data);
	free(f);
	return xl_gate_ok;
}

/* a <script src>'s file: through the Gateway, asked for as QuickJS's bytecode
   (tag: this build's), which webgate compiles when its compiler has the
   same tag, and kept as such (under its own key); in Direct mode as it
   is, and src/js keeps what it compiles (jh_code_put) */
static int jh_fetch_script(void *ud, const char *site, const char *url, const char *tag, char **data, long *len,
			   int *status, char *mime, int msize)
{
	const char *more = fetch_more, *variant = fetch_variant;
	char ask[96], var[80];
	int r;
	if (!http_gateway[0] || !gate_compiles(ud, tag))
		return jh_fetch(ud, site, url, "GET", NULL, 0, NULL, data, len, status, mime, msize);
	snprintf(ask, sizeof ask, "X-Gateway-Script: %s\r\n", tag);
	snprintf(var, sizeof var, "qjs:%s", tag);
	fetch_more = ask;
	fetch_variant = var;
	r = jh_fetch(ud, site, url, "GET", NULL, 0, NULL, data, len, status, mime, msize);
	fetch_more = more;
	fetch_variant = variant;
	return r;
}

/* a script's compiled code, kept in the disk cache as EWeb's own data
   (its key its source's sums) */
static int jh_code_get(void *ud, const char *key, char **data, long *len)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_JH_CODE_GET);
	DC_GOT g;
	(void) ud;
	if (!dc_get(key, &g))
		return 0;
	*data = g.data;
	*len = g.len;
	return 1;
}

static void jh_code_put(void *ud, const char *key, const char *data, long len)
{
	(void) ud;
	dc_put_own(key, "compiled script", data, len);
}

static void jh_resolve(void *ud, const char *base, const char *href, char *out, int size, int utf8)
{
	browser *b = ud;
	if (!resolve_enc(base, href, out, size, utf8 ? NULL : doc_enc(js_doc != NULL ? js_doc : b->d)))
		out[0] = 0;
}

static void jh_cookie_get(void *ud, const char *url, char *out, int size)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_JH_COOKIE_GET);
	URL *u = malloc(sizeof *u);
	CKCTX x;
	SBUF v;
	(void) ud;
	out[0] = 0;
	if (u == NULL)
		return;
	x.top = 1;
	x.safe = 1;
	x.site = url;
	x.script = 1;
	sb_init(&v);
	if (url_parse(u, url, NULL) && ck_get(u, &x, &v) && v.s != NULL)
		str_copy(out, v.s, size);
	sb_free(&v);
	free(u);
}

static void jh_cookie_set(void *ud, const char *url, const char *line)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_JH_COOKIE_SET);
	URL *u = malloc(sizeof *u);
	CKCTX x;
	(void) ud;
	if (u == NULL)
		return;
	x.top = 1;
	x.safe = 1;
	x.site = url;
	x.script = 1;
	if (url_parse(u, url, NULL))
		ck_set(u, line, &x);
	free(u);
}

static int jh_ask(void *ud, int kind, const char *text, char *out, int size)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_JH_ASK);
	browser *b = ud;
	return b->ask != NULL ? b->ask(b->ud, kind, text, out, size) : 1;
}

static void jh_log(void *ud, const char *line)
{
	CODE_PAD((uintptr_t) line == 1, CP_BROWSE_JH_LOG);
	browser *b = ud;
	if (b->log != NULL)
		b->log(b->ud, line);
}

static void jh_console(void *ud, const char *line)
{
	CODE_PAD((uintptr_t) line == 1, CP_BROWSE_JH_CONSOLE);
	browser *b = ud;
	if (b->console != NULL)
		b->console(b->ud, line);
}

static int jh_relayout(void *ud, doc *d);

static void js_host_of(browser *b, js_host *h)
{
	h->fetch = jh_fetch;
	h->resolve = jh_resolve;
	h->cookie_get = jh_cookie_get;
	h->cookie_set = jh_cookie_set;
	h->ask = jh_ask;
	h->log = jh_log;
	h->console = jh_console;
	h->fetch_script = jh_fetch_script;
	h->code_get = jh_code_get;
	h->code_put = jh_code_put;
	h->relayout = jh_relayout;
	h->ud = b;
}

/* the page shown styled and laid out again after a script changed it */
static int restyle(browser *b)
{
	char base[4096];
	doc *d = b->d;
	page *p;
	doc_refresh(d);
	base_of(b, d, b->url, base, sizeof base);
	if (doc_sheets_key(d) != d->sheets_key)
		readd_sheets(b, d, base, 0, 1, 1);	/* it changed the page's sheets */
	else
		ec_unstyle(d->css);
	if (select_doc(d, base) < 0)
		return 0;		/* (out of memory: as laying it out) */
	p = lay(b, d, base);
	if (p == NULL)
		return 0;
	pg_free(b->p);
	b->p = p;
	js_set_page(d, p);
	shown_imgs(b);
	str_copy(b->title, d->title, sizeof b->title);
	return 1;
}

int br_restyle(browser *b)
{
	return b->d != NULL && b->p != NULL && !br_building && restyle(b);
}

/* a script reading its boxes after changing them: the page shown laid
   out again now (not a frame's: its page is spliced into this one's) */
static int jh_relayout(void *ud, doc *d)
{
	browser *b = ud;
	return d == b->d && b->p != NULL && restyle(b);
}

int br_hover_click(browser *b, int32_t x, int32_t y)
{
	dnode *n = NULL, *k;
	if (b->d == NULL || b->p == NULL || b->d->css == NULL || !ec_hover_reveal(b->d->css))
		return 0;
	if (b->hclick_d != b->d) {
		b->hclick = NULL;
		b->hclick_d = b->d;
	}
	if (x >= 0 && (n = page_node_at(b->p, x, y)) != NULL) {
		if (n->type != DN_ELEMENT)
			n = n->parent;
		for (k = n; k != NULL && k->parent != NULL; k = k->parent)
			;
		if (k != b->d->root)
			n = NULL;	/* (a frame's element: its own page's) */
	}
	if (n == b->hclick)
		return 0;
	{
		/* laid out again only when an element the hover leaves or
		   comes to is one a rule's :hover names (the menu, not the
		   paragraph clicked beside it) */
		int may = 0;
		dnode *c, *j;
		/* c: the element both are in, whose hover stays */
		for (c = b->hclick; c != NULL; c = c->parent) {
			for (j = n; j != NULL && j != c; j = j->parent)
				;
			if (j == c)
				break;
		}
		for (k = b->hclick; k != NULL && k != c; k = k->parent)
			if (k->type == DN_ELEMENT) {
				k->e.flags &= (uint16_t) ~EC_NODE_HOVER;
				if (!may)
					may = ec_hover_may(b->d->css, &k->e);
			}
		for (k = n; k != NULL && k != c; k = k->parent)
			if (k->type == DN_ELEMENT) {
				k->e.flags |= EC_NODE_HOVER;
				if (!may)
					may = ec_hover_may(b->d->css, &k->e);
			}
		b->hclick = n;
		return may ? restyle(b) : 0;
	}
}

/* what the page's scripts did: a new address, or a changed page */
static int js_after(browser *b, int *load_r)
{
	static int depth;
	const char *to, *post, *ctype;
	long len;
	b->moves_d = NULL;	/* (a listener of the mouse's moves may have come) */
	if (b->d == NULL || b->d->js == NULL)
		return BRJ_NONE;
	if ((to = js_navigation(b->d, &post, &len, &ctype)) != NULL && depth < 4) {
		char *u = str_ndup(to, (long) strlen(to));
		FSUBMIT s;
		/* a link with a download attribute it clicked (a.click()):
		   saved, as a click on the link is */
		if (u != NULL && link_to_save(b, u, js_navigation_download(b->d))) {
			js_navigation_done(b->d);
			free(u);
			*load_r = BR_SAVE;
			return BRJ_LOAD;
		}
		/* window.open, from a click or key of the user's: for another
		   window (a new one, or the one of its name), what the script
		   wrote kept for it to show in place of about:blank */
		{
			const char *html, *win;
			long hlen;
			if (u != NULL && (win = js_navigation_window(b->d, &html, &hlen)) != NULL &&
			    strlen(u) < sizeof b->elsewhere) {
				str_copy(b->elsewhere, u, sizeof b->elsewhere);
				str_copy(b->window, win, sizeof b->window);
				free(opened_html);
				opened_html = html != NULL && !strcmp(u, "about:blank") ? str_ndup(html, hlen) : NULL;
				opened_len = opened_html != NULL ? hlen : 0;
				str_copy(opened_from, b->url, sizeof opened_from);
				js_navigation_done(b->d);
				free(u);
				*load_r = BR_WINDOW;
				return BRJ_LOAD;
			}
		}
		memset(&s, 0, sizeof s);
		if (post != NULL) {
			s.post = 1;
			s.body = str_ndup(post, len);
			s.len = len;
			str_copy(s.ctype, ctype, sizeof s.ctype);
		}
		js_navigation_done(b->d);
		if (u == NULL) {
			free(s.body);
			return BRJ_NONE;
		}
		depth++;
		if (!strcmp(u, "about:back"))
			*load_r = br_back(b);
		else if (!strcmp(u, "about:forward"))
			*load_r = br_forward(b);
		else if (s.post) {
			*load_r = load_post(b, u, NAV_NEW, &s);
			dc_job_end();
		} else {
			*load_r = load(b, u, NAV_NEW);
		}
		depth--;
		free(s.body);
		free(u);
		return BRJ_LOAD;
	}
	if (js_navigation(b->d, NULL, NULL, NULL) != NULL)
		js_navigation_done(b->d);	/* sent on and on: no further */
	switch (js_changed(b->d)) {
	case 2:
		return BRJ_DRAWN;	/* (laid out as it is for a script: jh_relayout) */
	case 1:
		if (restyle(b))
			return BRJ_DRAWN;
	}
	return BRJ_NONE;
}

long br_js_due(const browser *b)
{
	return b->d != NULL ? js_due(b->d) : -1;
}

int br_js_step(browser *b, int *load_r)
{
	if (b->d == NULL || b->d->js == NULL)
		return BRJ_NONE;
	js_run_timers(b->d);
	return js_after(b, load_r);
}

/* what is under (x, y) for a mouse's event: its element, else the body
   (a press beside every box is the page's still: jQuery UI's drag
   listens on the document) */
static dnode *mouse_node(browser *b, int32_t x, int32_t y)
{
	dnode *n = page_node_at(b->p, x, y);
	if (n != NULL && n->type != DN_ELEMENT)
		n = n->parent;
	return n != NULL ? n : b->d->body;
}

int br_js_click(browser *b, int32_t x, int32_t y, int detail, int down, int *cancelled, int *load_r)
{
	*cancelled = 0;
	if (b->d != NULL && b->d->js != NULL && b->p != NULL) {
		/* (as browsers: mousedown, mouseup and click at the press's
		   element; a double click's second press its dblclick too) */
		dnode *n = mouse_node(b, x, y);
		if (n != NULL) {
			if (down)
				js_mouse(b->d, n, "mousedown", x, y, 0, detail, NULL);
			js_mouse(b->d, n, "mouseup", x, y, 0, detail, NULL);
			*cancelled = js_mouse(b->d, n, "click", x, y, 0, detail, NULL);
			if (detail == 2)
				*cancelled |= js_mouse(b->d, n, "dblclick", x, y, 0, detail, NULL);
		}
		return js_after(b, load_r);
	}
	(void) load_r;
	return BRJ_NONE;
}

/* A press in a snapshot (DESIGN.md, Presses in a snapshot; the owner, 7
   Dec 2026): Quick links on a forum, a tab, a menu, a "more" button are
   the site's scripts, which the snapshot hasn't; webgate-ext marks what
   they take a press of (data-gw-press=N) and keeps the page in the Gateway's
   browser (X-Gateway-Press-Page). A click on one is sent to webgate
   (POST http://webgate/press, page=PAGE&el=N), which clicks it there and
   answers with what changed (press.c), or GO and the page it went to. A
   page the browser has left (409), or changes that aren't this page's,
   and the page is asked for again */
int br_press(browser *b, int32_t x, int32_t y, int *load_r)
{
#ifndef EW_ST
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_BR_PRESS);
	const dnode *n, *at;
	long el;
	char body[64], go[2048];
	FSUBMIT post;
	FETCH *f;
	int r, st;
	if (!b->press[0] || b->press_shows != b->shows || !http_gateway[0] || b->d == NULL || b->p == NULL ||
	    b->d->js != NULL || br_building || (n = page_node_at(b->p, x, y)) == NULL ||
	    (el = press_of(n, &at)) < 0)
		return BRJ_NONE;
	for (n = at; n->parent != NULL; n = n->parent)
		;
	if (n != b->d->root)
		return BRJ_NONE;	/* (a frame's: its own page's) */
	if ((f = malloc(sizeof *f)) == NULL)
		return BRJ_NONE;
	snprintf(body, sizeof body, "page=%s&el=%ld", b->press, el);
	memset(&post, 0, sizeof post);
	post.post = 1;
	post.body = body;
	post.len = (long) strlen(body);
	str_copy(post.ctype, "application/x-www-form-urlencoded", sizeof post.ctype);
	conn_stop = 0;
	say(b, "%s", "Pressing it in the Gateway's browser...");
	{
		/* EWeb's cookies for the page's site, for the browser to have
		   while it is pressed (as for the page itself) */
		URL *u = malloc(sizeof *u);
		CKCTX x;
		SBUF ck, more;
		sb_init(&ck);
		sb_init(&more);
		x.top = 1;
		x.safe = 0;
		x.site = b->url;
		x.script = 0;
		if (u != NULL && url_parse(u, b->url, NULL) && ck_get(u, &x, &ck) && ck.s != NULL) {
			sb_adds(&more, "Cookie: ");
			sb_adds(&more, ck.s);
			sb_adds(&more, "\r\n");
		}
		free(u);
		fetch_more = more.s;
		r = fetch(b, "http://webgate/press", NULL, 1, "*/*", 0, 0, &post, f);
		fetch_more = NULL;
		sb_free(&more);
		sb_free(&ck);
	}
	st = r ? f->status : 0;
	if (b->log != NULL) {
		char line[80];
		snprintf(line, sizeof line, "press %ld: %d %.40s %ld bytes", el, st, r ? f->mime : "", r ? f->len : 0L);
		b->log(b->ud, line);
	}
	if (st == 200 && !strcmp(f->mime, PRESS_MIME)) {
		int a = press_apply(b->d, f->data, f->len, go, sizeof go);
		free(f->data);
		free(f);
		if (a == 1 && go[0]) {
			/* it went to another page: its snapshot (webgate gives
			   the browser's page as it is, not opened again) */
			*load_r = load(b, go, NAV_NEW);
			return BRJ_LOAD;
		}
		if (a == 1 && restyle(b)) {
			b->hclick = NULL;
			return BRJ_DRAWN;
		}
		st = 409;	/* not this page's (or out of memory, some in): asked for again */
	} else {
		if (r)
			free(f->data);
		free(f);
	}
	if (st == 409) {
		*load_r = load(b, b->url, NAV_RELOAD);
		return BRJ_LOAD;
	}
	/* (404: no such element; an older webgate; stopped) the click is EWeb's */
	if (conn_stop) {
		conn_stop = 0;
		*load_r = BR_STOPPED;
		return BRJ_LOAD;
	}
#else
	(void) b, (void) x, (void) y, (void) load_r;
#endif
	return BRJ_NONE;
}

int br_js_draggable(browser *b, int32_t x, int32_t y)
{
	dnode *n;
	const char *v;
	b->drag = b->drag_over = NULL;
	b->drag_d = NULL;
	if (b->d == NULL || b->d->js == NULL || b->p == NULL)
		return 0;
	for (n = mouse_node(b, x, y); n != NULL && n->type == DN_ELEMENT; n = n->parent)
		if ((v = dn_attr(n, "draggable")) != NULL) {
			if (strcmp(v, "true") != 0)
				return 0;	/* (draggable="false": not this one, nor what it is in) */
			b->drag = n;
			b->drag_d = b->d;
			return 1;
		}
	return 0;
}

int br_js_mouse(browser *b, const char *type, int32_t x, int32_t y, int detail, int *cancelled, int *load_r)
{
	*cancelled = 0;
	if (b->d != NULL && b->d->js != NULL && b->p != NULL) {
		dnode *n = mouse_node(b, x, y);
		if (!strncmp(type, "drag", 4) || !strcmp(type, "drop")) {
			/* HTML's drag and drop (the HTML Standard's 6.11): dragstart
			   and dragend at the element dragged, dragenter and
			   dragleave as the one under the mouse changes, dragover
			   there at each move, drop there when the last dragover
			   was cancelled (win.c asks for it only then) */
			if (b->drag_d != b->d || b->drag == NULL)
				return BRJ_NONE;
			if (!strcmp(type, "dragstart") || !strcmp(type, "dragend")) {
				*cancelled = js_mouse(b->d, b->drag, type, x, y, 0, 1, NULL);
				if (type[4] == 'e')
					b->drag = b->drag_over = NULL;
			} else if (n != NULL) {
				if (!strcmp(type, "dragover") && n != b->drag_over) {
					if (b->drag_over != NULL)
						js_mouse(b->d, b->drag_over, "dragleave", x, y, 0, 1, n);
					js_mouse(b->d, n, "dragenter", x, y, 0, 1, b->drag_over);
					b->drag_over = n;
				}
				*cancelled = js_mouse(b->d, n, type, x, y, 0, 1, NULL);
			}
			return js_after(b, load_r);
		}
		if (n != NULL)
			*cancelled = js_mouse(b->d, n, type, x, y, 0, detail, NULL);
		return js_after(b, load_r);
	}
	(void) load_r;
	return BRJ_NONE;
}

int br_js_moves(browser *b)
{
	return b->d != NULL && b->d->js != NULL && js_moves(b->d);
}

/* the mouse come over (x, y) (-1: off the page): when the element under
   it isn't the one before, mouseout and mouseleave from that one (up to
   the element over both), mouseover and mouseenter to this one, and a
   mousemove (the UI Events spec's order) */
int br_js_hover(browser *b, int32_t x, int32_t y, int *load_r)
{
	dnode *n, *old, *k, *c, *path[64];
	int np = 0, i;
	if (b->d == NULL || b->d->js == NULL || b->p == NULL)
		return BRJ_NONE;
	if (b->hov_d != b->d) {
		b->hov = NULL;
		b->hov_d = b->d;
	}
	if (b->moves_d != b->d) {
		b->moves = js_moves(b->d);	/* (asked again after the scripts ran: js_after) */
		b->moves_d = b->d;
	}
	if (!b->moves && b->hov == NULL)
		return BRJ_NONE;
	n = x < 0 || !b->moves ? NULL : mouse_node(b, x, y);
	old = b->hov;
	if (n == old)
		return BRJ_NONE;
	b->hov = n;
	/* c: the element over both (NULL: none) */
	for (c = old; c != NULL; c = c->parent) {
		for (k = n; k != NULL && k != c; k = k->parent)
			;
		if (k == c)
			break;
	}
	if (old != NULL) {
		js_mouse(b->d, old, "mouseout", x, y, 0, 0, n);
		for (k = old; k != NULL && k != c && k->type == DN_ELEMENT; k = k->parent)
			js_mouse(b->d, k, "mouseleave", x, y, 0, 0, n);
	}
	if (n != NULL) {
		js_mouse(b->d, n, "mouseover", x, y, 0, 0, old);
		for (k = n; k != NULL && k != c && k->type == DN_ELEMENT && np < 64; k = k->parent)
			path[np++] = k;
		for (i = np - 1; i >= 0; i--)
			js_mouse(b->d, path[i], "mouseenter", x, y, 0, 0, old);
		js_mouse(b->d, n, "mousemove", x, y, 0, 0, NULL);
	}
	{
		/* (asked again after scripts the mouse's moves ran only when the
		   page changed: not a walk of the page at each element the
		   mouse goes over) */
		doc *md = b->d;
		int mv = b->moves, r = js_after(b, load_r);
		if (b->d == md && r == BRJ_NONE) {
			b->moves = mv;
			b->moves_d = md;
		}
		return r;
	}
}

int br_js_event(browser *b, fctl *c, const char *type, int *cancelled, int *load_r)
{
	*cancelled = 0;
	if (b->d == NULL || b->d->js == NULL || c == NULL || frame_of(b, c->n) > 0)
		return BRJ_NONE;	/* (a frame's control: its scripts don't run) */
	*cancelled = js_event(b->d, c->n, type);
	return js_after(b, load_r);
}

int br_js_key(browser *b, fctl *c, const char *type, const char *key, long keycode, long charcode,
	      int *cancelled, int *load_r)
{
	*cancelled = 0;
	if (b->d == NULL || b->d->js == NULL || c == NULL || frame_of(b, c->n) > 0)
		return BRJ_NONE;
	*cancelled = js_key(b->d, c->n, type, key, keycode, charcode);
	return js_after(b, load_r);
}

int br_js_url(browser *b, const char *url, int *load_r)
{
	char *code;
	long n;
	if (b->d == NULL || b->d->js == NULL || !has_scheme(url, "javascript"))
		return BRJ_NONE;
	/* its code, %-escapes undone */
	url += 11;
	n = (long) strlen(url);
	if ((code = malloc((size_t) n + 1)) == NULL)
		return BRJ_NONE;
	{
		long i, k = 0;
		for (i = 0; i < n; i++) {
			int a, c;
			if (url[i] == '%' && i + 2 < n && (a = hexval(url[i + 1])) >= 0 && (c = hexval(url[i + 2])) >= 0) {
				code[k++] = (char) (a * 16 + c);
				i += 2;
			} else
				code[k++] = url[i];
		}
		code[k] = 0;
	}
	js_run(b->d, code);
	free(code);
	return js_after(b, load_r);
}

#else	/* the ST edition: no scripts */

int br_scripts_for(const browser *b, const char *url)
{
	(void) b, (void) url;
	return 0;
}

void br_scripts_retry(browser *b, const char *url)
{
	(void) b, (void) url;
}

long br_js_due(const browser *b)
{
	(void) b;
	return -1;
}

int br_js_step(browser *b, int *load_r)
{
	(void) b, (void) load_r;
	return BRJ_NONE;
}

int br_js_click(browser *b, int32_t x, int32_t y, int detail, int down, int *cancelled, int *load_r)
{
	(void) b, (void) x, (void) y, (void) detail, (void) down, (void) load_r;
	*cancelled = 0;
	return BRJ_NONE;
}

int br_js_mouse(browser *b, const char *type, int32_t x, int32_t y, int detail, int *cancelled, int *load_r)
{
	(void) b, (void) type, (void) x, (void) y, (void) detail, (void) load_r;
	*cancelled = 0;
	return BRJ_NONE;
}

int br_js_moves(browser *b)
{
	(void) b;
	return 0;
}

int br_js_draggable(browser *b, int32_t x, int32_t y)
{
	(void) b, (void) x, (void) y;
	return 0;
}

int br_hover_click(browser *b, int32_t x, int32_t y)
{
	(void) b, (void) x, (void) y;
	return 0;
}

int br_js_hover(browser *b, int32_t x, int32_t y, int *load_r)
{
	(void) b, (void) x, (void) y, (void) load_r;
	return BRJ_NONE;
}

int br_js_event(browser *b, fctl *c, const char *type, int *cancelled, int *load_r)
{
	(void) b, (void) c, (void) type, (void) load_r;
	*cancelled = 0;
	return BRJ_NONE;
}

int br_js_key(browser *b, fctl *c, const char *type, const char *key, long keycode, long charcode,
	      int *cancelled, int *load_r)
{
	(void) b, (void) c, (void) type, (void) key, (void) keycode, (void) charcode, (void) load_r;
	*cancelled = 0;
	return BRJ_NONE;
}

int br_js_url(browser *b, const char *url, int *load_r)
{
	(void) b, (void) url, (void) load_r;
	return BRJ_NONE;
}

static int js_after(browser *b, int *load_r)
{
	(void) b, (void) load_r;
	return BRJ_NONE;
}
#endif

static int go_to(browser *b, int i)
{
	unsigned long shows;
	int old = b->cur, r;
	if (i < 0 || i >= b->nhist)
		return BR_STOPPED;
	br_refresh_cancel(b);
	b->refresh_run = 0;
	if (b->p != NULL && same_but_fragment(b->hist[i].url, b->url)) {
		b->cur = i;
		enc_set(b, b->charset, b->enc, b->encodable);	/* the same page */
		str_copy(b->url, b->hist[i].url, sizeof b->url);
		b->scroll_to = b->hist[i].y;
		b->relaid = 0;
		b->note[0] = 0;
		if (frames_apply(b, i)) {
			/* its frames as they were then (a frame's link followed) */
			b->at = i;
			r = frames_relaid(b);
			b->scroll_to = b->hist[i].y;
			return r;
		}
		return BR_SAME;
	}
	if (b->hist[i].p != NULL && b->hist[i].p->opt.zoom == b->zoom && b->hist[i].p->opt.text == b->text
#ifndef EW_ST
	    && b->hist[i].p->opt.wide_sans == (b->wide_sans != 0)
#endif
	    ) {
		/* kept: shown at once, laid out again only for another width */
		BR_ENTRY *e = &b->hist[i];
		doc *d = e->d;
		page *p = e->p;
		int status = e->status;
		long src_len = e->src_len;
		char *src = e->src;
		char security[96], cs[sizeof b->charset];
		str_copy(security, e->security ? e->security : "", sizeof security);
		str_copy(cs, e->charset ? e->charset : "", sizeof cs);
		e->d = NULL;
		e->p = NULL;
		e->src = NULL;
		unkeep(e);
		show(b, d, p, e->url, security, status, 1);
		b->needs_scripts = 0;	/* (the last page made's, not this one's) */
		b->src_len = src_len;
		b->src = src;
		str_copy(b->mime, e->mime, sizeof b->mime);
		b->note[0] = 0;		/* (the last page built's) */
		b->cur = i;
		b->at = i;
		enc_set(b, cs, e->enc ? br_encodings[e->enc - 1].name : "", e->encodable);
		b->ms_fetch = b->ms_parse = b->ms_style = b->ms_layout = 0;
		if (p->opt.width != b->width) {
			unsigned long t = pf_ms();
			br_relayout(b, b->width);
			b->ms_layout = pf_ms() - t;
		}
		{
			/* a link on it visited since (the one followed from it):
			   styled again for its colour when the window is idle, as
			   for a picture's size, so Back stays at once */
			char base[4096];
			base_of(b, d, b->url, base, sizeof base);
			if (mark_links(d, base, 1) > 0)
				b->relink = b->pic_relayout = 1;
		}
		keep_trim(b);
		b->scroll_to = e->y;
		return BR_SHOWN;
	}
	b->cur = i;
	shows = b->shows;
	fr_want = b->hist[i].frames;	/* (its frames as they were) */
	r = load(b, b->hist[i].url, NAV_HISTORY);
	fr_want = NULL;
	if ((r == BR_STOPPED || r == BR_DOWNLOAD || r == BR_SAVE) && b->shows == shows)
		b->cur = old;	/* (not when its page was shown, and its script went on) */
	return r;
}

int br_back(browser *b)
{
	return go_to(b, b->cur - 1);
}

int br_forward(browser *b)
{
	return go_to(b, b->cur + 1);
}

int br_reload(browser *b)
{
	int r;
	if (b->cur < 0)
		return BR_STOPPED;
	fr_want = b->hist[b->cur].frames;	/* (its frames as they are) */
	r = load(b, b->hist[b->cur].url, NAV_RELOAD);
	fr_want = NULL;
	return r;
}

int br_can_back(const browser *b)
{
	return b->cur > 0;
}

int br_can_forward(const browser *b)
{
	return b->cur >= 0 && b->cur < b->nhist - 1;
}

void br_scrolled(browser *b, int32_t y)
{
	if (b->cur >= 0)
		b->hist[b->cur].y = y;
}

int br_relayout(browser *b, int32_t width)
{
	char base[4096];
	page *p;
	int32_t w;
	b->width = width;
	if (b->d == NULL || br_building)
		return 1;	/* (a page being made: laid out at this width when it is) */
	if (in_turn) {
		/* (the window sized in GEM's turn of a layout under way, a
		   picture's: laid out at this width after it) */
		b->pic_relayout = 1;
		return 1;
	}
	if (resheeting) {
		/* sized as the page's sheets are added again (a sheet coming):
		   laid out at this width after them, as for a picture's size;
		   for one of br_relayout's own, at once (below) */
		b->pic_relayout = 1;
		return 1;
	}
	base_of(b, b->d, b->url, base, sizeof base);
	MARK("relayout: media");
	do {
		/* a media query the page's sheets have (theirs, or an @media in
		   them) goes the other way at this width: its sheets are added
		   again (Media Queries 4, 2), those that hold now fetched (the
		   window's messages go on meanwhile: another resize is done
		   after) */
		ec_media m;
		w = b->width;
		m = media_of(b);
		if (m.width >= b->d->span_lo && m.width <= b->d->span_hi) {
			ec_set_media(b->d->css, &m);	/* <source media>, sizes */
		} else if (net_busy) {
			/* sized while a request is under way (a picture's): not
			   another inside it; its sheets after it, as for a
			   picture's size (br_pictures_step) */
			ec_set_media(b->d->css, &m);
			b->pic_relayout = 1;
		} else {
			int stop = conn_stop;
			conn_stop = 0;
			readd_sheets(b, b->d, base, 0, 1, 0);
			select_doc(b->d, base);
			conn_stop = stop;
		}
	} while (b->width != w);
	MARK("relayout: layout");
	p = lay_turns(b, b->d, base);
	if (p == NULL) {
		if (pic_turns && conn_stop)
			b->pic_relayout = 1;	/* (stopped for what came: again after it) */
		return 0;
	}
	if (br_relaying != NULL && b->p != NULL)
		br_relaying(b, b->p);
	MARK("relayout: old page freed");
	pg_free(b->p);
	b->p = p;
	js_set_page(b->d, p);
	MARK("relayout: pictures shown");
	shown_imgs(b);
	if (b->width != w)
		b->pic_relayout = 1;	/* (sized meanwhile: again at its width) */
	return 1;
}

/* (the page's scripts get a toggle event, after: js_toggled) */
static void toggled(void *ud, dnode *k)
{
	browser *b = ud;
	if (b->d->js != NULL)
		js_toggled(b->d, k);
}

/* the page shown styled again (details[open] > summary's triangle, and
   the page's own [open] rules), as after a script, and laid out again;
   its tree is as it was. Out of memory (a small machine), what a page that
   doesn't fit gives back goes, as for build: what shed gives back, and it
   is tried once more; then the page shown itself (its tree kept), and it
   is tried a last time. 0 when it still doesn't fit: b->p is then NULL */
static int relay(browser *b)
{
	char base[4096];
	doc *d = b->d;
	page *p = NULL;
	int k, styled;
	base_of(b, d, b->url, base, sizeof base);
	for (k = 0; k < 3 && p == NULL; k++) {
		if (k == 1) {
			shed(b);
		} else if (k == 2) {
			js_set_page(d, NULL);
			pg_free(b->p);
			b->p = NULL;
		}
		ec_unstyle(d->css);
		if (pic_turns)
			ec_poll = gem_turn;
		styled = select_doc(d, base) >= 0;
		ec_poll = NULL;
		if (styled)
			p = lay_turns(b, d, base);
		if (p == NULL && conn_stop)
			break;		/* (stopped for what came: not out of memory) */
	}
	if (p == NULL)
		return 0;
	pg_free(b->p);
	b->p = p;
	js_set_page(d, p);
	shown_imgs(b);
	return 1;
}

int br_details(browser *b, dnode *det)
{
	int fr = frame_of(b, det);
	if (fr > 0) {
		/* a frame's: its document styled again, the page laid out again */
		br_frame *f = &((br_frames *) b->d->frames)->f[fr - 1];
		char base[4096];
		if (!dn_details_toggle(f->d, det, NULL, NULL))
			return 0;
		base_of(b, f->d, f->url, base, sizeof base);
		ec_unstyle(f->d->css);
		if (select_doc(f->d, base) < 0)
			return 0;
		return br_relayout(b, b->width);
	}
	if (b->d == NULL || det == NULL || !dn_details_toggle(b->d, det, toggled, b))
		return 0;
	return relay(b);
}

/* ---------------------------------------------------------------- the page's pictures */

static int b64(int c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;
	if (c >= '0' && c <= '9')
		return c - '0' + 52;
	if (c == '+' || c == '-')
		return 62;
	if (c == '/' || c == '_')
		return 63;
	return -1;
}

/* the bytes of a data: address, base64 or percent-escaped (malloc'ed);
   NULL if it isn't one */
static char *data_url(const char *url, long *len)
{
	CODE_PAD((uintptr_t) url == 1, CP_BROWSE_DATA_URL);
	const char *comma = strchr(url, ','), *p;
	char *out, *o;
	int base64;
	if (!has_scheme(url, "data") || comma == NULL)
		return NULL;
	base64 = comma - url >= 7 && strncmp(comma - 7, ";base64", 7) == 0;
	out = malloc(strlen(comma) + 1);
	if (out == NULL)
		return NULL;
	o = out;
	if (base64) {
		unsigned long acc = 0;
		int bits = 0, v;
		for (p = comma + 1; *p; p++) {
			if (*p == '%' && p[1] == '3' && (p[2] == 'D' || p[2] == 'd'))
				break;	/* =, escaped */
			if ((v = b64((unsigned char) *p)) < 0)
				continue;	/* = and white space */
			acc = (acc << 6) | (unsigned long) v;
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				*o++ = (char) (acc >> bits);
			}
		}
	} else {
		for (p = comma + 1; *p; p++) {
			if (*p == '%' && p[1] && p[2]) {
				char h[3] = { p[1], p[2], 0 };
				*o++ = (char) strtol(h, NULL, 16);
				p += 2;
			} else {
				*o++ = *p;
			}
		}
	}
	*len = (long) (o - out);
	return out;
}

static void log_img(browser *b, ew_img *im, const char *what, unsigned long ms_fetch, unsigned long ms_decode)
{
	static const char *dsp;		/* where JPEGs are transformed, as last logged */
	char line[600];
	int32_t w, h;
	if (b->log == NULL)
		return;
	img_size(im, &w, &h);
	snprintf(line, sizeof line, "picture %.300s %s %ldx%ld fetch %lu decode %lu",
		 strncmp(img_url(im), "data:", 5) == 0 ? "data:" : img_url(im), what, (long) w, (long) h,
		 ms_fetch, ms_decode);
	b->log(b->ud, line);
	if (dsp != pic_dsp_state() && strcmp(pic_dsp_state(), "-") != 0) {
		/* the first JPEG, or the DSP's check failed */
		dsp = pic_dsp_state();
		snprintf(line, sizeof line, "JPEGs transformed on the %s", dsp);
		b->log(b->ud, line);
	}
}

/* a picture still to do at item d: to fetch, or to decode at its size */
static int to_do(const browser *b, const dl_item *d)
{
	ew_img *im = d->img;
	int st;
	if (d->type != DL_IMAGE)
		return 0;
	st = img_state(im);
	/* to fetch, or to fetch again (img_recheck), unless Esc stopped them */
	if ((st == IMG_WAITING || img_stale(im)) && !b->pic_stopped)
		return 1;
	return st == IMG_HERE && !(d->flags & DLF_ALT) && !img_tried(im, DL_PIC_W(d), DL_PIC_H(d));
}

/* the page's picture items, their indexes in items (n of them): found
   once a layout. br_pictures_pending and next_item looked at each of the
   page's items at every turn of the main loop, a stock Falcon's 25 ms a
   turn on the news page (the guidelines' Speed, 31 Oct 2026); NULL with
   n -1 when there isn't the memory (then each item is looked at) */
static const long *pics_of(browser *b, long *n)
{
	const page *p = b->p;
	long i, k = 0;
	if (b->pix_p != p || b->pix_serial != p->serial || b->pix_items != p->nitems) {
		free(b->pix);
		b->pix = NULL;
		b->npix = 0;
		for (i = 0; i < p->nitems; i++)
			k += p->items[i].type == DL_IMAGE;
		if (k > 0 && (b->pix = malloc((size_t) k * sizeof *b->pix)) == NULL) {
			b->pix_p = NULL;
			*n = -1;
			return NULL;
		}
		for (i = 0, k = 0; i < p->nitems; i++)
			if (p->items[i].type == DL_IMAGE)
				b->pix[k++] = i;
		b->npix = k;
		b->pix_p = p;
		b->pix_serial = p->serial;
		b->pix_items = p->nitems;
	}
	*n = b->npix;
	return b->pix;
}

/* the picture is to be fetched now (to_do's first case) */
static int to_fetch(const browser *b, const ew_img *im)
{
	return img_state(im) == IMG_WAITING || (img_stale(im) && !b->pic_stopped);
}

/* the item to work on next: in the window first, then below, then above */
static long next_item(browser *b, int32_t top, int32_t height)
{
	long i, k, n, best = -1;
	unsigned long bd = 0xffffffffUL;
	const long *ix = pics_of(b, &n);
	for (k = 0; k < (n >= 0 ? n : b->p->nitems); k++) {
		const dl_item *d;
		unsigned long dist;
		i = n >= 0 ? ix[k] : k;
		d = &b->p->items[i];
		if (!to_do(b, d))
			continue;
		if (d->y + d->h > top && d->y < top + height)
			dist = 0;
		else if (d->y >= top + height)
			dist = 1 + (unsigned long) (d->y - (top + height));
		else
			dist = 0x40000000UL + (unsigned long) (top - (d->y + d->h));
		if (dist < bd) {
			bd = dist;
			best = i;
			if (dist == 0)
				break;
		}
	}
	return best;
}

/* the page shown's next frame to fetch, -1 none (or Esc stopped them):
   a frameset's (the page itself) when sets is 1, else an iframe too. One
   not laid out yet, or laid out smaller than 4 px (a counter's, a
   tracker's), isn't fetched */
static int frame_waiting(const browser *b, int sets)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_FRAME_WAITING);
	const br_frames *fs = b->d != NULL ? b->d->frames : NULL;
	int k;
	if (fs == NULL || b->pic_stopped)
		return -1;
	for (k = 0; k < fs->n; k++)
		if (fs->f[k].el != NULL && fs->f[k].state == FR_NEW && fs->f[k].w >= 4 && fs->f[k].h >= 4 &&
		    (!sets || fs->f[k].el->tag == T_FRAME))
			return k;
	return -1;
}

void br_mem(const browser *b, long *docb, long *css, long *kept)
{
	*docb = b->d != NULL ? doc_mem(b->d) : 0;
	*css = b->d != NULL && b->d->css != NULL ? (long) ec_mem(b->d->css) : 0;
	*kept = cache_used;
}

int br_pictures_pending(browser *b)
{
	long i;
	if (b->p == NULL)
		return 0;
	const long *ix;
	long n;
	if (b->pic_relayout || frame_waiting(b, 0) >= 0)
		return 1;
	ix = pics_of(b, &n);
	for (i = 0; i < (n >= 0 ? n : b->p->nitems); i++)
		if (to_do(b, &b->p->items[n >= 0 ? ix[i] : i]))
			return 1;
	dc_job_end();		/* the page's pictures have come: into the pack */
	refresh_count(b);	/* (the page loaded, as the standard has it) */
	return 0;
}

void br_pictures_stop(browser *b)
{
	b->pic_stopped = 1;
	dc_job_end();
}

/* pictures still to fetch, each once */
static int waiting(const browser *b)
{
	long i, k;
	int n = 0;
	for (i = 0; i < b->p->nitems; i++) {
		const dl_item *d = &b->p->items[i];
		if (d->type != DL_IMAGE || !to_fetch(b, d->img))
			continue;
		for (k = 0; k < i; k++)
			if (b->p->items[k].type == DL_IMAGE && b->p->items[k].img == d->img)
				break;
		n += k == i;
	}
	return n;
}

/* a picture of a kind EWeb can't show, by its address's ending (AVIF,
   a gzipped SVG...; WebP in the ST edition: EWEB.PRG decodes it,
   libwebp): not fetched on its own (the Gateway makes them JPEG or
   PNG). An SVG is EWeb's own (src/svg) */
static int unshowable(const char *url)
{
	static const char *const ends[] = {
#ifdef EW_ST
		".webp",
#endif
		".avif", ".svgz", ".jxl", ".heic", ".heif", ".tif", ".tiff" };
	size_t n = strcspn(url, "?#"), i;
	for (i = 0; i < sizeof ends / sizeof ends[0]; i++) {
		size_t k = strlen(ends[i]);
		if (n > k && !strncasecmp(url + n - k, ends[i], k))
			return 1;
	}
	return 0;
}

/* the kinds of answer a picture's request leaves unread: those EWeb
   can't show (a page of HTML too, a site's "not found") */
static const char picture_refuse[] =
#ifdef EW_ST
	"image/webp "
#endif
	"image/avif image/jxl image/heic image/heif image/tiff text/";

/* pictures through the Gateway as the screen's pens (webgate's
   aerapens: the Atari's own decoder and dither, on the Gateway)? The ST
   edition always (a picture is tens of seconds on a 68000, its pens a
   moment), and a 68030 without the DSP; with the DSP when the answers
   come at 30 KB/s or more (16 colours or fewer) or 45 (256): below
   that, the JPEG is quicker (DESIGN.md, Pens from the Gateway) */
static int pens_wanted(const browser *b)
{
	if (!http_gateway[0] || img_pal == NULL || b->pens == 0)
		return 0;
	if (b->pens > 0)
		return 1;
#ifdef EW_ST
	return 1;
#else
	return pic_dsp == NULL || b->rate >= (img_pal->n <= 16 ? 30L : 45L) * 1024;
#endif
}

/* the colours sent to the Gateway (webgate keeps them by their CRC), for the
   pens it makes: 1 if it took them */
static int send_colours(browser *b)
{
	FSUBMIT post;
	FETCH *f = malloc(sizeof *f);
	char rgb[768];
	int ok;
	if (f == NULL || img_pal == NULL) {
		free(f);
		return 0;
	}
	memset(&post, 0, sizeof post);
	memcpy(rgb, img_pal->rgb, (size_t) img_pal->n * 3);
	post.post = 1;
	post.body = rgb;
	post.len = (long) img_pal->n * 3;
	str_copy(post.ctype, "application/octet-stream", sizeof post.ctype);
	ok = fetch(b, "http://webgate/palette", NULL, 1, "*/*", 4096, 0, &post, f) && f->status == 204;
	free(f->data);
	free(f);
	return ok;
}

/* the size a picture is shown at, when the layout knows it without the
   picture (its width and height said): 1 and w, h; 0 */
static int shown_size(const browser *b, const ew_img *im, int32_t *w, int32_t *h)
{
	long i;
	for (i = 0; i < b->p->nitems; i++) {
		const dl_item *d = &b->p->items[i];
		if (d->type != DL_IMAGE || d->img != im || (d->flags & DLF_ALT))
			continue;
		if (d->flags & DLF_NOSIZE)
			return 0;
		*w = DL_PIC_W(d);
		*h = DL_PIC_H(d);
		return *w > 0 && *h > 0 && *w <= 4096 && *h <= 4096;
	}
	return 0;
}

/* how a picture is asked for through the Gateway (rw x rh: at
   that size, else at the size it is shown, else as wide as the page):
   its header line ("X-Gateway-Picture: ...\r\n", fit), and with pens
   the disk cache's variant for them (variant); 1 if pens are asked for */
static int pic_ask(const browser *b, const ew_img *im, const char *url, int32_t rw, int32_t rh, char *fit, int fsize,
		   char *variant, int vsize)
{
	CODE_PAD(rw < -30000, CP_BROWSE_PIC_ASK);
	int pens = !has_scheme(url, "file") && pens_wanted(b);
	int32_t w = rw, h = rh, page = b->width > 0 ? b->width : 640;
	char size[32] = "";
	if (pens && ((w > 0 && h > 0) || shown_size(b, im, &w, &h))) {
		if (w > page)
			/* never pens wider than the window (decided 29 Oct 2026: a
			   layout gone wrong asked the Gateway for yaary.music's
			   portrait at 1,651 x 2,201, 3.6 MB of pens, and a little
			   larger at each picture that came): no wider than the
			   page, as a picture, made larger here if it must be */
			pens = 0;
		else
			snprintf(size, sizeof size, "size=%ldx%ld; ", (long) w, (long) h);
	}
	if (pens) {
		/* soft=N: the dither's share (pic_pal_soft), so the Gateway's pens are
		   the screen's own; a webgate that doesn't know it leaves it out */
		char soft[12] = "";
		if (img_pal->soft)
			snprintf(soft, sizeof soft, "; soft=%d", img_pal->soft);
		snprintf(fit, fsize, "X-Gateway-Picture: fit=%ld; %spens=%d; pal=%08lx; ed=%s%s\r\n",
			 (long) page, size, img_pal->n, img_pal_crc(),
#ifdef EW_ST
			 "tj",
#else
			 "lj",
#endif
			 soft);
		if (size[0])
			snprintf(variant, vsize, "pens=%d,%08lx,s%d,%s", img_pal->n, img_pal_crc(), img_pal->soft, size + 5);
		else
			snprintf(variant, vsize, "pens=%d,%08lx,s%d,fit%ld", img_pal->n, img_pal_crc(), img_pal->soft,
				 (long) page);
		variant[strcspn(variant, ";")] = 0;
	} else {
		/* deep=1: a screen of no palette (true colour) shows every colour
		   of a picture the Gateway makes smaller, so it keeps them (a PNG not
		   cut to 256, a JPEG of quality 90: the owner, 8 Nov 2026, the pictures
		   through the Gateway as exact as direct) */
		snprintf(fit, fsize, "X-Gateway-Picture: fit=%ld%s\r\n", (long) page, img_pal == NULL ? "; deep=1" : "");
		variant[0] = 0;
	}
	return pens;
}

/* ---------------------------------------------------------------- pictures made ahead */

/* Through the Gateway, a page's pictures are named to webgate when
   they begin (POST http://webgate/prefetch, a line each: the address as
   the request will have it, its X-Gateway-Picture, its cookies), the
   window's first: webgate fetches and makes them a few at a time, so
   that each request after is answered at once, without the server's
   time for each in turn. Those the disk cache has (fresh, or to be asked
   about) aren't named. A webgate that doesn't make them ahead answers
   otherwise: not asked again this run */
#define PF_MAX 64
static int pf_none;

static void prefetch(browser *b, int32_t top, int32_t height)
{
	SBUF body;
	long i, k, n = 0;
	struct { long item; unsigned long dist; } *list;
	if (pf_none || !http_gateway[0] || b->p == NULL || (list = malloc(PF_MAX * sizeof *list)) == NULL)
		return;
	/* each picture to fetch once, by how far it is from the window (as
	   next_item takes them) */
	for (i = 0; i < b->p->nitems; i++) {
		const dl_item *d = &b->p->items[i];
		unsigned long dist;
		long j;
		if (d->type != DL_IMAGE || !to_fetch(b, d->img) || img_stale(d->img) ||
		    (!b->trackers && br_tracker(img_url(d->img))))
			continue;	/* (a tracker's isn't named to the Gateway either) */
		for (k = 0; k < n && b->p->items[list[k].item].img != d->img; k++)
			;
		if (k < n)
			continue;
		dist = d->y + d->h > top && d->y < top + height ? 0 :
		       d->y >= top + height ? 1 + (unsigned long) (d->y - (top + height)) :
		       0x40000000UL + (unsigned long) (top - (d->y + d->h));
		if (n == PF_MAX && dist >= list[n - 1].dist)
			continue;
		j = n < PF_MAX ? n++ : n - 1;
		while (j > 0 && list[j - 1].dist > dist) {
			list[j] = list[j - 1];
			j--;
		}
		list[j].item = i;
		list[j].dist = dist;
	}
	sb_init(&body);
	sb_adds(&body, "Referer: ");
	sb_adds(&body, b->url);
	sb_adds(&body, "\n");
	sb_adds(&body, "Accept: image/jpeg,image/png,image/svg+xml,image/gif;q=0.9\n");
	for (k = 0, i = 0; k < n; k++) {
		const ew_img *im = b->p->items[list[k].item].img;
		const char *url = img_url(im);
		char fit[200], variant[64], key[4096], target[URL_MAX], hp[300];
		URL *u = malloc(sizeof *u);
		CKCTX x;
		SBUF ck;
		if (u == NULL)
			break;
		if (!url_parse(u, url, NULL) || !u->special ||
		    (u->hostlen == 7 && memcmp(u->href + u->host, "webgate", 7) == 0)) {
			/* (webgate's own, live view's screen: nothing to make
			   ahead, and the Gateway would look for a site named webgate) */
			free(u);
			continue;
		}
		pic_ask(b, im, url, 0, 0, fit, sizeof fit, variant, sizeof variant);
		/* (what the disk cache has, fresh or to be asked about: not made) */
		str_copy(key, url, sizeof key);
		key[strcspn(key, "#")] = 0;
		if (variant[0] && strlen(key) + strlen(variant) + 2 < sizeof key) {
			strcat(key, "#");
			strcat(key, variant);
		}
		if (dc_has(key)) {
			free(u);
			continue;
		}
		url_target(u, target, sizeof target);
		url_hostport(u, hp, sizeof hp);
		fit[strcspn(fit, "\r")] = 0;
		/* (sb_adds: an address may be longer than sb_printf's line) */
		sb_adds(&body, u->tls ? "https://" : "http://");
		sb_adds(&body, hp);
		sb_adds(&body, target);
		sb_adds(&body, "\t");
		sb_adds(&body, strchr(fit, ':') + 2);
		x.top = 0;
		x.safe = 1;
		x.site = has_scheme(b->url, "http") || has_scheme(b->url, "https") ? b->url : NULL;
		x.script = 0;
		sb_init(&ck);
		if (ck_get(u, &x, &ck) && ck.s != NULL) {
			sb_adds(&body, "\t");
			sb_adds(&body, ck.s);
		}
		sb_free(&ck);
		sb_adds(&body, "\n");
		free(u);
		i++;
	}
	free(list);
	if (i > 0 && body.s != NULL) {
		FSUBMIT post;
		FETCH *f = malloc(sizeof *f);
		int r;
		memset(&post, 0, sizeof post);
		post.post = 1;
		post.body = body.s;
		post.len = body.len;
		str_copy(post.ctype, "text/plain; charset=utf-8", sizeof post.ctype);
		if (f != NULL) {
			r = fetch(b, "http://webgate/prefetch", NULL, 1, "*/*", 4096, 0, &post, f) ? f->status : 0;
			if (r == 409) {
				/* the Gateway hasn't the screen's colours: sent, then the list again */
				free(f->data);
				r = send_colours(b) && fetch(b, "http://webgate/prefetch", NULL, 1, "*/*", 4096, 0, &post, f) ?
				    f->status : 0;
			}
			if (r != 204 && !conn_stop)
				pf_none = 1;	/* (an older webgate) */
			free(f->data);
			free(f);
			if (b->log != NULL) {
				char line[80];
				snprintf(line, sizeof line, "prefetch %ld: %s", i, r == 204 ? "made ahead" : "not made ahead");
				b->log(b->ud, line);
			}
		}
	}
	sb_free(&body);
}

/* the file of a picture: from the network, a file or a data: address.
   Through the Gateway, the picture is asked for as the page can
   show it: no wider than the page (webgate makes a bigger one smaller,
   and WebP and the like JPEG or PNG, saying the picture's own size in
   it: img.c), or as the screen's pens (pens_wanted) at the size it is
   shown (rw x rh when it is to be asked for again at that size, else
   the layout's when it knows it, else no wider than the page) */
static int fetch_picture(browser *b, ew_img *im, int32_t rw, int32_t rh)
{
	const char *url = img_url(im);
	char *data;
	long len = 0;
	if (!http_gateway[0] && !has_scheme(url, "file") && unshowable(url)) {
		b->pic_done++;
		return 0;
	}
	if (has_scheme(url, "data")) {
		data = data_url(url, &len);
	} else {
		FETCH *f = malloc(sizeof *f);
		char host[128], msg[200], fit[160], variant[64];
		long max = img_max / 2 < (4L << 20) ? img_max / 2 : (4L << 20);
		int ok, pens;
		if (f == NULL)
			return 0;
		host_of(url, host, sizeof host);
		if (b->pic_n == 0)
			b->pic_n = waiting(b) + b->pic_done;
		snprintf(msg, sizeof msg, "Pictures: %d of %d from %s...", b->pic_done + 1,
			 b->pic_n > b->pic_done ? b->pic_n : b->pic_done + 1, has_scheme(url, "file") ? "the disk" : host);
		say(b, "%s", msg);
		pens = pic_ask(b, im, url, rw, rh, fit, sizeof fit, variant, sizeof variant);
		fetch_more = http_gateway[0] ? fit : NULL;
		fetch_variant = pens ? variant : NULL;
		fetch_refuse = picture_refuse;
		/* its record from the disk cache will do (each size kept found
		   by it); a record's picture asked for again (a size not kept)
		   is fetched whole */
		fetch_whole = !pens && img_has_record(im);
		fetch_record_ok = !fetch_whole;
		ok = fetch(b, url, b->url, 0, "image/jpeg,image/png,image/svg+xml,image/gif;q=0.9", max, 0, NULL, f);
		if (ok && pens && f->status == 409 && !conn_stop) {
			/* the Gateway hasn't the screen's colours: sent, then asked again */
			free(f->data);
			f->data = NULL;
			fetch_more = fetch_variant = fetch_refuse = NULL;
			if (send_colours(b)) {
				fetch_more = fit;
				fetch_variant = variant;
				fetch_refuse = picture_refuse;
				ok = fetch(b, url, b->url, 0, "image/jpeg,image/png,image/svg+xml,image/gif;q=0.9", max, 0, NULL, f);
			} else {
				ok = 0;
			}
		}
		fetch_more = fetch_refuse = fetch_variant = NULL;
		if (!ok || (f->status != 0 && (f->status < 200 || f->status >= 300))) {
			free(f->data);
			free(f);
			if (conn_stop)
				return -1;
			b->pic_done++;
			return 0;
		}
		b->pic_done++;
		data = f->data;
		len = f->len;
		free(f);
	}
	if (data == NULL)
		return 0;
	return img_set_file(im, data, len);
}

static int pictures_step(browser *b, int32_t top, int32_t height, int32_t *y0, int32_t *y1);

int br_pictures_step(browser *b, int32_t top, int32_t height, int32_t *y0, int32_t *y1)
{
	int r;
	pic_turns = 1;
	r = pictures_step(b, top, height, y0, y1);
	pic_turns = 0;
	return r;
}

static int pictures_step(browser *b, int32_t top, int32_t height, int32_t *y0, int32_t *y1)
{
	CODE_PAD(top < -0x7fffffffL, CP_BROWSE_PICTURES_STEP);
	long k, i;
	int fk;
	ew_img *im;
	int32_t iw, ih, lo = 0x7fffffff, hi = -1;
	int fetched = 0;
	unsigned long t0 = pf_ms(), ms_fetch = 0, ms_decode = 0;
	char what[120];
	*y0 = *y1 = 0;
	if (b->p == NULL)
		return BRP_NONE;
	conn_stop = 0;
	if (b->pf_shows != b->shows) {
		/* (a page's pictures begin: through the Gateway, made ahead) */
		b->pf_shows = b->shows;
		prefetch(b, top, height);
		if (conn_stop)
			return BRP_STOPPED;
	}
	/* a frameset's frames first (they are the page), its pictures (and
	   those of the frames come), then its iframes (an embedded player, a
	   map: less than the page's own pictures) */
	if ((fk = frame_waiting(b, 1)) >= 0)
		goto frame;
	k = next_item(b, top, height);
	if (k < 0) {
		if ((fk = frame_waiting(b, 0)) >= 0)
			goto frame;
		if (!b->pic_relayout)
			return BRP_NONE;
		goto relayout;
	}
	im = b->p->items[k].img;
	if (to_fetch(b, im)) {
		int again = img_stale(im);
		int r = fetch_picture(b, im, 0, 0);
		if (r < 0) {
			img_waiting(im);
			return BRP_STOPPED;
		}
		ms_fetch = pf_ms() - t0;
		if (r == 0 && again && img_state(im) == IMG_HERE) {
			/* asked for again, it didn't come (the server couldn't
			   be reached): shown as it was */
			img_kept(im);
			log_img(b, im, "kept (it didn't come again)", ms_fetch, 0);
		} else if (r == 0) {
			img_failed(im);
			snprintf(what, sizeof what, "failed (%s)", img_why(im));
			log_img(b, im, what, ms_fetch, 0);
		} else if (r == 2) {
			log_img(b, im, "unchanged", ms_fetch, 0);	/* asked for again: as it was decoded */
		}
		fetched = 1;
		/* laid out with a size it hasn't: laid out again */
		img_size(im, &iw, &ih);
		for (i = 0; i < b->p->nitems && iw > 0; i++) {
			const dl_item *d = &b->p->items[i];
			int64_t a, c;
			if (d->type != DL_IMAGE || d->img != im || !(d->flags & DLF_NOSIZE))
				continue;
			a = (int64_t) iw * d->h;
			c = (int64_t) ih * d->w;
			if ((d->flags & DLF_ALT) || (a > c ? a - c : c - a) > (iw > ih ? iw : ih))
				b->pic_relayout = 1;
		}
	}
	/* laid out again at most a quarter of the time while they come
	   (demozoo.org on a stock Falcon, 26 Oct 2026: 3.5 s each, back to
	   back), and once when the last has come */
	if (b->pic_relayout && (pf_ms() - b->pic_laid >= (b->pic_lay_ms * 3 > 2000 ? b->pic_lay_ms * 3 : 2000) ||
				waiting(b) == 0))
		goto relayout;
	/* decoded at each size it is shown at; what to draw again */
	for (i = 0; i < b->p->nitems; i++) {
		const dl_item *d = &b->p->items[i];
		const page *p0 = b->p;
		if (d->type != DL_IMAGE || d->img != im || (d->flags & DLF_ALT))
			continue;
		if (img_refetch(im, DL_PIC_W(d), DL_PIC_H(d)) && img_refetched(im) < 4) {
			/* pens from the Gateway for another size or screen: asked for
			   at this size, for this screen */
			int r;
			br_pic_again = 1;
			r = fetch_picture(b, im, DL_PIC_W(d), DL_PIC_H(d));
			br_pic_again = 0;
			if (r < 0)
				return BRP_STOPPED;
			b->pic_done--;	/* the same picture */
			if (r == 0) {
				img_failed(im);
				snprintf(what, sizeof what, "failed (%s)", img_why(im));
				log_img(b, im, what, 0, 0);
			}
			/* laid out again during the fetch (GEM's turns: a window
			   sized, fulled or moved to the screen's edge): d was the
			   old page's, freed with it; its size is read again from
			   the new one at the next step (the owner's bombs of 1 Nov 2026,
			   pictures through the Gateway fetched again at their size) */
			if (b->p != p0)
				return BRP_LAYOUT;
		}
		if (!img_tried(im, DL_PIC_W(d), DL_PIC_H(d)) && img_state(im) == IMG_HERE) {
			unsigned long t = pf_ms();
			int32_t w = DL_PIC_W(d), h = DL_PIC_H(d);
			int ok;
			if (!fetched)
				say(b, "%s", "Pictures: decoding...");
			MARK("picture: decode");
			ok = img_decode(im, w, h);
			MARK("picture: pens");
			if (!ok && conn_stop)
				return BRP_STOPPED;
			/* its pens for the screen now, GEM's turns between (not
			   as the window is drawn, without them) */
			if (ok && !img_dither(im, w, h) && conn_stop)
				return BRP_STOPPED;
			if (b->p != p0)
				return BRP_LAYOUT;	/* laid out again meanwhile (the window sized) */
			ms_decode += pf_ms() - t;
			snprintf(what, sizeof what, "%s at %ldx%ld", ok ? (img_is_pens(im) ? "pens from the Gateway" :
							       img_from_cache(im) ? "from the cache" : "decoded") :
				 img_why(im), (long) w, (long) h);
			MARK("picture: logged");
			log_img(b, im, what, ms_fetch, pf_ms() - t);
		}
		if (d->y < lo)
			lo = d->y;
		if (d->y + d->h > hi)
			hi = d->y + d->h;
	}
	MARK("pictures: trimmed");
	img_trim();
	if (hi > lo) {
		*y0 = lo;
		*y1 = hi;
	}
	return BRP_DRAWN;
frame:
	/* (GEM's turns either side of the frame's making: the news page's
	   iframe, 85 ms of a stock Falcon's, was in one stretch with the
	   step before it, 110 ms of the speed rig's 100) */
	turn_now = 1;
	gem_turn();
	MARK("frame: made");
	if (!frame_load(b, fk, NULL, 0))
		return BRP_STOPPED;
	turn_now = 1;
	gem_turn();
	t0 = pf_ms();
	k = br_relayout(b, b->width);
	b->pic_laid = pf_ms();
	b->pic_lay_ms = b->pic_laid - t0;	/* (a picture's next waits for it too) */
	if (!k)
		return BRP_STOPPED;
	frames_bury(b->d->frames);
	return BRP_LAYOUT;
relayout:
	b->pic_relayout = 0;
	t0 = pf_ms();
	if (b->relink) {
		b->relink = 0;
		k = relay(b);
		if (!k && conn_stop)
			b->relink = 1;
	} else {
		k = br_relayout(b, b->width);
	}
	if (!k && conn_stop)
		b->pic_relayout = 1;	/* (stopped for what came: again after it) */
	b->pic_laid = pf_ms();
	b->pic_lay_ms = b->pic_laid - t0;
	return k ? BRP_LAYOUT : BRP_STOPPED;
}

int br_bookmark(browser *b)
{
	if (b->cur < 0 || b->url[0] == 0 || has_scheme(b->url, "about"))
		return 0;
	return bm_add(b->url, b->title);
}

/* ---------------------------------------------------------------- saving */

static int name_char(int c)
{
	return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static int to_upper(int c)
{
	return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* n characters of s that a TOS name may hold, in capitals, to out (max
   of them); in an address (pct), '%' and the two digits after it left
   out */
static int name_part(const char *s, long n, int pct, char *out, int max)
{
	int k = 0;
	long i;
	for (i = 0; i < n && k < max; i++) {
		int c = to_upper((unsigned char) s[i]);
		if (c == '%' && pct && i + 2 < n) {
			i += 2;
			continue;
		}
		if (name_char(c))
			out[k++] = (char) c;
	}
	out[k] = 0;
	return k;
}

/* s to e (an address's last part, pct, or a name given) as a TOS name's
   base (8) and ending (5, cut to 3 later), from its last dot; ".tar.gz"
   is ".TGZ" */
static void split_name(const char *s, const char *e, int pct, char *base, char *ext)
{
	const char *dot;
	for (dot = e; dot > s && dot[-1] != '.'; dot--)
		;
	if (dot > s) {
		const char *b = dot - 1;
		name_part(dot, e - dot, pct, ext, 5);
		if (strcmp(ext, "GZ") == 0 && ends_in(s, b, ".tar")) {
			b -= 4;
			strcpy(ext, "TGZ");
		}
		name_part(s, b - s, pct, base, 8);
	} else {
		name_part(s, e - s, pct, base, 8);
		ext[0] = 0;
	}
}

void br_file_name(const char *url, const char *given, const char *mime, char *out, int size)
{
	static const char *const by_mime[][2] = {
		{ "text/html", "HTM" }, { "application/xhtml+xml", "HTM" }, { "text/plain", "TXT" },
		{ "text/css", "CSS" }, { "image/jpeg", "JPG" }, { "image/png", "PNG" }, { "image/gif", "GIF" },
		{ "application/zip", "ZIP" }, { "application/pdf", "PDF" }, { "application/gzip", "GZ" },
		{ "application/x-gzip", "GZ" }, { "application/x-tar+gzip", "TGZ" }, { "application/x-tar", "TAR" }
	};
	static const char *const pages[] = { "HTML", "HTM", "XHTML", "SHTML", "PHP", "ASP", "ASPX", "JSP" };
	const char *p = strstr(url, "://"), *e, *seg;
	char base[9], ext[6], kext[6];
	int page = strcmp(mime, "text/html") == 0 || strcmp(mime, "application/xhtml+xml") == 0;
	int kept = 0, script = 0;	/* the ending is a given name's; the address's is a script's */
	size_t i;

	base[0] = ext[0] = kext[0] = 0;
	if (given != NULL && *given) {
		/* the name given: its last part only (RFC 6266, 4.3), its ending kept */
		const char *g = given;
		e = given + strlen(given);
		for (seg = given; seg < e; seg++)
			if (*seg == '/' || *seg == '\\')
				g = seg + 1;
		split_name(g, e, 0, base, kext);
		kept = kext[0] != 0;
	}
	if (base[0] == 0) {
		/* the address's path's last part, without its query and fragment */
		p = p != NULL ? p + 3 : url;
		e = p + strcspn(p, "?#");
		seg = e;
		while (seg > p && seg[-1] != '/')
			seg--;
		if (seg == p)		/* the host alone */
			seg = e;
		split_name(seg, e, 1, base, ext);
		if (!kept)
			for (i = 0; i < sizeof pages / sizeof pages[0]; i++)
				if (strcmp(ext, pages[i]) == 0) {
					/* a script's ending: a page's, or not the file's */
					if (mime[0] == 0)
						page = 1;
					script = !page;
				}
	}
	if (kept) {
		strcpy(ext, kext);
		for (i = 0; page && i < sizeof pages / sizeof pages[0]; i++)
			if (strcmp(ext, pages[i]) == 0)
				strcpy(ext, "HTM");
	} else if (page) {
		strcpy(ext, "HTM");
	} else if (ext[0] == 0 || script) {
		ext[0] = 0;
		for (i = 0; i < sizeof by_mime / sizeof by_mime[0]; i++)
			if (strcmp(mime, by_mime[i][0]) == 0)
				strcpy(ext, by_mime[i][1]);
		if (mime[0] == 0 && base[0] == 0) {	/* an address ending in / is a page */
			page = 1;
			strcpy(ext, "HTM");
		}
	}
	if (strcmp(ext, "JPEG") == 0)
		strcpy(ext, "JPG");
	ext[3] = 0;
	snprintf(out, (size_t) size, "%s%s%s", base[0] ? base : page ? "INDEX" : "DOWNLOAD", ext[0] ? "." : "", ext);
}

int br_save_page(browser *b, const char *path)
{
	return b->src != NULL && pf_save(path, b->src, b->src_len) == 0;
}

void br_dl_free(browser *b)
{
	free(b->dl.data);
	memset(&b->dl, 0, sizeof b->dl);
}

int br_dl_save(browser *b, const char *path)
{
	int r = b->dl.data != NULL && pf_save(path, b->dl.data, b->dl.len) == 0;
	br_dl_free(b);
	return r;
}

long br_save_buf = 256L << 10, br_saved, br_save_total;

typedef struct {
	browser *b;
	int h;			/* the file, once the answer has begun (-1 before) */
	char *buf;
	long n, size;
	unsigned long said;
	int failed;		/* the disk wouldn't take it: 1 a write, 2 the file itself */
	int cancelled;		/* save_as said no */
	int asked;		/* save_as was asked, the answer held unread meanwhile */
	const char *given;	/* the link's download attribute, or NULL */
	char *path;
	int pathsize;
	int ranges;		/* its server takes ranges (Accept-Ranges: bytes), as it was sent */
	long from;		/* asked again from here (Range), the file open; 0: from its start */
} SAVING;

/* 1: the file saved to is opened for each buffer's write and closed again
   (EWEB.ACC: an accessory's file is the program's in front, which may end
   while the answer comes; the guidelines' 2.2) */
int br_save_shut;
#define SAVE_SHUT 0x7fff	/* s->h: the file made, and closed between writes */

static int save_out(SAVING *s)
{
	if (s->n > 0 && s->h == SAVE_SHUT) {
		int h = pf_open(s->path, PF_APPEND);
		long w = h >= 0 ? pf_write(h, s->buf, s->n) : -1;
		if (h >= 0)
			pf_close(h);
		if (w != s->n) {
			s->failed = 1;
			return 0;
		}
	} else if (s->n > 0 && pf_write(s->h, s->buf, s->n) != s->n) {
		s->failed = 1;
		return 0;
	}
	s->n = 0;
	return 1;
}

static int save_sink(void *ud, const char *data, long n)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_SAVE_SINK);
	SAVING *s = ud;
	while (n > 0) {
		long k = s->size - s->n < n ? s->size - s->n : n;
		memcpy(s->buf + s->n, data, (size_t) k);
		s->n += k;
		data += k;
		n -= k;
		br_saved += k;
		if (s->n == s->size && !save_out(s))
			return 0;
	}
	if (s->b->say != NULL && pf_ms() - s->said >= 500) {
		char t[64];
		s->said = pf_ms();
		snprintf(t, sizeof t, "Saving... %ld KB", br_saved >> 10);
		s->b->say(s->b->ud, t);
	}
	return 1;
}

/* br_save_url's HTTPREQ.head: what came named (the HTML Standard's "get
   the suggested filename", 4.6.5: Content-Disposition's when it says
   attachment, else the download attribute's for an answer from the page's
   own site, else Content-Disposition's inline one), where it goes asked
   of the front end, and the file made */
static int save_head(void *ud, HTTPRESP *rs)
{
	CODE_PAD((uintptr_t) ud == 1, CP_BROWSE_SAVE_HEAD);
	SAVING *s = ud;
	browser *b = s->b;
	const char *v = http_header_at(rs, "Content-Disposition");
	char cd[256], name[16];
	int t = -1;
	cd[0] = 0;
	if (s->from > 0) {
		/* the rest, asked for: its bytes must start where the file
		   ends (Content-Range: bytes FROM-...), else nothing is added */
		v = http_header_at(rs, "Content-Range");
		return rs->status == 206 && rs->encoding == 0 && v != NULL && strncmp(v, "bytes ", 6) == 0 &&
		       strtol(v + 6, NULL, 10) == s->from;
	}
	if (v != NULL)
		t = http_disposition(v, cd, sizeof cd);
	str_copy(b->dl.url, rs->url.href, sizeof b->dl.url);
	str_copy(b->dl.mime, rs->mime, sizeof b->dl.mime);
	if (!(t == 1 && cd[0]) && s->given != NULL && *s->given && same_origin(rs->url.href, b->url))
		str_copy(b->dl.name, s->given, sizeof b->dl.name);
	else
		str_copy(b->dl.name, cd, sizeof b->dl.name);
	br_file_name(b->dl.url, b->dl.name, b->dl.mime, name, sizeof name);
	/* its size, where its server says (a body as it is sent, not packed) */
	v = http_header_at(rs, "Content-Length");
	br_save_total = v != NULL && rs->encoding == 0 ? strtol(v, NULL, 10) : -1;
	if (br_save_total < 0)
		br_save_total = -1;
	v = http_header_at(rs, "Accept-Ranges");
	s->ranges = rs->status == 200 && rs->encoding == 0 && br_save_total > 0 && v != NULL &&
		    strncmp(v, "bytes", 5) == 0;
	if (s->path[0] == 0) {
		if (b->save_as == NULL || !b->save_as(b->ud, name, s->path, s->pathsize)) {
			s->cancelled = 1;
			return 0;
		}
		s->asked = 1;
	}
	s->h = pf_open(s->path, PF_WRITE);
	if (s->h < 0) {
		s->failed = 2;
		return 0;
	}
	if (br_save_shut) {
		pf_close(s->h);
		s->h = SAVE_SHUT;
	}
	return 1;
}

int br_save_url(browser *b, const char *url, const char *given, char *path, int size, char *err, int errlen)
{
	CODE_PAD((uintptr_t) b == 1, CP_BROWSE_BR_SAVE_URL);
	HTTPREQ rq;
	HTTPRESP *rs;
	SBUF body;
	SAVING s;
	char host[128], range[48];
	int ok, tries = 0, made = 0, again = 0;

	br_saved = 0;
	br_save_total = -1;
	err[0] = 0;
	conn_stop = 0;
	/* what is being saved, until the answer says more */
	br_dl_free(b);
	str_copy(b->dl.url, url, sizeof b->dl.url);
	str_copy(b->dl.name, given != NULL ? given : "", sizeof b->dl.name);
	if (!has_scheme(url, "http") && !has_scheme(url, "https")) {
		snprintf(err, (size_t) errlen, "EWeb saves files from http and https addresses.");
		return BRS_FAILED;
	}
	memset(&s, 0, sizeof s);
	s.b = b;
	s.h = -1;
	s.given = given;
	s.path = path;
	s.pathsize = size;
	s.size = br_save_buf > 8192 ? br_save_buf : 8192;
	while ((s.buf = malloc((size_t) s.size)) == NULL && s.size > 8192)
		s.size /= 2;
	rs = malloc(sizeof *rs);
	if (s.buf == NULL || rs == NULL) {
		free(s.buf);
		free(rs);
		snprintf(err, (size_t) errlen, "Out of memory.");
		return BRS_FAILED;
	}
	host_of(url, host, sizeof host);
	say(b, "Opening %s...", host);
	memset(&rq, 0, sizeof rq);
	rq.url = url;
	rq.sink = save_sink;
	rq.head = save_head;
	rq.ud = &s;
	rq.top = 1;		/* a link followed, for its cookies */
	rq.site = has_scheme(b->url, "http") || has_scheme(b->url, "https") ? b->url : NULL;
	rq.referrer = rq.site;
	sb_init(&body);
	for (;;) {
		net_busy++;
		ok = http_request(&rq, rs, &body, err, errlen);
		net_busy--;
		if (!ok && s.ranges && s.h >= 0 && !s.failed && !s.cancelled && !conn_stop && br_saved > s.from &&
		    br_saved < br_save_total && again < 64) {
			/* lost part-way (a big file over a slow line: a server
			   may end a connection that has been open for minutes):
			   the rest asked for, from where the file ends (RFC 9110,
			   14.2), as long as each try brings more */
			if (!save_out(&s))
				break;
			s.from = br_saved;
			snprintf(range, sizeof range, "Range: bytes=%ld-\r\n", s.from);
			rq.headers = range;
			again++;
			err[0] = 0;
			http_resp_free(rs);
			sb_free(&body);
			sb_init(&body);
			say(b, "Asking %s for the rest...", host);
			continue;
		}
		/* lost once the file selector had been up, the answer unread
		   meanwhile: its server may have given up waiting (nginx and
		   Apache end a connection that takes nothing for 60 s), so it is
		   asked for once more, into the file chosen */
		if (ok || !s.asked || s.h < 0 || s.failed || conn_stop || s.from > 0 || tries++)
			break;
		if (s.h != SAVE_SHUT)
			pf_close(s.h);
		s.h = -1;
		made = 1;
		s.asked = 0;
		s.n = 0;
		br_saved = 0;
		err[0] = 0;
		http_resp_free(rs);
		sb_free(&body);
		sb_init(&body);
		say(b, "Opening %s again...", host);
	}
	if (ok && (rs->status < 200 || rs->status >= 300)) {
		snprintf(err, (size_t) errlen, "The server answered %d %.60s.", rs->status, rs->reason);
		ok = 0;
	}
	if (!ok && s.from > 0 && !conn_stop && !s.failed && br_saved == s.from)
		snprintf(err, (size_t) errlen, "The connection was lost after %ld KB, and %.100s wouldn't send the rest.",
			 s.from >> 10, host);
	if (ok && s.h >= 0)
		ok = save_out(&s);
	if (s.failed == 2)
		snprintf(err, (size_t) errlen, "EWeb can't write %.150s.", path);
	else if (s.failed)
		snprintf(err, (size_t) errlen, "The disk is full, or %.150s can't be written.", path);
	if (s.h >= 0 && s.h != SAVE_SHUT)
		pf_close(s.h);
	sb_free(&body);
	http_resp_free(rs);
	free(rs);
	free(s.buf);
	if (!ok) {
		if (s.h >= 0 || made)
			pf_remove(path);
		if (s.cancelled)
			return BRS_CANCELLED;
		if (conn_stop) {
			conn_stop = 0;
			return BRS_STOPPED;
		}
		if (err[0] == 0)
			snprintf(err, (size_t) errlen, "Nothing came.");
		return BRS_FAILED;
	}
	return BRS_SAVED;
}

#ifndef EW_ST
/* a Box shared link (app.box.com/s/NAME, or a company's own
   NAME.app.box.com/s/... and /v/VANITY, a folder in it .../folder/ID):
   its page is a script's, but it comes with the folder's list as JSON,
   Box.postStreamData: the shared item ("sharedName", "itemType") and the
   folder's items, each "typedID" (d_ a folder, f_ a file), "name" and
   "itemSize", 20 a page ("pageCount": ?page=N the next). A folder opens
   as a folder (this page again), a file downloads from Box's
   box_download_shared_file. Its Download all is a script's (a zip Box
   makes through its API), so there is none here */
static int box_url(const char *url)
{
	const char *h, *p;
	if (strncmp(url, "https://", 8) != 0)
		return 0;
	h = url + 8;
	if ((p = strchr(h, '/')) == NULL || p - h < 11 || memcmp(p - 11, "app.box.com", 11) != 0 ||
	    (p - h > 11 && p[-12] != '.'))
		return 0;
	return !strncmp(p, "/s/", 3) || !strncmp(p, "/v/", 3);
}

/* a size Box gives in bytes (digits at p) as the page shows it: past 2 GB
   in GB or TB (a 68030's long holds no more) */
static void box_size(char *out, int size, const char *p)
{
	unsigned long long v = 0;
	if (*p < '0' || *p > '9')
		return;
	for (; *p >= '0' && *p <= '9'; p++)
		v = v * 10 + (unsigned) (*p - '0');
	if (v < 1024)
		snprintf(out, size, "%lu bytes", (unsigned long) v);
	else if (v < 1024UL * 1024)
		snprintf(out, size, "%lu KB", (unsigned long) ((v + 512) >> 10));
	else if (v < 100UL * 1024 * 1024)
		snprintf(out, size, "%lu.%lu MB", (unsigned long) (v >> 20), (unsigned long) ((v & 0xfffff) * 10 >> 20));
	else if (v < 0x7fffffffULL)
		snprintf(out, size, "%lu MB", (unsigned long) ((v + (512UL << 10)) >> 20));
	else if (v < 1024ULL << 30)
		snprintf(out, size, "%lu GB", (unsigned long) ((v + (512UL << 20)) >> 30));
	else
		snprintf(out, size, "%lu.%lu TB", (unsigned long) (v >> 40), (unsigned long) (((v >> 30) & 1023) * 10 / 1024));
}

static void box_items(const char *data, long len, const char *base, const char *shared, share *sh)
{
	const char *p, *e = data + len, *end, *v;
	if ((p = find_text(data, len, "\"items\":[")) == NULL)
		return;
	p += 8;
	if ((end = bc_json_end(p)) == NULL || end > e)
		return;
	while (sh->n < SHARE_MAX && (p = find_text(p, (long) (end - p), "{\"typedID\":\"")) != NULL) {
		share_item *it = &sh->it[sh->n];
		const char *o = p, *oe = bc_json_end(p);
		char tid[40];
		const char *sz = NULL;
		if (oe == NULL || oe > end)
			break;
		p = oe;
		if (bc_json_str(o + 11, tid, sizeof tid) == NULL || (tid[0] != 'd' && tid[0] != 'f') || tid[1] != '_')
			continue;
		if ((v = find_text(o, (long) (oe - o), "\"name\":\"")) == NULL ||
		    bc_json_str(v + 7, it->name, sizeof it->name) == NULL || !it->name[0])
			continue;
		if ((v = find_text(o, (long) (oe - o), "\"itemSize\":")) != NULL)
			sz = v + 11;
		if (sz != NULL)
			box_size(it->size, sizeof it->size, sz);
		if ((v = find_text(o, (long) (oe - o), "\"contentUpdated\":")) != NULL && v[17] >= '0' && v[17] <= '9')
			share_date(it->date, sizeof it->date, strtoul(v + 17, NULL, 10));
		if (tid[0] == 'd') {
			it->folder = 1;
			snprintf(it->url, sizeof it->url, "%s/folder/%s", base, tid + 2);
		} else {
			const char *h = base + 8, *s = strchr(h, '/');
			share_type(it->type, sizeof it->type, it->name);
			snprintf(it->url, sizeof it->url,
				 "https://%.*s/index.php?rm=box_download_shared_file&shared_name=%s&file_id=%s",
				 (int) (s - h), h, shared, tid);
		}
		sh->n++;
	}
}

static int box_share(browser *b, const FETCH *f, share *sh)
{
	char base[512], shared[96], kind[16], page[640];
	const char *d, *v, *e, *s;
	long pages = 1, i;
	size_t n;
	if (!box_url(f->url) || f->status != 200 || f->data == NULL ||
	    (d = find_text(f->data, f->len, "Box.postStreamData = ")) == NULL)
		return 0;
	e = f->data + f->len;
	shared[0] = kind[0] = 0;
	if ((v = find_text(d, (long) (e - d), "\"sharedName\":\"")) != NULL)
		bc_json_str(v + 13, shared, sizeof shared);
	if ((v = find_text(d, (long) (e - d), "\"itemType\":\"")) != NULL)
		bc_json_str(v + 11, kind, sizeof kind);
	if (!shared[0])
		return 0;
	/* the link without its query: /s/NAME or /v/NAME and /folder/ID */
	n = strcspn(f->url, "?#");
	if (n >= sizeof base)
		return 0;
	memcpy(base, f->url, n);
	base[n] = 0;
	sh->service = "Box";
	s = strchr(base + 8, '/');
	snprintf(sh->host, sizeof sh->host, "%.*s", (int) (s - base - 8), base + 8);
	str_copy(sh->page, f->url, sizeof sh->page);
	if ((v = find_text(d, (long) (e - d), "\"currentFolderName\":\"")) != NULL)
		bc_json_str(v + 20, sh->title, sizeof sh->title);
	if (!strcmp(kind, "file")) {
		/* a file's own link: its name from the page's JSON ("name" of
		   the shared file), the file from its item's ID */
		share_item *it = &sh->it[0];
		long id = (v = find_text(d, (long) (e - d), "\"itemID\":")) != NULL ? strtol(v + 9, NULL, 10) : 0;
		if (id <= 0)
			return 0;
		if ((v = find_text(d, (long) (e - d), "\"name\":\"")) != NULL)
			bc_json_str(v + 7, it->name, sizeof it->name);
		if (!it->name[0])
			str_copy(it->name, "The file", sizeof it->name);
		str_copy(sh->title, it->name, sizeof sh->title);
		share_type(it->type, sizeof it->type, it->name);
		if ((v = find_text(d, (long) (e - d), "\"itemSize\":")) != NULL)
			box_size(it->size, sizeof it->size, v + 11);
		if ((v = find_text(d, (long) (e - d), "\"contentUpdated\":")) != NULL && v[17] >= '0' && v[17] <= '9')
			share_date(it->date, sizeof it->date, strtoul(v + 17, NULL, 10));
		snprintf(it->url, sizeof it->url,
			 "https://%s/index.php?rm=box_download_shared_file&shared_name=%s&file_id=f_%ld", sh->host,
			 shared, id);
		sh->n = 1;
		return 1;
	}
	/* (a folder in the link: its address's /folder/ID kept for its
	   folders' own, which go one deeper from the link's root) */
	if ((s = strstr(base + 8, "/folder/")) != NULL)
		base[s - base] = 0;
	box_items(f->data, f->len, base, shared, sh);
	if ((v = find_text(d, (long) (e - d), "\"pageCount\":")) != NULL)
		pages = strtol(v + 12, NULL, 10);
	for (i = 2; i <= pages && i <= 10 && sh->n < SHARE_MAX; i++) {
		FETCH *g = malloc(sizeof *g);
		if (g == NULL)
			break;
		snprintf(page, sizeof page, "%.*s?page=%ld", (int) n, f->url, i);
		if (fetch(b, page, f->url, 0, "text/html,*/*;q=0.1", 4L << 20, 1, NULL, g) && g->status == 200 &&
		    g->data != NULL)
			box_items(g->data, g->len, base, shared, sh);
		free(g->data);
		free(g);
	}
	sh->empty = "Nothing to show: the folder is empty.";
	return 1;
}
#endif

#ifndef EW_ST
/* ---------------------------------------------------------------- the bookmarks' icons */

/* one site's icon looked for, a request a step (bmicon.h): its
   apple-touch-icon.png (Safari's: made for a tile), else the best icon its
   bookmark's page names (bmi_link), else its favicon.ico's PNG */
static int icons_off;			/* the network gave up this run: no more */
static int icons_fails;			/* sites not reached in a row */
static int icon_stage = -1, icon_bm = -1;
/* (icon_origin 248, not the 96 it needs: these, icons_off and icons_fails
   a whole number of 256 bytes, so the BSS after them is at 1.36's places
   modulo 256, as the 68030's data cache saw it) */
static char icon_origin[248], icon_href[1024];

/* the kinds a tile shows */
static int icon_kind(const char *d, long n)
{
	int k = pic_kind((const unsigned char *) d, n);
	return k == PIC_PNG || k == PIC_JPEG || k == PIC_GIF || k == PIC_WEBP || k == PIC_SVG ? k : PIC_NONE;
}

/* what came as an icon kept: 1; 0 nothing a tile can show */
static int icon_keep(const FETCH *f)
{
	long off, len;
	int k;
	if (f->data == NULL || f->len <= 0 || f->status < 200 || f->status >= 300)
		return 0;
	if (bmi_ico_png((const unsigned char *) f->data, f->len, &off, &len))
		return bmi_got(icon_origin, f->data + off, len, PIC_PNG);
	if ((k = icon_kind(f->data, f->len)) == PIC_NONE)
		return 0;
	return bmi_got(icon_origin, f->data, f->len, k);
}

int br_icons_due(void)
{
	return !icons_off && (icon_stage >= 0 || bmi_due());
}

int br_icons_step(browser *b)
{
	FETCH *f;
	char url[1200];
	void (*said)(void *, const char *) = b->say;
	int ok, nothing;
	if (icons_off)
		return 0;
	if (icon_stage < 0 || icon_bm >= bm_n || icon_bm < 0) {
		if ((icon_bm = bmi_next()) < 0)
			return 0;
		if (!bmi_origin(bm_list[icon_bm].url, icon_origin, sizeof icon_origin)) {
			icon_stage = -1;
			return 0;
		}
		icon_stage = 0;
	}
	if ((f = malloc(sizeof *f)) == NULL)
		return 0;
	if (icon_stage == 0)
		snprintf(url, sizeof url, "%s/apple-touch-icon.png", icon_origin);
	else if (icon_stage == 1)
		str_copy(url, bm_list[icon_bm].url, sizeof url);
	else if (icon_stage == 2)
		str_copy(url, icon_href, sizeof url);
	else
		snprintf(url, sizeof url, "%s/favicon.ico", icon_origin);
	conn_stop = 0;
	b->say = NULL;		/* (behind the scenes: nothing on the status line) */
	fetch_bare = 1;		/* (no cookies, not the disk cache: the icon is kept apart) */
	ok = fetch(b, url, icon_origin, 0, icon_stage == 1 ? "text/html,*/*;q=0.1" :
		   "image/png,image/svg+xml,image/*;q=0.8", icon_stage == 1 ? 512L * 1024 : 256L * 1024, 0, NULL, f);
	b->say = said;
	if (conn_stop) {
		/* the user's turn: the same request again later */
		free(f->data);
		free(f);
		return -1;
	}
	nothing = !ok && f->status == 0;
	if (nothing) {
		/* not reached at all: the site isn't looked at again this run,
		   and after three in a row the network is taken to be away */
		bmi_failed(icon_origin);
		icon_stage = -1;
		if (++icons_fails >= 3)
			icons_off = 1;
	} else if (icon_stage == 1) {
		icons_fails = 0;
		icon_href[0] = 0;
		if (ok && f->data != NULL && f->status >= 200 && f->status < 300) {
			char href[1024];
			bmi_link(f->data, f->len, href, sizeof href);
			if (href[0] && !resolve(f->url[0] ? f->url : url, href, icon_href, sizeof icon_href))
				icon_href[0] = 0;
		}
		icon_stage = icon_href[0] && (has_scheme(icon_href, "http") || has_scheme(icon_href, "https")) ? 2 : 3;
		if (icon_href[0] && has_scheme(icon_href, "data")) {
			/* (an icon in the page itself) */
			long n = 0;
			char *d = data_url(icon_href, &n);
			int k = d != NULL ? icon_kind(d, n) : PIC_NONE;
			if (k != PIC_NONE && bmi_got(icon_origin, d, n, k))
				icon_stage = -1;
			free(d);
		}
	} else {
		icons_fails = 0;
		if (ok && icon_keep(f)) {
			icon_stage = -1;
		} else if (icon_stage == 0) {
			icon_stage = 1;
		} else if (icon_stage == 2) {
			icon_stage = 3;
		} else {
			bmi_none(icon_origin);
			icon_stage = -1;
		}
	}
	free(f->data);
	free(f);
	return 1;
}

/* a tile's Remove, from its link's menu (the guidelines' context menus):
   on about:bookmarks, a link to bookmark I gives the address that removes
   it (as its Remove link in ?edit); 0 another page or link */
int br_bookmark_remove_url(const browser *b, const char *link, char *out, int size)
{
	int i, edit;
	if (strncmp(b->url, "about:bookmarks", 15) != 0 || (b->url[15] && b->url[15] != '?'))
		return 0;
	edit = strstr(b->url, "?edit") != NULL;
	for (i = 0; i < bm_n; i++)
		if (!strcmp(bm_list[i].url, link)) {
			snprintf(out, size, "about:bookmarks?%sremove=%d-%08lx", edit ? "edit&" : "", i, bm_mark(i));
			return 1;
		}
	return 0;
}

/* ---------------------------------------------------------------- Drive's sizes and dates */

/* a character of the folder page's _DRIVE_ivd, a JavaScript string of
   JSON (its brackets and quotes as \x5b and \x22, / as \/): the next one
   at *p, unescaped, or -1 at e */
static int ivd_ch(const char **p, const char *e)
{
	const char *q = *p;
	int c, k, v;
	if (q >= e)
		return -1;
	c = (unsigned char) *q++;
	if (c == '\\' && q < e) {
		if ((*q == 'x' || *q == 'u') && e - q > (*q == 'x' ? 2 : 4)) {
			int n = *q == 'x' ? 2 : 4;
			for (v = 0, k = 1; k <= n; k++) {
				int h = q[k];
				h = h >= '0' && h <= '9' ? h - '0' : (h | 32) >= 'a' && (h | 32) <= 'f' ? (h | 32) - 'a' + 10 : -1;
				if (h < 0)
					break;
				v = v * 16 + h;
			}
			if (k > n) {
				*p = q + n + 1;
				return v < 128 ? v : '?';
			}
		}
		c = (unsigned char) *q++;	/* \/ \\ \' and the others: the character */
	}
	*p = q;
	return c;
}

/* an item of _DRIVE_ivd, from its [ at p: the 11th field (when it last
   changed, in ms since 1970) and the 14th (its bytes, as digits), as
   Drive's folder page has them (gdrive-folder, 26 Nov 2026) */
static void ivd_item(const char *p, const char *e, share_item *it, int sized)
{
	int depth = 0, k = 0, c, fresh = 0;
	while ((c = ivd_ch(&p, e)) >= 0) {
		if (c == '"') {		/* a string, to its end */
			while ((c = ivd_ch(&p, e)) >= 0 && c != '"')
				if (c == '\\')
					ivd_ch(&p, e);
			fresh = 0;
			continue;
		}
		if (c == '[')
			depth++;
		else if (c == ']' && --depth <= 0)
			return;
		else if (c == ',' && depth == 1) {
			k++;
			fresh = 1;
			continue;
		} else if (fresh && depth == 1 && c >= '0' && c <= '9') {
			const char *n = p - 1;
			int nd = 0;
			while (n + nd < e && n[nd] >= '0' && n[nd] <= '9')
				nd++;
			if (k == 10 && nd == 13) {
				char sec[11];
				memcpy(sec, n, 10);	/* (seconds: the ms' first ten digits) */
				sec[10] = 0;
				share_date(it->date, sizeof it->date, strtoul(sec, NULL, 10));
			} else if (k == 13 && sized) {
				box_size(it->size, sizeof it->size, n);
				return;
			}
		}
		fresh = 0;
	}
}

/* a Drive folder's items' sizes and dates, from its own page's
   _DRIVE_ivd (the embedded view has a date as Drive writes it, and no
   size): each item found there by its ID; a Google document's size is
   none (Drive's is a token 1024, and its export is made as it is asked) */
static void drive_dates(const FETCH *f, share *sh)
{
	const char *s = find_text(f->data, f->len, "_DRIVE_ivd'] = '"), *e;
	int i, sized = 0;
	if (s == NULL)
		return;
	s += 16;
	if ((e = find_text(s, (long) (f->data + f->len - s), "';")) == NULL)
		return;
	for (i = 0; i < sh->n; i++) {
		share_item *it = &sh->it[i];
		static const char *const at[] = { "download?id=", "/folders/", "/d/" };
		char key[120];
		const char *u = NULL, *q;
		int j, n = 0, file = 0;
		for (j = 0; j < 3 && u == NULL; j++)
			if ((u = strstr(it->url, at[j])) != NULL) {
				u += strlen(at[j]);
				file = j == 0;	/* (a file's download: its size too) */
			}
		if (u == NULL)
			continue;
		while ((u[n] >= '0' && u[n] <= '9') || ((u[n] | 32) >= 'a' && (u[n] | 32) <= 'z') || u[n] == '-' ||
		       u[n] == '_')
			n++;
		if (n < 10 || n > 96)
			continue;
		snprintf(key, sizeof key, "\\x5b\\x22%.*s\\x22,", n, u);
		if ((q = find_text(s, (long) (e - s), key)) == NULL)
			continue;
		ivd_item(q, e, it, file);
		sized |= it->size[0] != 0;
	}
	if (!sized)
		sh->note = "Drive gives this folder's files without their sizes.";
}
#endif
