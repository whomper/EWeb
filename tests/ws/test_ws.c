/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_ws.c - common/src/ws.c against a scripted network: RFC 6455's own
 * examples (the accept key of 1.3, the framing samples of 5.7), the
 * handshake and what it refuses, fragmentation with control frames between
 * the pieces, 126 and 127 byte lengths up to 70,000 bytes, the byte-at-a-time
 * and slice-limited reads of a slow link, messages too big for the buffer
 * (failed, or skipped and counted), protocol errors, the close handshake
 * both ways, masking of what the client sends, under AddressSanitizer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "conn.h"
#include "util.h"
#include "ws.h"

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	fails += !ok;
}

/* ---- the stand-in platform ---- */
static unsigned long now;
static unsigned char sent[200000];
static long sentlen, sentpos;
static unsigned char feed[200000];
static long feedlen, feedpos;
static int feed_eof;
static long chunk = 4096;
static int net_open_n;

long pf_read(int h, void *buf, long n) { (void)h, (void)buf, (void)n; return -1; }
int pf_open(const char *path, int mode) { (void)path, (void)mode; return -1; }
long pf_write(int h, const void *buf, long n) { (void)h, (void)buf; return n; }
void pf_close(int h) { (void)h; }
long pf_size(const char *path) { (void)path; return -1; }
int pf_remove(const char *path) { (void)path; return 0; }
int pf_rename(const char *from, const char *to) { (void)from, (void)to; return 0; }
long pf_seek(int h, long off) { (void)h; return off; }
void pf_now(PFTIME *t) { memset(t, 0, sizeof(*t)); }
unsigned long pf_ms(void) { return now; }
void (*pf_idle)(void);

int net_open(const char *host, unsigned short port, char *err, int errlen)
{
	(void)host, (void)port, (void)err, (void)errlen;
	return 100 + net_open_n++;
}
long net_write(int h, const void *buf, long n)
{
	(void)h;
	if (sentlen + n > (long)sizeof(sent))
		return -1;
	memcpy(sent + sentlen, buf, (size_t)n);
	sentlen += n;
	return n;
}
long net_read(int h, void *buf, long max)
{
	long n = feedlen - feedpos;
	(void)h;
	now++;
	if (n <= 0)
		return feed_eof ? -1 : 0;
	if (n > chunk)
		n = chunk;
	if (n > max)
		n = max;
	memcpy(buf, feed + feedpos, (size_t)n);
	feedpos += n;
	return n;
}
void net_close(int h) { (void)h; }
void net_close_wait(int h, int seconds) { (void)h, (void)seconds; }

/* the masks: RFC 6455 5.7's, 37 fa 21 3d, unless a test wants others */
static unsigned char the_mask[4] = { 0x37, 0xfa, 0x21, 0x3d };
static int mask_calls, key_calls;
int tlsc_random_fast(void *out, size_t n)
{
	size_t i;
	if (n == 16) {		/* the handshake's key */
		for (i = 0; i < n; i++)
			((unsigned char *)out)[i] = (unsigned char)(0x10 + i + key_calls);
		key_calls++;
		return 0;
	}
	mask_calls++;
	for (i = 0; i < n; i++)
		((unsigned char *)out)[i] = the_mask[i & 3];
	return 0;
}

/* ---- helpers ---- */
static CONN *conn;
static WS w;
static char msg[1024];

static void reset(void)
{
	sentlen = sentpos = feedlen = feedpos = 0;
	feed_eof = 0;
	chunk = 4096;
	now = 0;
	if (conn)
		conn_close(conn);
	{
		char err[100];
		conn = conn_open("WS", "example.test", 80, 0, SEC_PLAIN, err, sizeof err);
		conn->timeout_ms = 2000;
	}
}

static void feed_add(const void *d, long n)
{
	memcpy(feed + feedlen, d, (size_t)n);
	feedlen += n;
}

/* a server frame (never masked) */
static void srv_frame(int op, int fin, const void *d, long n)
{
	unsigned char h[10];
	int hl;
	h[0] = (unsigned char)((fin ? 0x80 : 0) | op);
	if (n < 126)
		h[1] = (unsigned char)n, hl = 2;
	else if (n < 65536) {
		h[1] = 126, h[2] = (unsigned char)(n >> 8), h[3] = (unsigned char)n, hl = 4;
	} else {
		h[1] = 127, h[2] = h[3] = h[4] = h[5] = 0;
		h[6] = (unsigned char)(n >> 24), h[7] = (unsigned char)(n >> 16), h[8] = (unsigned char)(n >> 8), h[9] = (unsigned char)n;
		hl = 10;
	}
	feed_add(h, hl);
	if (n)
		feed_add(d, n);
}

