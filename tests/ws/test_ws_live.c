/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_ws_live.c - ws.c against tests/standin/discord_standin.py over real
 * sockets on 127.0.0.1 (plain HTTP, no real network): the Gateway's whole
 * opening (Upgrade, HELLO, IDENTIFY, READY, GUILD_CREATE, heartbeat and its
 * ACK, a ping), a buffer too small for READY (skipped, counted, the stream
 * goes on), a wrong token (close 4004) and our own close.
 * usage: test_ws_live PORT   (run_live.sh starts the stand-in)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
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

long pf_read(int h, void *buf, long n) { (void)h, (void)buf, (void)n; return -1; }
int pf_open(const char *path, int mode) { (void)path, (void)mode; return -1; }
long pf_write(int h, const void *buf, long n) { (void)h, (void)buf; return n; }
void pf_close(int h) { (void)h; }
long pf_size(const char *path) { (void)path; return -1; }
int pf_remove(const char *path) { (void)path; return 0; }
int pf_rename(const char *from, const char *to) { (void)from, (void)to; return 0; }
long pf_seek(int h, long off) { (void)h; return off; }
void pf_now(PFTIME *t) { memset(t, 0, sizeof(*t)); }
unsigned long pf_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}
static void idle(void) { usleep(1000); }
void (*pf_idle)(void) = idle;

int net_open(const char *host, unsigned short port, char *err, int errlen)
{
	struct sockaddr_in a;
	int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	inet_pton(AF_INET, host, &a.sin_addr);
	if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a) < 0) {
		snprintf(err, (size_t)errlen, "connect: %s", strerror(errno));
		return -1;
	}
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	return s;
}
long net_write(int h, const void *buf, long n)
{
	long done = 0;
	while (done < n) {
		ssize_t r = send(h, (const char *)buf + done, (size_t)(n - done), MSG_NOSIGNAL);
		if (r < 0 && (errno == EAGAIN || errno == EINTR)) {
			usleep(500);
			continue;
		}
		if (r <= 0)
			return -1;
		done += r;
	}
	return n;
}
long net_read(int h, void *buf, long max)
{
	ssize_t r = recv(h, buf, (size_t)max, 0);
	if (r > 0)
		return r;
	if (r == 0)
		return -1;
	return errno == EAGAIN || errno == EINTR ? 0 : -1;
}
void net_close(int h) { close(h); }
void net_close_wait(int h, int seconds) { (void)seconds; close(h); }

static unsigned short port;
static char big[262144];

static CONN *dial(void)
{
	char err[100];
	CONN *c = conn_open("WS", "127.0.0.1", port, 0, SEC_PLAIN, err, sizeof err);
	if (c)
		c->timeout_ms = 5000;
	return c;
}

/* poll up to 5 s for an event other than WS_NONE */
static int pump(WS *w)
{
	unsigned long t0 = pf_ms();
	int r;
	while ((r = ws_poll(w)) == WS_NONE)
		if (pf_ms() - t0 > 5000)
			return WS_NONE;
		else
			usleep(500);
	return r;
}

static int connect_ws(WS *w, CONN **cp, char *buf, long cap, int flags, const char *path)
{
	char host[40];
	*cp = dial();
	if (!*cp)
		return 0;
	snprintf(host, sizeof host, "127.0.0.1:%u", port);
	ws_init(w, buf, cap, flags);
	return ws_start(w, *cp, host, path, "User-Agent: EChat-test\r\n") && pump(w) == WS_OPENED;
}

static const char IDENT[] =
	"{\"op\":2,\"d\":{\"token\":\"fake-bot-token\",\"intents\":37377,\"properties\":{\"os\":\"tos\",\"browser\":\"echat\",\"device\":\"echat\"}}}";

