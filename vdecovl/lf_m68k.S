/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 AERA | Erez Yaary */
/* H.264's luma loop filter (the normal one, not intra), 8-bit, for a 68040
   and a 68060: FFmpeg's h264_loop_filter_luma (libavcodec/h264dsp_template.c)
   as the C has it, line for line, the same bytes written.

       void vdec_lf_luma8(uint8_t *pix, long xstride, long ystride,
                          int inner_iters, int alpha, int beta, int8_t *tc0);

   (the build for the 68000 and the 68030 never has it; patch 0004's
   VDEC_LF_ASM is set for the 68040 build alone). What it does a line:
   |p0-q0| < alpha, |p1-p0| < beta, |q1-q0| < beta each as one unsigned
   compare, (a + alpha - 1) < (2 alpha - 1): no absolute value; the bytes
   read as they are needed, p2 and q2 only for the lines that pass. Registers:
   a0 the line's q0, a2 -x, a3 -2x, a4 -3x, a5 x, a6 2x (x the stride across
   the edge); d0 p0, d1 q0, d2 p1, d3 q1, d5 p2 or q2 (their top bytes always
   0: only move.b writes them), d4 and d6 temporaries, d7 tc.
   The stack: 0 alpha-1, 4 2alpha-1, 8 beta-1, 12 2beta-1, 20 the group's
   lines left, 24 tc0, 28 -tc0, 32 the groups left. */
	.text
	.globl	vdec_lf_luma8
	.type	vdec_lf_luma8,@function
vdec_lf_luma8:
	moveml	%d2-%d7/%a2-%a6,%sp@-
	lea	%sp@(-40),%sp
	| (now: pix 88, xstride 92, ystride 96, inner 100, alpha 104, beta 108, tc0 112)
	movel	%sp@(104),%d0
	jeq	.Lout			| (alpha 0: no line passes)
	movel	%sp@(108),%d1
	jeq	.Lout			| (beta 0 too)
	movel	%d0,%d2
	subql	#1,%d2
	movel	%d2,%sp@(0)
	addl	%d0,%d2
	movel	%d2,%sp@(4)
	movel	%d1,%d2
	subql	#1,%d2
	movel	%d2,%sp@(8)
	addl	%d1,%d2
	movel	%d2,%sp@(12)
	movel	%sp@(88),%a0
	movel	%sp@(112),%a1
	movel	%sp@(92),%d0
	movel	%d0,%a5
	movel	%d0,%d1
	addl	%d1,%d1
	movel	%d1,%a6
	negl	%d0
	movel	%d0,%a2
	negl	%d1
	movel	%d1,%a3
	addl	%d0,%d1
	movel	%d1,%a4
	moveq	#0,%d0
	moveq	#0,%d1
	moveq	#0,%d2
	moveq	#0,%d3
	moveq	#0,%d5
	moveq	#4,%d4
	movel	%d4,%sp@(32)
.Lgroup:
	moveb	%a1@+,%d4
	extbl	%d4
	jmi	.Lskip
	movel	%d4,%sp@(24)
	negl	%d4
	movel	%d4,%sp@(28)
	movel	%sp@(100),%sp@(20)
.Lline:
	moveb	%a0@(0,%a2:l),%d0	| p0
	moveb	%a0@,%d1		| q0
	movel	%d0,%d4
	subl	%d1,%d4
	addl	%sp@(0),%d4
	cmpl	%sp@(4),%d4
	jcc	.Lnext
	moveb	%a0@(0,%a3:l),%d2	| p1
	movel	%d2,%d4
	subl	%d0,%d4
	addl	%sp@(8),%d4
	cmpl	%sp@(12),%d4
	jcc	.Lnext
	moveb	%a0@(0,%a5:l),%d3	| q1
	movel	%d3,%d4
	subl	%d1,%d4
	addl	%sp@(8),%d4
	cmpl	%sp@(12),%d4
	jcc	.Lnext
	movel	%sp@(24),%d7		| tc = tc0
	movel	%d0,%d6
	addl	%d1,%d6
	addql	#1,%d6
	lsrl	#1,%d6			| (p0 + q0 + 1) >> 1
	moveb	%a0@(0,%a4:l),%d5	| p2
	movel	%d5,%d4
	subl	%d0,%d4
	addl	%sp@(8),%d4
	cmpl	%sp@(12),%d4
	jcc	.Lq
	movel	%d5,%d4
	addl	%d6,%d4
	lsrl	#1,%d4
	subl	%d2,%d4
	cmpl	%sp@(24),%d4
	jle	1f
	movel	%sp@(24),%d4
	jra	2f
1:	cmpl	%sp@(28),%d4
	jge	2f
	movel	%sp@(28),%d4
2:	addl	%d2,%d4
	moveb	%d4,%a0@(0,%a3:l)	| p1'
	addql	#1,%d7
.Lq:
	moveb	%a0@(0,%a6:l),%d5	| q2
	movel	%d5,%d4
	subl	%d1,%d4
	addl	%sp@(8),%d4
	cmpl	%sp@(12),%d4
	jcc	.Ld
	movel	%d5,%d4
	addl	%d6,%d4
	lsrl	#1,%d4
	subl	%d3,%d4
	cmpl	%sp@(24),%d4
	jle	3f
	movel	%sp@(24),%d4
	jra	4f
3:	cmpl	%sp@(28),%d4
	jge	4f
	movel	%sp@(28),%d4
4:	addl	%d3,%d4
	moveb	%d4,%a0@(0,%a5:l)	| q1'
	addql	#1,%d7
.Ld:
	movel	%d1,%d4
	subl	%d0,%d4
	lsll	#2,%d4
	addl	%d2,%d4
	subl	%d3,%d4
	addql	#4,%d4
	asrl	#3,%d4			| ((q0 - p0) * 4 + p1 - q1 + 4) >> 3
	cmpl	%d7,%d4
	jle	5f
	movel	%d7,%d4
	jra	6f
5:	movel	%d7,%d6
	negl	%d6
	cmpl	%d6,%d4
	jge	6f
	movel	%d6,%d4
6:	movel	%d0,%d6
	addl	%d4,%d6
	cmpil	#255,%d6
	jls	7f
	notl	%d6
	addl	%d6,%d6
	subxl	%d6,%d6
7:	moveb	%d6,%a0@(0,%a2:l)	| p0'
	movel	%d1,%d6
	subl	%d4,%d6
	cmpil	#255,%d6
	jls	8f
	notl	%d6
	addl	%d6,%d6
	subxl	%d6,%d6
8:	moveb	%d6,%a0@		| q0'
.Lnext:
	addl	%sp@(96),%a0
	subql	#1,%sp@(20)
	jne	.Lline
.Lgnext:
	subql	#1,%sp@(32)
	jne	.Lgroup
.Lout:
	lea	%sp@(40),%sp
	moveml	%sp@+,%d2-%d7/%a2-%a6
	rts
.Lskip:
	movel	%sp@(100),%d4
	mulsl	%sp@(96),%d4
	addl	%d4,%a0
	jra	.Lgnext
	.size	vdec_lf_luma8,.-vdec_lf_luma8