/* the key the client sent, from its request */
static int sent_key(char *out)
{
	const char *p = strstr((const char *)sent, "Sec-WebSocket-Key: ");
	if (!p)
		return 0;
	memcpy(out, p + 19, 24);
	out[24] = 0;
	return 1;
}

static void feed_handshake(const char *accept_override, const char *extra)
{
	char key[32], acc[32], b[512];
	sent_key(key);
	ws_accept_key(key, acc);
	snprintf(b, sizeof b, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
		 "Sec-WebSocket-Accept: %s\r\n%s\r\n", accept_override ? accept_override : acc, extra ? extra : "");
	feed_add(b, (long)strlen(b));
}

/* open it: a started, answered, polled WS */
static void open_ws(long cap, int flags)
{
	int r, i;
	reset();
	ws_init(&w, msg, cap, flags);
	ws_start(&w, conn, "example.test", "/?v=10&encoding=json", 0);
	feed_handshake(0, 0);
	for (i = 0, r = 0; i < 2000 && !r; i++)
		r = ws_poll(&w);
	if (r != WS_OPENED)
		printf("(open_ws: %d %s)\n", r, w.err);
}

/* the next frame the client sent: op, payload unmasked; 0 none, -1 unmasked or broken */
static unsigned char got[100000];
static long got_n;
static int got_fin;
static int next_sent(void)
{
	const unsigned char *p = sent + sentpos;
	long left = sentlen - sentpos, n, h = 2, i;
	int op;
	if (left < 2)
		return 0;
	op = p[0] & 15;
	got_fin = p[0] >> 7;
	if (!(p[1] & 0x80))
		return -1;
	n = p[1] & 0x7f;
	if (n == 126)
		n = (p[2] << 8) | p[3], h = 4;
	else if (n == 127) {
		n = ((long)p[6] << 24) | ((long)p[7] << 16) | (p[8] << 8) | p[9], h = 10;
	}
	if (left < h + 4 + n)
		return -1;
	for (i = 0; i < n; i++)
		got[i] = (unsigned char)(p[h + 4 + i] ^ p[h + (i & 3)]);
	got_n = n;
	sentpos += h + 4 + n;
	return op;
}

/* poll until something other than WS_NONE, at most 100000 polls */
static int pump(void)
{
	int r, i;
	for (i = 0; i < 100000; i++)
		if ((r = ws_poll(&w)) != WS_NONE)
			return r;
	return WS_NONE;
}

