/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * presstest - a press's changes from the Gateway's browser put into a page
 * (src/browse/press.c; DESIGN.md, Presses in a snapshot): an element
 * found by its path and replaced, several at once, one inside another,
 * a table's row, the press's number found from an element in it, a
 * GO, and answers that aren't this page's (a wrong path or name, cut
 * short, not changes) leaving the page as it was. Then random answers
 * under the sanitizers. Prints each failure and how many passed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doc.h"
#include "press.h"

static int failed, passed;

static void check(const char *name, int ok)
{
	if (ok)
		passed++;
	else {
		failed++;
		fprintf(stderr, "presstest: %s failed\n", name);
	}
}

static dnode *by_id(dnode *n, const char *id)
{
	dnode *c, *f;
	const char *v;
	if (n->type == DN_ELEMENT && (v = dn_attr(n, "id")) != NULL && strcmp(v, id) == 0)
		return n;
	for (c = n->first; c != NULL; c = c->next)
		if ((f = by_id(c, id)) != NULL)
			return f;
	return NULL;
}

/* n's text, all of it */
static void text(const dnode *n, char *out, size_t size)
{
	const dnode *c;
	if (n->type == DN_TEXT) {
		size_t l = strlen(out);
		if (l + n->len < size) {
			memcpy(out + l, n->text, n->len);
			out[l + n->len] = 0;
		}
	}
	for (c = n->first; c != NULL; c = c->next)
		text(c, out, size);
}

static const char PAGE[] =
	"<!DOCTYPE html><html><head><title>t</title></head><body>"
	"<div id=nav><a href=\"#\" id=ql data-gw-press=3><span id=in>Quick links</span></a>"
	"<div id=menu style=\"display:none\"></div></div>"
	"<p id=two>Two</p><table><tbody><tr id=row><td>a</td></tr></tbody></table>"
	"<p id=last>Last</p></body></html>";

static ec_media media = { 640, 400, 16 };

static doc *page(void)
{
	return doc_parse(PAGE, sizeof PAGE - 1, "utf-8", &media);
}

static void body_text(doc *d, char *out, size_t size)
{
	out[0] = 0;
	text(d->body, out, size);
}

static int apply(doc *d, const char *s, char *go)
{
	char g[256];
	return press_apply(d, s, (long) strlen(s), go != NULL ? go : g, sizeof g);
}

int main(void)
{
	char t[512], go[256];
	doc *d;
	const dnode *at;
	char big[4096];
	int i;

	/* the press's number: the element's, or the one it is in */
	d = page();
	check("press_of", press_of(by_id(d->root, "in"), &at) == 3 && at == by_id(d->root, "ql"));
	check("press_of none", press_of(by_id(d->root, "two"), NULL) == -1);

	/* the menu opened: its parent (body's first element, 1.0) replaced */
	{
		const char *menu = "<div id=nav class=open><a href=\"#\" id=ql data-gw-press=3>Quick links</a>"
				   "<div id=menu><a href=\"/faq\" id=faq>FAQ</a></div></div>";
		snprintf(big, sizeof big, "EWEB-CHANGES 1\nR 1.0 div %d\n%s\n", (int) strlen(menu), menu);
	}
	check("replaced", apply(d, big, NULL) == 1);
	check("its new element", by_id(d->root, "faq") != NULL && by_id(d->root, "in") == NULL);
	check("the element links", by_id(d->root, "nav")->e.next == &by_id(d->root, "two")->e);
	body_text(d, t, sizeof t);
	check("the text", strcmp(t, "Quick linksFAQTwoaLast") == 0);
	doc_free(d);

	/* two at once, a table's row among them (parsed in its tbody), and
	   one inside another (the outer is all of it) */
	d = page();
	snprintf(big, sizeof big, "EWEB-CHANGES 1\nR 1.1 p 15\n<p id=two>2</p>\nR 1.2.0.0 tr 26\n"
		 "<tr id=row><td>b</td></tr>\nR 1.0.0.0 span 13\n<span></span>\nR 1.0 div 12\n<div>X</div>\n");
	check("several", apply(d, big, NULL) == 1);
	body_text(d, t, sizeof t);
	check("several's text", strcmp(t, "X2bLast") == 0);
	check("the row in its body", by_id(d->root, "row") != NULL && by_id(d->root, "row")->parent->tag == T_TBODY);
	doc_free(d);

	/* GO: the address the press went to */
	d = page();
	check("go", apply(d, "EWEB-CHANGES 1\nGO https://example.com/next\n", go) == 1 &&
	      strcmp(go, "https://example.com/next") == 0);
	doc_free(d);

	/* not this page's: nothing put in */
	{
		static const char *bad[] = {
			"EWEB-CHANGES 1\nR 1.0 p 4\n<p>x\n",			/* not a p there */
			"EWEB-CHANGES 1\nR 1.9 div 4\n<p>x\n",		/* no such element */
			"EWEB-CHANGES 1\nR 1.1 p 15\n<p id=two>2</p>\nR 1.0 span 4\n<b>x\n", /* the second wrong */
			"EWEB-CHANGES 1\nR 1.1 p 50\n<p>x</p>\n",		/* cut short */
			"EWEB-CHANGES 1\nR  p 3\nabc\n",			/* the document element */
			"EWEB-CHANGES 1\n",					/* nothing */
			"EWEB-CHANGES 2\nR 1.1 p 3\nabc\n",			/* another version */
			"<html>a page</html>",
			"EWEB-CHANGES 1\nR 1.x p 3\nabc\n",
			"EWEB-CHANGES 1\nR 1.1 p 3\nabcd",
		};
		for (i = 0; i < (int) (sizeof bad / sizeof bad[0]); i++) {
			char name[32];
			d = page();
			snprintf(name, sizeof name, "refused %d", i);
			check(name, apply(d, bad[i], NULL) == 0);
			body_text(d, t, sizeof t);
			check(name, strcmp(t, "Quick linksTwoaLast") == 0);
			doc_free(d);
		}
	}

	/* random answers, under the sanitizers */
	srand(7);
	d = page();
	for (i = 0; i < 20000; i++) {
		static const char *parts[] = {"EWEB-CHANGES 1\n", "R ", "1.0", "1.1", ".0", " div ", " p ", " tr ",
					      "5\n", "12\n", "<p>x</p>", "\n", "GO ", "http://a/", "0", " ", "<div>"};
		int n = 1 + rand() % 8, k;
		big[0] = 0;
		for (k = 0; k < n; k++)
			strcat(big, parts[k == 0 && rand() % 4 ? 0 : rand() % 17]);
		press_apply(d, big, (long) strlen(big), go, sizeof go);
		if (i % 1000 == 999) {
			doc_free(d);
			d = page();
		}
	}
	doc_free(d);
	check("random", 1);

	printf("presstest: %d passed, %d failed\n", passed, failed);
	return failed != 0;
}
