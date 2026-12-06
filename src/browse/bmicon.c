/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bmicon.c - the bookmarks' sites' icons (bmicon.h).
 *
 * ICONS.TXT has a line a site: its origin, a tab, Y (its icon is the
 * file named next) or N (none found, on the day next: looked at again
 * after BMI_AGAIN days), a tab, the file's name, a tab, the day. A
 * site that couldn't be reached is only remembered until quit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bmicon.h"
#include "bookmark.h"
#include "pic.h"
#include "plat.h"
#include "util.h"

#define BMI_AGAIN 30		/* days before a site with none is looked at again */

typedef struct {
	char origin[96];
	char state;		/* 'Y' its icon is file, 'N' none, 'F' not reached (this run) */
	char file[16];
	long day;
} bmi_entry;

static char dir[256];
static bmi_entry *ent;
static int nent, cap, loaded, dirty, came;
/* the entries by their origins' hashes (open addressing, -1 empty, nslot
   a power of 2 at least twice nent): a site found in a step, not a pass
   over the list, for each bookmark of a big file (a Safari export's
   hundreds) as about:bookmarks is made and the next icon looked for */
static int *slot, nslot;
/* where bmi_next looks from: the bookmarks before it settled, for
   bm_changes' count of the list (bmi_next at each rest of the event loop:
   a step, not the whole list each time) */
static int from;
static unsigned from_changes;

void bmi_dir(const char *d)
{
	/* (the list read again from the new folder, when first needed) */
	free(ent);
	ent = NULL;
	nent = cap = loaded = dirty = came = 0;
	free(slot);
	slot = NULL;
	nslot = 0;
	from_changes = bm_changes - 1;
	str_copy(dir, d, sizeof dir);
}

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* the day, as a number that grows with it (31 days a month will do) */
static long today(void)
{
	PFTIME t;
	pf_now(&t);
	return ((long) t.year * 12 + t.mon - 1) * 31 + t.day - 1;
}

int bmi_origin(const char *url, char *out, int size)
{
	const char *h;
	int o, n;
	for (n = 0; n < 8 && url[n] && lower((unsigned char) url[n]) == "https://"[n]; n++)
		;
	if (n == 8 || (n == 4 && strncmp(url + 4, "://", 3) == 0))
		n = n == 8 ? 8 : 7;
	else
		return 0;
	h = url + n;
	if (size <= n + 1)
		return 0;
	memcpy(out, n == 8 ? "https://" : "http://", (size_t) n);
	for (o = n; *h && *h != '/' && *h != '?' && *h != '#' && o < size - 1; h++) {
		if (*h == '@')
			o = n;	/* (a user name before the host: left out) */
		else
			out[o++] = (char) lower((unsigned char) *h);
	}
	out[o] = 0;
	return o > n;
}

static int reindex(void);

static void load(void)
{
	char path[300], *d, *p, *line;
	long len;
	if (loaded)
		return;
	loaded = 1;
	if (!dir[0])
		return;
	path_join(path, sizeof path, dir, "icons.txt");
	if ((d = pf_load(path, &len)) == NULL)
		return;
	for (p = d; *p; p = line) {
		char *f[4];
		int k = 0;
		line = p + strcspn(p, "\r\n");
		if (*line)
			*line++ = 0;
		while (*line == '\r' || *line == '\n')
			line++;
		f[k++] = p;
		while (k < 4 && (p = strchr(p, '\t')) != NULL) {
			*p++ = 0;
			f[k++] = p;
		}
		if (k < 4 || (f[1][0] != 'Y' && f[1][0] != 'N') || strlen(f[0]) >= sizeof ent->origin ||
		    strlen(f[2]) >= sizeof ent->file || strchr(f[2], '\\') != NULL || strchr(f[2], '/') != NULL)
			continue;
		if (nent == cap) {
			int c = cap ? cap * 2 : 32;
			bmi_entry *e = realloc(ent, (size_t) c * sizeof *e);
			if (e == NULL)
				break;
			ent = e;
			cap = c;
		}
		str_copy(ent[nent].origin, f[0], sizeof ent->origin);
		ent[nent].state = f[1][0];
		str_copy(ent[nent].file, f[2], sizeof ent->file);
		ent[nent].day = atol(f[3]);
		nent++;
	}
	free(d);
	if (!reindex())
		nent = 0;	/* (out of memory: the list as if empty, looked at again) */
}