/* ---- the cases ---- */
static void t_accept(void)
{
	char a[29];
	ws_accept_key("dGhlIHNhbXBsZSBub25jZQ==", a);
	check(strcmp(a, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") == 0, "RFC 6455 1.3: the accept key of the sample nonce");
	ws_accept_key("x3JJHMbDL1EzLkh9GBhXDw==", a);
	check(strcmp(a, "HSmrc0sMlYUkAGmm5OPpG2HaGWk=") == 0, "RFC 6455 4.2.2's other sample key");
}

static void t_handshake(void)
{
	int r, polls = 0;
	char key[32];
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	check(ws_start(&w, conn, "gateway.example.test", "/?v=10&encoding=json", "User-Agent: EChat\r\nOrigin: http://x\r\n"), "start sends the request");
	check(strncmp((char *)sent, "GET /?v=10&encoding=json HTTP/1.1\r\n", 35) == 0, "request line");
	check(strstr((char *)sent, "\r\nHost: gateway.example.test\r\n") != 0, "Host header");
	check(strstr((char *)sent, "\r\nUpgrade: websocket\r\n") && strstr((char *)sent, "\r\nConnection: Upgrade\r\n"), "Upgrade and Connection");
	check(strstr((char *)sent, "\r\nSec-WebSocket-Version: 13\r\n") != 0, "version 13");
	check(strstr((char *)sent, "\r\nUser-Agent: EChat\r\nOrigin: http://x\r\n\r\n") != 0, "extra headers, then the blank line");
	check(sent_key(key) && strlen(key) == 24 && key[22] == '=' && key[23] == '=', "a 16-byte key in base64");
	check(ws_poll(&w) == WS_NONE && w.state == WS_S_HANDSHAKE, "no answer yet: nothing");
	feed_handshake(0, "Server: test\r\n");
	chunk = 1;
	do {
		r = ws_poll(&w);
		polls++;
	} while (r == WS_NONE && polls < 5000);
	check(r == WS_OPENED && w.state == WS_S_OPEN && w.http_status == 101, "the answer a byte at a time: opened");
	/* the data right behind the answer belongs to the frames */
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	feed_handshake(0, 0);
	srv_frame(1, 1, "{\"op\":10}", 9);
	chunk = 4096;
	check(ws_poll(&w) == WS_OPENED, "answer and first frame in one read: opened");
	check(ws_poll(&w) == WS_MESSAGE && w.len == 9 && memcmp(w.buf, "{\"op\":10}", 10) == 0, "the frame behind it is intact");
}

static void t_handshake_bad(void)
{
	int r;
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	feed_handshake("AAAAAAAAAAAAAAAAAAAAAAAAAAA=", 0);
	r = ws_poll(&w);
	check(r == WS_ERROR && strstr(w.err, "Accept") && w.state == WS_S_CLOSED, "a wrong Sec-WebSocket-Accept fails");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	{
		const char *a = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
		feed_add(a, (long)strlen(a));
	}
	r = ws_poll(&w);
	check(r == WS_ERROR && w.http_status == 200 && strstr(w.err, "200"), "a 200 is not an upgrade");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	{
		const char *a = "HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\n\r\n";
		feed_add(a, (long)strlen(a));
	}
	check(ws_poll(&w) == WS_ERROR, "no Upgrade header fails");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	feed_handshake(0, "Sec-WebSocket-Extensions: permessage-deflate\r\n");
	check(ws_poll(&w) == WS_ERROR && strstr(w.err, "extension"), "an extension we did not offer fails");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	w.timeout_ms = 500;
	ws_start(&w, conn, "h", "/", 0);
	for (r = 0; r < 2000 && (r = ws_poll(&w)) == WS_NONE; )
		r = 0, now += 10;
	check(w.state == WS_S_CLOSED && strstr(w.err, "timed out"), "no answer: the handshake times out");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	ws_start(&w, conn, "h", "/", 0);
	feed_eof = 1;
	check(ws_poll(&w) == WS_ERROR, "the server hangs up in the handshake");
	reset();
	ws_init(&w, msg, sizeof msg, 0);
	check(!ws_start(&w, conn, "h", "/x\r\nEvil: 1", 0), "a path with CRLF is refused (no header injection)");
	check(!ws_start(&w, conn, "h", "nopath", 0), "a path without a slash is refused");
	{
		char big[1200];
		memset(big, 'a', sizeof big - 1);
		big[sizeof big - 1] = 0;
		check(!ws_start(&w, conn, "h", big, 0), "a request past 1 KB is refused, not cut");
	}
}

static void t_rfc_frames(void)
{
	int r;
	open_ws(sizeof msg, 0);
	feed_add("\x81\x05Hello", 7);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.type == WS_TEXT && w.len == 5 && strcmp(w.buf, "Hello") == 0, "RFC 5.7: unmasked text frame 'Hello'");
	/* fragmented: 01 03 Hel / 80 02 lo */
	feed_add("\x01\x03Hel", 5);
	check(ws_poll(&w) == WS_NONE, "first fragment: not yet");
	feed_add("\x80\x02lo", 4);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.len == 5 && strcmp(w.buf, "Hello") == 0 && w.type == WS_TEXT, "RFC 5.7: fragmented 'Hel' + 'lo'");
	/* ping with Hello: the pong is masked and carries the same bytes */
	sentpos = sentlen;
	feed_add("\x89\x05Hello", 7);
	r = ws_poll(&w);
	check(r == WS_NONE, "a ping is no event");
	check(next_sent() == 10 && got_n == 5 && memcmp(got, "Hello", 5) == 0 && got_fin, "...and is answered with a pong of its bytes");
	check(memcmp(sent + sentlen - 11, "\x8a\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 11) == 0, "RFC 5.7's masked 'Hello' bytes on the wire");
	feed_add("\x8a\x00", 2);
	ws_poll(&w);
	check(w.pongs == 1, "a pong is counted");
	/* a fragmented message with a ping between its pieces */
	feed_add("\x02\x03" "abc", 5);
	feed_add("\x89\x02hi", 4);
	feed_add("\x80\x03" "def", 5);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.type == WS_BINARY && w.len == 6 && memcmp(w.buf, "abcdef", 7) == 0, "a ping between fragments: answered, message whole, binary");
	check(next_sent() == 10 && got_n == 2 && memcmp(got, "hi", 2) == 0, "...with its pong");
	/* empty message and an empty ping */
	feed_add("\x81\x00", 2);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.len == 0 && w.buf[0] == 0, "an empty text message");
	feed_add("\x89\x00", 2);
	ws_poll(&w);
	check(next_sent() == 10 && got_n == 0, "an empty ping gets an empty pong");
	feed_add("\x01\x00\x00\x00\x80\x00", 6);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.len == 0, "empty fragments make an empty message");
	/* two messages in one read: one per call */
	feed_add("\x81\x01" "a\x81\x01" "b", 6);
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.buf[0] == 'a', "two frames in one read: the first");
	r = ws_poll(&w);
	check(r == WS_MESSAGE && w.buf[0] == 'b' && w.len == 1, "...then the second");
	check(ws_poll(&w) == WS_NONE, "...then nothing");
}

