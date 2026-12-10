/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * A press in a snapshot from the Gateway's browser: the changes it made, put
 * into EWeb's page (press.h; DESIGN.md, Presses in a snapshot).
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "press.h"
#include "codepad.h"
#include "html.h"
#include "ecss.h"

#ifndef EW_ST

long press_of(const dnode *n, const dnode **at)
{
	for (; n != NULL; n = n->parent)
		if (n->type == DN_ELEMENT) {
			const char *v = dn_attr(n, "data-gw-press");
			char *e;
			long k;
			if (v == NULL || *v < '0' || *v > '9')
				continue;
			k = strtol(v, &e, 10);
			if (*e || k < 0)
				continue;
			if (at != NULL)
				*at = n;
			return k;
		}
	return -1;
}

/* the element at path p (len pl) under the document element, NULL none */
static dnode *at_path(doc *d, const char *p, size_t pl)
{
	dnode *n = NULL, *c;
	size_t i = 0;
	for (c = d->root->first; c != NULL; c = c->next)
		if (c->type == DN_ELEMENT) {
			n = c;
			break;
		}
	while (n != NULL && i < pl) {
		long k = 0;
		if (p[i] < '0' || p[i] > '9')
			return NULL;
		while (i < pl && p[i] >= '0' && p[i] <= '9') {
			k = k * 10 + (p[i++] - '0');
			if (k > 100000)
				return NULL;
		}
		if (i < pl && p[i++] != '.')
			return NULL;
		for (c = n->first; c != NULL; c = c->next)
			if (c->type == DN_ELEMENT && k-- == 0)
				break;
		n = c;
	}
	return n;
}

/* the next word of the line at *s (up to e), its length in *wl */
static const char *word(const char **s, const char *e, size_t *wl)
{
	const char *w;
	while (*s < e && **s == ' ')
		(*s)++;
	w = *s;
	while (*s < e && **s != ' ' && **s != '\n')
		(*s)++;
	*wl = (size_t) (*s - w);
	return w;
}

int press_apply(doc *d, const char *s, long len, char *go, size_t gosize)
{
	CODE_PAD((uintptr_t) d == 1, CP_PRESS_PRESS_APPLY);
	struct { dnode *old; const char *html; long n; } r[PRESS_MAX];
	const char *e = s + len, *nl;
	int nr = 0, i;
	if (gosize)
		go[0] = 0;
	if (d == NULL || d->root == NULL || len < 15 || memcmp(s, "EWEB-CHANGES 1\n", 15) != 0)
		return 0;
	s += 15;
	while (s < e) {
		const char *w, *path, *tag;
		size_t wl, pl, tl;
		char *end;
		long n;
		if ((nl = memchr(s, '\n', (size_t) (e - s))) == NULL)
			return 0;
		w = word(&s, nl, &wl);
		if (wl == 2 && memcmp(w, "GO", 2) == 0) {
			/* the press went to another page: the address, for
			   the snapshot of it */
			w = word(&s, nl, &wl);
			if (wl == 0 || wl >= gosize)
				return 0;
			memcpy(go, w, wl);
			go[wl] = 0;
			s = nl + 1;
			continue;
		}
		if (wl != 1 || *w != 'R' || nr == PRESS_MAX)
			return 0;
		path = word(&s, nl, &pl);
		tag = word(&s, nl, &tl);
		w = word(&s, nl, &wl);
		if (pl == 0 || tl == 0 || wl == 0 || wl > 9)
			return 0;
		n = strtol(w, &end, 10);
		if (end != w + wl || n < 0 || n > e - (nl + 1) - 1 || nl[1 + n] != '\n')
			return 0;
		r[nr].old = at_path(d, path, pl);
		if (r[nr].old == NULL || r[nr].old->parent == NULL || r[nr].old->parent->type != DN_ELEMENT)
			return 0;	/* (not the document element itself) */
		{
			size_t ol;
			const char *on = ec_atom_text(r[nr].old->e.name, &ol);
			if (on == NULL || ol != tl || strncasecmp(on, tag, tl) != 0)
				return 0;
		}
		r[nr].html = nl + 1;
		r[nr].n = n;
		nr++;
		s = nl + 1 + n + 1;
	}
	if (nr == 0 && !(gosize && go[0]))
		return 0;
	/* one inside another: the outer one is all of it */
	for (i = 0; i < nr; i++) {
		int j;
		for (j = 0; j < nr; j++) {
			const dnode *k;
			if (j == i || r[j].old == NULL)
				continue;
			for (k = r[i].old->parent; k != NULL && k != r[j].old; k = k->parent)
				;
			if (k != NULL)
				break;
		}
		if (j < nr)
			r[i].old = NULL;
	}
	for (i = 0; i < nr; i++) {
		dnode *old = r[i].old, *p, *f, *c, *at;
		char ctx[32] = "body";
		size_t cl;
		const char *cn;
		if (old == NULL)
			continue;
		p = old->parent;
		cn = ec_atom_text(p->e.name, &cl);
		if (cn != NULL && cl < sizeof ctx) {
			memcpy(ctx, cn, cl);
			ctx[cl] = 0;
		}
		f = html_fragment(d, ctx, p->ns, r[i].html, (size_t) r[i].n, d->scripting);
		if (f == NULL)
			return -1;
		/* its nodes in the old one's place, which goes */
		at = old->next;
		while ((c = f->first) != NULL) {
			f->first = c->next;
			if (f->first == NULL)
				f->last = NULL;
			else
				f->first->prev = NULL;
			c->parent = p;
			c->next = at;
			c->prev = at != NULL ? at->prev : p->last;
			if (c->prev != NULL)
				c->prev->next = c;
			else
				p->first = c;
			if (at != NULL)
				at->prev = c;
			else
				p->last = c;
		}
		if (old->prev != NULL)
			old->prev->next = old->next;
		else
			p->first = old->next;
		if (old->next != NULL)
			old->next->prev = old->prev;
		else
			p->last = old->prev;
		old->parent = old->prev = old->next = NULL;
		old->e.parent = old->e.prev = old->e.next = NULL;
	}
	doc_refresh(d);
	return 1;
}

#endif
