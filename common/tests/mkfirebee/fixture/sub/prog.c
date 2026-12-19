/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* a program for tests/mkfirebee: nothing but cpucheck's contract and a 64-bit multiply */
const long cpu_need = 0;
const char cpu_alert[] = "[3][Not here.][ Quit ]";
volatile unsigned long long a = 1234567890123ULL, b = 99ULL;
int app_main(void)
{
	return (int)(a * b >> 40);
}
