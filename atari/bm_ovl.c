/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bm_ovl.c - EWEB.PRG's side of EWEBBM.OVL (bm_ovl.h): bmgrid.h's and
 * bmicon.h's functions, each loading the overlay the first time it is
 * needed (about:bookmarks shown, or the first icon looked for) and
 * calling it. bmi_dir only keeps the folder until then; bmi_save and
 * bmi_came do nothing while it isn't loaded. Missing, damaged or from
 * another version, it is said once in the log: about:bookmarks is then
 * browse.c's list, and no icon is fetched.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tos.h>

#include "bm_ovl.h"
#include "bmgrid.h"
#include "bmicon.h"
#include "bookmark.h"
#include "plat.h"
#include "ovl.h"

#ifndef BM_ABI
#error "BM_ABI: the Makefile gives it"
#endif

static char ovl_path[256];
static char icon_dir[256];
static const bm_exports *ovl;
static int failed;		/* for good: missing, damaged, another version */

void bm_ovl_at(const char *path)
{
	snprintf(ovl_path, sizeof ovl_path, "%s", path);
}

static int fail(const char *why)
{
	char line[160];
	snprintf(line, sizeof line, "EWEB bm: EWEBBM.OVL %s\n", why);
	pf_debug(line);
	return 0;
}

/* as tw_ovl.c's: common's ovl_load_tail and ovl_imports, the caches
   flushed */
static int load(void)
{
	OVL_IMPORTS im;
	char err[120], line[80];
	long taken;
	int later = 0;
	const bm_exports *o;
	ovl_imports_start(&im, "EWBI", bm_imports, bm_imports_n, bm_imports_crc);
	o = ovl_load_tail(ovl_path, &taken, err, sizeof err, ovl_imports, &im, &later);
	if (o == NULL) {
		if (later) {
			fail("doesn't fit in the memory.");
			return -1;	/* (tried again when next needed) */
		}
		if (strstr(err, " is missing") != NULL)
			return fail("is missing (it goes next to EWEB.PRG): the bookmarks are a list, without icons.");
		return fail(im.result == OVL_IMP_OTHER ? "is from another version of EWeb." : "is damaged.");
	}
	if (taken < (long) sizeof(bm_exports) || o->magic != BM_OVL_MAGIC || o->abi != BM_ABI_OF) {
		free((void *) o);
		return fail("is from another version of EWeb.");
	}
	ovl = o;
	ovl_flush();
	ovl->dir(icon_dir);
	snprintf(line, sizeof line, "EWEB bm: EWEBBM.OVL loaded at %08lx\n", (unsigned long) o);
	pf_debug(line);
	return 1;
}

static int ready(void)
{
	if (ovl == NULL && !failed && load() == 0)
		failed = 1;
	return ovl != NULL;
}

int bmg_page(SBUF *s, int edit, const char *style)
{
	return ready() ? ovl->page(s, edit, style) : 0;
}

void bmi_dir(const char *dir)
{
	snprintf(icon_dir, sizeof icon_dir, "%s", dir);
	if (ovl != NULL)
		ovl->dir(icon_dir);
}

int bmi_next(void)
{
	/* (no folder for them, the accessory's: nothing loaded for icons) */
	if (icon_dir[0] == 0 && ovl == NULL)
		return -1;
	return ready() ? ovl->next() : -1;
}

int bmi_got(const char *origin, const char *data, long len, int kind)
{
	return ready() ? ovl->got(origin, data, len, kind) : 0;
}

void bmi_none(const char *origin)
{
	if (ready())
		ovl->none(origin);
}

void bmi_failed(const char *origin)
{
	if (ready())
		ovl->failed(origin);
}

void bmi_save(void)
{
	if (ovl != NULL)
		ovl->save();
}

int bmi_came(void)
{
	return ovl != NULL ? ovl->came() : 0;
}

int bmi_origin(const char *url, char *out, int size)
{
	return ready() ? ovl->origin(url, out, size) : 0;
}

void bmi_link(const char *html, long len, char *href, int size)
{
	if (ready())
		ovl->link(html, len, href, size);
	else if (size > 0)
		href[0] = 0;
}

int bmi_ico_png(const unsigned char *d, long n, long *off, long *len)
{
	return ready() ? ovl->ico_png(d, n, off, len) : 0;
}

int bmi_due(void)
{
	if (ovl == NULL)
		return bm_n > 0 && icon_dir[0] != 0 && !failed;
	return ovl->next() >= 0;
}