int main(int argc, char **argv)
{
	WS w;
	CONN *c;
	int r, n_msgs = 0, got_ready = 0, got_guild = 0, got_ack = 0;
	long biggest = 0;
	if (argc < 2)
		return 2;
	port = (unsigned short)atoi(argv[1]);

	check(connect_ws(&w, &c, big, sizeof big, 0, "/?v=10&encoding=json"), "Upgrade on /?v=10&encoding=json: opened, accept key right");
	r = pump(&w);
	check(r == WS_MESSAGE && w.type == WS_TEXT && strstr(w.buf, "\"op\":10") && strstr(w.buf, "heartbeat_interval"), "HELLO (op 10) with heartbeat_interval");
	check(ws_send(&w, WS_TEXT, IDENT, (long)strlen(IDENT)), "IDENTIFY sent");
	while (n_msgs < 6 && !(got_ready && got_guild) && (r = pump(&w)) == WS_MESSAGE) {
		n_msgs++;
		if (w.len > biggest)
			biggest = w.len;
		if (strstr(w.buf, "\"t\":\"READY\""))
			got_ready = 1;
		if (strstr(w.buf, "\"t\":\"GUILD_CREATE\""))
			got_guild = 1;
	}
	check(got_ready && got_guild, "READY and GUILD_CREATE arrive (sequence numbers and all)");
	printf("     (biggest message %ld bytes)\n", biggest);
	check(ws_send(&w, WS_TEXT, "{\"op\":1,\"d\":3}", 14), "heartbeat sent");
	check(ws_ping(&w, "hb", 2), "ping sent");
	for (n_msgs = 0; n_msgs < 4 && !got_ack; n_msgs++) {
		r = pump(&w);
		if (r == WS_MESSAGE && strstr(w.buf, "\"op\":11"))
			got_ack = 1;
	}
	check(got_ack, "heartbeat ACK (op 11)");
	for (n_msgs = 0; n_msgs < 50 && !w.pongs; n_msgs++)
		ws_poll(&w), usleep(2000);
	check(w.pongs == 1, "the stand-in's pong came back");
	check(ws_close(&w, 1000, "bye"), "our close sent");
	r = pump(&w);
	check(r == WS_CLOSED || r == WS_ERROR, "the stand-in ends the session");
	conn_close(c);

	/* a buffer smaller than READY: skipped and counted, the stream goes on */
	{
		char small[300];
		int skipped = 0, msgs = 0;
		long skipped_bytes = 0;
		check(connect_ws(&w, &c, small, sizeof small, WS_SKIP_BIG, "/?v=10&encoding=json"), "second link, 300-byte buffer, WS_SKIP_BIG");
		r = pump(&w);
		check(r == WS_MESSAGE && strstr(w.buf, "\"op\":10"), "HELLO fits");
		ws_send(&w, WS_TEXT, IDENT, (long)strlen(IDENT));
		while ((msgs + skipped) < 2 && (r = pump(&w)) != WS_NONE && r != WS_ERROR && r != WS_CLOSED) {
			if (r == WS_SKIPPED)
				skipped++, skipped_bytes += (long)w.skipped;
			else if (r == WS_MESSAGE)
				msgs++;
		}
		check(skipped >= 1 && skipped_bytes > 300, "READY/GUILD_CREATE bigger than the buffer: skipped with their sizes");
		ws_send(&w, WS_TEXT, "{\"op\":1,\"d\":null}", (long)strlen("{\"op\":1,\"d\":null}"));
		r = pump(&w);
		check(r == WS_MESSAGE && strstr(w.buf, "\"op\":11"), "...and the heartbeat's ACK is read fine after them");
		conn_close(c);
	}

	/* a wrong token: Discord's 4004 */
	check(connect_ws(&w, &c, big, sizeof big, 0, "/?v=10&encoding=json"), "third link");
	pump(&w);
	{
		const char *bad = "{\"op\":2,\"d\":{\"token\":\"nope\",\"intents\":1}}";
		ws_send(&w, WS_TEXT, bad, (long)strlen(bad));
	}
	r = pump(&w);
	check(r == WS_CLOSED && w.close_code == 4004, "a wrong token: close 4004 read");
	conn_close(c);

	printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
	return fails != 0;
}
