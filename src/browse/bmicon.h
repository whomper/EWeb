/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bmicon.h - the bookmarks' sites' icons for about:bookmarks' grid
 * (decided 5 Dec 2026, the owner: "a nice bookmarks page just like
 * Safari", the icons fetched behind the scenes at start, not in the way
 * of browsing). Each site's (scheme://host[:port]) icon is kept as a
 * file in BMICONS\ next to EWEB.PRG, with the list ICONS.TXT of the
 * sites looked at: read once when first needed, written at quit when it
 * changed (the guidelines' 6.5). What is fetched and in what order is
 * browse.c's (br_icons_step); this keeps the files and reads the pages.
 */
#ifndef BMICON_H
#define BMICON_H

/* the folder the icons are kept in (made when the first is written);
   "" none: nothing kept, nothing fetched */
void bmi_dir(const char *dir);
/* a bookmark's site's icon as a file: URL into out; 0 none yet */
int bmi_url(const char *bookmark, char *out, int size);
/* the next bookmark whose site has no icon and hasn't been looked at
   (or was looked at long ago and had none, or couldn't be reached at an
   earlier start): its index in bm_list, -1 none */
int bmi_next(void);
/* whether there may be a bookmark for bmi_next: asked at every turn of
   the event loop, so on the Atari it never loads EWEBBM.OVL itself (that
   is done at rest, by bmi_next in br_icons_step): until it is loaded,
   whether there are bookmarks and a folder for their icons */
int bmi_due(void);
/* what came for a site (its origin, scheme://host[:port], as bmi_origin
   makes it): an icon (PNG, JPEG, GIF, WebP or SVG) kept as a file; none
   to be found (looked at again in a month); or it couldn't be reached
   (not again until the next start). 0 the disk wouldn't take it */
int bmi_got(const char *origin, const char *data, long len, int kind);
void bmi_none(const char *origin);
void bmi_failed(const char *origin);
/* the list written, if it changed (at quit) */
void bmi_save(void);
/* how many icons came since the count was last taken (a grid shown
   while they come is made again) */
int bmi_came(void);

/* a URL's site: "scheme://host[:port]", the host in lower case; 0 for
   one that isn't http or https */
int bmi_origin(const char *url, char *out, int size);
/* a page's best icon, from its <link>s in the head: apple-touch-icon
   first, then the biggest PNG, SVG or other icon ("" none): its href as
   written (entities undone), to be resolved against the page's address */
void bmi_link(const char *html, long len, char *href, int size);
/* the biggest PNG inside an icon file (.ico): its offset and length; 0
   none (an icon of bitmaps only) */
int bmi_ico_png(const unsigned char *d, long n, long *off, long *len);

#endif