static unsigned long hash(const char *s)
{
	unsigned long h = 2166136261UL;
	for (; *s; s++)
		h = ((h ^ (unsigned char) *s) * 16777619UL) & 0xFFFFFFFFUL;
	return h;
}

static void slot_add(int i)
{
	unsigned long k = hash(ent[i].origin) & (unsigned long) (nslot - 1);
	while (slot[k] >= 0)
		k = (k + 1) & (unsigned long) (nslot - 1);
	slot[k] = i;
}

/* the index made again for nent entries; 0 out of memory (none then) */
static int reindex(void)
{
	int n = 64, i, *s;
	while (n < nent * 2)
		n *= 2;
	if ((s = realloc(slot, (size_t) n * sizeof *s)) == NULL) {
		free(slot);
		slot = NULL;
		nslot = 0;
		return 0;
	}
	slot = s;
	nslot = n;
	for (i = 0; i < n; i++)
		slot[i] = -1;
	for (i = 0; i < nent; i++)
		slot_add(i);
	return 1;
}

static bmi_entry *find(const char *origin)
{
	unsigned long k;
	load();
	if (nslot == 0)
		return NULL;
	for (k = hash(origin) & (unsigned long) (nslot - 1); slot[k] >= 0; k = (k + 1) & (unsigned long) (nslot - 1))
		if (strcmp(ent[slot[k]].origin, origin) == 0)
			return &ent[slot[k]];
	return NULL;
}

/* the site's entry, made if it isn't there; NULL out of memory */
static bmi_entry *entry(const char *origin)
{
	bmi_entry *e = find(origin);
	if (e != NULL)
		return e;
	if (strlen(origin) >= sizeof ent->origin)
		return NULL;
	if (nent == cap) {
		int c = cap ? cap * 2 : 32;
		bmi_entry *n = realloc(ent, (size_t) c * sizeof *n);
		if (n == NULL)
			return NULL;
		ent = n;
		cap = c;
	}
	if ((nent + 1) * 2 > nslot && !reindex())
		return NULL;
	e = &ent[nent++];
	memset(e, 0, sizeof *e);
	str_copy(e->origin, origin, sizeof e->origin);
	slot_add(nent - 1);
	return e;
}

int bmi_url(const char *bookmark, char *out, int size)
{
	char o[96], path[300];
	const bmi_entry *e;
	int k, i;
	if (!dir[0] || !bmi_origin(bookmark, o, sizeof o) || (e = find(o)) == NULL || e->state != 'Y')
		return 0;
	path_join(path, sizeof path, dir, e->file);
	/* C:\EWEB\BMICONS\X.PNG as file:///C:/EWEB/BMICONS/X.PNG; a path
	   of this computer's (the host builds) as file:///home/... */
	k = snprintf(out, size, path[0] == '/' ? "file://" : "file:///");
	for (i = 0; path[i] && k < size - 1; i++)
		out[k++] = path[i] == '\\' ? '/' : path[i];
	out[k] = 0;
	return k < size - 1;
}

int bmi_next(void)
{
	int i;
	long now = -1;
	char o[96];
	if (!dir[0])
		return -1;
	load();
	if (from_changes != bm_changes) {
		from = 0;
		from_changes = bm_changes;
	}
	for (i = from; i < bm_n; i++) {
		const bmi_entry *e;
		if (bmi_origin(bm_list[i].url, o, sizeof o)) {
			if ((e = find(o)) == NULL)
				return i;
			if (e->state == 'N') {
				if (now < 0)
					now = today();
				if (now - e->day >= BMI_AGAIN)
					return i;
			}
		}
		/* (settled: its icon, none for now, or not reached this run) */
		if (i == from)
			from++;
	}
	return -1;
}

