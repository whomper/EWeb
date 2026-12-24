/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dctest - EWeb's disk cache (src/browse/dcache.c) on a clock of its
 * own: how long HTTP lets an answer stay fresh (max-age, Expires and
 * Date, a tenth of the time since Last-Modified, Age, no-cache), what it
 * doesn't let be kept (no-store, Vary: *, a page that sets a cookie, too
 * big), asking again (ETag, Last-Modified) and a 304, Vary,
 * must-revalidate and immutable, an answer forgotten, EWeb's own data
 * (decoded pictures), the pack and the index read at the next start, a
 * reset between a job and quit, the pack a ring of the cache's size (and
 * after a reset, what the ring wrote over not read), and a pack that
 * isn't the index's; and the two slots its index, the cookies and the
 * history are kept in (src/net/slots.c): written over in place, the
 * newer read, a save cut short, a file of before them.
 *
 *   dctest DIR      (a folder it may make cache in)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dcache.h"
#include "plat.h"
#include "slots.h"

static int fails, checks;
static long long clock_s = 1792400000LL;	/* Oct 2026 */

static long long fake_now(void)
{
	return clock_s;
}

static void want(const char *what, int ok)
{
	checks++;
	if (!ok) {
		fails++;
		printf("dctest: %s failed\n", what);
	}
}

/* the answer for key: 1 fresh, 0 stale, -1 none; its bytes must be data */
static int got(const char *key, const char *data, char *validate)
{
	DC_GOT g;
	int r;
	if (!dc_get(key, &g))
		return -1;
	r = data == NULL || ((long) strlen(data) == g.len && memcmp(g.data, data, (size_t) g.len) == 0) ? g.fresh : -2;
	if (validate != NULL)
		strcpy(validate, g.validate);
	free(g.data);
	return r;
}

static void put(const char *key, const char *headers, const char *data)
{
	dc_put(key, key, headers, "text/html", "utf-8", strncmp(key, "https", 5) ? "" : "TLS 1.2, test",
	       data, (long) strlen(data));
}

