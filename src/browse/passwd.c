/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * passwd.c - saved passwords (passwd.h; DESIGN.md, Saved passwords).
 */
#include <stdlib.h>
#include <string.h>

#include "cookie.h"
#include "passwd.h"
#include "plat.h"
#include "tlscrypto.h"

#ifndef EW_ST	/* (not in the ST edition) */

#define HEAD "EWEB PASSWORDS 1"
#define SALT 16

typedef struct {
	char *origin;
	unsigned char nonce[12], tag[16];
	unsigned char *data;		/* sealed: user NUL password */
	int n;
} LOGIN;

static char path[256];
static LOGIN *list;
static int nlist, caplist;
static char **nev;
static int nnev, capnev;
static int have_k;			/* the K line */
static unsigned char salt[SALT], knonce[12], ktag[16];
static unsigned long kiter;
static unsigned char key[32];
static int unlocked;
static TLSC_PBKDF2 *job;
static int job_create;
static unsigned long job_left;		/* the iterations left at the last step */
static int batch;			/* pw_import_csv: one save at its end */

unsigned long pw_iterations = 1000000;

static void wipe(void *p, long n)
{
	volatile unsigned char *b = p;
	while (n-- > 0)
		*b++ = 0;
}

static int hexv(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* n bytes from hex s of exactly 2n digits: 1 */
static int unhex(const char *s, long sl, unsigned char *out, long n)
{
	long i;
	if (sl != 2 * n)
		return 0;
	for (i = 0; i < n; i++) {
		int a = hexv(s[2 * i]), b = hexv(s[2 * i + 1]);
		if (a < 0 || b < 0)
			return 0;
		out[i] = (unsigned char)(a << 4 | b);
	}
	return 1;
}

static char *put_hex(char *o, const unsigned char *b, long n)
{
	static const char d[] = "0123456789abcdef";
	long i;
	for (i = 0; i < n; i++) {
		*o++ = d[b[i] >> 4];
		*o++ = d[b[i] & 15];
	}
	return o;
}

static char *dup_n(const char *s, long n)
{
	char *p = malloc((size_t)n + 1);
	if (p) {
		memcpy(p, s, (size_t)n);
		p[n] = 0;
	}
	return p;
}

void pw_free(void)
{
	int i;
	for (i = 0; i < nlist; i++) {
		free(list[i].origin);
		free(list[i].data);
	}
	for (i = 0; i < nnev; i++)
		free(nev[i]);
	free(list);
	free(nev);
	list = NULL;
	nev = NULL;
	nlist = caplist = nnev = capnev = 0;
	have_k = 0;
	pw_lock();
}

void pw_lock(void)
{
	wipe(key, sizeof key);
	unlocked = 0;
	if (job) {
		wipe(job, sizeof *job);
		free(job);
		job = NULL;
	}
}

int pw_has_master(void)
{
	return have_k;
}

int pw_unlocked(void)
{
	return unlocked;
}

static int grow_list(void)
{
	if (nlist == caplist) {
		int c = caplist ? caplist * 2 : 16;
		LOGIN *l = realloc(list, (size_t)c * sizeof *l);
		if (l == NULL)
			return 0;
		list = l;
		caplist = c;
	}
	return 1;
}

static int add_never(const char *o, long n)
{
	char *s;
	if (nnev == capnev) {
		int c = capnev ? capnev * 2 : 8;
		char **l = realloc(nev, (size_t)c * sizeof *l);
		if (l == NULL)
			return 0;
		nev = l;
		capnev = c;
	}
	if ((s = dup_n(o, n)) == NULL)
		return 0;
	nev[nnev++] = s;
	return 1;
}

/* the words of a line: up to max, each start and length */
static int words(const char *s, const char *e, const char **w, long *wl, int max)
{
	int k = 0;
	while (s < e && k < max) {
		const char *a;
		while (s < e && (*s == ' ' || *s == '\t'))
			s++;
		if (s == e)
			break;
		a = s;
		while (s < e && *s != ' ' && *s != '\t')
			s++;
		w[k] = a;
		wl[k++] = s - a;
	}
	return k;
}

static void parse(const char *d, long len)
{
	const char *p = d, *end = d + len;
	int first = 1;
	while (p < end) {
		const char *e = memchr(p, '\n', (size_t)(end - p)), *w[6];
		long wl[6];
		int k;
		if (e == NULL)
			e = end;
		if (e > p && e[-1] == '\r')
			k = words(p, e - 1, w, wl, 6);
		else
			k = words(p, e, w, wl, 6);
		if (first) {
			first = 0;
			if (e - p < (long)strlen(HEAD) || memcmp(p, HEAD, strlen(HEAD)) != 0)
				return;
		} else if (k == 5 && wl[0] == 1 && w[0][0] == 'K') {
			char num[16];
			if (wl[2] < (long)sizeof num && unhex(w[1], wl[1], salt, SALT)
			    && unhex(w[3], wl[3], knonce, 12) && unhex(w[4], wl[4], ktag, 16)) {
				memcpy(num, w[2], (size_t)wl[2]);
				num[wl[2]] = 0;
				kiter = strtoul(num, NULL, 10);
				have_k = kiter > 0;
			}
		} else if (k == 5 && wl[0] == 1 && w[0][0] == 'L' && wl[3] % 2 == 0 && wl[3] > 0) {
			LOGIN l;
			l.n = (int)(wl[3] / 2);
			l.data = malloc((size_t)l.n);
			l.origin = dup_n(w[1], wl[1]);
			if (l.data && l.origin && unhex(w[2], wl[2], l.nonce, 12) && unhex(w[3], wl[3], l.data, l.n)
			    && unhex(w[4], wl[4], l.tag, 16) && grow_list())
				list[nlist++] = l;
			else {
				free(l.data);
				free(l.origin);
			}
		} else if (k == 2 && wl[0] == 1 && w[0][0] == 'N')
			add_never(w[1], wl[1]);
		p = e + 1;
	}
}

void pw_file(const char *p)
{
	long len;
	char *d;
	pw_free();
	strncpy(path, p, sizeof path - 1);
	path[sizeof path - 1] = 0;
	d = pf_load(path, &len);
	if (d) {
		parse(d, len);
		free(d);
	}
}

static int save(void)
{
	long n = (long)strlen(HEAD) + 2 + 4 + 2 * SALT + 12 + 2 * 12 + 2 * 16 + 4;
	char *d, *o;
	int i, ok;
	if (batch)
		return 1;
	for (i = 0; i < nlist; i++)
		n += (long)strlen(list[i].origin) + 2 * (12 + 16 + list[i].n) + 6;
	for (i = 0; i < nnev; i++)
		n += (long)strlen(nev[i]) + 4;
	if ((d = malloc((size_t)n)) == NULL)
		return 0;
	o = d;
	memcpy(o, HEAD "\n", strlen(HEAD) + 1);
	o += strlen(HEAD) + 1;
	if (have_k) {
		char num[12];
		unsigned long v = kiter;
		int k = 0, j;
		do {
			num[k++] = (char)('0' + v % 10);
			v /= 10;
		} while (v && k < 11);
		*o++ = 'K';
		*o++ = ' ';
		o = put_hex(o, salt, SALT);
		*o++ = ' ';
		for (j = k - 1; j >= 0; j--)
			*o++ = num[j];
		*o++ = ' ';
		o = put_hex(o, knonce, 12);
		*o++ = ' ';
		o = put_hex(o, ktag, 16);
		*o++ = '\n';
	}
	for (i = 0; i < nlist; i++) {
		long l = (long)strlen(list[i].origin);
		*o++ = 'L';
		*o++ = ' ';
		memcpy(o, list[i].origin, (size_t)l);
		o += l;
		*o++ = ' ';
		o = put_hex(o, list[i].nonce, 12);
		*o++ = ' ';
		o = put_hex(o, list[i].data, list[i].n);
		*o++ = ' ';
		o = put_hex(o, list[i].tag, 16);
		*o++ = '\n';
	}
	for (i = 0; i < nnev; i++) {
		long l = (long)strlen(nev[i]);
		*o++ = 'N';
		*o++ = ' ';
		memcpy(o, nev[i], (size_t)l);
		o += l;
		*o++ = '\n';
	}
	ok = path[0] == 0 || pf_save(path, d, o - d) == 0;
	free(d);
	return ok;
}

static const char check_aad[] = HEAD;

int pw_unlock_begin(const char *master, int create)
{
	pw_lock();
	if (!tlsc_have())
		return -1;
	if (!create && !have_k)
		return -1;
	if ((job = malloc(sizeof *job)) == NULL)
		return -1;
	job_create = create;
	if (create) {
		pf_entropy(salt, SALT);
		kiter = pw_iterations;
	}
	tlsc_pbkdf2_begin(job, master, strlen(master), salt, SALT, kiter);
	job_left = kiter ? kiter - 1 : 0;
	return 0;
}

unsigned long pw_unlock_step(unsigned long n)
{
	return job ? (job_left = tlsc_pbkdf2_step(job, n)) : 0;
}

int pw_unlock_end(void)
{
	unsigned char out[64], none[1];
	int r = 1;
	if (job == NULL)
		return -1;
	if (!job_create && job_left) {
		pw_lock();	/* (stopped before its end) */
		return -1;
	}
	if (job_create)
		kiter -= job_left;	/* (a new one: as many as were done) */
	tlsc_pbkdf2_end(job, out);
	wipe(job, sizeof *job);
	free(job);
	job = NULL;
	memcpy(key, out, 32);
	wipe(out, sizeof out);
	if (job_create) {
		/* a new master password: logins sealed under another key can't
		   be opened again, so they go */
		int i;
		for (i = 0; i < nlist; i++) {
			free(list[i].origin);
			free(list[i].data);
		}
		nlist = 0;
		pf_entropy(knonce, 12);
		if (tlsc_aead(key, knonce, check_aad, strlen(check_aad), none, 0, ktag, 1) != 0)
			r = -1;
		else {
			have_k = 1;
			if (!save())
				r = -1;
		}
	} else if (tlsc_aead(key, knonce, check_aad, strlen(check_aad), none, 0, ktag, 0) != 0)
		r = 0;
	if (r == 1)
		unlocked = 1;
	else
		wipe(key, sizeof key);
	return r;
}

int pw_origin(const char *url, char *out, int size)
{
	const char *s = strstr(url, "://"), *h, *e, *at;
	long n;
	int i;
	if (s == NULL || s == url)
		return 0;
	for (h = url; h < s; h++)
		if (!((*h >= 'a' && *h <= 'z') || (*h >= 'A' && *h <= 'Z') || (*h >= '0' && *h <= '9') || *h == '+'
		      || *h == '-' || *h == '.'))
			return 0;
	h = s + 3;
	e = h + strcspn(h, "/?#");
	at = h;
	for (s = h; s < e; s++)
		if (*s == '@')
			at = s + 1;
	if (e == at)
		return 0;
	n = (strstr(url, "://") - url) + 3 + (e - at);
	if (n >= size)
		return 0;
	i = (int)(strstr(url, "://") - url) + 3;
	memcpy(out, url, (size_t)i);
	memcpy(out + i, at, (size_t)(e - at));
	out[n] = 0;
	for (i = 0; i < n; i++) {
		if (out[i] >= 'A' && out[i] <= 'Z')
			out[i] = (char)(out[i] + 32);
		if (out[i] == ' ' || out[i] == '\t' || out[i] == '\r' || out[i] == '\n')
			return 0;
	}
	return 1;
}

int pw_count(void)
{
	return nlist;
}

const char *pw_site(int i)
{
	return i >= 0 && i < nlist ? list[i].origin : NULL;
}

int pw_get(int i, char *user, int usize, char *pass, int psize)
{
	unsigned char *b;
	const char *p;
	int ok = 0;
	if (!unlocked || i < 0 || i >= nlist)
		return 0;
	if ((b = malloc((size_t)list[i].n + 1)) == NULL)
		return 0;
	memcpy(b, list[i].data, (size_t)list[i].n);
	b[list[i].n] = 0;
	if (tlsc_aead(key, list[i].nonce, list[i].origin, strlen(list[i].origin), b, (size_t)list[i].n,
		      list[i].tag, 0) == 0 && (p = memchr(b, 0, (size_t)list[i].n)) != NULL) {
		p++;
		if (user && usize > 0) {
			strncpy(user, (char *)b, (size_t)usize - 1);
			user[usize - 1] = 0;
		}
		if (pass && psize > 0) {
			strncpy(pass, p, (size_t)psize - 1);
			pass[psize - 1] = 0;
		}
		ok = 1;
	}
	wipe(b, list[i].n + 1);
	free(b);
	return ok;
}

/* an origin's host, without its port (an address in brackets whole) */
static int host_of(const char *origin, char *h, int size)
{
	const char *s = strstr(origin, "://"), *e;
	if (s == NULL)
		return 0;
	s += 3;
	e = *s == '[' ? strchr(s, ']') : NULL;
	e = e != NULL ? e + 1 : s + strcspn(s, ":");
	if (e - s >= size)
		return 0;
	memcpy(h, s, (size_t)(e - s));
	h[e - s] = 0;
	return 1;
}

/* a host's site, as cookie.c's site_of: its last two labels, three
   under one of ck_suffixes (its own copy, so that cookie.c's code stays
   where the speed rig had it), an address whole */
static const char *site_of(const char *h)
{
	const char *last1 = NULL, *last2 = NULL, *q, *two;
	int i;
	for (q = h; (*q >= '0' && *q <= '9') || *q == '.'; q++)
		;
	if (!*q || strchr(h, ':') != NULL)
		return h;	/* (an address) */
	for (q = h; *q; q++)
		if (*q == '.') {
			last2 = last1;
			last1 = q;
		}
	if (last1 == NULL)
		return h;
	two = last2 ? last2 + 1 : h;
	for (i = 0; ck_suffixes[i] != NULL; i++)
		if (strcmp(two, ck_suffixes[i]) == 0) {
			if (two == h)
				return h;
			q = two - 1;
			while (q > h && q[-1] != '.')
				q--;
			return q;
		}
	return two;
}

/* a login saved at `saved` offered at `origin`: the same site, by its
   domain (www.example.co.uk's at forum.example.co.uk: the owner, 13 Dec
   2026), never one saved on a secure page to a page that isn't */
static int site_match(const char *saved, const char *origin)
{
	char a[PW_ORIGIN], b[PW_ORIGIN];
	if (strcmp(saved, origin) == 0)
		return 1;
	if (strncmp(saved, "https://", 8) == 0 && strncmp(origin, "https://", 8) != 0)
		return 0;
	return host_of(saved, a, sizeof a) && host_of(origin, b, sizeof b) && strcmp(site_of(a), site_of(b)) == 0;
}

int pw_find(const char *origin, int from)
{
	int i;
	for (i = from < 0 ? 0 : from; i < nlist; i++)
		if (site_match(list[i].origin, origin))
			return i;
	return -1;
}

int pw_find_user(const char *origin, const char *user)
{
	char u[PW_USER];
	int i = -1;
	while ((i = pw_find(origin, i + 1)) >= 0)
		if (pw_get(i, u, sizeof u, NULL, 0) && strcmp(u, user) == 0) {
			wipe(u, sizeof u);
			return i;
		}
	wipe(u, sizeof u);
	return -1;
}

/* l sealed anew with user and pass */
static int seal(LOGIN *l, const char *user, const char *pass)
{
	int un = (int)strlen(user), pn = (int)strlen(pass);
	unsigned char *b = malloc((size_t)(un + 1 + pn));
	if (b == NULL)
		return 0;
	memcpy(b, user, (size_t)un + 1);
	memcpy(b + un + 1, pass, (size_t)pn);
	pf_entropy(l->nonce, 12);
	if (tlsc_aead(key, l->nonce, l->origin, strlen(l->origin), b, (size_t)(un + 1 + pn), l->tag, 1) != 0) {
		wipe(b, un + 1 + pn);
		free(b);
		return 0;
	}
	free(l->data);
	l->data = b;
	l->n = un + 1 + pn;
	return 1;
}

int pw_save(const char *origin, const char *user, const char *pass)
{
	int i;
	if (!unlocked || strlen(user) >= PW_USER || strlen(pass) >= PW_PASS || strlen(origin) >= PW_ORIGIN
	    || strpbrk(origin, " \t\r\n") || !origin[0])
		return 0;
	i = pw_find_user(origin, user);
	if (i < 0) {
		LOGIN l;
		memset(&l, 0, sizeof l);
		if (!grow_list() || (l.origin = dup_n(origin, (long)strlen(origin))) == NULL)
			return 0;
		if (!seal(&l, user, pass)) {
			free(l.origin);
			return 0;
		}
		list[nlist++] = l;
	} else if (!seal(&list[i], user, pass))
		return 0;
	return save();
}

int pw_remove(int i)
{
	if (i < 0 || i >= nlist)
		return 0;
	free(list[i].origin);
	free(list[i].data);
	memmove(list + i, list + i + 1, (size_t)(nlist - i - 1) * sizeof *list);
	nlist--;
	return save();
}

int pw_never(const char *origin)
{
	int i;
	for (i = 0; i < nnev; i++)
		if (strcmp(nev[i], origin) == 0)
			return 1;
	return 0;
}

int pw_set_never(const char *origin)
{
	if (pw_never(origin))
		return 1;
	if (!origin[0] || strpbrk(origin, " \t\r\n") || !add_never(origin, (long)strlen(origin)))
		return 0;
	return save();
}

int pw_never_count(void)
{
	return nnev;
}

const char *pw_never_site(int i)
{
	return i >= 0 && i < nnev ? nev[i] : NULL;
}

int pw_never_remove(int i)
{
	if (i < 0 || i >= nnev)
		return 0;
	free(nev[i]);
	memmove(nev + i, nev + i + 1, (size_t)(nnev - i - 1) * sizeof *nev);
	nnev--;
	return save();
}

/* one CSV field (RFC 4180) from *pp into out (at most size, cut beyond):
   answers 1 at the field's end with more on the line, 0 at the line's
   end, -1 at the data's */
static int field(const char **pp, const char *end, char *out, int size)
{
	const char *p = *pp;
	int k = 0, r;
	if (p >= end) {
		out[0] = 0;
		return -1;
	}
	if (*p == '"') {
		p++;
		while (p < end) {
			if (*p == '"') {
				if (p + 1 < end && p[1] == '"')
					p++;
				else {
					p++;
					break;
				}
			}
			if (k < size - 1)
				out[k++] = *p;
			p++;
		}
	}
	while (p < end && *p != ',' && *p != '\n' && *p != '\r') {
		if (k < size - 1)
			out[k++] = *p;
		p++;
	}
	out[k] = 0;
	if (p >= end)
		r = -1;
	else if (*p == ',') {
		p++;
		r = 1;
	} else {
		if (*p == '\r')
			p++;
		if (p < end && *p == '\n')
			p++;
		r = 0;
	}
	*pp = p;
	return r;
}

static int same_ci(const char *a, const char *b)
{
	while (*a && *b) {
		char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
		if (x != *b)
			return 0;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

int pw_import_csv(const char *data, long len)
{
	const char *p = data, *end = data + len;
	char f[1024], url[1024], user[PW_USER], pass[PW_PASS], origin[PW_ORIGIN];
	int col = 0, cu = -1, cn = -1, cp = -1, r, taken = 0, failed = 0;
	if (len >= 3 && (unsigned char)p[0] == 0xef && (unsigned char)p[1] == 0xbb && (unsigned char)p[2] == 0xbf)
		p += 3;
	do {
		r = field(&p, end, f, sizeof f);
		if (same_ci(f, "url") || same_ci(f, "website") || same_ci(f, "login_uri"))
			cu = col;
		else if (same_ci(f, "username") || same_ci(f, "login_username") || same_ci(f, "user name"))
			cn = col;
		else if (same_ci(f, "password") || same_ci(f, "login_password"))
			cp = col;
		col++;
	} while (r == 1);
	if (cu < 0 || cn < 0 || cp < 0 || !unlocked)
		return -1;
	batch = 1;
	while (p < end) {
		url[0] = user[0] = pass[0] = 0;
		col = 0;
		do {
			r = field(&p, end, f, sizeof f);
			if (col == cu)
				strcpy(url, f);
			else if (col == cn) {
				strncpy(user, f, sizeof user - 1);
				user[sizeof user - 1] = 0;
			} else if (col == cp) {
				strncpy(pass, f, sizeof pass - 1);
				pass[sizeof pass - 1] = 0;
			}
			col++;
		} while (r == 1);
		if (pass[0] && pw_origin(url, origin, sizeof origin)) {
			if (pw_save(origin, user, pass))
				taken++;
			else
				failed++;
		}
	}
	wipe(f, sizeof f);
	wipe(pass, sizeof pass);
	batch = 0;
	if (taken && !save())
		return -1;
	return taken || !failed ? taken : -1;
}

static unsigned long fnv(unsigned long h, const unsigned char *b, long n)
{
	while (n-- > 0)
		h = ((h ^ *b++) * 16777619UL) & 0xFFFFFFFFUL;
	return h;
}

unsigned long pw_mark(int i)
{
	if (i < 0 || i >= nlist)
		return 0;
	return fnv(fnv(2166136261UL, (const unsigned char *)list[i].origin, (long)strlen(list[i].origin)), list[i].tag,
		   16);
}

unsigned long pw_never_mark(int i)
{
	if (i < 0 || i >= nnev)
		return 0;
	return fnv(2166136261UL, (const unsigned char *)nev[i], (long)strlen(nev[i]));
}
#endif
