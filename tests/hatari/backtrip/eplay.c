/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * EPlay's stand-in for tests/hatari/gui_test.py's playtos group (EPlay itself isn't run
 * beside EWeb: the guidelines' 1.2): started in EWeb's place on a
 * single-tasking AES (ui/play.c), it says what it was started with and
 * the first line of the track list that names, and ends; with --back=PATH
 * (the guidelines' 4.6, as EPlay 1.72) it starts PATH again with
 * --resume as it ends, as the real EPlay does on the user's Quit.
 */
#include <string.h>
#include "tos.h"
#include "gem.h"

long nf_on = 1;		/* a test program: NatFeats always */

int main(void)
{
	static char cmd[128], tail[130], line[200], back[128];
	long fd, n;
	char *e;
	appl_init();
	shel_read(cmd, tail);
	tail[1 + (unsigned char) tail[0]] = 0;
	nf_debug("EPLAY started ");
	nf_debug(tail + 1);
	nf_debug("\n");
	if ((e = strstr(tail + 1, " --back=")) != NULL) {
		strcpy(back, e + 8);
		*e = 0;
		nf_debug("EPLAY back ");
		nf_debug(back);
		nf_debug("\n");
	}
	fd = Fopen(tail + 1, 0);
	if (fd >= 0) {
		n = Fread((short) fd, sizeof line - 1, line);
		Fclose((short) fd);
		line[n > 0 ? n : 0] = 0;
		if ((e = strchr(line, '\r')) != NULL || (e = strchr(line, '\n')) != NULL)
			*e = 0;
		nf_debug("EPLAY list ");
		nf_debug(line);
		nf_debug("\n");
	} else
		nf_debug("EPLAY no list\n");
	if (back[0]) {
		static char resume[] = "\011 --resume";	/* (its length first: 9) */
		shel_write(1, 1, 0, back, resume);
		nf_debug("EPLAY resume asked\n");
	}
	appl_exit();
	return 0;
}
