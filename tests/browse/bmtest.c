/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bmtest - EWeb's bookmarks (src/browse/bookmark.c): files other
 * browsers export read (each bookmark's folder, the innermost, the
 * folders' bookmarks together; character references, quotes of either
 * kind, links that aren't pages left out), what EWeb writes read back
 * the same, folders and all, adding (twice: once; into the first
 * folder), removing, and the file written at each change and read at
 * the next start.
 *
 *   bmtest DIR      (a folder it may write BOOKMARK.HTM in)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bmicon.h"
#include "bookmark.h"
#include "pic.h"
#include "plat.h"
#include "util.h"

static int fails, checks;

static void want(const char *what, int ok)
{
	checks++;
	if (!ok) {
		fails++;
		printf("bmtest: %s failed\n", what);
	}
}

static int is(int i, const char *url, const char *title)
{
	return i < bm_n && strcmp(bm_list[i].url, url) == 0 && strcmp(bm_list[i].title, title) == 0;
}

static const char firefox[] =
	"<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
	"<!-- This is an automatically generated file. -->\n"
	"<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
	"<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks Menu</H1>\n\n<DL><p>\n"
	"    <DT><A HREF=\"place:parent=toolbar\">Most Visited</A>\n"
	"    <DT><H3 ADD_DATE=\"1600000000\">Atari</H3>\n"
	"    <DL><p>\n"
	"        <DT><A HREF=\"https://en.wikipedia.org/wiki/Atari_Falcon\" ADD_DATE=\"1600000001\" "
	"ICON=\"data:image/png;base64,iVBOR\">Atari Falcon - Wikipedia</A>\n"
	"        <DT><a href='http://68k.news/?a=1&amp;b=2' add_date=1>68k.news &amp; more\n  news</a>\n"
	"    </DL><p>\n"
	"    <DT><A HREF=\"javascript:alert(1)\">A bookmarklet</A>\n"
	"    <DT><A HREF=\"https://example.com/\">&#x5e9;&#1500;&#x05D5;&#1501; &lt;b&gt; &quot;q&quot; <b>x</b></A>\n"
	"    <DT><A HREF=\"\">Nothing</A>\n"
	"    <DT><A NAME=x>No address</A>\n"
	"</DL><p>\n";

/* Safari's export: Favorites (its bar) first, then its menu's folders,
   one inside another, and a bookmark outside any between them */
static const char safari[] =
	"<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
	"\t<HTML>\n\t<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
	"\t<Title>Bookmarks</Title>\n\t<H1>Bookmarks</H1>\n\t<DT><H3 FOLDED>Favorites</H3>\n\t<DL><p>\n"
	"\t\t<DT><A HREF=\"https://one.example/\">One</A>\n"
	"\t\t<DT><A HREF=\"https://two.example/\">Two</A>\n"
	"\t</DL><p>\n"
	"\t<DT><A HREF=\"https://loose.example/\">Loose</A>\n"
	"\t<DT><H3 FOLDED>Music &amp; synths</H3>\n\t<DL><p>\n"
	"\t\t<DT><A HREF=\"https://three.example/\">Three</A>\n"
	"\t\t<DT><H3>Shops</H3>\n\t\t<DL><p>\n"
	"\t\t\t<DT><A HREF=\"https://shop.example/\">Shop</A>\n"
	"\t\t</DL><p>\n"
	"\t\t<DT><A HREF=\"https://four.example/\">Four</A>\n"
	"\t</DL><p>\n"
	"\t<DT><H3>Empty</H3>\n\t<DL><p>\n\t</DL><p>\n"
	"</HTML>\n";

/* bookmark i is url in the folder named folder */
static int in(int i, const char *url, const char *folder)
{
	return i < bm_n && strcmp(bm_list[i].url, url) == 0 && bm_list[i].folder < bm_nfolders &&
	       strcmp(bm_folders[bm_list[i].folder], folder) == 0;
}

static int safari_order(void)
{
	return bm_n == 6 && bm_nfolders == 4 && in(0, "https://one.example/", "Favorites") &&
	       in(1, "https://two.example/", "Favorites") && in(2, "https://loose.example/", "") &&
	       in(3, "https://three.example/", "Music & synths") && in(4, "https://four.example/", "Music & synths") &&
	       in(5, "https://shop.example/", "Shops");
}

/* the bookmarks' icons (bmicon.c): the pages read, the list kept */
static void icons(const char *path)
{
	static const char head[] =
		"<html><head><link rel=\"stylesheet\" href=\"a.css\">"
		"<link rel=\"icon\" href=\"/f.ico\">"
		"<link rel=\"icon\" type=\"image/png\" sizes=\"16x16\" href=\"/s16.png\">"
		"<link rel=\"icon\" type=\"image/png\" sizes=\"96x96\" href=\"/s96.png\">"
		"<link rel=\"mask-icon\" href=\"/m.svg\">"
		"<LINK REL='shortcut icon' HREF='/s.ico'>"
		"</head><body><link rel=\"apple-touch-icon\" href=\"/late.png\"></body></html>";
	static const char apple[] =
		"<head><link rel=icon href=/big.svg sizes=any>"
		"<link rel=\"apple-touch-icon-precomposed\" href=\"/t.png?a=1&amp;b=2\"></head>";
	static const char none[] = "<head><title>x</title></head><body>no icons</body>";
	/* an icon file with a bitmap (16x16) and a PNG (32x32) inside */
	static const unsigned char ico[] = {
		0, 0, 1, 0, 2, 0,
		16, 16, 0, 0, 1, 0, 32, 0, 8, 0, 0, 0, 38, 0, 0, 0,
		32, 32, 0, 0, 1, 0, 32, 0, 12, 0, 0, 0, 46, 0, 0, 0,
		40, 0, 0, 0, 16, 0, 0, 0,
		0x89, 'P', 'N', 'G', 13, 10, 26, 10, 1, 2, 3, 4 };
	char href[256], o[96], u[700], dir[600];
	long off = 0, len = 0;
	FILE *f;
	bmi_link(head, (long) strlen(head), href, sizeof href);
	want("icons: the biggest PNG named in the head", !strcmp(href, "/s96.png"));
	bmi_link(apple, (long) strlen(apple), href, sizeof href);
	want("icons: apple-touch-icon first, entities undone", !strcmp(href, "/t.png?a=1&b=2"));
	bmi_link(none, (long) strlen(none), href, sizeof href);
	want("icons: none", href[0] == 0);
	want("icons: the PNG in an icon file", bmi_ico_png(ico, (long) sizeof ico, &off, &len) && off == 46 &&
	     len == 12);
	want("icons: an icon file cut short", !bmi_ico_png(ico, 30, &off, &len));
	want("icons: a site", bmi_origin("HTTPS://WWW.Example.COM:8080/a/b?c", o, sizeof o) &&
	     !strcmp(o, "https://www.example.com:8080"));
	want("icons: no site", !bmi_origin("file:///c/x.htm", o, sizeof o) &&
	     !bmi_origin("about:bookmarks", o, sizeof o));

	/* the list: an icon kept, a site with none, one not reached */
	snprintf(dir, sizeof dir, "%s.icons", path);
	bm_free();
	pf_save(path, safari, (long) strlen(safari));
	bm_file(path);
	bmi_dir(dir);
	want("icons: the first to look for", bmi_next() == 0);
	want("icons: one kept", bmi_got("https://one.example", (const char *) ico + 46, 12, PIC_PNG));
	bmi_none("https://two.example");
	bmi_failed("https://loose.example");
	want("icons: the next", bmi_next() == 3);
	want("icons: its file", bmi_url("https://one.example/x", u, sizeof u) && !strncmp(u, "file://", 7) &&
	     strstr(u, ".png") != NULL);
	want("icons: none yet", !bmi_url("https://two.example/", u, sizeof u));
	want("icons: two came", bmi_came() == 1 && bmi_came() == 0);
	bmi_save();
	bmi_dir("");
	bmi_dir(dir);
	want("icons: the next start (not reached: looked for again)", bmi_next() == 2 &&
	     bmi_url("https://one.example/", u, sizeof u));
	bmi_save();
	snprintf(u, sizeof u, "%s/icons.txt", dir);
	f = fopen(u, "r");
	want("icons: the list kept", f != NULL);
	if (f != NULL)
		fclose(f);
	pf_remove(u);
	bmi_url("https://one.example/", u, sizeof u);
	pf_remove(u + 7);
	rmdir(dir);
	bmi_dir("");
	bm_free();
	pf_remove(path);
}

/* a big file (a Safari export's hundreds): 500 bookmarks on 250 sites,
   the index grown as their entries come, each looked for once, then all
   settled; and found again at the next start, from the list */
static void many(const char *path)
{
	SBUF s;
	char dir[600], o[96], u[700];
	int i, n = 0, next, ok = 1;
	sb_init(&s);
	sb_adds(&s, "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<DL><p>\n");
	for (i = 0; i < 500; i++) {
		char line[160];
		snprintf(line, sizeof line, "<DT><A HREF=\"https://site%d.example/page%d.html\">Page %d</A>\n", i % 250,
			 i, i);
		sb_adds(&s, line);
	}
	sb_adds(&s, "</DL><p>\n");
	bm_free();
	want("many: read", bm_parse(s.s, s.len) && bm_n == 500);
	sb_free(&s);
	snprintf(dir, sizeof dir, "%s.many", path);
	bmi_dir(dir);
	while ((next = bmi_next()) >= 0 && n < 1000) {
		ok &= bmi_origin(bm_list[next].url, o, sizeof o);
		/* (every other site none, the rest not reached) */
		if (n % 2)
			bmi_none(o);
		else
			bmi_failed(o);
		n++;
	}
	want("many: each site looked for once, then none left", ok && next < 0 && n == 250);
	want("many: none left, asked again", bmi_next() < 0 && bmi_next() < 0);
	bmi_save();
	bmi_dir("");
	bmi_dir(dir);
	n = 0;
	while ((next = bmi_next()) >= 0 && n < 1000) {
		bmi_origin(bm_list[next].url, o, sizeof o);
		ok &= strncmp(o, "https://site", 12) == 0 && atoi(o + 12) % 2 == 0;
		bmi_failed(o);
		n++;
	}
	want("many: the next start, from the list: only the sites not reached", ok && n == 125);
	want("many: no icon for any", !bmi_url("https://site7.example/", u, sizeof u));
	snprintf(u, sizeof u, "%s/icons.txt", dir);
	pf_remove(u);
	rmdir(dir);
	bmi_dir("");
	bm_free();
}

int main(int argc, char **argv)
{
	char path[512];
	char *d;
	long len;

	if (argc < 2) {
		fprintf(stderr, "bmtest DIR\n");
		return 2;
	}
	snprintf(path, sizeof path, "%s/BOOKMARK.HTM", argv[1]);
	pf_remove(path);

	/* another browser's file */
	want("parse", bm_parse(firefox, (long) strlen(firefox)));
	want("three links", bm_n == 3);
	want("in a folder", is(0, "https://en.wikipedia.org/wiki/Atari_Falcon", "Atari Falcon - Wikipedia"));
	want("single quotes, &amp;, white space", is(1, "http://68k.news/?a=1&b=2", "68k.news & more news"));
	want("character references, a tag", is(2, "https://example.com/",
						"\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d <b> \"q\" x"));

	/* what EWeb writes, read back */
	d = bm_write(&len);
	want("written", d != NULL && strstr(d, "<!DOCTYPE NETSCAPE-Bookmark-file-1>") == d &&
	     strstr(d, "HREF=\"http://68k.news/?a=1&amp;b=2\">68k.news &amp; more news</A>\r\n") != NULL);
	want("read back", d != NULL && bm_parse(d, len) && bm_n == 3 &&
	     is(1, "http://68k.news/?a=1&b=2", "68k.news & more news") &&
	     is(2, "https://example.com/", "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d <b> \"q\" x"));
	free(d);

	/* Safari's, its folders */
	want("Safari's", bm_parse(safari, (long) strlen(safari)));
	want("Safari's folders, each one's together", safari_order());
	d = bm_write(&len);
	want("folders written", d != NULL && strstr(d, "<DT><H3>Favorites</H3>") != NULL &&
	     strstr(d, "<DT><H3>Music &amp; synths</H3>") != NULL && strstr(d, "Empty") == NULL);
	want("folders read back", d != NULL && bm_parse(d, len) && safari_order());
	free(d);
	pf_save(path, safari, (long) strlen(safari));
	bm_file(path);
	want("added into the first folder", bm_add("https://new.example/", "New") == 1 && bm_n == 7 &&
	     in(2, "https://new.example/", "Favorites") && in(3, "https://loose.example/", ""));
	bm_free();
	bm_file(path);
	want("there at the next start", bm_n == 7 && in(2, "https://new.example/", "Favorites") &&
	     in(6, "https://shop.example/", "Shops"));
	bm_free();
	pf_remove(path);

	/* adding and removing, each on the disk at once */
	bm_file(path);
	want("none at first", bm_n == 0);
	want("added", bm_add("http://a.example/?x=1&y=<2>", "A & \"B\" <c>") == 1);
	want("added again: no", bm_add("http://a.example/?x=1&y=<2>", "other") == -1);
	want("a second", bm_add("http://b.example/", "") == 1);
	want("a third", bm_add("http://c.example/", "C") == 1);
	want("kept as given", is(0, "http://a.example/?x=1&y=<2>", "A & \"B\" <c>") && is(1, "http://b.example/", ""));
	want("found", bm_find("http://c.example/") == 2 && bm_find("http://d.example/") == -1);
	want("removed", bm_remove(1) == 1 && bm_n == 2 && is(1, "http://c.example/", "C"));
	want("removed: none there", bm_remove(5) == 0);
	bm_free();
	bm_file(path);
	want("the next start", bm_n == 2 && is(0, "http://a.example/?x=1&y=<2>", "A & \"B\" <c>") &&
	     is(1, "http://c.example/", "C"));
	bm_free();
	pf_remove(path);
	icons(path);
	many(path);
	printf("bookmarks: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
