/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * ws.c - ws.h: the WebSocket client of RFC 6455 on conn.c.
 * No allocation, no 64-bit arithmetic (lengths are 32-bit, longer refused).
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "plat.h"
#include "conn.h"
#include "util.h"
#include "tlscrypto.h"
#include "ws.h"

/* TLS.OVL's random bytes where it has them (1.32); absent (an ST, no overlay) or older: 0 */
extern int tlsc_random_fast(void *out, size_t n) __attribute__((weak));

#define WS_GUID "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
#define HS_DEFAULT_MS 30000UL
#define SLICE_DEFAULT 4096UL

/* ---- SHA-1 of at most 119 bytes (the key and the GUID are 60) ---- */
#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static void sha1_block(uint32_t h[5], const unsigned char *p)
{
	uint32_t w[80], a, b, c, d, e, f, k, t;
	int i;
	for (i = 0; i < 16; i++)
		w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
	for (; i < 80; i++) {
		t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
		w[i] = ROL(t, 1);
	}
	a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
	for (i = 0; i < 80; i++) {
		if (i < 20)
			f = (b & c) | (~b & d), k = 0x5A827999UL;
		else if (i < 40)
			f = b ^ c ^ d, k = 0x6ED9EBA1UL;
		else if (i < 60)
			f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCUL;
		else
			f = b ^ c ^ d, k = 0xCA62C1D6UL;
		t = ROL(a, 5) + f + e + k + w[i];
		e = d, d = c, c = ROL(b, 30), b = a, a = t;
	}
	h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
}

static void sha1_small(const unsigned char *d, unsigned n, unsigned char out[20])
{
	unsigned char blk[128];
	uint32_t h[5] = { 0x67452301UL, 0xEFCDAB89UL, 0x98BADCFEUL, 0x10325476UL, 0xC3D2E1F0UL };
	unsigned total = n + 9 <= 64 ? 64 : 128, i;
	uint32_t bits = (uint32_t)n << 3;
	memcpy(blk, d, n);
	blk[n] = 0x80;
	memset(blk + n + 1, 0, total - n - 1);
	blk[total - 4] = (unsigned char)(bits >> 24);
	blk[total - 3] = (unsigned char)(bits >> 16);
	blk[total - 2] = (unsigned char)(bits >> 8);
	blk[total - 1] = (unsigned char)bits;
	for (i = 0; i < total; i += 64)
		sha1_block(h, blk + i);
	for (i = 0; i < 5; i++) {
		out[4 * i] = (unsigned char)(h[i] >> 24);
		out[4 * i + 1] = (unsigned char)(h[i] >> 16);
		out[4 * i + 2] = (unsigned char)(h[i] >> 8);
		out[4 * i + 3] = (unsigned char)h[i];
	}
}

static void b64(const unsigned char *s, int n, char *out)
{
	static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	int i;
	for (i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)s[i] << 16;
		if (i + 1 < n)
			v |= (uint32_t)s[i + 1] << 8;
		if (i + 2 < n)
			v |= s[i + 2];
		*out++ = T[(v >> 18) & 63];
		*out++ = T[(v >> 12) & 63];
		*out++ = i + 1 < n ? T[(v >> 6) & 63] : '=';
		*out++ = i + 2 < n ? T[v & 63] : '=';
	}
	*out = 0;
}

void ws_accept_key(const char *key, char out[29])
{
	unsigned char buf[96], dig[20];
	size_t n = strlen(key);
	if (n > 59) {
		out[0] = 0;
		return;
	}
	memcpy(buf, key, n);
	memcpy(buf + n, WS_GUID, 36);
	sha1_small(buf, (unsigned)(n + 36), dig);
	b64(dig, 20, out);
}