int main(int argc, char **argv)
{
	char dir[400], path[500], v[256];
	long bytes;
	int i;

	if (argc < 2) {
		fprintf(stderr, "dctest DIR\n");
		return 2;
	}
	snprintf(dir, sizeof dir, "%s/cache", argv[1]);
	dc_now = fake_now;
	dc_dir(dir, 1L << 20);
	dc_clear();

	/* freshness */
	put("http://a/1", "Cache-Control: max-age=60\n", "one");
	want("max-age: fresh", got("http://a/1", "one", NULL) == 1);
	clock_s += 61;
	want("max-age: stale after", got("http://a/1", "one", v) == 0 && v[0] == 0);
	put("http://a/2", "Date: Mon, 19 Oct 2026 10:00:00 GMT\nExpires: Mon, 19 Oct 2026 11:00:00 GMT\n", "two");
	clock_s += 3599;
	want("Expires less Date", got("http://a/2", "two", NULL) == 1);
	clock_s += 2;
	want("Expires: stale after", got("http://a/2", "two", NULL) == 0);
	put("http://a/3", "Date: Mon, 19 Oct 2026 10:00:00 GMT\nLast-Modified: Thu, 09 Oct 2025 10:00:00 GMT\n"
	    "ETag: \"x3\"\n", "three");
	clock_s += 86399;
	want("a tenth since Last-Modified, a day at most", got("http://a/3", "three", v) == 1);
	clock_s += 2;
	want("then asked with its ETag", got("http://a/3", "three", v) == 0 &&
	     strcmp(v, "If-None-Match: \"x3\"\r\n") == 0);
	put("http://a/4", "Cache-Control: max-age=100\nAge: 90\n", "four");
	clock_s += 11;
	want("less its Age", got("http://a/4", "four", NULL) == 0);
	put("http://a/5", "Cache-Control: no-cache, max-age=500\nLast-Modified: Thu, 09 Oct 2025 10:00:00 GMT\n", "five");
	want("no-cache: asked each time, by date", got("http://a/5", "five", v) == 0 &&
	     strcmp(v, "If-Modified-Since: Thu, 09 Oct 2025 10:00:00 GMT\r\n") == 0);
	dc_fresh("http://a/5", "Cache-Control: max-age=30\n");
	want("a 304 makes it fresh", got("http://a/5", "five", NULL) == 1);

	/* not kept */
	put("http://b/1", "Cache-Control: no-store, max-age=60\n", "x");
	put("http://b/2", "Cache-Control: max-age=60\nVary: *\n", "x");
	put("http://b/3", "Cache-Control: max-age=60\nSet-Cookie: id=1\n", "x");
	put("http://b/4", "Content-Type: text/html\n", "x");
	/* (a cookie longer than the old 8-byte look at the header) */
	put("http://b/8", "Cache-Control: max-age=60\nSet-Cookie: session=0123456789abcdef; Path=/\n", "x");
	want("no-store, Vary *, a page that sets a cookie, nothing to go by: not kept",
	     got("http://b/1", NULL, NULL) == -1 && got("http://b/2", NULL, NULL) == -1 &&
	     got("http://b/3", NULL, NULL) == -1 && got("http://b/4", NULL, NULL) == -1 &&
	     got("http://b/8", NULL, NULL) == -1);
	put("http://b/7", "Cache-Control: max-age=60\nRefresh: 5; url=https://example.com/a/longer/address\n", "x");
	want("a page with a Refresh header (from the cache it wouldn't go on): not kept",
	     got("http://b/7", NULL, NULL) == -1);
	dc_put("http://b/6", "http://b/6", "Cache-Control: max-age=60\nSet-Cookie: id=1\n", "image/png", "", "",
	       "png", 3);
	want("a picture that sets a cookie: kept", got("http://b/6", "png", NULL) == 1);
	{
		char *big = malloc((1L << 18) + 2);
		memset(big, 'b', (1L << 18) + 1);
		big[(1L << 18) + 1] = 0;
		put("http://b/5", "Cache-Control: max-age=60\n", big);
		want("a quarter of the cache: not kept", got("http://b/5", NULL, NULL) == -1);
		big[1L << 18] = 0;
		put("http://b/5", "Cache-Control: max-age=60\n", big);
		want("just under a quarter: kept", got("http://b/5", big, NULL) == 1);
		free(big);
		dc_drop("http://b/5");
	}
	put("http://a/1", "Cache-Control: no-store\n", "x");
	want("no-store forgets what was kept", got("http://a/1", NULL, NULL) == -1);

	/* the next start: the pack and the index */
	dc_job_end();
	put("http://c/1", "Cache-Control: max-age=1000\n", "kept in memory, then the pack at quit");
	put("https://c/2", "Cache-Control: max-age=1000\n", "secure");
	dc_close();
	dc_dir(dir, 1L << 20);
	want("the next start", got("http://a/3", "three", NULL) == 0 && got("http://a/5", "five", NULL) == 1 &&
	     got("http://c/1", "kept in memory, then the pack at quit", NULL) == 1 && dc_count(&bytes) == 7);
	{
		DC_GOT g;
		want("how it came, kept", dc_get("https://c/2", &g) && strcmp(g.security, "TLS 1.2, test") == 0 &&
		     strcmp(g.mime, "text/html") == 0 && strcmp(g.charset, "utf-8") == 0);
		free(g.data);
	}

	/* a reset after a job: what it brought is lost, the rest is read */
	put("http://d/1", "Cache-Control: max-age=1000\n", "lost");
	dc_job_end();
	dc_dir(dir, 1L << 20);		/* no dc_close: the index from before */
	want("a reset: the job's answers lost", got("http://d/1", NULL, NULL) == -1);
	want("a reset: the others read", got("http://c/1", "kept in memory, then the pack at quit", NULL) == 1);
	put("http://d/2", "Cache-Control: max-age=1000\n", "after the reset");
	dc_job_end();
	want("added after the pack's lost end", got("http://d/2", "after the reset", NULL) == 1 &&
	     got("http://a/3", "three", NULL) == 0);
	dc_close();

	/* a ring of the cache's size: never bigger, the oldest written over */
	dc_dir(dir, 64L << 10);
	dc_clear();
	{
		char data[4097];
		memset(data, 'z', 4096);
		data[4096] = 0;
		for (i = 0; i < 30; i++) {
			char key[64];
			snprintf(key, sizeof key, "http://e/%d", i);
			data[0] = (char) ('A' + i);
			clock_s++;
			put(key, "Cache-Control: max-age=100000\n", data);
			if (i % 3 == 2)
				dc_close();	/* a run: what it brought into the pack in one write */
		}
		dc_close();
		dc_dir(dir, 64L << 10);
		dc_count(&bytes);
		data[0] = (char) ('A' + 29);
		want("the ring: the newest kept", got("http://e/29", data, NULL) == 1);
		want("the ring: the oldest written over", got("http://e/0", NULL, NULL) == -1);
		want("the ring: most of its size in use", bytes <= 64L << 10 && bytes >= 36L << 10);
		{
			/* four pieces of a quarter (and a head and a tag) each, no more */
			long all = 0, most = 0, n;
			for (i = 0; i < 6; i++) {
				snprintf(path, sizeof path, "%s/eweb%02x.pak", dir, i);
				n = pf_size(path);
				if (n > 0) {
					all += n;
					most = n > most ? n : most;
				}
			}
			snprintf(path, sizeof path, "%s/EWEB04.PAK", dir);
			want("the ring: four pieces, none bigger than a quarter", pf_size(path) < 0 &&
			     most <= (16L << 10) + 24 && all <= (64L << 10) + 96);
		}
		dc_close();
		/* a reset after the ring went round: the index from before names
		   answers written over since, and none of them is read */
		dc_dir(dir, 64L << 10);
		for (i = 30; i < 38; i++) {
			char key[64];
			snprintf(key, sizeof key, "http://e/%d", i);
			data[0] = (char) ('a' + i - 30);
			clock_s++;
			put(key, "Cache-Control: max-age=100000\n", data);
			dc_job_end();	/* (each a sixteenth of the cache: in the pack at once) */
		}
		dc_dir(dir, 64L << 10);	/* no dc_close */
		{
			int bad = 0, kept = 0;
			for (i = 0; i < 30; i++) {
				char key[64];
				int r;
				snprintf(key, sizeof key, "http://e/%d", i);
				data[0] = (char) ('A' + i);
				r = got(key, data, NULL);
				bad += r == -2;
				kept += r == 1;
			}
			want("a reset after the ring went round: nothing written over is read", bad == 0);
			want("a reset: what wasn't written over still read", kept > 0);
		}
		dc_close();
	}

	/* pieces that aren't the index's: forgotten */
	{
		int h, opened = 0;
		for (i = 0; i < 4; i++) {
			snprintf(path, sizeof path, "%s/eweb%02x.pak", dir, i);
			h = pf_open(path, PF_UPDATE);
			if (h >= 0) {
				pf_write(h, "EWDCffffffff", 12);
				pf_close(h);
				opened++;
			}
		}
		want("the pieces opened", opened == 4);
		dc_dir(dir, 64L << 10);
		{
			int any = 0;
			for (i = 0; i < 38; i++) {
				char key[64];
				snprintf(key, sizeof key, "http://e/%d", i);
				any += got(key, NULL, NULL) != -1;
			}
			want("another pack: nothing read", any == 0 && dc_count(NULL) == 0);
		}
		dc_close();
	}
	/* the one pack of before pieces (EWEB.PAK, an index "EWDC 3"):
	   removed, not read (Erez: no migration, 29 Oct 2026) */
	{
		char idx[500];
		int h;
		dc_dir(dir, 1L << 20);
		dc_clear();
		snprintf(idx, sizeof idx, "%s%ceweb.idx", dir, PF_SEP);
		{
			static const char old[] = "EWDC 3 0000abcd 100 16\n16 4 0 0 0 0\ttext/html\t\t\t\t\thttp://old/\t\n";
			slot_save(idx, old, (long) strlen(old));
		}
		snprintf(path, sizeof path, "%s%ceweb.pak", dir, PF_SEP);
		h = pf_open(path, PF_WRITE);
		pf_write(h, "EWDC0000abcd\r\n\r\nTAG.page", 24);
		pf_close(h);
		dc_dir(dir, 1L << 20);
		want("the pack of before: nothing read from it", dc_count(NULL) == 0 && got("http://old/", NULL, NULL) == -1);
		want("the pack of before: removed", pf_size(path) < 0);
		put("http://new/1", "Cache-Control: max-age=60\n", "new");
		dc_close();
		dc_dir(dir, 1L << 20);
		want("the pieces after it", got("http://new/1", "new", NULL) == 1);
		dc_close();
	}

	/* what the server says about keeping it current (RFC 9111, RFC 8246) */
	dc_dir(dir, 1L << 20);
	{
		DC_GOT g;
		put("http://v/1", "Cache-Control: max-age=60\nVary: Accept-Encoding, User-Agent\n", "v1");
		want("Vary: what EWeb sends the same: kept", got("http://v/1", "v1", NULL) == 1);
		put("http://v/2", "Cache-Control: max-age=60\nVary: Cookie\n", "v2");
		want("Vary: Cookie: not kept", got("http://v/2", NULL, NULL) == -1);
		put("http://v/3", "Cache-Control: max-age=60\nVary: accept-language,referer\n", "v3");
		want("Vary: Referer among others: not kept", got("http://v/3", NULL, NULL) == -1);
		/* what EWeb never sends is the same in every request (iamexpat.de's
		   pictures, 29 Oct 2026) */
		put("http://v/5", "Cache-Control: max-age=60\nVary: Origin, Cache-Control\n", "v5");
		want("Vary: Origin, Cache-Control (never sent): kept", got("http://v/5", "v5", NULL) == 1);
		put("http://v/6", "Cache-Control: max-age=60\nVary: Origin, Access-Control-Request-Method, "
		    "Access-Control-Request-Headers\n", "v6");
		want("Vary: a CDN's CORS three: kept", got("http://v/6", "v6", NULL) == 1);
		put("http://v/4", "Cache-Control: max-age=60, must-revalidate\nETag: \"m\"\n", "v4");
		put("http://v/5", "Cache-Control: no-cache\nETag: \"n\"\n", "v5");
		put("http://v/6", "Cache-Control: max-age=60\nETag: \"s\"\n", "v6");
		put("http://v/7", "Cache-Control: max-age=31536000, immutable\n", "v7");
		want("must-revalidate: not shown stale", dc_get("http://v/4", &g) && !g.stale_ok && !g.immutable);
		free(g.data);
		want("no-cache: not shown stale", dc_get("http://v/5", &g) && !g.stale_ok);
		free(g.data);
		want("plain: may be shown stale when cut off", dc_get("http://v/6", &g) && g.stale_ok && !g.immutable);
		free(g.data);
		want("immutable", dc_get("http://v/7", &g) && g.immutable && g.fresh);
		free(g.data);
		/* asked about a moment ago: recent for a minute, then not */
		put("http://v/8", "Cache-Control: max-age=0\nETag: \"r\"\n", "v8");
		want("max-age=0: not fresh, but recent", dc_get("http://v/8", &g) && !g.fresh && g.recent && g.stale_ok);
		free(g.data);
		clock_s += DC_RECENT_S - 1;
		want("recent for a minute", dc_get("http://v/8", &g) && !g.fresh && g.recent);
		free(g.data);
		clock_s += 1;
		want("not recent after it", dc_get("http://v/8", &g) && !g.fresh && !g.recent);
		free(g.data);
		dc_fresh("http://v/8", "Cache-Control: max-age=0\nETag: \"r\"\n");
		want("a 304 makes it recent again", dc_get("http://v/8", &g) && g.recent);
		free(g.data);
		put("http://v/9", "Cache-Control: no-cache\nETag: \"n\"\n", "v9");
		want("no-cache: recent, but not shown stale (never used as recent)", dc_get("http://v/9", &g) && g.recent && !g.stale_ok);
		free(g.data);
		dc_drop("http://v/6");
		want("dropped (a POST there)", got("http://v/6", NULL, NULL) == -1);
		dc_put_own("pix:abc", "http://v/pic.jpg", "PIXELS", 6);
		want("own data kept", got("pix:abc", "PIXELS", NULL) == 1);
		clock_s += 40000000;	/* over a year */
		want("own data: never stale by itself", got("pix:abc", "PIXELS", NULL) >= 0);
		dc_job_end();
		dc_close();
		/* the flags kept across a run */
		dc_dir(dir, 1L << 20);
		want("must-revalidate kept in the index", dc_get("http://v/4", &g) && !g.stale_ok);
		free(g.data);
		want("immutable kept in the index", dc_get("http://v/7", &g) && g.immutable);
		free(g.data);
		dc_clear();
		dc_close();
	}

	{
		/* a picture's file put in place by its record (dc_stub, img.c:
		   Erez, 3 Nov 2026), in memory and once on the disk: its
		   validator and freshness kept, its bytes the record's, across
		   a run; EWeb's own data and an address not kept left alone */
		char v[300];
		static const char big[] = "JPEG-FILE-JPEG-FILE-JPEG-FILE-JPEG-FILE";
		dc_dir(dir, 1L << 20);
		put("http://r/a.jpg", "Cache-Control: max-age=600\nETag: \"a1\"\n", big);
		want("record: put in place in memory", dc_stub("http://r/a.jpg", "REC", 3) == 1);
		want("record: its bytes", got("http://r/a.jpg", "REC", v) == 1 && strstr(v, "\"a1\"") != NULL);
		put("http://r/b.jpg", "Cache-Control: max-age=600\nLast-Modified: Mon, 02 Nov 2026 10:00:00 GMT\n", big);
		dc_job_end();
		dc_close();	/* b on the disk as it came */
		dc_dir(dir, 1L << 20);
		want("record: the file there first", got("http://r/b.jpg", big, NULL) == 1);
		want("record: put in place of one on the disk", dc_stub("http://r/b.jpg", "RECB", 4) == 1);
		want("record: no bigger than what it replaces", dc_stub("http://r/b.jpg", big, (long) strlen(big)) == 0);
		want("record: none for an address not kept", dc_stub("http://r/none.jpg", "R", 1) == 0);
		dc_put_own("pix:r", "http://r/a.jpg", "PIXELS-PIXELS", 13);
		want("record: not over EWeb's own data", dc_stub("pix:r", "R", 1) == 0);
		dc_job_end();
		dc_close();
		dc_dir(dir, 1L << 20);
		want("record: kept across a run", got("http://r/a.jpg", "REC", NULL) == 1);
		want("record: on the disk's in place of the file", got("http://r/b.jpg", "RECB", v) == 1 &&
		     strstr(v, "If-Modified-Since: Mon, 02 Nov 2026") != NULL);
		want("record: the own data beside it", got("pix:r", "PIXELS-PIXELS", NULL) == 1);
		clock_s += 3600;
		want("record: stale as the file was, its validator to ask with", got("http://r/a.jpg", "REC", v) == 0 &&
		     strstr(v, "If-None-Match: \"a1\"") != NULL);
		dc_clear();
		dc_close();
	}

	{
		/* the slots (slots.c) */
		char p[500], twin[520], *d;
		long n;
		int h;
		snprintf(p, sizeof p, "%s%cSLOTS.TXT", dir, PF_SEP);
		slot_twin(p, twin, sizeof twin);
		slot_remove(p);
		h = pf_open(p, PF_WRITE);	/* a file of before slots: no head */
		pf_write(h, "old file\n", 9);
		pf_close(h);
		d = slot_load(p, &n);
		want("slots: a file of before them read as it is", d != NULL && n == 9 && !strcmp(d, "old file\n"));
		free(d);
		want("slots: the first save", slot_save(p, "first, the longest of them\n", 27) == 0);
		want("slots: the first save in the twin", pf_size(twin) == 24 + 27 && pf_size(p) == 9);
		d = slot_load(p, &n);
		want("slots: the newer read", d != NULL && n == 27 && !strncmp(d, "first", 5));
		free(d);
		want("slots: a second save", slot_save(p, "second\n", 7) == 0);
		want("slots: written over the older", pf_size(p) == 24 + 7 && pf_size(twin) == 24 + 27);
		want("slots: a third save", slot_save(p, "third\n", 6) == 0);
		want("slots: in place, not made again", pf_size(twin) == 24 + 27);
		d = slot_load(p, &n);
		want("slots: the newest read, what lies past it left", d != NULL && n == 6 && !strcmp(d, "third\n"));
		free(d);
		/* a save cut short: the twin's head as a save leaves it before
		   its end */
		h = pf_open(twin, PF_UPDATE);
		pf_write(h, "EWS0  ", 6);
		pf_close(h);
		d = slot_load(p, &n);
		want("slots: a save cut short, the older read", d != NULL && n == 7 && !strcmp(d, "second\n"));
		free(d);
		/* a head that says more than the file has */
		h = pf_open(p, PF_UPDATE);
		pf_write(h, "EWS1 00000009 0000ffff\r\n", 24);
		pf_close(h);
		d = slot_load(p, &n);
		want("slots: neither whole, nothing", d == NULL);
		/* read again in a new run: the save goes over the right one */
		want("slots: saved again", slot_save(p, "fourth\n", 7) == 0);
		d = slot_load(p, &n);
		want("slots: the fourth read", d != NULL && n == 7 && !strcmp(d, "fourth\n"));
		free(d);
		slot_remove(p);
		want("slots: both gone", pf_size(p) < 0 && pf_size(twin) < 0);
	}

	/* a page's many pictures: held in memory as they come (dc_hold), none
	   written, then written a step at a time when idle (dc_write_step),
	   each read back from the pack; and a few, under the mark, wait for
	   quit */
	{
		char key[64], *pic = malloc(100001);
		long w0, n, k, steps = 0;
		int ok = 1;
		dc_dir(dir, 4L << 20);
		dc_clear();
		dc_hold(8L << 20);
		memset(pic, 'p', 100000);
		pic[100000] = 0;
		for (k = 0; k < 20; k++) {
			snprintf(key, sizeof key, "http://p/%ld.jpg", k);
			pic[0] = (char) ('a' + k);
			put(key, "Cache-Control: max-age=1000\n", pic);
		}
		dc_unsaved(&w0, &n);
		snprintf(path, sizeof path, "%s%ceweb00.pak", dir, PF_SEP);
		want("held: 2 MB of pictures, nothing written while they come", w0 >= 2000000L &&
		     pf_size(path) < 0 && dc_write_due());
		while (dc_write_due() && steps < 100) {
			dc_write_step();
			steps++;
		}
		dc_unsaved(&w0, &n);
		want("then written at idle, a step at a time", w0 == 0 && steps >= 20 && steps < 40);
		for (k = 0; k < 20; k++) {
			snprintf(key, sizeof key, "http://p/%ld.jpg", k);
			pic[0] = (char) ('a' + k);
			ok &= got(key, pic, NULL) == 1;
		}
		want("each read back from the pack", ok);
		put("http://p/small", "Cache-Control: max-age=1000\n", "small");
		want("a little, under the mark: kept in memory, not due", !dc_write_due());
		dc_close();
		dc_dir(dir, 4L << 20);
		want("and at quit into the pack: there at the next start",
		     got("http://p/small", "small", NULL) == 1 && got("http://p/3.jpg", NULL, NULL) == 1);
		dc_hold(1L << 20);
		free(pic);
	}

	/* a big page's answer (3 MB, iamexpat.de's HTML) written at idle a
	   step at a time, never more than a step's 64 KB in one (it was one
	   write of seconds on Erez's SD card, GEM held all the while, 2 Nov
	   2026), read back whole; and one left half written at quit, written
	   whole by dc_close */
	{
		long big = 3L << 20, w0, n, steps = 0, was = 0, most = 0, sz;
		char *page = malloc((size_t) big + 1);
		int i;
		for (i = 0; i < big; i++)
			page[i] = (char) ('a' + i % 23);
		page[big] = 0;
		dc_dir(dir, 16L << 20);
		dc_clear();
		dc_hold(8L << 20);
		put("http://big/page", "Cache-Control: max-age=1000\n", page);
		snprintf(path, sizeof path, "%s%ceweb00.pak", dir, PF_SEP);
		while (dc_write_due() && steps < 200) {
			dc_write_step();
			steps++;
			sz = pf_size(path);
			if (sz - was > most)
				most = sz - was;
			was = sz;
		}
		dc_unsaved(&w0, &n);
		want("a 3 MB answer written at idle in steps of 64 KB at most", w0 == 0 && steps >= 48 &&
		     most <= (64L << 10) + 64);
		want("and read back whole", got("http://big/page", page, NULL) == 1);
		page[7] = 'Z';
		put("http://big/half", "Cache-Control: max-age=1000\n", page);
		for (i = 0; i < 10 && dc_write_due(); i++)
			dc_write_step();
		dc_unsaved(&w0, &n);
		want("half of another written at idle", w0 > 0);
		dc_close();
		dc_dir(dir, 16L << 20);
		want("the rest of it at quit: whole at the next start", got("http://big/half", page, NULL) == 1 &&
		     got("http://big/page", NULL, NULL) == 1);
		dc_hold(1L << 20);
		free(page);
	}

	dc_dir(dir, 1L << 20);
	dc_clear();
	printf("disk cache: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
