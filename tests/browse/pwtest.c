/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * pwtest.c - saved passwords (src/browse/passwd.c): a master password
 * made, the logins saved, read back, changed and removed; the file read
 * again and opened with the right master password only; nothing of a
 * user name or a password in the file in the clear; a login moved to
 * another site, or its bytes changed, not opening; Chrome's and Safari's
 * CSV taken; the sites never offered. pwtest DIR (a folder for its files)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "passwd.h"
#include "plat.h"

static int checks, failed;

static void check(int ok, const char *what)
{
	checks++;
	if (!ok)
		failed++;
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

static int unlock(const char *m, int create)
{
	if (pw_unlock_begin(m, create) != 0)
		return -2;
	while (pw_unlock_step(7))
		;
	return pw_unlock_end();
}

static char *file(const char *p, long *len)
{
	return pf_load(p, len);
}

static int has(const char *d, long n, const char *s)
{
	long k = (long)strlen(s), i;
	for (i = 0; i + k <= n; i++)
		if (!memcmp(d + i, s, (size_t)k))
			return 1;
	return 0;
}

int main(int argc, char **argv)
{
	char p[512], u[PW_USER], w[PW_PASS], o[PW_ORIGIN];
	char *d;
	long n;
	int i;

	if (argc < 2) {
		fprintf(stderr, "pwtest DIR\n");
		return 2;
	}
	snprintf(p, sizeof p, "%s/passwords.dat", argv[1]);
	pf_remove(p);
	pw_iterations = 50;

	check(pw_origin("https://User:pw@WWW.Example.COM:8443/login?x#y", o, sizeof o)
	      && !strcmp(o, "https://www.example.com:8443"), "an address's origin: no user, lowercase, the port kept");
	check(pw_origin("http://a.example", o, sizeof o) && !strcmp(o, "http://a.example"), "... with no path");
	check(!pw_origin("about:blank", o, sizeof o) && !pw_origin("://x", o, sizeof o)
	      && !pw_origin("http:///", o, sizeof o), "... none for about:, no scheme or no host");

	pw_file(p);
	check(!pw_has_master() && !pw_unlocked() && pw_count() == 0, "no file: no master password, locked");
	check(pw_save("https://a.example", "ann", "pw1") == 0, "locked: nothing saved");
	check(unlock("open sesame", 1) == 1 && pw_unlocked() && pw_has_master(), "a master password made");
	check(pw_save("https://a.example", "ann", "s3cret-ann") && pw_save("https://a.example", "bob", "b0b-pass")
	      && pw_save("https://b.example", "ann@b", "anotherone"), "three logins saved");
	check(pw_count() == 3 && pw_find("https://a.example", 0) == 0 && pw_find("https://a.example", 1) == 1
	      && pw_find("https://a.example", 2) == -1, "... two for a.example, found in turn");
	check(pw_get(1, u, sizeof u, w, sizeof w) && !strcmp(u, "bob") && !strcmp(w, "b0b-pass"), "... read back");
	check(pw_save("https://a.example", "bob", "new-b0b") && pw_count() == 3 && pw_get(1, u, sizeof u, w, sizeof w)
	      && !strcmp(w, "new-b0b"), "a changed password replaces the user's login");
	check(pw_find_user("https://a.example", "ann") == 0 && pw_find_user("https://b.example", "bob") == -1,
	      "a site's login found by its user name");
	/* found by the site's domain (the owner, 13 Dec 2026) */
	i = -1;
	check(pw_save("https://www.forum.co.uk", "fay", "f-pass") && (i = pw_find("https://www.forum.co.uk", 0)) >= 0
	      && pw_find("https://forum.co.uk", 0) == i && pw_find("https://talk.forum.co.uk:8443", 0) == i
	      && pw_find("https://www.forum.co.uk", i + 1) == -1, "a login found anywhere on its domain");
	check(pw_find("https://other.co.uk", 0) == -1 && pw_find("https://co.uk", 0) == -1
	      && pw_find("https://forum.co.uk.evil.example", 0) == -1, "... not on another domain or the suffix");
	check(pw_find("http://forum.co.uk", 0) == -1, "... not on a page that isn't secure");
	check(pw_find_user("https://talk.forum.co.uk", "fay") == i && pw_save("https://talk.forum.co.uk", "fay", "f-new")
	      && pw_count() == 4 && pw_get(i, u, sizeof u, w, sizeof w) && !strcmp(w, "f-new")
	      && !strcmp(pw_site(i), "https://www.forum.co.uk"), "... and changed there, kept as it was saved");
	check(pw_remove(i) && pw_count() == 3, "... removed");

	d = file(p, &n);
	check(d && !has(d, n, "ann") && !has(d, n, "bob") && !has(d, n, "s3cret") && !has(d, n, "new-b0b")
	      && !has(d, n, "open sesame") && has(d, n, "https://a.example"),
	      "the file: no user name, password or master password in the clear, the sites are");
	free(d);

	pw_file(p);
	check(pw_has_master() && !pw_unlocked() && pw_count() == 3, "read again: locked, three logins");
	check(!pw_get(0, u, sizeof u, w, sizeof w), "... none read while locked");
	check(unlock("open sesame!", 0) == 0 && !pw_unlocked(), "the wrong master password: not opened");
	check(unlock("open sesame", 0) == 1 && pw_get(2, u, sizeof u, w, sizeof w) && !strcmp(u, "ann@b")
	      && !strcmp(w, "anotherone"), "the right one: opened, read");

	/* a login's line moved to another site, or a byte of it changed */
	d = file(p, &n);
	if (d) {
		char *l = strstr(d, "L https://b.example ");
		FILE *f;
		if (l) {
			memcpy(l + 10, "c", 1);		/* b.example -> c.example */
			f = fopen(p, "wb");
			fwrite(d, 1, (size_t)n, f);
			fclose(f);
		}
		free(d);
	}
	pw_file(p);
	unlock("open sesame", 0);
	i = pw_find("https://c.example", 0);
	check(i == 2 && !pw_get(i, u, sizeof u, w, sizeof w), "a login moved to another site doesn't open");
	check(pw_get(0, u, sizeof u, w, sizeof w) && !strcmp(w, "s3cret-ann"), "... the others still do");
	check(pw_remove(2) && pw_count() == 2, "removed");

	check(!pw_never("https://n.example") && pw_set_never("https://n.example") && pw_never("https://n.example")
	      && pw_never_count() == 1, "a site never offered");
	pw_file(p);
	check(pw_never("https://n.example") && pw_count() == 2, "... kept in the file");
	check(pw_never_remove(0) && !pw_never("https://n.example"), "... and taken off");

	check(pw_import_csv("a,b\n1,2\n", 8) == -1, "a CSV without url, username, password: refused");
	unlock("open sesame", 0);
	{
		static const char chrome[] = "name,url,username,password,note\n"
			"a.example,https://a.example/login,ann,from-chrome,\n"
			"q,\"https://q.example/x?y=1,2\",\"quo\"\"ted\",\"p,w\"\r\n"
			"nopass,https://z.example/,zed,,\n";
		static const char safari[] = "\xef\xbb\xbfTitle,URL,Username,Password,Notes,OTPAuth\n"
			"S,https://s.example/,sam,from-safari,,\n";
		check(pw_import_csv(chrome, (long)strlen(chrome)) == 2, "Chrome's CSV: two taken, one with no password not");
		check(pw_get(pw_find_user("https://a.example", "ann"), NULL, 0, w, sizeof w) && !strcmp(w, "from-chrome"),
		      "... a login there replaced");
		i = pw_find_user("https://q.example", "quo\"ted");
		check(i >= 0 && pw_get(i, NULL, 0, w, sizeof w) && !strcmp(w, "p,w"), "... quoted fields");
		check(pw_import_csv(safari, (long)strlen(safari)) == 1 && pw_find_user("https://s.example", "sam") >= 0,
		      "Safari's CSV (with its BOM)");
	}
	pw_file(p);
	unlock("open sesame", 0);
	check(pw_count() == 4 && pw_find_user("https://s.example", "sam") >= 0, "... written once, read again");

	check(unlock("another", 1) == 1 && pw_count() == 0, "a new master password: the old logins go");
	pw_file(p);
	check(pw_unlock_begin("timed", 1) == 0 && pw_unlock_step(10) == 39 && pw_unlock_end() == 1,
	      "a new master password's steps ended early (its time up)");
	check(pw_save("https://t.example", "tim", "pw"), "... a login saved with it");
	pw_file(p);
	check(pw_unlock_begin("timed", 0) == 0 && pw_unlock_step(5) && pw_unlock_end() == -1 && !pw_unlocked(),
	      "... opening it stopped half way: not opened");
	check(unlock("timed", 0) == 1 && pw_find_user("https://t.example", "tim") == 0,
	      "... opened with as many iterations as were done");
	check(unlock("another", 1) == 1, "another master password again");
	pw_file(p);
	check(unlock("open sesame", 0) == 0 && unlock("another", 0) == 1, "... the new one opens the file");

	pw_free();
	pf_remove(p);
	printf("%d checks, %d failed\n", checks, failed);
	return failed != 0;
}
