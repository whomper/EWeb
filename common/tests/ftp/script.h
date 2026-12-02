/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* script.h - stubs.c's scripted server: n lines, line[i] sent (with CR LF)
   once the clock, in ms from script_set, reaches at[i] */
#ifndef SCRIPT_H
#define SCRIPT_H
void script_set(const char *const *line, const unsigned long *at, int n);
#endif
