/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * ws.h - a WebSocket client (RFC 6455) on common's connections (conn.c,
 * and TLS through it for wss:). EChat's Discord gateway is the first user.
 *
 * - No allocation: the WS struct (about 1.7 KB) and the message buffer are
 *   the caller's. SHA-1 for the accept key is in ws.c, so a plain ws: link
 *   works on an ST with no TLS.OVL; masks come from tlsc_random_fast where
 *   TLS.OVL has it (weak reference), else from a weaker generator.
 * - Nonblocking: ws_poll() takes what the connection has now, at most
 *   w->slice payload bytes a call (4096), and returns; the app calls it
 *   from its step, as the Telegram adapter does its own reads.
 * - 32-bit arithmetic only (no 64-bit mulu/divu on a 68060): a frame longer
 *   than 4 GB - 1 is refused with close code 1009.
 * - Text is not checked for UTF-8; the JSON reader after it is. No
 *   extensions (no permessage-deflate: Discord does not use it).
 *
 *   WS w;  char msg[65536];
 *   ws_init(&w, msg, sizeof msg, WS_SKIP_BIG);
 *   ws_start(&w, c, "gateway.discord.gg", "/?v=10&encoding=json", 0);
 *   for (;;) switch (ws_poll(&w)) {	// c: conn_open(..., SEC_TLS or SEC_PLAIN)
 *   case WS_OPENED:  break;			// the 101 came, the accept key is right
 *   case WS_MESSAGE: use(w.buf, w.len, w.type); break;	// valid until the next ws_poll
 *   case WS_SKIPPED: note(w.skipped); break;		// too big for buf: read and dropped
 *   case WS_CLOSED:  ... w.close_code ...;		// the reply is sent: conn_close(c)
 *   case WS_ERROR:   ... w.err ...;			// conn_close(c)
 *   }
 * Anything sent (ws_send, ws_close) is written whole, waiting as conn_write
 * does (a message is a few hundred bytes in practice).
 */
#ifndef AERA_WS_H
#define AERA_WS_H

#include "conn.h"

/* ws_init flags */
#define WS_SKIP_BIG 1	/* a message that does not fit buf is read through and dropped
			   (WS_SKIPPED, how long it was) instead of failing with 1009 */

/* message types (the opcodes) */
#define WS_TEXT   1
#define WS_BINARY 2

/* ws_poll's answers */
#define WS_ERROR   (-1)	/* w->err; the link is no use: conn_close */
#define WS_NONE    0	/* nothing complete yet (or the slice is used up: call again) */
#define WS_OPENED  1	/* handshake done */
#define WS_MESSAGE 2	/* w->buf, w->len bytes (NUL after them), w->type */
#define WS_SKIPPED 3	/* a message of w->skipped bytes did not fit and was dropped (w->type) */
#define WS_CLOSED  4	/* the peer closed (w->close_code, w->close_reason) and the reply has been sent */

/* w->state */
#define WS_S_IDLE 0
#define WS_S_HANDSHAKE 1
#define WS_S_OPEN 2
#define WS_S_CLOSING 3	/* we sent a close: waiting for the peer's */
#define WS_S_CLOSED 4

typedef struct WS {
	/* for the caller */
	char *buf;		/* the message buffer (ws_init's) */
	long cap;		/* its size; a message may be cap - 1 bytes (the NUL) */
	long len;		/* WS_MESSAGE: its length */
	int type;		/* WS_TEXT or WS_BINARY */
	unsigned long skipped;	/* WS_SKIPPED: the dropped message's length (saturates at 4 GB - 1) */
	int state;		/* WS_S_* */
	int http_status;	/* the handshake's status line (101), 0 before it came */
	unsigned short close_code;	/* WS_CLOSED: the peer's code, 1005 when it gave none */
	char close_reason[124];
	unsigned long slice;	/* payload bytes taken by one ws_poll (4096; 0: no limit) */
	unsigned long timeout_ms;	/* the handshake's whole wait (30000) */
	unsigned long pongs;	/* pongs received (an app's liveness check, if it pings) */
	char err[96];
	/* ws.c's */
	CONN *c;
	int flags;
	unsigned long t0;
	int hslen;
	int hdn, hdneed;
	unsigned char hd[14];
	int fop, ffin, pay, in_msg, skipping;
	unsigned long plen, pgot, mlen, mtotal;
	char acc[32];
	union {
		char hs[1024];		/* the handshake's request and answer */
		unsigned char tx[512];	/* then the frames sent, masked in pieces */
	} u;
	unsigned char ctl[128];	/* a control frame's payload (at most 125) */
} WS;

/* buf, cap: where messages are put (cap >= 2); flags: WS_SKIP_BIG */
void ws_init(WS *w, char *buf, long cap, int flags);
/* send the Upgrade request on c (open, TLS or plain). host: the Host header;
   path: with its query ("/?v=10&encoding=json"); extra: more header lines,
   each ending in CRLF (an Origin, a User-Agent), or 0. 1 sent, 0 with w->err */
int ws_start(WS *w, CONN *c, const char *host, const char *path, const char *extra);
/* one slice of work: see the answers above. The buffer of a WS_MESSAGE is
   the caller's until the next call */
int ws_poll(WS *w);
/* send a message (WS_TEXT or WS_BINARY), masked. 1 sent, 0 on failure (w->err; the state is then closed) */
int ws_send(WS *w, int type, const void *data, long n);
/* a ping (n <= 125); the pong arrives as w->pongs growing */
int ws_ping(WS *w, const void *data, long n);
/* start the close handshake: code (1000 normal; 0 sends no code) and a short reason (or 0).
   Keep calling ws_poll until WS_CLOSED, or conn_close after a moment */
int ws_close(WS *w, int code, const char *reason);

/* the accept key for a Sec-WebSocket-Key (28 chars + NUL into out[29]); exported for the tests */
void ws_accept_key(const char *key, char out[29]);

#endif
