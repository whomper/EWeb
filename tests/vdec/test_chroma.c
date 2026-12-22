// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 AERA | Erez Yaary
/* h264chroma.c's 8-wide put and avg (8-bit) against the four-weight
   formula, every fraction x, y in 0..7, heights 1..16, sources of random
   bytes and the extremes (0 and 255), unaligned sources, strides odd and
   even: the separable form must give the same pixel for pixel */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libavcodec/h264chroma.c"

static unsigned long rnd = 12345;
static int r(void)
{
    rnd = rnd * 1103515245 + 12345;
    return (rnd >> 16) & 0xff;
}

int main(void)
{
    static uint8_t src[40 * 64], d1[40 * 64], d2[40 * 64];
    long checks = 0;
    int bad = 0, kind, x, y, h, off, st, avg;
    for (kind = 0; kind < 4; kind++) {
        for (x = 0; x < 64 * 40; x++)
            src[x] = kind == 0 ? 0 : kind == 1 ? 255 : kind == 2 ? (x & 1 ? 255 : 0) : r();
        for (avg = 0; avg < 2; avg++)
            for (x = 0; x < 8; x++)
                for (y = 0; y < 8; y++)
                    for (h = 1; h <= 16; h++)
                        for (off = 0; off < 3; off++)
                            for (st = 17; st <= 20; st++) {
                                int A = (8 - x) * (8 - y), B = x * (8 - y), C = (8 - x) * y, D = x * y, i, j;
                                for (i = 0; i < 40 * 64; i++)
                                    d1[i] = d2[i] = (uint8_t)(kind == 3 ? r() : i * 7);
                                (avg ? avg_h264_chroma_mc8_8_c : put_h264_chroma_mc8_8_c)(d1, src + off, st, h, x, y);
                                for (j = 0; j < h; j++)
                                    for (i = 0; i < 8; i++) {
                                        const uint8_t *s = src + off + j * st + i;
                                        int v = (A * s[0] + B * s[1] + C * s[st] + D * s[st + 1] + 32) >> 6;
                                        d2[j * st + i] = avg ? (d2[j * st + i] + v + 1) >> 1 : v;
                                    }
                                checks++;
                                if (memcmp(d1, d2, sizeof(d1)) && bad++ < 5)
                                    printf("FAIL kind %d avg %d x %d y %d h %d off %d stride %d\n", kind, avg, x, y, h, off, st);
                            }
    }
    printf("%s chroma mc8 put and avg: %ld cases\n", bad ? "FAIL" : "ok  ", checks);
    return bad != 0;
}
