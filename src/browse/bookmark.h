/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bookmark.h - EWeb's bookmarks: kept in BOOKMARK.HTM next to EWEB.PRG
 * in the bookmark file other browsers read and write (Netscape's, an
 * HTML page: a <DT><A HREF> for each), read once a start and written in
 * one safe save at each change (the guidelines' 6.5). A file another
 * browser exported is read too: its folders are left out, its links
 * kept in order.
 */
#ifndef BOOKMARK_H
#define BOOKMARK_H

typedef struct {
	char *url;
	char *title;		/* UTF-8, "" for none */
	int folder;		/* its folder: bm_folders' */
} BM;

/* the bookmarks, each folder's together, the folders in the order the
   file first has them (Safari's Favorites first in its export) */
extern BM *bm_list;
extern int bm_n;
/* the folders' names (UTF-8; "" the file's own list, outside any
   folder), the innermost folder's for one inside another */
extern char **bm_folders;
extern int bm_nfolders;
extern unsigned bm_changes;	/* counts every change (a menu of them is made again) */

/* where the bookmarks are kept: read from there now (none there: none) */
void bm_file(const char *path);
/* the bookmarks from a file's bytes, in place of those there were;
   0 if out of memory */
int bm_parse(const char *data, long len);
/* the file for them, malloc'ed, *len its bytes; NULL if out of memory */
char *bm_write(long *len);
/* the one for url, or -1 */
int bm_find(const char *url);
/* at the end of the first folder and saved: 1; -1 already there; 0 out of memory or the
   disk wouldn't take it (then it isn't added) */
int bm_add(const char *url, const char *title);
/* gone and saved: 1; 0 the disk wouldn't take it (then it stays) */
int bm_remove(int i);
void bm_free(void);
/* a bookmark's mark in a link that names it (about:bookmarks' Remove, a
   tile dragged), so that a page shown before the list changed can't
   name the wrong one */
unsigned long bm_mark(int i);
/* bookmark i moved before bookmark j, into j's folder; j -1: to the end
   of folder f's. Saved: 1; 0 the disk wouldn't take it (then it stays) */
int bm_move(int i, int j, int f);
/* bookmark i's name changed (UTF-8), saved at once; 0 if the disk won't take it */
int bm_rename(int i, const char *title);
/* a folder's mark, as bm_mark a bookmark's (about:bookmarks?edit's pen
   by a folder's name: ?edit&rename=fK-MARK) */
unsigned long bm_fmark(int f);
/* folder f's name changed (UTF-8), saved at once; 0 if it is empty, is
   another folder's or the disk won't take it */
int bm_rename_folder(int f, const char *name);

#endif