/* ---- random: the masks and the key ---- */
static void ws_rand(void *out, size_t n)
{
	unsigned char *p = out;
	static uint32_t s;
	if (tlsc_random_fast && tlsc_random_fast(out, n) == 0)
		return;
	/* no TLS.OVL: xorshift32 stirred with the clock. A mask only keeps a
	   proxy from mistaking the frames for HTTP, and the same holds for it here, so this is enough */
	if (!s)
		s = (uint32_t)pf_ms() * 2654435761UL + (uint32_t)(uintptr_t)&s + 1;
	while (n--) {
		s ^= s << 13;
		s ^= s >> 17;
		s ^= s << 5;
		s += (uint32_t)pf_ms();
		*p++ = (unsigned char)(s >> 11);
	}
}

static int fail(WS *w, int code, const char *msg);

void ws_init(WS *w, char *buf, long cap, int flags)
{
	memset(w, 0, sizeof(*w));
	w->buf = buf;
	w->cap = cap < 2 ? 2 : cap;
	w->flags = flags;
	w->slice = SLICE_DEFAULT;
	w->timeout_ms = HS_DEFAULT_MS;
	w->close_code = 0;
	w->hdneed = 2;
}

static int bad_text(const char *s)
{
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f)
			return 1;
	return 0;
}

int ws_start(WS *w, CONN *c, const char *host, const char *path, const char *extra)
{
	unsigned char kb[16];
	char key[32];
	int n;
	w->c = c;
	w->err[0] = 0;
	w->hdn = w->pay = w->in_msg = w->skipping = 0;
	w->hdneed = 2;
	w->hslen = 0;
	w->http_status = 0;
	if (!path || !*path || path[0] != '/' || !host || !*host || bad_text(host) || bad_text(path)) {
		str_copy(w->err, "bad host or path", sizeof(w->err));
		w->state = WS_S_CLOSED;
		return 0;
	}
	ws_rand(kb, sizeof kb);
	b64(kb, 16, key);
	ws_accept_key(key, w->acc);
	n = snprintf(w->u.hs, sizeof(w->u.hs),
		     "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
		     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n%s\r\n",
		     path, host, key, extra ? extra : "");
	if (n < 0 || n >= (int)sizeof(w->u.hs)) {
		str_copy(w->err, "the request is too long", sizeof(w->err));
		w->state = WS_S_CLOSED;
		return 0;
	}
	w->t0 = pf_ms();
	if (!conn_write(c, w->u.hs, n)) {
		str_copy(w->err, c->err[0] ? c->err : "connection lost while sending", sizeof(w->err));
		w->state = WS_S_CLOSED;
		return 0;
	}
	w->state = WS_S_HANDSHAKE;
	w->hslen = 0;
	return 1;
}

/* ---- the handshake's answer ---- */
static int ieq(const char *a, const char *b, int n)
{
	while (n--) {
		char x = *a++, y = *b++;
		if (x >= 'A' && x <= 'Z')
			x = (char)(x + 32);
		if (y >= 'A' && y <= 'Z')
			y = (char)(y + 32);
		if (x != y)
			return 0;
	}
	return 1;
}

/* the value of a header line "name: value" (p..e without the CRLF), or 0 when it is another header */
static const char *hval(const char *p, const char *e, const char *name, int *vlen)
{
	int nl = (int)strlen(name);
	if (e - p < nl + 1 || !ieq(p, name, nl) || p[nl] != ':')
		return 0;
	p += nl + 1;
	while (p < e && (*p == ' ' || *p == '\t'))
		p++;
	while (e > p && (e[-1] == ' ' || e[-1] == '\t'))
		e--;
	*vlen = (int)(e - p);
	return p;
}

/* Connection: a list; "upgrade" among its tokens */
static int has_upgrade(const char *v, int n)
{
	int i;
	for (i = 0; i + 7 <= n; i++)
		if (ieq(v + i, "upgrade", 7) && (i == 0 || v[i - 1] == ',' || v[i - 1] == ' ') &&
		    (i + 7 == n || v[i + 7] == ',' || v[i + 7] == ' '))
			return 1;
	return 0;
}