static void t_sizes(void)
{
	static char big[140000], src[70000];
	long sizes[] = { 125, 126, 127, 255, 256, 4096, 65535, 65536, 65537, 70000 };
	long chunks[] = { 1, 7, 4096 };
	int i, j, ok;
	for (i = 0; i < (int)sizeof src; i++)
		src[i] = (char)('a' + i % 26);
	for (j = 0; j < 3; j++) {
		for (i = 0; i < 10; i++) {
			long n = sizes[i], polls = 0;
			int r;
			static char dst[70100];
			ws_init(&w, dst, sizeof dst, 0);
			open_ws(1, 0);	/* (resets) */
			ws_init(&w, dst, sizeof dst, 0);
			w.state = WS_S_OPEN;
			w.c = conn;
			chunk = chunks[j];
			if (chunks[j] == 1 && n > 4096)
				continue;	/* (a byte a read: 70,000 reads, slow under ASan, same code as 7) */
			srv_frame(2, 1, src, n);
			do {
				r = ws_poll(&w);
				polls++;
			} while (r == WS_NONE && polls < 2000000);
			ok = r == WS_MESSAGE && w.len == n && memcmp(w.buf, src, (size_t)n) == 0 && w.buf[n] == 0;
			{
				char t[100];
				snprintf(t, sizeof t, "%ld bytes, %ld a read (%ld polls)", n, chunks[j], polls);
				check(ok, t);
			}
		}
	}
	(void)big;
}

static void t_slice(void)
{
	static char src[10000], dst[10100];
	int i, r, polls = 0;
	for (i = 0; i < (int)sizeof src; i++)
		src[i] = (char)i;
	open_ws(1, 0);
	ws_init(&w, dst, sizeof dst, 0);
	w.state = WS_S_OPEN;
	w.c = conn;
	w.slice = 1000;
	srv_frame(2, 1, src, 10000);
	while ((r = ws_poll(&w)) == WS_NONE && polls < 100)
		polls++;
	check(r == WS_MESSAGE && polls >= 9 && polls <= 12 && memcmp(dst, src, 10000) == 0, "a 1000-byte slice: 10 KB takes ~10 polls, not one");
}

