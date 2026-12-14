/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * front.c - EWeb's menu bar while another program's window is in front
 * (the hub's overlap fault, 13 Dec 2026): a page come in behind it changes
 * the Window menu, and a menu bar put up then brings EWeb in front of that
 * window under XaAES. The bar is made again when one of EWeb's windows
 * comes in front (main.c's menu_update then). A file of its own, linked
 * last, as pwui.c: EWEB.PRG's code stays where the speed rig had it. Not in
 * the ST edition (its TOS runs one program).
 */
#include "tos.h"
#include "gem.h"
#include "ui.h"

/* 1: bm_menu leaves the bar as it is (nothing changed, or a change left
   for later); changed: the bookmarks or the windows' list changed */
int bar_later(int changed, int acc)
{
	static char owed;
	short t, d;
	if (!changed && !owed)
		return 1;
	if (acc)
		return 0;	/* (the accessory has no bar: its toolbar's menu reads it) */
	wind_get(0, WF_TOP, &t, &d, &d, &d);
	owed = t > 0 && win_of(t) == NULL;
	return owed;
}