static int hs_check(WS *w)
{
	const char *p = w->u.hs, *end = w->u.hs + w->hslen;
	const char *e;
	int st = 0, got_up = 0, got_conn = 0, got_acc = 0, vl;
	if (strncmp(p, "HTTP/1.", 7) != 0 || (p[7] != '0' && p[7] != '1') || p[8] != ' ')
		return fail(w, 0, "not an HTTP answer");
	for (p += 9; *p >= '0' && *p <= '9'; p++)
		st = st * 10 + (*p - '0');
	w->http_status = st;
	if (st != 101) {
		snprintf(w->err, sizeof(w->err), "the server answered %d, not 101", st);
		return fail(w, 0, 0);
	}
	while (p < end && *p != '\n')
		p++;
	for (p++; p < end; p = e + 2) {
		const char *v;
		e = p;
		while (e < end && !(e[0] == '\r' && e[1] == '\n'))
			e++;
		if (e == p)
			break;
		if ((v = hval(p, e, "upgrade", &vl)) != 0) {
			got_up = vl == 9 && ieq(v, "websocket", 9);
		} else if ((v = hval(p, e, "connection", &vl)) != 0) {
			got_conn |= has_upgrade(v, vl);
		} else if ((v = hval(p, e, "sec-websocket-accept", &vl)) != 0) {
			got_acc = vl == (int)strlen(w->acc) && memcmp(v, w->acc, (size_t)vl) == 0;
		} else if (hval(p, e, "sec-websocket-extensions", &vl) || hval(p, e, "sec-websocket-protocol", &vl)) {
			return fail(w, 0, "the server chose an extension or protocol we did not offer");
		}
	}
	if (!got_up || !got_conn)
		return fail(w, 0, "the answer is not an Upgrade to websocket");
	if (!got_acc)
		return fail(w, 0, "Sec-WebSocket-Accept is wrong");
	w->state = WS_S_OPEN;
	w->hdn = 0;
	w->hdneed = 2;
	w->pay = 0;
	return WS_OPENED;
}

/* ---- sending ---- */
static int send_frame(WS *w, int op, const unsigned char *d, long n)
{
	unsigned char mask[4], *t = w->u.tx;
	long i = 0, o, h;
	t[0] = (unsigned char)(0x80 | op);
	if (n < 126) {
		t[1] = (unsigned char)(0x80 | n);
		h = 2;
	} else if (n < 65536L) {
		t[1] = 0x80 | 126;
		t[2] = (unsigned char)(n >> 8);
		t[3] = (unsigned char)n;
		h = 4;
	} else {
		t[1] = 0x80 | 127;
		t[2] = t[3] = t[4] = t[5] = 0;
		t[6] = (unsigned char)(n >> 24);
		t[7] = (unsigned char)(n >> 16);
		t[8] = (unsigned char)(n >> 8);
		t[9] = (unsigned char)n;
		h = 10;
	}
	ws_rand(mask, 4);
	memcpy(t + h, mask, 4);
	o = h + 4;
	do {
		while (o < (long)sizeof(w->u.tx) && i < n) {
			t[o++] = (unsigned char)(d[i] ^ mask[i & 3]);
			i++;
		}
		if (!conn_write(w->c, (const char *)t, o)) {
			str_copy(w->err, w->c->err[0] ? w->c->err : "connection lost while sending", sizeof(w->err));
			w->state = WS_S_CLOSED;
			return 0;
		}
		o = 0;
	} while (i < n);
	return 1;
}

int ws_send(WS *w, int type, const void *data, long n)
{
	if (w->state != WS_S_OPEN || (type != WS_TEXT && type != WS_BINARY) || n < 0)
		return 0;
	return send_frame(w, type, data, n);
}

int ws_ping(WS *w, const void *data, long n)
{
	if (w->state != WS_S_OPEN || n < 0 || n > 125)
		return 0;
	return send_frame(w, 9, data, n);
}

int ws_close(WS *w, int code, const char *reason)
{
	unsigned char b[125];
	long n = 0;
	if (w->state != WS_S_OPEN)
		return 0;
	if (code) {
		b[n++] = (unsigned char)(code >> 8);
		b[n++] = (unsigned char)code;
		if (reason)
			while (*reason && n < 125)
				b[n++] = (unsigned char)*reason++;
	}
	if (!send_frame(w, 8, b, n))
		return 0;
	w->state = WS_S_CLOSING;
	return 1;
}

