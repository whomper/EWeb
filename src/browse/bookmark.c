/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bookmark.c - EWeb's bookmarks (bookmark.h): Netscape's bookmark file,
 * read and written.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bookmark.h"
#include "plat.h"
#include "util.h"
#include "codepad.h"

BM *bm_list;
int bm_n;
char **bm_folders;
int bm_nfolders;
unsigned bm_changes;
static int bm_cap;
static char bm_path[256];

void bm_free(void)
{
	CODE_PAD(bm_n < -30000, CP_BOOKMARK_BM_FREE);
	int i;
	for (i = 0; i < bm_n; i++) {
		free(bm_list[i].url);
		free(bm_list[i].title);
	}
	free(bm_list);
	bm_list = NULL;
	bm_n = bm_cap = 0;
	for (i = 0; i < bm_nfolders; i++)
		free(bm_folders[i]);
	free(bm_folders);
	bm_folders = NULL;
	bm_nfolders = 0;
	bm_changes++;
}

/* the folder named name (UTF-8), made if it isn't there; -1 out of
   memory */
static int folder_of(const char *name)
{
	int i;
	char **l, *n;
	for (i = 0; i < bm_nfolders; i++)
		if (strcmp(bm_folders[i], name) == 0)
			return i;
	l = realloc(bm_folders, (size_t) (bm_nfolders + 1) * sizeof *l);
	if (l == NULL)
		return -1;
	bm_folders = l;
	if ((n = malloc(strlen(name) + 1)) == NULL)
		return -1;
	strcpy(n, name);
	bm_folders[bm_nfolders] = n;
	return bm_nfolders++;
}

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static int space(int c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

/* s (to end) starts with word, in any case */
static int starts(const char *s, const char *end, const char *word)
{
	for (; *word; s++, word++)
		if (s >= end || lower((unsigned char) *s) != *word)
			return 0;
	return 1;
}

static void put_utf8(SBUF *b, unsigned long c)
{
	if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
		c = 0xFFFD;
	if (c < 0x80) {
		sb_addc(b, (char) c);
	} else if (c < 0x800) {
		sb_addc(b, (char) (0xC0 | (c >> 6)));
		sb_addc(b, (char) (0x80 | (c & 0x3F)));
	} else if (c < 0x10000) {
		sb_addc(b, (char) (0xE0 | (c >> 12)));
		sb_addc(b, (char) (0x80 | ((c >> 6) & 0x3F)));
		sb_addc(b, (char) (0x80 | (c & 0x3F)));
	} else {
		sb_addc(b, (char) (0xF0 | (c >> 18)));
		sb_addc(b, (char) (0x80 | ((c >> 12) & 0x3F)));
		sb_addc(b, (char) (0x80 | ((c >> 6) & 0x3F)));
		sb_addc(b, (char) (0x80 | (c & 0x3F)));
	}
}

/* s to end as text: the character references these files have decoded,
   tags left out, white space made one space and trimmed */
static char *text_of(const char *s, const char *end)
{
	static const struct {
		const char *name;
		char c;
	} named[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' } };
	SBUF b;
	int gap = 0;
	size_t i;
	sb_init(&b);
	while (s < end) {
		unsigned char c = (unsigned char) *s;
		if (c == '<') {
			while (s < end && *s != '>')
				s++;
			s++;
			continue;
		}
		if (space(c) || c < 0x20) {	/* control characters (a NUL too) as white space */
			gap = 1;
			s++;
			continue;
		}
		if (c == '&' && s + 1 < end && s[1] == '#') {
			const char *p = s + 2;
			unsigned long v = 0;
			int hex = p < end && (*p == 'x' || *p == 'X'), n = 0;
			if (hex)
				p++;
			for (; p < end && n < 8; p++, n++) {
				int d = *p >= '0' && *p <= '9' ? *p - '0' :
					hex && lower((unsigned char) *p) >= 'a' && lower((unsigned char) *p) <= 'f' ?
					lower((unsigned char) *p) - 'a' + 10 : -1;
				if (d < 0)
					break;
				v = v * (hex ? 16 : 10) + (unsigned long) d;
			}
			if (n > 0) {
				s = p < end && *p == ';' ? p + 1 : p;
				if (v <= 0x20 || v == 0x7F || (v >= 0x80 && v < 0xA0)) {
					gap = 1;	/* a space or a control character: white space */
					continue;
				}
				if (gap && b.len > 0)
					sb_addc(&b, ' ');
				gap = 0;
				put_utf8(&b, v);
				continue;
			}
		}
		if (c == '&' && starts(s + 1, end, "nbsp;")) {
			gap = 1;
			s += 6;
			continue;
		}
		if (gap && b.len > 0)
			sb_addc(&b, ' ');
		gap = 0;
		if (c == '&') {
			for (i = 0; i < sizeof named / sizeof named[0]; i++)
				if (starts(s + 1, end, named[i].name)) {
					sb_addc(&b, named[i].c);
					s += 1 + strlen(named[i].name);
					break;
				}
			if (i < sizeof named / sizeof named[0])
				continue;
		}
		sb_addc(&b, (char) c);
		s++;
	}
	return sb_steal(&b);
}

/* a bookmark at the end, in the folder named folder (made, the first
   time it has one); 0 out of memory */
static int add(const char *url, long ulen, const char *t, const char *tend, const char *folder)
{
	CODE_PAD((uintptr_t) url == 1, CP_BOOKMARK_ADD);
	int f;
	char *u, *title;
	if (bm_n == bm_cap) {
		int cap = bm_cap ? bm_cap * 2 : 32;
		BM *l = realloc(bm_list, (size_t) cap * sizeof *l);
		if (l == NULL)
			return 0;
		bm_list = l;
		bm_cap = cap;
	}
	u = text_of(url, url + ulen);
	title = text_of(t, tend);
	/* no address, a bookmarklet or Firefox's place: query: left out */
	if (u == NULL || title == NULL || u[0] == 0 || starts(u, u + strlen(u), "javascript:") ||
	    starts(u, u + strlen(u), "place:")) {
		free(u);
		free(title);
		return u != NULL && title != NULL;	/* none: left out */
	}
	if ((f = folder_of(folder)) < 0) {
		free(u);
		free(title);
		return 0;
	}
	bm_list[bm_n].url = u;
	bm_list[bm_n].title = title;
	bm_list[bm_n].folder = f;
	bm_n++;
	bm_changes++;
	return 1;
}

/* each folder's bookmarks together, in the order they came: the
   folders' order (a folder's are counted from its first bookmark) */
static void group(void)
{
	int i, j;
	for (i = 1; i < bm_n; i++) {
		BM x = bm_list[i];
		for (j = i; j > 0 && bm_list[j - 1].folder > x.folder; j--)
			bm_list[j] = bm_list[j - 1];
		bm_list[j] = x;
	}
}

/* the folders a bookmark is in, outermost first: each <DT><H3>'s name,
   for the <DL> after it */
#define BM_DEPTH 16

/* a tag named name at p ("<name" then a space, '>' or '/') */
static int tag_at(const char *p, const char *end, const char *name)
{
	CODE_PAD((uintptr_t) p == 1, CP_BOOKMARK_TAG_AT);
	size_t n = strlen(name);
	return p < end && *p == '<' && starts(p + 1, end, name) && p + 1 + (long) n < end &&
	       (space((unsigned char) p[1 + n]) || p[1 + n] == '>' || p[1 + n] == '/');
}

int bm_parse(const char *data, long len)
{
	CODE_PAD((uintptr_t) data == 1, CP_BOOKMARK_BM_PARSE);
	const char *p = data, *end = data + len;
	char *names[BM_DEPTH], *pending = NULL;
	int depth = 0, ok = 1, i;
	bm_free();
	while (p < end) {
		const char *href = NULL, *t;
		long hlen = 0;
		if (*p != '<') {
			p++;
			continue;
		}
		if (tag_at(p, end, "h3")) {
			/* a folder's name, for the list after it */
			while (p < end && *p != '>')
				p++;
			t = ++p;
			while (p < end && !(*p == '<' && starts(p + 1, end, "/h3")))
				p++;
			free(pending);
			if ((pending = text_of(t, p)) == NULL) {
				ok = 0;
				break;
			}
			continue;
		}
		if (tag_at(p, end, "dl")) {
			/* a list: the folder just named, else its parent's */
			char *n = pending;
			pending = NULL;
			if (n == NULL && depth > 0 && depth <= BM_DEPTH) {
				if ((n = malloc(strlen(names[depth - 1]) + 1)) != NULL)
					strcpy(n, names[depth - 1]);
			} else if (n == NULL && (n = malloc(1)) != NULL) {
				n[0] = 0;
			}
			if (n == NULL) {
				ok = 0;
				break;
			}
			if (depth < BM_DEPTH)
				names[depth] = n;
			else
				free(n);
			depth++;
			p += 3;
			continue;
		}
		if (starts(p + 1, end, "/dl") && p + 4 < end && (space((unsigned char) p[4]) || p[4] == '>')) {
			if (depth > 0 && --depth < BM_DEPTH)
				free(names[depth]);
			p += 4;
			continue;
		}
		if (!starts(p + 1, end, "a") || p + 2 >= end || !space((unsigned char) p[2])) {
			p++;
			continue;
		}
		/* the tag's attributes: its href */
		for (p += 2; p < end && *p != '>';) {
			if (space((unsigned char) *p)) {
				p++;
				continue;
			}
			if (starts(p, end, "href") && p + 4 < end && (p[4] == '=' || space((unsigned char) p[4]))) {
				p += 4;
				while (p < end && space((unsigned char) *p))
					p++;
				if (p < end && *p == '=') {
					p++;
					while (p < end && space((unsigned char) *p))
						p++;
					if (p < end && (*p == '"' || *p == '\'')) {
						char q = *p++;
						href = p;
						while (p < end && *p != q)
							p++;
						hlen = p - href;
						if (p < end)
							p++;
					} else {
						href = p;
						while (p < end && !space((unsigned char) *p) && *p != '>')
							p++;
						hlen = p - href;
					}
				}
				continue;
			}
			/* another attribute: its name, then its value if any */
			while (p < end && !space((unsigned char) *p) && *p != '>' && *p != '=')
				p++;
			if (p < end && *p == '=') {
				p++;
				if (p < end && (*p == '"' || *p == '\'')) {
					char q = *p++;
					while (p < end && *p != q)
						p++;
					if (p < end)
						p++;
				} else {
					while (p < end && !space((unsigned char) *p) && *p != '>')
						p++;
				}
			}
		}
		if (p >= end)
			break;
		t = ++p;
		while (p < end && !(*p == '<' && starts(p + 1, end, "/a")))
			p++;
		if (href != NULL) {
			if (!add(href, hlen, t, p, depth > 0 && depth <= BM_DEPTH ? names[depth - 1] :
				 depth > BM_DEPTH ? names[BM_DEPTH - 1] : "")) {
				ok = 0;
				break;
			}
		}
	}
	free(pending);
	for (i = 0; i < depth && i < BM_DEPTH; i++)
		free(names[i]);
	if (!ok)
		return 0;
	group();
	return 1;
}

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

char *bm_write(long *len)
{
	CODE_PAD((uintptr_t) len == 1, CP_BOOKMARK_BM_WRITE);
	SBUF s;
	int i, f;
	sb_init(&s);
	sb_adds(&s, "<!DOCTYPE NETSCAPE-Bookmark-file-1>\r\n"
		"<!-- EWeb's bookmarks: read and written by EWEB.PRG, and by other browsers'"
		" bookmark import and export. -->\r\n"
		"<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\r\n"
		"<TITLE>Bookmarks</TITLE>\r\n<H1>Bookmarks</H1>\r\n<DL><p>\r\n");
	for (f = 0; f < bm_nfolders; f++) {
		/* each folder that has bookmarks, its list after its name;
		   those outside any folder in the file's own list */
		int named = bm_folders[f][0] != 0, any = 0;
		for (i = 0; i < bm_n; i++) {
			if (bm_list[i].folder != f)
				continue;
			if (named && !any) {
				sb_adds(&s, "    <DT><H3>");
				esc(&s, bm_folders[f]);
				sb_adds(&s, "</H3>\r\n    <DL><p>\r\n");
			}
			any = 1;
			sb_adds(&s, named ? "        <DT><A HREF=\"" : "    <DT><A HREF=\"");
			esc(&s, bm_list[i].url);
			sb_adds(&s, "\">");
			esc(&s, bm_list[i].title);
			sb_adds(&s, "</A>\r\n");
		}
		if (named && any)
			sb_adds(&s, "    </DL><p>\r\n");
	}
	sb_adds(&s, "</DL><p>\r\n");
	*len = s.len;
	return sb_steal(&s);
}

/* the list on the disk at once (6.5); 1 written (or nowhere to) */
static int save(void)
{
	long len;
	char *d;
	int ok;
	if (bm_path[0] == 0)
		return 1;
	d = bm_write(&len);
	if (d == NULL)
		return 0;
	ok = pf_save(bm_path, d, len) == 0;
	free(d);
	return ok;
}

void bm_file(const char *path)
{
	long len;
	char *d;
	str_copy(bm_path, path, sizeof bm_path);
	d = pf_load(path, &len);
	bm_free();
	if (d != NULL)
		bm_parse(d, len);
	free(d);
}

int bm_find(const char *url)
{
	int i;
	for (i = 0; i < bm_n; i++)
		if (strcmp(bm_list[i].url, url) == 0)
			return i;
	return -1;
}

int bm_add(const char *url, const char *title)
{
	CODE_PAD((uintptr_t) url == 1, CP_BOOKMARK_BM_ADD);
	int n = bm_n, f = 0, at, i;
	if (bm_find(url) >= 0)
		return -1;
	/* through the file's own escaping: what is kept is what is read */
	{
		SBUF u, t;
		int ok;
		sb_init(&u);
		sb_init(&t);
		esc(&u, url);
		esc(&t, title);
		ok = u.s != NULL && add(u.s, u.len, t.s ? t.s : "", t.s ? t.s + t.len : "",
				       bm_nfolders > 0 ? bm_folders[0] : "");
		sb_free(&u);
		sb_free(&t);
		if (!ok || bm_n == n)
			return 0;
	}
	/* at the end of the first folder's */
	for (at = 0; at < n && bm_list[at].folder == f; at++)
		;
	{
		BM x = bm_list[n];
		for (i = n; i > at; i--)
			bm_list[i] = bm_list[i - 1];
		bm_list[at] = x;
	}
	if (!save()) {
		BM x = bm_list[at];
		for (i = at; i < n; i++)
			bm_list[i] = bm_list[i + 1];
		bm_n--;
		free(x.url);
		free(x.title);
		return 0;
	}
	return 1;
}

int bm_remove(int i)
{
	CODE_PAD(i < -30000, CP_BOOKMARK_BM_REMOVE);
	BM gone;
	if (i < 0 || i >= bm_n)
		return 0;
	gone = bm_list[i];
	memmove(bm_list + i, bm_list + i + 1, (size_t) (bm_n - i - 1) * sizeof *bm_list);
	bm_n--;
	if (!save()) {
		memmove(bm_list + i + 1, bm_list + i, (size_t) (bm_n - i) * sizeof *bm_list);
		bm_list[i] = gone;
		bm_n++;
		return 0;
	}
	free(gone.url);
	free(gone.title);
	bm_changes++;
	return 1;
}

unsigned long bm_mark(int i)
{
	const char *u = bm_list[i].url;
	unsigned long h = 2166136261UL;
	for (; *u; u++)
		h = ((h ^ (unsigned char) *u) * 16777619UL) & 0xFFFFFFFFUL;
	return h;
}

int bm_move(int i, int j, int f)
{
	BM x, *was;
	int at = 0;
	if (i < 0 || i >= bm_n || j >= bm_n || (j < 0 && (f < 0 || f >= bm_nfolders)) || i == j)
		return i == j;
	/* the list as it was, put back if the disk won't take the new one */
	if ((was = malloc((size_t) bm_n * sizeof *was)) == NULL)
		return 0;
	memcpy(was, bm_list, (size_t) bm_n * sizeof *was);
	x = bm_list[i];
	if (j >= 0) {
		x.folder = bm_list[j].folder;
		at = j > i ? j - 1 : j;
	}
	memmove(bm_list + i, bm_list + i + 1, (size_t) (bm_n - i - 1) * sizeof *bm_list);
	if (j < 0) {
		/* after folder f's last; a folder with none: where its place in
		   the folders' order puts it (each folder's together, in order) */
		x.folder = f;
		for (at = 0; at < bm_n - 1 && bm_list[at].folder <= f; at++)
			;
	}
	memmove(bm_list + at + 1, bm_list + at, (size_t) (bm_n - 1 - at) * sizeof *bm_list);
	bm_list[at] = x;
	if (!save()) {
		memcpy(bm_list, was, (size_t) bm_n * sizeof *was);
		free(was);
		return 0;
	}
	free(was);
	bm_changes++;
	return 1;
}

int bm_rename(int i, const char *title)
{
	char *t, *was;
	size_t n;
	if (i < 0 || i >= bm_n || title == NULL)
		return 0;
	/* (a name of one line, its spaces at the ends left out) */
	while (*title == ' ' || *title == '\t')
		title++;
	n = strlen(title);
	while (n > 0 && (title[n - 1] == ' ' || title[n - 1] == '\t'))
		n--;
	if ((t = malloc(n + 1)) == NULL)
		return 0;
	memcpy(t, title, n);
	t[n] = 0;
	for (size_t k = 0; k < n; k++)
		if (t[k] == '\r' || t[k] == '\n')
			t[k] = ' ';
	was = bm_list[i].title;
	bm_list[i].title = t;
	if (!save()) {
		bm_list[i].title = was;
		free(t);
		return 0;
	}
	free(was);
	bm_changes++;
	return 1;
}

unsigned long bm_fmark(int f)
{
	const char *u = bm_folders[f];
	unsigned long h = 2166136261UL;
	for (; *u; u++)
		h = ((h ^ (unsigned char) *u) * 16777619UL) & 0xFFFFFFFFUL;
	return h ^ 0x5a5a5a5aUL;
}

int bm_rename_folder(int f, const char *name)
{
	char *t, *was;
	size_t n, k;
	int g;
	if (f < 0 || f >= bm_nfolders || !bm_folders[f][0] || name == NULL)
		return 0;
	while (*name == ' ' || *name == '\t')
		name++;
	n = strlen(name);
	while (n > 0 && (name[n - 1] == ' ' || name[n - 1] == '\t'))
		n--;
	if (n == 0)
		return 0;	/* (no name: the file's own list, not a folder) */
	if ((t = malloc(n + 1)) == NULL)
		return 0;
	memcpy(t, name, n);
	t[n] = 0;
	for (k = 0; k < n; k++)
		if (t[k] == '\r' || t[k] == '\n')
			t[k] = ' ';
	for (g = 0; g < bm_nfolders; g++)
		if (g != f && strcmp(bm_folders[g], t) == 0) {
			free(t);	/* (another folder's name: two would read as one) */
			return 0;
		}
	was = bm_folders[f];
	bm_folders[f] = t;
	if (!save()) {
		bm_folders[f] = was;
		free(t);
		return 0;
	}
	free(was);
	bm_changes++;
	return 1;
}
