/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * EVideo's stand-in for tests/hatari/gui_test.py's playtos group (EVideo
 * itself isn't run beside EWeb: the guidelines' 1.2): started in EWeb's
 * place on a single-tasking AES by a YouTube page's Play in EVideo
 * (ui/play.c, play_video), it says what it was started with, the --back=
 * path and the video's address (EVideo 0.10's order: --back=PATH first),
 * and ends; with --back= it starts PATH again with --resume as it ends,
 * as the real EVideo does on the user's Quit.
 */
#include <string.h>
#include "tos.h"
#include "gem.h"

long nf_on = 1;		/* a test program: NatFeats always */

int main(void)
{
	static char cmd[128], tail[130], back[128];
	char *a, *e;
	appl_init();
	shel_read(cmd, tail);
	tail[1 + (unsigned char) tail[0]] = 0;
	nf_debug("EVIDEO started ");
	nf_debug(tail + 1);
	nf_debug("\n");
	a = tail + 1;
	if (strncmp(a, "--back=", 7) == 0) {
		if ((e = strchr(a, ' ')) != NULL)
			*e++ = 0;
		strcpy(back, a + 7);
		a = e != NULL ? e : a + strlen(a);
		nf_debug("EVIDEO back ");
		nf_debug(back);
		nf_debug("\n");
	}
	nf_debug("EVIDEO video ");
	nf_debug(a);
	nf_debug("\n");
	if (back[0]) {
		static char resume[] = "\011 --resume";	/* (its length first: 9) */
		shel_write(1, 1, 0, back, resume);
		nf_debug("EVIDEO resume asked\n");
	}
	appl_exit();
	return 0;
}
