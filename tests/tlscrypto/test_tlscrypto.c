/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_tlscrypto.c - src/tlscrypto.c's sealing and its key derivation, here
 * and as 68030 code under qemu-m68k (make test): tlsc_aead against RFC
 * 8439's section 2.8.2 (its ciphertext and tag), opened back, and refused
 * with a byte of the data, the tag or the aad changed (the data then zeros);
 * nothing at all sealed; tlsc_pbkdf2 against Python's hashlib (PBKDF2-HMAC-
 * SHA512 of "password" and "salt", 1, 2 and 4096 iterations), in one step
 * and 7 at a time. The ColdFire's tlsfb.ovl runs the same vector in
 * tests/coldfire's test_tlsfb.
 */
#include <stdio.h>
#include <string.h>
#include "tlscrypto.h"

int (*tls_rsa_accel)(unsigned char *x, size_t xlen, const unsigned char *n, size_t nlen, const unsigned char *e,
		     size_t elen);

static int failed;

static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failed++;
}

static void unhex(const char *h, unsigned char *out)
{
	unsigned v;
	while (*h && sscanf(h, "%2x", &v) == 1) {
		*out++ = (unsigned char)v;
		h += 2;
	}
}

static const char PT[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the "
			 "future, sunscreen would be it.";
static const char CT[] = "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb"
			 "69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad6"
			 "75945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116";
static const char TAG[] = "1ae10b594f09e26a7e902ecbd0600691";
static const char *PB[3] = {
	"867f70cf1ade02cff3752599a3a53dc4af34c7a669815ae5d513554e1c8cf252c02d470a285a0501bad999bfe943c08f05"
	"0235d7d68b1da55e63f73b60a57fce",
	"e1d9c16aa681708a45f5c7c4e215ceb66e011a2e9f0040713f18aefdb866d53cf76cab2868a39b9f7840edce4fef5a82be"
	"67335c77a6068e04112754f27ccf4e",
	"d197b1b33db0143e018b12f3d1d1479e6cdebdcc97c5c0f87f6902e072f457b5143f30602641b3d55cd335988cb36b8437"
	"6060ecd532e039b742a239434af2d5"
};

int main(void)
{
	unsigned char key[32], nonce[12], aad[12], buf[sizeof PT], ct[sizeof PT], tag[16], want[16], zero[sizeof PT];
	size_t n = sizeof PT - 1, i;
	static const unsigned long its[3] = { 1, 2, 4096 };
	int k;
	for (i = 0; i < 32; i++)
		key[i] = (unsigned char)(0x80 + i);
	unhex("070000004041424344454647", nonce);
	unhex("50515253c0c1c2c3c4c5c6c7", aad);
	unhex(CT, ct);
	unhex(TAG, want);
	memset(zero, 0, sizeof zero);

	memcpy(buf, PT, n);
	check(tlsc_aead(key, nonce, aad, 12, buf, n, tag, 1) == 0 && memcmp(buf, ct, n) == 0 &&
	      memcmp(tag, want, 16) == 0, "aead: RFC 8439 2.8.2 sealed, its ciphertext and tag");
	check(tlsc_aead(key, nonce, aad, 12, buf, n, tag, 0) == 0 && memcmp(buf, PT, n) == 0,
	      "aead: opened back");
	memcpy(buf, ct, n);
	buf[57] ^= 1;
	check(tlsc_aead(key, nonce, aad, 12, buf, n, want, 0) == -1 && memcmp(buf, zero, n) == 0,
	      "aead: a byte of the data changed: refused, the data zeros");
	memcpy(buf, ct, n);
	want[15] ^= 0x80;
	check(tlsc_aead(key, nonce, aad, 12, buf, n, want, 0) == -1, "aead: the tag changed: refused");
	want[15] ^= 0x80;
	memcpy(buf, ct, n);
	aad[0] ^= 1;
	check(tlsc_aead(key, nonce, aad, 12, buf, n, want, 0) == -1, "aead: the aad changed: refused");
	aad[0] ^= 1;
	check(tlsc_aead(key, nonce, aad, 12, buf, 0, tag, 1) == 0 && tlsc_aead(key, nonce, aad, 12, buf, 0, tag, 0) == 0,
	      "aead: nothing sealed, its tag opened");

	for (k = 0; k < 3; k++) {
		TLSC_PBKDF2 j;
		unsigned char out[64], exp[64];
		char what[80];
		unhex(PB[k], exp);
		tlsc_pbkdf2_begin(&j, "password", 8, "salt", 4, its[k]);
		while (tlsc_pbkdf2_step(&j, 7))
			;
		tlsc_pbkdf2_end(&j, out);
		snprintf(what, sizeof what, "pbkdf2: %lu iterations, 7 a step", its[k]);
		check(memcmp(out, exp, 64) == 0, what);
		tlsc_pbkdf2_begin(&j, "password", 8, "salt", 4, its[k]);
		check(tlsc_pbkdf2_step(&j, its[k]) == 0, "pbkdf2: all in one step");
		tlsc_pbkdf2_end(&j, out);
		check(memcmp(out, exp, 64) == 0, "pbkdf2: the same key");
	}
	printf(failed ? "tlscrypto: %d failed\n" : "tlscrypto: all passed\n", failed);
	return failed != 0;
}
