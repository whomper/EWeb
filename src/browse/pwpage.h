/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * pwpage.h - about:passwords (pwpage.c).
 */
#ifndef EW_PWPAGE_H
#define EW_PWPAGE_H

#include "util.h"

/* the page into s: 0; 1 when the master password is to be asked first
   (the front end asks, then opens about:passwords again, or
   about:passwords?locked when it wasn't given). own: the address came
   from about:passwords itself, so its Delete and Remove are done */
int pw_page(SBUF *s, const char *url, int own, const char *style);

#endif