/* a short name of its own for a site's file: its origin's FNV-1a hash */
static void name_of(const char *origin, int kind, char *out, int size)
{
	unsigned long h = 2166136261UL;
	const char *ext = kind == PIC_JPEG ? "jpg" : kind == PIC_GIF ? "gif" : kind == PIC_WEBP ? "webp" :
			  kind == PIC_SVG ? "svg" : "png";
	for (; *origin; origin++)
		h = ((h ^ (unsigned char) *origin) * 16777619UL) & 0xFFFFFFFFUL;
	snprintf(out, size, "%08lx.%.3s", h, ext);
}

int bmi_got(const char *origin, const char *data, long len, int kind)
{
	char path[300], name[16];
	bmi_entry *e = entry(origin);
	if (e == NULL || !dir[0])
		return 0;
	name_of(origin, kind, name, sizeof name);
	pf_mkdir(dir);
	path_join(path, sizeof path, dir, name);
	if (pf_save(path, data, len) != 0)
		return 0;
	e->state = 'Y';
	str_copy(e->file, name, sizeof e->file);
	e->day = today();
	dirty = 1;
	came++;
	return 1;
}

void bmi_none(const char *origin)
{
	bmi_entry *e = entry(origin);
	if (e == NULL)
		return;
	e->state = 'N';
	e->file[0] = 0;
	e->day = today();
	dirty = 1;
}

void bmi_failed(const char *origin)
{
	bmi_entry *e = entry(origin);
	if (e != NULL && e->state != 'Y')
		e->state = 'F';
}

void bmi_save(void)
{
	SBUF s;
	char path[300];
	int i;
	if (!dirty || !dir[0])
		return;
	sb_init(&s);
	for (i = 0; i < nent; i++)
		if (ent[i].state == 'Y' || ent[i].state == 'N')
			sb_printf(&s, "%s\t%c\t%s\t%ld\r\n", ent[i].origin, ent[i].state, ent[i].file, ent[i].day);
	pf_mkdir(dir);
	path_join(path, sizeof path, dir, "icons.txt");
	if (s.s != NULL && pf_save(path, s.s, s.len) == 0)
		dirty = 0;
	sb_free(&s);
}

int bmi_came(void)
{
	int n = came;
	came = 0;
	return n;
}

/* ---------------------------------------------------------------- a page's icon */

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

/* an attribute's value (entities &amp; and &quot; undone) into out */
static void value(const char *v, long n, char *out, int size)
{
	int o = 0;
	long i;
	for (i = 0; i < n && o < size - 1; i++) {
		if (v[i] == '&' && i + 4 < n && strncmp(v + i, "&amp;", 5) == 0) {
			out[o++] = '&';
			i += 4;
		} else if (v[i] == '&' && i + 5 < n && strncmp(v + i, "&quot;", 6) == 0) {
			out[o++] = '"';
			i += 5;
		} else {
			out[o++] = v[i];
		}
	}
	out[o] = 0;
}

/* word as one of a space-separated list's, in any case */
static int has_word(const char *list, const char *word)
{
	size_t n = strlen(word);
	const char *p = list;
	while (*p) {
		while (space((unsigned char) *p))
			p++;
		if (starts(p, p + strlen(p), word) && (p[n] == 0 || space((unsigned char) p[n])))
			return 1;
		while (*p && !space((unsigned char) *p))
			p++;
	}
	return 0;
}

/* a link's worth as the grid's icon (0: none): apple-touch-icon above
   all (Safari's, made for a tile), then by its size, an icon file's
   (.ico, whose PNG may be small) halved */