static void t_send(void)
{
	static char src[70000];
	int i, op;
	open_ws(sizeof msg, 0);
	sentpos = sentlen;
	check(ws_send(&w, WS_TEXT, "Hello", 5), "send 'Hello'");
	check(memcmp(sent + sentpos, "\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 11) == 0 && sentlen - sentpos == 11, "RFC 5.7: masked 'Hello' exactly");
	sentpos = sentlen;
	mask_calls = 0;
	the_mask[0] = 1, the_mask[1] = 2, the_mask[2] = 3, the_mask[3] = 4;
	for (i = 0; i < (int)sizeof src; i++)
		src[i] = (char)(i * 7);
	check(ws_send(&w, WS_BINARY, src, 70000), "send 70,000 bytes");
	op = next_sent();
	check(op == 2 && got_n == 70000 && memcmp(got, src, 70000) == 0, "...64-bit length form, masked, whole");
	check(sent[sentpos - 70000 - 4 - 10 + 1] == (0x80 | 127), "...length marker 127");
	check(mask_calls == 1, "one mask a frame");
	sentpos = sentlen;
	ws_send(&w, WS_TEXT, src, 126);
	check(next_sent() == 1 && got_n == 126 && sent[sentpos - 126 - 4 - 4 + 1] == (0x80 | 126), "126 bytes: the 16-bit form");
	ws_send(&w, WS_TEXT, src, 125);
	check(next_sent() == 1 && got_n == 125, "125 bytes: the 7-bit form");
	ws_send(&w, WS_TEXT, "", 0);
	check(next_sent() == 1 && got_n == 0, "an empty message");
	check(ws_ping(&w, "xy", 2) && next_sent() == 9 && got_n == 2, "ping");
	check(!ws_ping(&w, src, 126), "a ping over 125 bytes is refused");
	check(!ws_send(&w, 7, "a", 1), "a bad type is refused");
	the_mask[0] = 0x37, the_mask[1] = 0xfa, the_mask[2] = 0x21, the_mask[3] = 0x3d;
}

static void t_big(void)
{
	static char src[5000];
	char small[100];
	int r;
	memset(src, 'x', sizeof src);
	/* without WS_SKIP_BIG: an error, and a close 1009 sent */
	open_ws(1, 0);
	ws_init(&w, small, sizeof small, 0);
	w.state = WS_S_OPEN, w.c = conn;
	sentpos = sentlen;
	srv_frame(1, 1, src, 200);
	r = ws_poll(&w);
	check(r == WS_ERROR && strstr(w.err, "too big") && w.state == WS_S_CLOSED, "too big for the buffer: an error");
	check(next_sent() == 8 && got_n == 2 && got[0] == 0x03 && got[1] == 0xf1, "...with close code 1009 sent");
	/* with it: skipped, counted, and the next message is fine */
	open_ws(1, 0);
	ws_init(&w, small, sizeof small, WS_SKIP_BIG);
	w.state = WS_S_OPEN, w.c = conn;
	srv_frame(1, 1, src, 5000);
	srv_frame(1, 1, "ok", 2);
	r = pump();
	check(r == WS_SKIPPED && w.skipped == 5000 && w.type == WS_TEXT, "WS_SKIP_BIG: 5000 bytes read through, counted");
	r = pump();
	check(r == WS_MESSAGE && w.len == 2 && strcmp(w.buf, "ok") == 0, "...the next message is intact");
	/* exactly cap - 1 fits, cap does not */
	srv_frame(1, 1, src, 99);
	r = pump();
	check(r == WS_MESSAGE && w.len == 99 && w.buf[99] == 0, "cap - 1 bytes fit (the NUL after them)");
	srv_frame(1, 1, src, 100);
	r = pump();
	check(r == WS_SKIPPED && w.skipped == 100, "cap bytes do not");
	/* fragments adding up past the buffer; a ping in the middle is still answered */
	sentpos = sentlen;
	srv_frame(2, 0, src, 60);
	srv_frame(9, 1, "p", 1);
	srv_frame(0, 0, src, 60);
	srv_frame(0, 1, src, 30);
	srv_frame(1, 1, "z", 1);
	r = pump();
	check(r == WS_SKIPPED && w.skipped == 150 && w.type == WS_BINARY, "fragments that add up too big: skipped, total counted");
	check(next_sent() == 10, "...the ping in the middle was answered");
	r = pump();
	check(r == WS_MESSAGE && w.buf[0] == 'z', "...and the next one is whole");
	/* a length of 4 GB - 1 and more */
	open_ws(1, 0);
	ws_init(&w, small, sizeof small, WS_SKIP_BIG);
	w.state = WS_S_OPEN, w.c = conn;
	feed_add("\x82\x7f\x00\x00\x00\x01\x00\x00\x00\x00", 10);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "4 GB"), "a frame of 4 GB: refused");
}

