/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tw_ovl.c - EWEB.PRG's side of EWEBTW.OVL (tw_ovl.h): tw_sheet loads the
 * overlay the first time a page needs it and calls it; tw_script, which
 * every page's head is looked at with, stays here. The loading is
 * common's ovl_load_tail with ovl_imports (the image read, TOS's fixups
 * and the imports applied), then the caches flushed. Missing, damaged or from another version, it is
 * said once in the log and the page shows without Tailwind's styles.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <tos.h>

#include "tw_ovl.h"
#include "plat.h"
#include "codepad.h"
#include "ovl.h"

#ifndef TW_ABI
#error "TW_ABI: the Makefile gives it"
#endif

static char ovl_path[256 + 4];	/* (+4: see below) */
static const tw_exports *ovl;
static int failed;		/* for good: missing, damaged, another version */
/* (ovl_path's 4 bytes more: the BSS 1.32's loader had, its CRC kept by common's
   ovl_imports since: without them the BSS after this object, and every
   block GEMDOS gives EWeb after the program, the heap's and the screen's
   bands too, sat 4 bytes from 1.32's, and on the stock Falcon memset and
   fill_px wrote 5 and 10 per cent slower, the news page drawn 820 ms to
   840: 1.33's gate; on ovl_path, as a variable of their own is let go
   by the linker) */

void tw_ovl_at(const char *path)
{
	snprintf(ovl_path, sizeof ovl_path, "%s", path);
}

int tw_script(const char *url)
{
	if (!strncmp(url, "https:", 6))
		url += 6;
	return !strncmp(url, "//cdn.tailwindcss.com", 21) && (url[21] == 0 || url[21] == '/' || url[21] == '?');
}

static int fail(const char *why)
{
	char line[160];
	snprintf(line, sizeof line, "EWEB tw: EWEBTW.OVL %s\n", why);
	pf_debug(line);
	return 0;
}

/* read, TOS's fixups and the imports applied by common's ovl_load_tail
   and ovl_imports (the family's, 1 Dec 2026: they began as this file's
   and js_ovl.c's), the caches flushed; EWeb's own check and words kept */
static int load(void)
{
	OVL_IMPORTS im;
	char err[120], line[80];
	long taken;
	int later = 0;
	const tw_exports *o;
	ovl_imports_start(&im, "EWTI", tw_imports, tw_imports_n, tw_imports_crc);
	o = ovl_load_tail(ovl_path, &taken, err, sizeof err, ovl_imports, &im, &later);
	if (o == NULL) {
		if (later) {
			fail("doesn't fit in the memory.");
			return -1;	/* (tried again when a page next needs it) */
		}
		if (strstr(err, " is missing") != NULL)
			return fail("is missing (it goes next to EWEB.PRG): pages made with Tailwind show without its styles.");
		return fail(im.result == OVL_IMP_OTHER ? "is from another version of EWeb." : "is damaged.");
	}
	if (taken < (long) sizeof(tw_exports) || o->magic != TW_OVL_MAGIC || o->abi != TW_ABI_OF) {
		free((void *) o);
		return fail("is from another version of EWeb.");
	}
	ovl = o;
	ovl_flush();
	snprintf(line, sizeof line, "EWEB tw: EWEBTW.OVL loaded at %08lx\n", (unsigned long) o);
	pf_debug(line);
	return 1;
}

char *tw_sheet(tw_name *names, int n, size_t *len)
{
	/* (the CSS engine's code, next, at 1.26's places modulo 256: never run) */
	CODE_PAD((uintptr_t) names == 1, CP_TW_OVL_TW_SHEET);
	if (ovl == NULL && !failed) {
		int r = load();
		if (r == 0)
			failed = 1;
	}
	return ovl != NULL ? ovl->sheet(names, n, len) : NULL;
}
