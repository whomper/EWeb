/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bmgrid.c - about:bookmarks as a grid of tiles, as Safari's Favorites
 * (the owner, 5 Dec 2026; DESIGN.md, A grid of tiles): a section a
 * folder, each site's icon (bmicon.h; its first letter on a colour of its
 * own until the icon has come) over its title. On the Atari it is in
 * EWEBBM.OVL with bmicon.c (atari/bm_ovl.h); the ST edition keeps
 * browse.c's list.
 *
 * Each tile is <div class=t id=bN> (N its place in bm_list) and each
 * folder's section <div class=s id=fN>: what ui/win.c's drag finds under
 * the mouse (a tile dragged onto another, or onto a folder's section:
 * the owner, 5 Dec 2026).
 */
#include <stdio.h>
#include <string.h>

#include "util.h"
#include "bookmark.h"
#include "bmicon.h"
#include "bmgrid.h"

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

/* a tile's label: the title (else the address's host), cut to two of
   the tile's lines */
static void tile_label(SBUF *s, int i)
{
	char host[128], cut[120];
	const char *t = bm_list[i].title;
	int n = 0, k = 0, most = 25;
	if (!t[0]) {
		/* (a host is one word, broken nowhere: a line's worth) */
		host_of(bm_list[i].url, host, sizeof host);
		t = strncmp(host, "www.", 4) == 0 ? host + 4 : host;
		most = 10;
	}
	/* (25 characters and an ellipsis: two lines of 12 px DejaVu Sans in
	   a tile 84 px wide; UTF-8, a character its first byte and those
	   that follow) */
	while (t[k] && k < (int) sizeof cut - 4 && !(n == most && (t[k] & 0xC0) != 0x80)) {
		if ((t[k] & 0xC0) != 0x80)
			n++;
		cut[k] = t[k];
		k++;
	}
	if (t[k]) {
		while (k > 0 && cut[k - 1] == ' ')
			k--;
		cut[k] = 0;
		strcat(cut, "\xE2\x80\xA6");
	} else {
		cut[k] = 0;
	}
	esc(s, cut);
}

/* an icon's corners rounded as Safari's (the owner, 6 Dec 2026): EWeb
   doesn't round a box (border-radius), so the page's white is drawn over
   each corner, a quarter of a square less a quarter circle, the icon's
   tenth of a turn its radius (12 px of 52) */
#define CORNERS "<svg viewBox=\"0 0 52 52\"><path fill=\"#fff\" d=\"M0 0H12A12 12 0 0 0 0 12Z" \
		"M52 0V12A12 12 0 0 0 40 0Z" "M52 52H40A12 12 0 0 0 52 40Z" "M0 52V40A12 12 0 0 0 12 52Z\"/></svg>"

/* edit mode's two marks under a tile, 16 by 16: a trash can (red) and a pen */
#define TRASH "<svg viewBox=\"0 0 16 16\"><path fill=\"#b00\" d=\"M6 1H10V2H14V4H2V2H6Z" \
		"M3 5H13L12 15H4ZM5.5 7V13H7V7ZM9 7V13H10.5V7Z\"/></svg>"
#define PEN "<svg viewBox=\"0 0 16 16\"><path fill=\"#333\" d=\"M11 1L15 5L6 14L2 15L1 14L2 10Z" \
		"\"/></svg>"