/* an error: code > 0 sends a close with it (best effort); msg 0 keeps w->err as set */
static int fail(WS *w, int code, const char *msg)
{
	if (msg)
		str_copy(w->err, msg, sizeof(w->err));
	if (code && w->state == WS_S_OPEN) {
		unsigned char b[2];
		b[0] = (unsigned char)(code >> 8);
		b[1] = (unsigned char)code;
		send_frame(w, 8, b, 2);
	}
	w->state = WS_S_CLOSED;
	return WS_ERROR;
}

/* ---- receiving ---- */
/* a whole frame is in: what it means. 0: go on reading */
static int frame_done(WS *w)
{
	int op = w->fop;
	w->hdn = 0;
	w->hdneed = 2;
	w->pay = 0;
	if (op >= 8) {
		if (op == 9) {
			if (w->state == WS_S_OPEN && !send_frame(w, 10, w->ctl, (long)w->plen))
				return WS_ERROR;
		} else if (op == 10) {
			w->pongs++;
		} else {
			int closing = w->state == WS_S_CLOSING;
			if (w->plen == 1)
				return fail(w, 1002, "a close frame with a one-byte payload");
			w->close_code = w->plen >= 2 ? (unsigned short)((w->ctl[0] << 8) | w->ctl[1]) : 1005;
			w->close_reason[0] = 0;
			if (w->plen > 2) {
				memcpy(w->close_reason, w->ctl + 2, w->plen - 2);
				w->close_reason[w->plen - 2] = 0;
			}
			if (!closing)
				send_frame(w, 8, w->ctl, w->plen >= 2 ? 2 : 0);	/* the same code back */
			w->state = WS_S_CLOSED;
			return WS_CLOSED;
		}
		return 0;
	}
	if (!w->skipping)
		w->mlen += w->plen;
	if (!w->ffin)
		return 0;
	w->in_msg = 0;
	if (w->skipping) {
		w->skipping = 0;
		w->skipped = w->mtotal;
		return WS_SKIPPED;
	}
	w->buf[w->mlen] = 0;
	w->len = (long)w->mlen;
	return WS_MESSAGE;
}

/* the header is in (hdneed bytes): the frame's kind and length */
static int frame_start(WS *w)
{
	int op = w->hd[0] & 15, ext = w->hdneed - 2;
	unsigned long n = w->hd[1] & 0x7f;
	if (ext == 2)
		n = ((unsigned long)w->hd[2] << 8) | w->hd[3];
	else if (ext == 8) {
		if (w->hd[2] | w->hd[3] | w->hd[4] | w->hd[5])
			return fail(w, 1009, "a frame longer than 4 GB");
		n = ((unsigned long)w->hd[6] << 24) | ((unsigned long)w->hd[7] << 16) | ((unsigned long)w->hd[8] << 8) | w->hd[9];
	}
	w->fop = op;
	w->ffin = w->hd[0] >> 7;
	w->plen = n;
	w->pgot = 0;
	w->pay = 1;
	if (op >= 8) {
		if (op > 10 || !w->ffin || n > 125)
			return fail(w, 1002, "a bad control frame");
	} else if (op == 1 || op == 2) {
		if (w->in_msg)
			return fail(w, 1002, "a new message inside a fragmented one");
		w->in_msg = 1;
		w->type = op;
		w->mlen = 0;
		w->mtotal = 0;
		w->skipping = 0;
	} else if (op == 0) {
		if (!w->in_msg)
			return fail(w, 1002, "a continuation with nothing to continue");
	} else {
		return fail(w, 1002, "a reserved opcode");
	}
	if (op < 8) {
		w->mtotal = n > 0xFFFFFFFFUL - w->mtotal ? 0xFFFFFFFFUL : w->mtotal + n;
		if (!w->skipping && n > (unsigned long)(w->cap - 1) - w->mlen) {
			if (!(w->flags & WS_SKIP_BIG))
				return fail(w, 1009, "message too big for the buffer");
			w->skipping = 1;
		}
	}
	return 0;
}

