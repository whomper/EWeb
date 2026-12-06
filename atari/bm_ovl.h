/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bm_ovl.h - EWEBBM.OVL, EWEB.PRG's bookmarks grid in a file of its own
 * (the AERA Orchestrator, 5 Dec 2026: the grid out of EWEB.PRG, so that
 * the program stays at 1.37's places and a page never pays for it):
 * src/browse/bmgrid.c (about:bookmarks' tiles) and bmicon.c (the sites'
 * icons), loaded the first time either is needed. atari/bm_ovl.c has the
 * same functions as bmgrid.h and bmicon.h for EWEB.PRG; this is the
 * table the overlay's text starts with.
 *
 * The file is made as EWEBTW.OVL is (common's tools/mkovl.py, its
 * imports "EWBI"). BM_ABI (the Makefile's, from bmgrid.h, bmicon.h,
 * bookmark.h, this file and VERSION) must be the same in both.
 */
#ifndef EW_BM_OVL_H
#define EW_BM_OVL_H

#include "util.h"

#define BM_OVL_MAGIC	0x45574247L	/* "EWBG" */
#ifdef __mcoldfire__
#define BM_ABI_OF	(BM_ABI ^ 0x43460000UL)	/* "CF": the FireBee's, refused elsewhere */
#else
#define BM_ABI_OF	BM_ABI
#endif

typedef struct bm_exports {
	long magic;
	unsigned long abi;
	int (*page)(SBUF *s, int edit, const char *style);
	void (*dir)(const char *dir);
	int (*next)(void);
	int (*got)(const char *origin, const char *data, long len, int kind);
	void (*none)(const char *origin);
	void (*failed)(const char *origin);
	void (*save)(void);
	int (*came)(void);
	int (*origin)(const char *url, char *out, int size);
	void (*link)(const char *html, long len, char *href, int size);
	int (*ico_png)(const unsigned char *d, long n, long *off, long *len);
} bm_exports;

/* the addresses of what the overlay imports, in mkovl.py's order, and a
   CRC of their names (build/gen/bm_imports.c) */
extern const void *const bm_imports[];
extern const unsigned long bm_imports_n, bm_imports_crc;

/* where EWEBBM.OVL is (next to EWEB.PRG), set at start */
void bm_ovl_at(const char *path);

#endif