static long worth(const char *rel, const char *href, const char *sizes, const char *type)
{
	long px = 0;
	const char *dot = strrchr(href, '.');
	int ico = (dot != NULL && starts(dot, dot + strlen(dot), ".ico")) || strstr(type, "icon") != NULL;
	int svg = (dot != NULL && starts(dot, dot + strlen(dot), ".svg")) || strstr(type, "svg") != NULL;
	if (has_word(rel, "mask-icon"))
		return 0;	/* (Safari's pinned tab: one colour) */
	if (sizes[0]) {
		px = atol(sizes);
		if (has_word(sizes, "any"))
			px = 256;
	} else {
		px = svg ? 256 : 32;
	}
	if (has_word(rel, "apple-touch-icon") || has_word(rel, "apple-touch-icon-precomposed"))
		return 100000 + (px ? px : 180);
	if (!has_word(rel, "icon"))
		return 0;
	return ico ? px / 2 + 1 : px + 1;
}

void bmi_link(const char *html, long len, char *href, int size)
{
	const char *p = html, *end = html + len;
	long best = 0;
	href[0] = 0;
	while (p < end) {
		char rel[64], h[1024], sizes[32], type[48];
		long w;
		if (*p != '<') {
			p++;
			continue;
		}
		if (starts(p + 1, end, "body") || starts(p + 1, end, "/head"))
			break;
		if (!starts(p + 1, end, "link") || p + 5 >= end || !space((unsigned char) p[5])) {
			p++;
			continue;
		}
		rel[0] = h[0] = sizes[0] = type[0] = 0;
		for (p += 5; p < end && *p != '>';) {
			const char *name = p, *v = NULL;
			long nlen, vlen = 0;
			if (space((unsigned char) *p) || *p == '/') {
				p++;
				continue;
			}
			while (p < end && !space((unsigned char) *p) && *p != '>' && *p != '=')
				p++;
			nlen = p - name;
			while (p < end && space((unsigned char) *p))
				p++;
			if (p < end && *p == '=') {
				p++;
				while (p < end && space((unsigned char) *p))
					p++;
				if (p < end && (*p == '"' || *p == '\'')) {
					char q = *p++;
					v = p;
					while (p < end && *p != q)
						p++;
					vlen = p - v;
					if (p < end)
						p++;
				} else {
					v = p;
					while (p < end && !space((unsigned char) *p) && *p != '>')
						p++;
					vlen = p - v;
				}
			}
			if (v == NULL)
				continue;
			if (nlen == 3 && starts(name, end, "rel"))
				value(v, vlen, rel, sizeof rel);
			else if (nlen == 4 && starts(name, end, "href"))
				value(v, vlen, h, sizeof h);
			else if (nlen == 5 && starts(name, end, "sizes"))
				value(v, vlen, sizes, sizeof sizes);
			else if (nlen == 4 && starts(name, end, "type"))
				value(v, vlen, type, sizeof type);
		}
		if (h[0] && rel[0] && (w = worth(rel, h, sizes, type)) > best) {
			best = w;
			str_copy(href, h, size);
		}
	}
}

static unsigned long le32(const unsigned char *d)
{
	return d[0] | ((unsigned long) d[1] << 8) | ((unsigned long) d[2] << 16) | ((unsigned long) d[3] << 24);
}

int bmi_ico_png(const unsigned char *d, long n, long *off, long *len)
{
	int i, count, best = -1;
	if (n < 6 || d[0] != 0 || d[1] != 0 || d[2] != 1 || d[3] != 0)
		return 0;
	count = d[4] | (d[5] << 8);
	for (i = 0; i < count && 6 + 16L * (i + 1) <= n; i++) {
		const unsigned char *e = d + 6 + 16 * i;
		unsigned long size = le32(e + 8), at = le32(e + 12);
		int w = e[0] ? e[0] : 256;
		if (at >= (unsigned long) n || size > (unsigned long) n - at || size < 8 ||
		    memcmp(d + at, "\x89PNG\r\n\x1a\n", 8) != 0)
			continue;
		if (w > best) {
			best = w;
			*off = (long) at;
			*len = (long) size;
		}
	}
	return best > 0;
}

int bmi_due(void)
{
	return bmi_next() >= 0;
}