int ws_poll(WS *w)
{
	unsigned long budget = w->slice ? w->slice : 0xFFFFFFFFUL;
	CONN *c = w->c;
	if (w->state == WS_S_HANDSHAKE) {
		while (conn_pending(c)) {
			char ch;
			long r = conn_read(c, &ch, 1);
			if (r <= 0) {
				if (r == 0)
					str_copy(w->err, "the server closed the connection", sizeof(w->err));
				else
					str_copy(w->err, c->err[0] ? c->err : "stopped", sizeof(w->err));
				w->state = WS_S_CLOSED;
				return WS_ERROR;
			}
			if (w->hslen >= (int)sizeof(w->u.hs) - 1)
				return fail(w, 0, "the answer's head is too long");
			w->u.hs[w->hslen++] = ch;
			if (w->hslen >= 4 && ch == '\n' && memcmp(w->u.hs + w->hslen - 4, "\r\n\r\n", 4) == 0) {
				w->u.hs[w->hslen] = 0;
				return hs_check(w);
			}
		}
		if (pf_ms() - w->t0 > w->timeout_ms)
			return fail(w, 0, "timed out waiting for the server's answer");
		return WS_NONE;
	}
	if (w->state != WS_S_OPEN && w->state != WS_S_CLOSING)
		return WS_NONE;
	for (;;) {
		long r, k;
		unsigned char *dst;
		int ev;
		if (!budget)
			return WS_NONE;
		if (!w->pay) {
			if (!conn_pending(c))
				return WS_NONE;
			r = conn_read(c, (char *)w->hd + w->hdn, w->hdneed - w->hdn);
		} else if (w->pgot < w->plen) {
			unsigned long rem = w->plen - w->pgot;
			if (!conn_pending(c))
				return WS_NONE;
			k = (long)(rem < budget ? rem : budget);
			if (w->fop >= 8)
				dst = w->ctl + w->pgot;
			else if (w->skipping) {
				dst = w->ctl;
				if (k > 128)
					k = 128;
			} else
				dst = (unsigned char *)w->buf + w->mlen + w->pgot;
			r = conn_read(c, (char *)dst, k);
		} else {
			r = -2;	/* an empty payload: nothing to read */
		}
		if (r == -2) {
			ev = frame_done(w);
		} else if (r <= 0) {
			if (r == 0 && w->state == WS_S_CLOSING) {	/* it hung up after our close */
				w->state = WS_S_CLOSED;
				w->close_code = 1006;
				return WS_CLOSED;
			}
			if (r == 0)
				str_copy(w->err, "the connection closed without a close frame", sizeof(w->err));
			else
				str_copy(w->err, c->err[0] ? c->err : "stopped", sizeof(w->err));
			w->state = WS_S_CLOSED;
			return WS_ERROR;
		} else if (!w->pay) {
			budget = budget > (unsigned long)r ? budget - (unsigned long)r : 0;
			w->hdn += (int)r;
			if (w->hdn == 2 && w->hdneed == 2) {
				int l7 = w->hd[1] & 0x7f;
				if (w->hd[0] & 0x70)
					return fail(w, 1002, "reserved bits set (an extension we did not ask for)");
				if (w->hd[1] & 0x80)
					return fail(w, 1002, "the server masked a frame");
				w->hdneed = l7 == 126 ? 4 : l7 == 127 ? 10 : 2;
			}
			if (w->hdn < w->hdneed)
				continue;
			ev = frame_start(w);
			if (ev == 0 && w->plen == 0)
				ev = frame_done(w);
		} else {
			budget = budget > (unsigned long)r ? budget - (unsigned long)r : 0;
			w->pgot += (unsigned long)r;
			if (w->pgot < w->plen)
				continue;
			ev = frame_done(w);
		}
		if (ev)
			return ev;
	}
}
