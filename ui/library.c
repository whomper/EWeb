/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * library.c - the Document Library as a place in File > Save page as and the
 * downloads' dialog (decided 19 Dec 2026): EWeb's side of common's libsave.c,
 * from EMail's ui/library.c. EWEBLIB.OVL is loaded for the length of a dialog
 * and for its store, and given back between them, so the memory a download
 * needs is the same as without it. The file is written to the cache's
 * SAVE.TMP and stored from there; the Gateway is Settings' own (no new field).
 * Not in the ST edition (frozen), and where no Gateway is set the dialog has
 * no place, as before. EWEB.PRG's log names nothing the Library holds (7.3).
 */
#ifndef EW_ST
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "ui.h"
#include "plat.h"
#include "libsave.h"

extern const void *const lib_imports[];	/* build/tos/lib/libimp.c, mkovl.py's */
extern const unsigned long lib_imports_n, lib_imports_crc;

/* the memory a loaded Library leaves free at least: the start's floor (guidelines 2.1) */
#define LIB_FLOOR_KB 300L

static char cache[210], ovl_path[210], dest[FP_PATH];
static LIBSAVE ls;
static int pending;		/* a file being written to the cache for dest */

/* ftp.c's platform calls EWeb has no use for: it only stores (a file's date is
   the Library's own), and the heap gives it its buffer */
void *pf_bigbuf(long want, long *got, int *tt)
{
	(void) want;
	(void) tt;
	*got = 0;
	return 0;
}

void pf_bigfree(void *p)
{
	(void) p;
}

int pf_settime_h(int h, const PFTIME *t)
{
	(void) h;
	(void) t;
	return -1;
}

/* a name of the Library's (UTF-8) as the dialog draws it */
static void lib_shown(const char *utf8, char *out, int n)
{
	atari_text(utf8, out, n);
}

/* the Library as a place in the next dialog (before it); none where there is no Gateway, or the memory
   after the overlay would be under the floor */
void library_open(void)
{
	if (!cache[0]) {
		path_join(cache, sizeof cache - 1, opt.workdir, "lib");
		strcat(cache, "\\");
		path_join(ovl_path, sizeof ovl_path, opt.workdir, "eweblib.ovl");
	}
	memset(&ls, 0, sizeof ls);
	ls.host = opt.gate;
	ls.cache = cache;
	ls.ovl_path = ovl_path;
	ls.ovl_name = "EWEBLIB.OVL";
	ls.tag = "EWLB";
	ls.imports = lib_imports;
	ls.imports_n = &lib_imports_n;
	ls.imports_crc = &lib_imports_crc;
	ls.floor_kb = LIB_FLOOR_KB;
	ls.all_files = 1;
	ls.shown = lib_shown;
	libsave_open(&ls);
}

/* after the dialog (r its answer, full the path): the overlay given back; a path of the Library's is
   remembered as the destination, and full becomes the cache's file the caller writes */
int library_picked(int r, char *full, int size)
{
	pending = 0;
	if (r && libsave_path(full)) {
		str_copy(dest, full, sizeof dest);
		str_copy(full, libsave_temp(&ls), size);
		pending = 1;
	}
	libsave_close();
	return r;
}

/* where the file is going, "LIB:\\Docs\\a.htm", or 0 when it is a file of the disk's */
const char *library_dest(void)
{
	return pending ? dest : 0;
}

/* the file written to the cache, stored (ok) or let go: the cache file is deleted, the dialog's place is
   done. 1 stored, 0 not (the alert said why), -1 stopped; 0 too when ok is 0 */
int library_finish(int ok)
{
	int r = 0;
	if (!pending)
		return 0;
	pending = 0;
	/* the page kept off the screen (win.c's pic) is given back if the overlay doesn't fit beside it: it is
	   made again at rest (the stock 4 MB Falcon in 256 colours: 503 KB free at the dialog, less after it) */
	if (ok && !libsave_open(&ls)) {
		win_pic_drop();
		libsave_open(&ls);
	}
	if (ok && filepick_place) {
		r = libsave_store(libsave_temp(&ls), dest);
		libsave_close();
	} else if (ok) {
		alert(1, "[3][EWeb can't reach the Library:|the file wasn't saved.][ OK ]");
	}
	pf_remove(libsave_temp(&ls));
	return r;
}
#endif
