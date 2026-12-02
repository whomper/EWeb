/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * js_ovl.c - EWEB.PRG's side of EWEBJS.OVL (js_ovl.h): js.h's calls, made
 * into the overlay once it is loaded, and as js_none.c's until then. It is
 * loaded by js_available, the first time a site whose scripts are on is
 * opened (only with an FPU: main.c's br.scripts), into the heap (TT RAM
 * first), and kept: the documents' runtimes and their js_free are in it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tos.h>

#include "js_ovl.h"
#include "plat.h"
#include "ovl.h"

#ifndef JS_ABI
#error "JS_ABI: the Makefile gives it"
#endif

const int js_built = 1;

static char ovl_path[256], else_path[256];
static const js_exports *ovl;
static int failed;		/* for good: missing, damaged, another version */
static char problem[120];

void js_ovl_at(const char *path)
{
	snprintf(ovl_path, sizeof ovl_path, "%s", path);
}

void js_ovl_else(const char *path)
{
	snprintf(else_path, sizeof else_path, "%s", path);
}

/* why it couldn't be loaded: for good (0), or only for now (-1: the
   memory, tried again when a page next needs it) */
static int fail(const char *why, int now)
{
	char line[160];
	snprintf(problem, sizeof problem, "%s", why);
	snprintf(line, sizeof line, "EWEB js: EWEBJS.OVL %s\n", why);
	pf_debug(line);
	return now ? -1 : 0;
}

/* read, TOS's fixups and the imports applied by common's ovl_load_tail
   and ovl_imports (the family's, 1 Dec 2026: they began as this file's),
   the caches flushed; EWeb's own check and words kept. EWEBJS60.OVL's
   place first on a 68060, EWEBJS.OVL's where it isn't there */
static int load(void)
{
	OVL_IMPORTS im;
	char err[120], line[80];
	long taken;
	int later = 0;
	const char *used = ovl_path, *name;
	const js_exports *o;
	ovl_imports_start(&im, "EWJI", js_imports, js_imports_n, js_imports_crc);
	o = ovl_load_tail(ovl_path, &taken, err, sizeof err, ovl_imports, &im, &later);
	if (o == NULL && !later && else_path[0] && strstr(err, " is missing") != NULL) {
		ovl_imports_start(&im, "EWJI", js_imports, js_imports_n, js_imports_crc);
		o = ovl_load_tail(used = else_path, &taken, err, sizeof err, ovl_imports, &im, &later);
	}
	if (o == NULL) {
		if (later)
			return fail("doesn't fit in the memory.", 1);
		if (strstr(err, " is missing") != NULL)
#ifdef __mcoldfire__
			return fail("is missing (it goes next to EWEBFB.PRG).", 0);
#else
			return fail("is missing (it goes next to EWEB.PRG).", 0);
#endif
		return fail(im.result == OVL_IMP_OTHER ? "is from another version of EWeb." : "is damaged.", 0);
	}
	if (taken < (long) sizeof(js_exports) || o->magic != JS_OVL_MAGIC || o->abi != JS_ABI_OF) {
		free((void *) o);
		return fail("is from another version of EWeb.", 0);
	}
	ovl = o;
	ovl_flush();
	/* where, for a crash in it (CRASH.LOG's address less this, in
	   build/tos/ewebjs.elf) */
	for (name = used + strlen(used); name > used && name[-1] != '\\' && name[-1] != '/'; name--)
		;
	snprintf(line, sizeof line, "EWEB js: %s loaded at %08lx\n", name, (unsigned long) o);
	pf_debug(line);
	return 1;
}

int js_available(void)
{
	if (ovl == NULL && !failed && load() == 0)
		failed = 1;
	return ovl != NULL;
}

const char *js_problem(void)
{
	return problem;
}

int js_page(doc *d, const char *url, const char *base, const js_host *h)
{
	return ovl ? ovl->page(d, url, base, h) : JS_NONE;
}

int js_changed(doc *d)
{
	return ovl ? ovl->changed(d) : 0;
}

const char *js_navigation(doc *d, const char **post, long *len, const char **ctype)
{
	return ovl ? ovl->navigation(d, post, len, ctype) : NULL;
}

const char *js_navigation_download(doc *d)
{
	return ovl ? ovl->navigation_download(d) : NULL;
}

const char *js_navigation_window(doc *d, const char **html, long *len)
{
	return ovl ? ovl->navigation_window(d, html, len) : NULL;
}

void js_navigation_done(doc *d)
{
	if (ovl)
		ovl->navigation_done(d);
}

long js_due(doc *d)
{
	return ovl ? ovl->due(d) : -1;
}

void js_run_timers(doc *d)
{
	if (ovl)
		ovl->run_timers(d);
}

int js_event(doc *d, dnode *n, const char *type)
{
	return ovl ? ovl->event(d, n, type) : 0;
}

int js_key(doc *d, dnode *n, const char *type, const char *key, long keycode, long charcode)
{
	return ovl ? ovl->key(d, n, type, key, keycode, charcode) : 0;
}

int js_mouse(doc *d, dnode *n, const char *type, long x, long y, int button, int detail, dnode *related)
{
	return ovl ? ovl->mouse(d, n, type, x, y, button, detail, related) : 0;
}

int js_moves(doc *d)
{
	return ovl ? ovl->moves(d) : 0;
}

void js_run(doc *d, const char *code)
{
	if (ovl)
		ovl->run(d, code);
}

void js_toggled(doc *d, dnode *n)
{
	if (ovl)
		ovl->toggled(d, n);
}

void js_set_page(doc *d, const struct page *p)
{
	if (ovl)
		ovl->set_page(d, p);
}

void js_stats(doc *d, unsigned long *ms, long *bytes)
{
	if (ovl)
		ovl->stats(d, ms, bytes);
	else {
		*ms = 0;
		*bytes = 0;
	}
}