int bmg_page(SBUF *s, int edit, const char *style)
{
	/* the letters' colours: a site's always the same one */
	static const char *const tint[] = { "#5b6ee1", "#d9534f", "#3a9d5d", "#e08a2e", "#8e5bd1", "#2a9bb8",
					    "#c2477d", "#6b7a3a" };
	int i, f = -1;
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>Bookmarks</title>");
	sb_adds(s, style);
	sb_adds(s, "<style>h1{display:inline}.ed{font-size:13px;margin-left:16px}"
		   "h2{font-size:15px;color:#555;margin:18px 0 8px;font-weight:bold}"
		   ".g{display:flex;flex-wrap:wrap}"
		   ".t{width:84px;margin:0 4px 14px 0;text-align:center}.t a{display:block;color:#222;text-decoration:none}"
		   ".i{position:relative;display:flex;align-items:center;width:52px;height:52px;margin:0 auto 5px;"
		   "overflow:hidden;background:#eee}"
		   ".i img{display:block;width:52px}"	/* (its own shape: one not square in the middle) */
		   ".i svg{position:absolute;left:0;top:0;width:52px;height:52px}"
		   ".c{display:block;width:52px;height:52px;line-height:52px;font-size:28px;text-align:center;color:#fff}"
		   ".l{display:block;font-size:12px;line-height:14px;height:28px;overflow:hidden}"
		   ".ed2{display:flex;justify-content:center;margin-top:3px}"
		   ".ed2 a{display:block;width:16px;height:16px;margin:0 6px}.ed2 svg{width:16px;height:16px}.fp{display:inline-block;width:16px;height:16px;margin-left:8px;vertical-align:middle}.fp svg{width:16px;height:16px}</style></head><body><h1>Bookmarks</h1>");
	if (bm_n > 0)
		sb_adds(s, edit ? "<a class=ed href=\"about:bookmarks\">Done</a>" :
			   "<a class=ed href=\"about:bookmarks?edit\">Edit</a>");
	if (bm_n == 0)
		sb_adds(s, "<p>None yet: Bookmarks &gt; Add bookmark (^D) keeps the page shown here, and in "
			   "the Bookmarks menu.</p>");
	for (i = 0; i < bm_n; i++) {
		char icon[400], host[128], mark[120];
		const char *h;
		if (bm_list[i].folder != f) {
			/* a folder's tiles, under its name (the file's own list: none) */
			if (f >= 0)
				sb_adds(s, "</div></div>");
			f = bm_list[i].folder;
			snprintf(mark, sizeof mark, "<div class=s id=f%d>", f);
			sb_adds(s, mark);
			if (f < bm_nfolders && bm_folders[f][0]) {
				sb_adds(s, "<h2>");
				esc(s, bm_folders[f]);
				if (edit) {
					/* a pen by its name that renames it (the owner, 12 Dec 2026) */
					snprintf(mark, sizeof mark, " <a class=fp href=\"about:bookmarks?edit&rename=f%d-%08lx\" "
						 "title=Rename>", f, bm_fmark(f));
					sb_adds(s, mark);
					sb_adds(s, PEN "</a>");
				}
				sb_adds(s, "</h2>");
			}
			sb_adds(s, "<div class=g>");
		}
		snprintf(mark, sizeof mark, "<div class=t id=b%d><a href=\"", i);
		sb_adds(s, mark);
		esc(s, bm_list[i].url);
		sb_adds(s, "\"><span class=i>");
		if (bmi_url(bm_list[i].url, icon, sizeof icon)) {
			sb_adds(s, "<img alt=\"\" src=\"");
			esc(s, icon);
			sb_adds(s, "\">");
		} else {
			unsigned long hash = 2166136261UL;
			char letter[8];
			host_of(bm_list[i].url, host, sizeof host);
			h = strncmp(host, "www.", 4) == 0 ? host + 4 : host;
			for (; *h; h++)
				hash = ((hash ^ (unsigned char) *h) * 16777619UL) & 0xFFFFFFFFUL;
			h = strncmp(host, "www.", 4) == 0 ? host + 4 : host;
			snprintf(letter, sizeof letter, "%c", *h >= 'a' && *h <= 'z' ? *h - 'a' + 'A' : *h ? *h : '?');
			sb_adds(s, "<span class=c style=\"background:");
			sb_adds(s, tint[(hash >> 16) % (sizeof tint / sizeof tint[0])]);
			sb_adds(s, "\">");
			esc(s, letter);
			sb_adds(s, "</span>");
		}
		sb_adds(s, CORNERS "</span><span class=l>");
		tile_label(s, i);
		sb_adds(s, "</span></a>");
		if (edit) {
			/* a trash can that deletes it and a pen that renames it
			   (the owner, 10 Dec 2026) */
			snprintf(mark, sizeof mark, "<span class=ed2><a href=\"about:bookmarks?edit&remove=%d-%08lx\" "
				 "title=Delete>", i, bm_mark(i));
			sb_adds(s, mark);
			sb_adds(s, TRASH "</a><a href=\"about:bookmarks?edit&rename=");
			snprintf(mark, sizeof mark, "%d-%08lx\" title=Rename>", i, bm_mark(i));
			sb_adds(s, mark);
			sb_adds(s, PEN "</a></span>");
		}
		sb_adds(s, "</div>");
	}
	if (f >= 0)
		sb_adds(s, "</div></div>");
	sb_adds(s, "<p class=small>They are kept in BOOKMARK.HTM, next to EWEB.PRG: a file other browsers "
		   "import and export. Drag a tile to move it, onto another or into a folder.</p></body></html>");
	return 1;
}
