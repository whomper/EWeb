/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_vidtile: common's vid_frame_tb and vid_frame_t (the tiles' frames, atari/vidtile.c and vidcopy.S), as
 * 68000 code under qemu-m68k -cpu m68000 (vid_frame_tb also as ColdFire code under -cpu cfv4e), every frame of
 * a file test_vidtile.py made played into a window of a wider screen; the screen written out for it to compare
 * with its own model, byte for byte.
 *
 *   test_vidtile IN OUT [m]     IN: u16 planes, tx, ty, frames, then each frame's u32 length and bytes;
 *                               m: vid_frame_t (MOVEP) instead of vid_frame_tb
 */
#include "rt.h"
#include "../../atari/vidcopy.h"

static unsigned char in[1 << 20];
static unsigned char book[2048 * 64];

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned long be32(const unsigned char *p) { return (unsigned long)be16(p) << 16 | be16(p + 2); }

int main(int argc, char **argv)
{
	long n, fd, stride, at, gout;
	unsigned planes, tx, ty, frames, i;
	unsigned char *scr;
	int movep = argc == 4 && argv[3][0] == 'm';
	if (argc != 3 && !movep)
		return 2;
	n = read_file(argv[1], in, sizeof(in));
	if (n < 8)
		return 2;
	planes = be16(in), tx = be16(in + 2), ty = be16(in + 4), frames = be16(in + 6);
	gout = planes > 4 ? 16 : 8;
	/* a window of tx x ty tiles in a screen 32 groups wider, so a tile drawn past its row would show */
	stride = (long)(tx / 2 + 32) * gout;
	scr = calloc((size_t)stride, ty * 8);
	at = 8;
	for (i = 0; i < frames && at + 4 <= n; i++) {
		unsigned long len = be32(in + at);
		const unsigned char *end = movep ? vid_frame_t(in + at + 4, scr, stride, tx, ty, planes, book) :
			vid_frame_tb(in + at + 4, scr, stride, tx, ty, planes, book);
		if (end != in + at + 4 + len) {
			out("frame ");
			out_num(i);
			out(": it ended at the wrong place\n");
			return 1;
		}
		at += 4 + len;
	}
	fd = sys_open(argv[2], 0x241, 0644);	/* O_WRONLY | O_CREAT | O_TRUNC */
	sys_write(fd, scr, stride * ty * 8);
	sys_close(fd);
	out("frames ");
	out_num(i);
	out("\n");
	return 0;
}
