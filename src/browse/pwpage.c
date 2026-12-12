/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * pwpage.c - about:passwords (DESIGN.md, Saved passwords): each saved
 * login's site and user name with Delete, then the sites never offered
 * with Remove. ?remove=I-MARK and ?never=I-MARK are done only from
 * about:passwords itself (own), as about:bookmarks' are; the passwords
 * themselves are never on the page. Locked, the page asks the front end
 * for the master password first (pw_page answers 1); ?locked shows the
 * sites without their user names. Not in the ST edition.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "passwd.h"
#include "pwpage.h"

#ifndef EW_ST	/* (not in the ST edition) */

static void esc(SBUF *s, const char *t)
{
	for (; *t; t++)
		switch (*t) {
		case '&': sb_adds(s, "&amp;"); break;
		case '<': sb_adds(s, "&lt;"); break;
		case '>': sb_adds(s, "&gt;"); break;
		case '"': sb_adds(s, "&quot;"); break;
		default: sb_addc(s, *t);
		}
}

/* ?KEY=I-MARK in url: the index, or -1 */
static int marked(const char *url, const char *key, unsigned long (*mark)(int), int n)
{
	const char *q = strstr(url, key);
	char *e;
	long i;
	if (q == NULL || (q[-1] != '?' && q[-1] != '&'))
		return -1;
	i = strtol(q + strlen(key), &e, 10);
	if (*e != '-' || i < 0 || i >= n || strtoul(e + 1, NULL, 16) != mark((int)i))
		return -1;
	return (int)i;
}

int pw_page(SBUF *s, const char *url, int own, const char *style)
{
	int i, locked = strstr(url, "?locked") != NULL;
	if (own) {
		if ((i = marked(url, "remove=", pw_mark, pw_count())) >= 0)
			pw_remove(i);
		if ((i = marked(url, "never=", pw_never_mark, pw_never_count())) >= 0)
			pw_never_remove(i);
	}
	if (pw_count() > 0 && !pw_unlocked() && !locked)
		return 1;
	sb_adds(s, "<!DOCTYPE html><html><head><meta charset=utf-8><title>Passwords</title>");
	sb_adds(s, style);
	sb_adds(s, "<style>table{border-collapse:collapse;margin:8px 0}td{padding:3px 14px 3px 0}"
		   ".rm{font-size:13px;color:#a00}h2{font-size:15px;color:#555;margin:18px 0 6px}</style></head>"
		   "<body><h1>Passwords</h1>");
	if (pw_count() == 0)
		sb_adds(s, "<p>None yet. When you sign in to a site, EWeb offers to keep the password; "
			   "File &gt; Import passwords... takes those Chrome and Safari export.</p>");
	else
		sb_adds(s, "<table>");
	for (i = 0; i < pw_count(); i++) {
		char user[PW_USER], mark[96];
		sb_adds(s, "<tr><td>");
		esc(s, pw_site(i));
		sb_adds(s, "</td><td>");
		if (!locked && pw_get(i, user, sizeof user, NULL, 0))
			esc(s, user[0] ? user : "(no user name)");
		memset(user, 0, sizeof user);
		snprintf(mark, sizeof mark, "</td><td><a class=rm href=\"about:passwords?remove=%d-%08lx\">", i,
			 pw_mark(i));
		sb_adds(s, mark);
		sb_adds(s, "Delete</a></td></tr>");
	}
	if (pw_count() > 0)
		sb_adds(s, "</table>");
	if (locked && pw_count() > 0)
		sb_adds(s, "<p class=small>The user names show once the master password is given "
			   "(<a href=\"about:passwords\">give it</a>).</p>");
	if (pw_never_count() > 0) {
		sb_adds(s, "<h2>Never kept for</h2><table>");
		for (i = 0; i < pw_never_count(); i++) {
			char mark[96];
			sb_adds(s, "<tr><td>");
			esc(s, pw_never_site(i));
			snprintf(mark, sizeof mark, "</td><td><a class=rm href=\"about:passwords?never=%d-%08lx\">", i,
				 pw_never_mark(i));
			sb_adds(s, mark);
			sb_adds(s, "Remove</a></td></tr>");
		}
		sb_adds(s, "</table>");
	}
	sb_adds(s, "<p class=small>They are kept in passwords.dat, next to EWEB.PRG, sealed with your master "
		   "password, which is never kept anywhere.</p></body></html>");
	return 0;
}
#endif
