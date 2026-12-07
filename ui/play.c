/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * play.c - a Bandcamp page's Play (decided 27 Nov 2026: "Album to EPlay";
 * src/browse/bandcamp.c makes the page): the album's tracks from the one
 * chosen on, as an .M3U with each track's "#EXTINF:SECONDS,ARTIST - TITLE",
 * written to EWeb's folder (eweb.m3u, written over each time) and handed to
 * EPlay: by VA_START when it runs ("EPLAY   ", the STE edition's
 * "EPLAYST "), else started with it where the AES runs programs side by
 * side (MiNT, MagiC).
 * On plain TOS EPlay is started in EWeb's place: EWeb ends and the AES
 * starts EPlay with the list (the owner, 7 Dec 2026), and --back= with
 * EWeb's own path, for EPlay to start EWeb again with --resume when the
 * user quits it (the guidelines' 4.6; EPlay 1.72); the accessory can't
 * end, and an alert says to start EPlay first. A file of its own, linked
 * last.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tos.h"
#include "gem.h"
#include "ui.h"
#include "plat.h"
#include "util.h"
#include "alert.h"
#include "av.h"
#include "bandcamp.h"

#ifdef EW_TOS
/* shel_read (AES 120) made here, on plain TOS only (the one place it is
   asked): common's gem.o has it inlined into app_dir, and linking its own
   copy moved the 51 functions after it in gem.o off the last release's
   places modulo 256, slower on the stock Falcon (1.39's first candidate) */
static short play_shel_read(char *cmd, char *tail)
{
	static short control[5] = { 120, 0, 1, 2, 0 }, global[15], intin[1], intout[1];
	static void *addrin[2], *addrout[1];
	static void *pb[6] = { control, global, intin, intout, addrin, addrout };
	addrin[0] = cmd;
	addrin[1] = tail;
	intout[0] = 0;
	__asm__ __volatile__("move.l %0,%%d1\n\tmove.w #200,%%d0\n\ttrap #2"
			     : : "g"(pb) : "d0", "d1", "d2", "a0", "a1", "a2", "memory", "cc");
	return intout[0];
}
#else
#define play_shel_read shel_read
#endif

extern short _is_acc;		/* crt0: started by TOS as an accessory */

/* EPLAY.PRG where the AES looks for a program (shel_find: the current
   folder, the program's, PATH, the boot drive's root; common's gem.c since
   28 Nov 2026), else in EWeb's own folder; 0 none */
static int eplay_path(char *out, int size)
{
	char f[128];
	str_copy(f, "EPLAY.PRG", sizeof f);
	if (shel_find(f) && pf_exists(f)) {
		str_copy(out, f, size);
		return 1;
	}
	path_join(out, size, opt.workdir, "eplay.prg");
	return pf_exists(out);
}

void play_tracks(const char *about)
{
	const char *a = strstr(about, "a="), *f = strstr(about, "from=");
	const bc_album *al = a != NULL ? bc_find(atoi(a + 2)) : NULL;
	char m3u[256];
	static char prog[256];
	SBUF s;
	int n;
	if (al == NULL) {
		alert(1, "[1][The tracks have gone from|memory: load the page again|(^R), then Play.][ OK ]");
		return;
	}
	sb_init(&s);
	n = bc_m3u(al, f != NULL ? atoi(f + 5) : 0, &s);
	path_join(m3u, sizeof m3u, opt.workdir, "eweb.m3u");
	if (n == 0 || pf_save(m3u, s.s, s.len) != 0) {
		sb_free(&s);
		alert(1, "[3][EWeb can't write the track list|for EPlay: is the disk locked|or full?][ OK ]");
		return;
	}
	sb_free(&s);
	log_event("play: %d tracks to EPlay", n);
	if (av_send("EPLAY|EPLAYST", m3u)) {
		win_status("Playing in EPlay.");
		return;
	}
	if (eplay_path(prog, sizeof prog)) {
		static char tail[128];
		int k = (int) strlen(m3u), side = aes_count() != 1 || get_cookie(0x4D616758L);
		if (!side && _is_acc) {
			/* (an accessory can't end for it: the program in front would) */
			log_event("play: start EPlay first");
			alert(1, "[1][EPlay plays this page's audio.|Start EPlay first, then|Play again.][ OK ]");
			return;
		}
		if (k > 120)
			k = 120;
		memcpy(tail + 1, m3u, (size_t) k);
		tail[k + 1] = 0;
		if (!side) {
			/* --back=: EWeb's own path, in capitals, without a space
			   (4.6: none, no round trip), if the line holds it */
			char me[160], cmd[256], t2[256];
			int i;
			if (play_shel_read(cmd, t2) && cmd[0] && cmd[1] == ':')
				str_copy(me, cmd, sizeof me);
			else
				path_join(me, sizeof me, opt.workdir, "EWEB.PRG");
			for (i = 0; me[i]; i++)
				if (me[i] >= 'a' && me[i] <= 'z')
					me[i] = (char) (me[i] - 'a' + 'A');
			if (!strchr(me, ' ') && k + 8 + (int) strlen(me) <= 124) {
				k += snprintf(tail + 1 + k, sizeof tail - 1 - (size_t) k, " --back=%s", me);
				log_event("play: --back= to EPlay");
			}
		}
		tail[0] = (char) k;
		if (side) {	/* (MiNT, MagiC: side by side) */
			shel_write(1, 1, get_cookie(0x4D616758L) ? 100 : 1, prog, tail);
			win_status(al->album ? "EPlay is starting with the album." : "EPlay is starting.");
			log_event("play: EPlay started");
			return;
		}
		/* plain TOS: EPlay in EWeb's place, started by the AES once EWeb
		   has ended (the owner, 7 Dec 2026: EWEB.PRG and EPlay can't run
		   together there; the guidelines' 4.6, as EMail starts EWeb) */
		if (shel_write(1, 1, 0, prog, tail) > 0) {
			log_event("play: EWeb ends for EPlay");
			quit_for_other();
			return;
		}
	}
	log_event("play: no EPlay");
	alert(1, "[1][EPlay plays this page's audio,|and EWeb can't find EPLAY.PRG|or start it.][ OK ]");
}
