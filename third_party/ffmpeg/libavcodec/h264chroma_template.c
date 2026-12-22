/*
 * Copyright (c) 2000, 2001 Fabrice Bellard
 * Copyright (c) 2002-2004 Michael Niedermayer <michaelni@gmx.at>
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */


#include <stddef.h>

#include "libavutil/avassert.h"
#include "bit_depth_template.c"

#define H264_CHROMA_MC(OPNAME, OP)\
static void FUNCC(OPNAME ## h264_chroma_mc1)(uint8_t *_dst /*align 8*/, const uint8_t *_src /*align 1*/, ptrdiff_t stride, int h, int x, int y){\
    pixel *dst = (pixel*)_dst;\
    const pixel *src = (const pixel*)_src;\
    const int A=(8-x)*(8-y);\
    const int B=(  x)*(8-y);\
    const int C=(8-x)*(  y);\
    const int D=(  x)*(  y);\
    int i;\
    stride >>= sizeof(pixel)-1;\
    \
    av_assert2(x<8 && y<8 && x>=0 && y>=0);\
\
    if(D){\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + B*src[1] + C*src[stride+0] + D*src[stride+1]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else if (B + C) {\
        const int E= B+C;\
        const int step= C ? stride : 1;\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + E*src[step+0]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else {\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0]));\
            dst+= stride;\
            src+= stride;\
        }\
    }\
}\
static void FUNCC(OPNAME ## h264_chroma_mc2)(uint8_t *_dst /*align 8*/, const uint8_t *_src /*align 1*/, ptrdiff_t stride, int h, int x, int y)\
{\
    pixel *dst = (pixel*)_dst;\
    const pixel *src = (const pixel*)_src;\
    const int A=(8-x)*(8-y);\
    const int B=(  x)*(8-y);\
    const int C=(8-x)*(  y);\
    const int D=(  x)*(  y);\
    int i;\
    stride >>= sizeof(pixel)-1;\
    \
    av_assert2(x<8 && y<8 && x>=0 && y>=0);\
\
    if(D){\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + B*src[1] + C*src[stride+0] + D*src[stride+1]));\
            OP(dst[1], (A*src[1] + B*src[2] + C*src[stride+1] + D*src[stride+2]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else if (B + C) {\
        const int E= B+C;\
        const ptrdiff_t step = C ? stride : 1;\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + E*src[step+0]));\
            OP(dst[1], (A*src[1] + E*src[step+1]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else {\
        for ( i = 0; i < h; i++){\
            OP(dst[0], A * src[0]);\
            OP(dst[1], A * src[1]);\
            dst += stride;\
            src += stride;\
        }\
    }\
}\
\
static void FUNCC(OPNAME ## h264_chroma_mc4)(uint8_t *_dst /*align 8*/, const uint8_t *_src /*align 1*/, ptrdiff_t stride, int h, int x, int y)\
{\
    pixel *dst = (pixel*)_dst;\
    const pixel *src = (const pixel*)_src;\
    const int A=(8-x)*(8-y);\
    const int B=(  x)*(8-y);\
    const int C=(8-x)*(  y);\
    const int D=(  x)*(  y);\
    int i;\
    stride >>= sizeof(pixel)-1;\
    \
    av_assert2(x<8 && y<8 && x>=0 && y>=0);\
\
    if(D){\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + B*src[1] + C*src[stride+0] + D*src[stride+1]));\
            OP(dst[1], (A*src[1] + B*src[2] + C*src[stride+1] + D*src[stride+2]));\
            OP(dst[2], (A*src[2] + B*src[3] + C*src[stride+2] + D*src[stride+3]));\
            OP(dst[3], (A*src[3] + B*src[4] + C*src[stride+3] + D*src[stride+4]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else if (B + C) {\
        const int E= B+C;\
        const ptrdiff_t step = C ? stride : 1;\
        for(i=0; i<h; i++){\
            OP(dst[0], (A*src[0] + E*src[step+0]));\
            OP(dst[1], (A*src[1] + E*src[step+1]));\
            OP(dst[2], (A*src[2] + E*src[step+2]));\
            OP(dst[3], (A*src[3] + E*src[step+3]));\
            dst+= stride;\
            src+= stride;\
        }\
    } else {\
        for ( i = 0; i < h; i++){\
            OP(dst[0], A * src[0]);\
            OP(dst[1], A * src[1]);\
            OP(dst[2], A * src[2]);\
            OP(dst[3], A * src[3]);\
            dst += stride;\
            src += stride;\
        }\
    }\
}\
\
static void FUNCC(OPNAME ## h264_chroma_mc8)(uint8_t *_dst /*align 8*/, const uint8_t *_src /*align 1*/, ptrdiff_t stride, int h, int x, int y)\
{\
    pixel *dst = (pixel*)_dst;\
    const pixel *src = (const pixel*)_src;\
    const int A=(8-x)*(8-y);\
    const int B=(  x)*(8-y);\
    const int C=(8-x)*(  y);\
    const int D=(  x)*(  y);\
    int i;\
    stride >>= sizeof(pixel)-1;\
    \
    av_assert2(x<8 && y<8 && x>=0 && y>=0);\
\
    if(D){\
        /* (the separable form of the four weights, two multiplies a pixel and\
           one byte read a pixel: a row's horizontal sums 8a + x(b-a), kept\
           for the row above's output, then 8h0 + y(h1-h0); the same integers\
           as A*a + B*b + C*c + D*d) */\
        int hp[8], hn, a, b;\
        a = src[0];\
        b = src[1]; hp[0] = (a << 3) + x * (b - a); a = b;\
        b = src[2]; hp[1] = (a << 3) + x * (b - a); a = b;\
        b = src[3]; hp[2] = (a << 3) + x * (b - a); a = b;\
        b = src[4]; hp[3] = (a << 3) + x * (b - a); a = b;\
        b = src[5]; hp[4] = (a << 3) + x * (b - a); a = b;\
        b = src[6]; hp[5] = (a << 3) + x * (b - a); a = b;\
        b = src[7]; hp[6] = (a << 3) + x * (b - a); a = b;\
        b = src[8]; hp[7] = (a << 3) + x * (b - a);\
        for(i=0; i<h; i++){\
            const pixel *s2 = src + stride;\
            a = s2[0];\
            b = s2[1]; hn = (a << 3) + x * (b - a); a = b; OP(dst[0], (hp[0] << 3) + y * (hn - hp[0])); hp[0] = hn;\
            b = s2[2]; hn = (a << 3) + x * (b - a); a = b; OP(dst[1], (hp[1] << 3) + y * (hn - hp[1])); hp[1] = hn;\
            b = s2[3]; hn = (a << 3) + x * (b - a); a = b; OP(dst[2], (hp[2] << 3) + y * (hn - hp[2])); hp[2] = hn;\
            b = s2[4]; hn = (a << 3) + x * (b - a); a = b; OP(dst[3], (hp[3] << 3) + y * (hn - hp[3])); hp[3] = hn;\
            b = s2[5]; hn = (a << 3) + x * (b - a); a = b; OP(dst[4], (hp[4] << 3) + y * (hn - hp[4])); hp[4] = hn;\
            b = s2[6]; hn = (a << 3) + x * (b - a); a = b; OP(dst[5], (hp[5] << 3) + y * (hn - hp[5])); hp[5] = hn;\
            b = s2[7]; hn = (a << 3) + x * (b - a); a = b; OP(dst[6], (hp[6] << 3) + y * (hn - hp[6])); hp[6] = hn;\
            b = s2[8]; hn = (a << 3) + x * (b - a);        OP(dst[7], (hp[7] << 3) + y * (hn - hp[7])); hp[7] = hn;\
            dst+= stride;\
            src+= stride;\
        }\
    } else if (B + C) {\
        /* (one direction: A + E = 64 with A = 8(8-w), E = 8w, w = x or y:\
           8 * (8a + w(b-a)), one multiply, not two) */\
        const int w = B ? x : y;\
        const ptrdiff_t step = C ? stride : 1;\
        for(i=0; i<h; i++){\
            OP(dst[0], 8 * ((src[0] << 3) + w * (src[step+0] - src[0])));\
            OP(dst[1], 8 * ((src[1] << 3) + w * (src[step+1] - src[1])));\
            OP(dst[2], 8 * ((src[2] << 3) + w * (src[step+2] - src[2])));\
            OP(dst[3], 8 * ((src[3] << 3) + w * (src[step+3] - src[3])));\
            OP(dst[4], 8 * ((src[4] << 3) + w * (src[step+4] - src[4])));\
            OP(dst[5], 8 * ((src[5] << 3) + w * (src[step+5] - src[5])));\
            OP(dst[6], 8 * ((src[6] << 3) + w * (src[step+6] - src[6])));\
            OP(dst[7], 8 * ((src[7] << 3) + w * (src[step+7] - src[7])));\
            dst+= stride;\
            src+= stride;\
        }\
    } else {\
        for ( i = 0; i < h; i++){\
            OP(dst[0], src[0] << 6);\
            OP(dst[1], src[1] << 6);\
            OP(dst[2], src[2] << 6);\
            OP(dst[3], src[3] << 6);\
            OP(dst[4], src[4] << 6);\
            OP(dst[5], src[5] << 6);\
            OP(dst[6], src[6] << 6);\
            OP(dst[7], src[7] << 6);\
            dst += stride;\
            src += stride;\
        }\
    }\
}

#define op_avg(a, b) a = (((a)+(((b) + 32)>>6)+1)>>1)
#define op_put(a, b) a = (((b) + 32)>>6)

H264_CHROMA_MC(put_       , op_put)
H264_CHROMA_MC(avg_       , op_avg)
#undef op_avg
#undef op_put
