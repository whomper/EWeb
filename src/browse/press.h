/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * A press in a snapshot from the Gateway's browser (DESIGN.md, Presses in a
 * snapshot): the element pressed is clicked there, and what changed comes
 * back as application/x-gateway-changes, put into EWeb's page here.
 */
#ifndef EWEB_PRESS_H
#define EWEB_PRESS_H

#include "doc.h"

/* the changes' type, as webgate names it */
#define PRESS_MIME "application/x-gateway-changes"
/* the most records a press's answer may have */
#define PRESS_MAX 32

/* the press's number of the element at n or the nearest it is in that
   has one (data-gw-press), and that element in *at; -1 none */
long press_of(const dnode *n, const dnode **at);

/* the changes (s, len: "EWEB-CHANGES 1", then for each a line "R PATH
   TAG BYTES" and that many bytes of HTML and a newline) put into d: each
   element found by its path (its place among its parent's elements, from
   the document element: "1.0.2"), its name as TAG says, and replaced by
   the HTML parsed in its parent's place. Every record is found and checked
   before any is put in. Then GO: *go (size gosize) the address the press
   went to, else "". 1 put in, 0 not this page's or not changes (nothing
   put in: the page is to be asked for again), -1 out of memory (some may
   be in) */
int press_apply(doc *d, const char *s, long len, char *go, size_t gosize);

#endif
