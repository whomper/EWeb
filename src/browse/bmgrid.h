/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bmgrid.h - about:bookmarks' grid of tiles (bmgrid.c; on the Atari in
 * EWEBBM.OVL, atari/bm_ovl.h). Not in the ST edition.
 */
#ifndef BMGRID_H
#define BMGRID_H

#include "util.h"

/* the page into s: its tiles (edit: each with its Remove), style
   EWeb's own pages' sheet; 1 made (0: EWEBBM.OVL couldn't be loaded) */
int bmg_page(SBUF *s, int edit, const char *style);

#endif