static void t_proto(void)
{
	int r;
	open_ws(sizeof msg, 0);
	feed_add("\x81\x82\x00\x00\x00\x00hi", 8);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "masked"), "a masked server frame: protocol error");
	open_ws(sizeof msg, 0);
	feed_add("\xc1\x01x", 3);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "reserved bits"), "RSV1 set (compression we did not ask for)");
	open_ws(sizeof msg, 0);
	feed_add("\x00\x01x", 3);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "continuation"), "a continuation with nothing before it");
	open_ws(sizeof msg, 0);
	feed_add("\x01\x01x\x01\x01y", 6);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "inside"), "a new message inside a fragmented one");
	open_ws(sizeof msg, 0);
	feed_add("\x09\x00", 2);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "control"), "a fragmented control frame");
	open_ws(sizeof msg, 0);
	srv_frame(9, 1, msg, 126);
	r = pump();
	check(r == WS_ERROR, "a ping of 126 bytes");
	open_ws(sizeof msg, 0);
	feed_add("\x83\x00", 2);
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "opcode"), "a reserved opcode");
	open_ws(sizeof msg, 0);
	feed_eof = 1;
	r = pump();
	check(r == WS_ERROR && strstr(w.err, "without a close"), "the line drops with no close frame");
	open_ws(sizeof msg, 0);
	feed_add("\x81\x05" "He", 4);
	feed_eof = 1;
	r = pump();
	check(r == WS_ERROR, "the line drops inside a frame");
	check(ws_poll(&w) == WS_NONE && !ws_send(&w, WS_TEXT, "a", 1), "after an error: no more polls or sends");
}

static void t_close(void)
{
	int r;
	/* the peer closes: 1000 and a reason; we answer with the code */
	open_ws(sizeof msg, 0);
	sentpos = sentlen;
	feed_add("\x88\x06\x03\xe8" "bye!", 8);
	r = pump();
	check(r == WS_CLOSED && w.close_code == 1000 && strcmp(w.close_reason, "bye!") == 0 && w.state == WS_S_CLOSED, "the peer's close: code and reason");
	check(next_sent() == 8 && got_n == 2 && got[0] == 0x03 && got[1] == 0xe8, "...answered with the same code");
	/* a close of 4004 (Discord's bad token) */
	open_ws(sizeof msg, 0);
	feed_add("\x88\x02\x0f\xa4", 4);
	r = pump();
	check(r == WS_CLOSED && w.close_code == 4004, "a 4004 close comes through");
	/* a close with no code */
	open_ws(sizeof msg, 0);
	sentpos = sentlen;
	feed_add("\x88\x00", 2);
	r = pump();
	check(r == WS_CLOSED && w.close_code == 1005 && next_sent() == 8 && got_n == 0, "no code: 1005, an empty close back");
	open_ws(sizeof msg, 0);
	feed_add("\x88\x01x", 3);
	check(pump() == WS_ERROR, "a close of one byte");
	/* we close first */
	open_ws(sizeof msg, 0);
	sentpos = sentlen;
	check(ws_close(&w, 1000, "done"), "we close");
	check(w.state == WS_S_CLOSING && next_sent() == 8 && got_n == 6 && got[0] == 3 && got[1] == 0xe8 && memcmp(got + 2, "done", 4) == 0, "...a masked close with code and reason");
	check(!ws_send(&w, WS_TEXT, "a", 1), "no sending after our close");
	feed_add("\x81\x01x", 3);
	r = pump();
	check(r == WS_MESSAGE, "a message still in flight arrives");
	sentpos = sentlen;
	feed_add("\x88\x02\x03\xe8", 4);
	r = pump();
	check(r == WS_CLOSED && w.close_code == 1000 && sentlen == sentpos, "the peer's answer ends it, and nothing more is sent");
	/* we close, the peer just hangs up */
	open_ws(sizeof msg, 0);
	ws_close(&w, 1000, 0);
	feed_eof = 1;
	r = pump();
	check(r == WS_CLOSED && w.close_code == 1006, "we closed and it hung up: closed, 1006");
	/* a data frame, then the close, in one read */
	open_ws(sizeof msg, 0);
	feed_add("\x81\x01" "q\x88\x02\x03\xe8", 8);
	check(pump() == WS_MESSAGE && pump() == WS_CLOSED, "a message and the close behind it, in that order");
}

static void t_slow_close_mid_frame(void)
{
	/* the close arriving a byte at a time with polls between */
	int r, i;
	open_ws(sizeof msg, 0);
	chunk = 1;
	feed_add("\x88\x04\x03\xe9xy", 6);
	for (i = 0, r = 0; i < 100 && !r; i++)
		r = ws_poll(&w);
	check(r == WS_CLOSED && w.close_code == 1001 && strcmp(w.close_reason, "xy") == 0, "a close a byte at a time");
}

int main(void)
{
	t_accept();
	t_handshake();
	t_handshake_bad();
	t_rfc_frames();
	t_sizes();
	t_slice();
	t_send();
	t_big();
	t_proto();
	t_close();
	t_slow_close_mid_frame();
	if (conn)
		conn_close(conn);
	printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
	return fails != 0;
}
