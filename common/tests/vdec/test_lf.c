// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 AERA | Erez Yaary
/* vdec_lf_luma8 (lf_m68k.S) against FFmpeg's C h264_loop_filter_luma (8-bit),
   under qemu-m68k -cpu m68040 and m68060: every alpha and beta of a set that
   covers the edges (0, 1, 2, small, mid, 255), tc0 groups of -1 (skipped), 0,
   1, a few, 25 and mixes, six kinds of pixels (flat, a slow walk, noise, the
   extremes, a step at the edge with noise, a ramp), across (v) and along (h)
   the edge, a stride of 16..21 and the line the filter starts at moved by 0..3:
   the whole buffer the same after, byte for byte. Freestanding: Linux's
   write and exit by trap. */
typedef unsigned char u8;
typedef signed char s8;
void vdec_lf_luma8(u8 *pix, long xstride, long ystride, int inner_iters, int alpha, int beta, s8 *tc0);

static int clip(int a, int lo, int hi) { return a < lo ? lo : a > hi ? hi : a; }
static int fabs_(int a) { return a < 0 ? -a : a; }
static void ref(u8 *pix, long xstride, long ystride, int inner_iters, int alpha, int beta, s8 *tc0)
{
    int i, d;
    for (i = 0; i < 4; i++) {
        const int tc_orig = tc0[i];
        if (tc_orig < 0) {
            pix += inner_iters * ystride;
            continue;
        }
        for (d = 0; d < inner_iters; d++) {
            const int p0 = pix[-1 * xstride], p1 = pix[-2 * xstride], p2 = pix[-3 * xstride];
            const int q0 = pix[0], q1 = pix[1 * xstride], q2 = pix[2 * xstride];
            if (fabs_(p0 - q0) < alpha && fabs_(p1 - p0) < beta && fabs_(q1 - q0) < beta) {
                int tc = tc_orig, i_delta;
                if (fabs_(p2 - p0) < beta) {
                    if (tc_orig)
                        pix[-2 * xstride] = p1 + clip(((p2 + ((p0 + q0 + 1) >> 1)) >> 1) - p1, -tc_orig, tc_orig);
                    tc++;
                }
                if (fabs_(q2 - q0) < beta) {
                    if (tc_orig)
                        pix[xstride] = q1 + clip(((q2 + ((p0 + q0 + 1) >> 1)) >> 1) - q1, -tc_orig, tc_orig);
                    tc++;
                }
                i_delta = clip((((q0 - p0) * 4) + (p1 - q1) + 4) >> 3, -tc, tc);
                pix[-xstride] = clip(p0 + i_delta, 0, 255);
                pix[0] = clip(q0 - i_delta, 0, 255);
            }
            pix += ystride;
        }
    }
}

static unsigned long rnd = 987654321;
static int r(void) { rnd = rnd * 1103515245 + 12345; return (rnd >> 16) & 0x7fff; }

static long sys(long n, long a, long b, long c)
{
    register long d0 __asm__("d0") = n, d1 __asm__("d1") = a, d2 __asm__("d2") = b, d3 __asm__("d3") = c;
    __asm__ volatile("trap #0" : "+r"(d0) : "r"(d1), "r"(d2), "r"(d3) : "memory");
    return d0;
}
static void say(const char *s, long v)
{
    char b[96]; int n = 0, i; char t[12];
    while (*s) b[n++] = *s++;
    if (v >= 0) {
        int k = 0;
        if (!v) t[k++] = '0';
        while (v) { t[k++] = '0' + v % 10; v /= 10; }
        while (k) b[n++] = t[--k];
    }
    b[n++] = '\n';
    (void)i;
    sys(4, 1, (long)b, n);
}

#define W 64
static u8 a[W * W], b[W * W];

static void fill(int mode)
{
    int i, v = 128;
    for (i = 0; i < W * W; i++) {
        switch (mode) {
        case 0: v = 77; break;
        case 1: v = clip(v + (r() % 5) - 2, 0, 255); break;
        case 2: v = r() & 255; break;
        case 3: v = (r() & 1) ? 255 : 0; break;
        case 4: v = clip(((i % W) < 32 ? 100 : 140) + (r() % 7) - 3, 0, 255); break;
        default: v = clip((i % W) * 4 + (r() % 3), 0, 255); break;
        }
        a[i] = b[i] = (u8)v;
    }
}

void cmain(void)
{
    static const int al[] = {0, 1, 2, 3, 7, 15, 40, 100, 254, 255};
    static const int be[] = {0, 1, 2, 4, 10, 20, 60, 255};
    static const s8 tcs[] = {-1, 0, 1, 3, 6, 13, 25};
    long cases = 0, bad = 0;
    int ia, ib, mode, orient, rep, st, off, g;
    for (ia = 0; ia < 10; ia++)
        for (ib = 0; ib < 8; ib++)
            for (mode = 0; mode < 6; mode++)
                for (orient = 0; orient < 2; orient++)
                    for (rep = 0; rep < 14; rep++) {
                        s8 tc[4];
                        for (g = 0; g < 4; g++)
                            tc[g] = rep < 7 ? tcs[rep] : tcs[r() % 7];
                        st = 16 + (r() % 6);
                        off = r() & 3;
                        fill(mode);
                        {
                            long xs = orient ? 1 : st, ys = orient ? st : 1;
                            u8 *pa = a + 8 * W + 8 + off, *pb = b + 8 * W + 8 + off;
                            if (orient == 0) { xs = W; ys = 1; } else { xs = 1; ys = W; }
                            vdec_lf_luma8(pa, xs, ys, 4, al[ia], be[ib], tc);
                            ref(pb, xs, ys, 4, al[ia], be[ib], tc);
                        }
                        cases++;
                        {
                            int i, d = 0;
                            for (i = 0; i < W * W; i++) d |= a[i] != b[i];
                            if (d && bad++ < 5) {
                                say("FAIL alpha ", al[ia]); say(" beta ", be[ib]); say(" mode ", mode); say(" orient ", orient);
                            }
                        }
                    }
    say(bad ? "FAIL cases " : "ok   luma loop filter, assembly and C: cases ", cases);
    sys(1, bad != 0, 0, 0);
}
__asm__(".globl _start\n_start:\n\tjsr cmain\n");
