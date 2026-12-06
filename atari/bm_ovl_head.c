/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * bm_ovl_head.c - the start of EWEBBM.OVL's text (atari/ovl.ld puts it
 * first): the calls EWEB.PRG makes into it (bm_ovl.h).
 */
#include "bm_ovl.h"
#include "bmgrid.h"
#include "bmicon.h"

#ifndef BM_ABI
#error "BM_ABI: the Makefile gives it"
#endif

const bm_exports bm_ovl_head __attribute__((section(".ovlhead"), used)) = {
	BM_OVL_MAGIC, BM_ABI_OF, bmg_page, bmi_dir, bmi_next, bmi_got, bmi_none, bmi_failed, bmi_save,
	bmi_came, bmi_origin, bmi_link, bmi_ico_png
};
