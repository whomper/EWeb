/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tlscrypto.c - tlscrypto.h: BearSSL's hashes and AES, TLS.OVL's RSA chain
 * (the DSP through tls_rsa_accel, rsa030.c on a 68020 or later, BearSSL's
 * i31 elsewhere) for any exponent, PBKDF2-HMAC-SHA512 in steps and
 * ChaCha20-Poly1305 on its own. In
 * TLS.OVL (tlsovl/head.c's table) and in the build machine's builds.
 */
#include <string.h>
#include <stdint.h>
#include "bearssl.h"
#include "tlscrypto.h"

/* BearSSL's i31 integers (its src/inner.h, which TLS.OVL's build doesn't include) */
void br_i31_decode(uint32_t *x, const void *src, size_t len);
uint32_t br_i31_decode_mod(uint32_t *x, const void *src, size_t len, const uint32_t *m);
void br_i31_encode(void *dst, size_t len, const uint32_t *x);
uint32_t br_i31_ninv31(uint32_t x);
uint32_t br_i31_modpow_opt(uint32_t *x, const unsigned char *e, size_t elen, const uint32_t *m, uint32_t m0i,
			   uint32_t *tmp, size_t twlen);
#include "tls.h"
#ifdef TLS_030
#include "rsa030.h"
#endif
#if defined(TLSOVL_BUILD) && defined(TLS_030) && !defined(__mcoldfire__)
#define HAVE_DSP_MODEXP
#include "dsprsa.h"
int falcon_dsp_trusted(void);		/* ui/dsp.c */
#endif

#ifndef TLSOVL_BUILD
int tlsc_have(void)
{
	return 1;
}
#endif

void tlsc_sha1(const void *a, size_t alen, const void *b, size_t blen, unsigned char out[20])
{
	br_sha1_context c;
	br_sha1_init(&c);
	br_sha1_update(&c, a, alen);
	if (b)
		br_sha1_update(&c, b, blen);
	br_sha1_out(&c, out);
}

void tlsc_sha256(const void *a, size_t alen, const void *b, size_t blen, const void *c, size_t clen,
		 unsigned char out[32])
{
	br_sha256_context x;
	br_sha256_init(&x);
	br_sha256_update(&x, a, alen);
	if (b)
		br_sha256_update(&x, b, blen);
	if (c)
		br_sha256_update(&x, c, clen);
	br_sha256_out(&x, out);
}

void tlsc_sha512(const void *d, size_t n, unsigned char out[64])
{
	br_sha512_context c;
	br_sha512_init(&c);
	br_sha512_update(&c, d, n);
	br_sha512_out(&c, out);
}

/* ---- AES-256-IGE: BearSSL's aes_big a block at a time ----
   (c_i = E(p_i ^ c_{i-1}) ^ p_{i-1}; c_0 = iv[0..15], p_0 = iv[16..31]) */
void tlsc_aes_ige(const unsigned char key[32], const unsigned char iv[32], unsigned char *data, size_t n,
		  int encrypt)
{
	union {
		br_aes_big_cbcenc_keys e;
		br_aes_big_cbcdec_keys d;
	} k;
	unsigned char x[16], y[16], t[16], keep[16], zero[16];
	size_t i, j;
	memcpy(x, iv, 16);
	memcpy(y, iv + 16, 16);
	if (encrypt)
		br_aes_big_cbcenc_init(&k.e, key, 32);
	else
		br_aes_big_cbcdec_init(&k.d, key, 32);
	for (i = 0; i + 16 <= n; i += 16) {
		unsigned char *b = data + i;
		memcpy(keep, b, 16);
		memset(zero, 0, 16);
		if (encrypt) {
			for (j = 0; j < 16; j++)
				t[j] = b[j] ^ x[j];
			br_aes_big_cbcenc_run(&k.e, zero, t, 16);
			for (j = 0; j < 16; j++)
				b[j] = t[j] ^ y[j];
			memcpy(y, keep, 16);
			memcpy(x, b, 16);
		} else {
			for (j = 0; j < 16; j++)
				t[j] = b[j] ^ y[j];
			br_aes_big_cbcdec_run(&k.d, zero, t, 16);
			for (j = 0; j < 16; j++)
				b[j] = t[j] ^ x[j];
			memcpy(x, keep, 16);
			memcpy(y, b, 16);
		}
	}
}

/* ---- the exponentiation ---- */

static const char *modexp_by = "";

const char *tlsc_modexp_by(void)
{
	return modexp_by;
}

int tlsc_modexp(unsigned char *out, const unsigned char *x, const unsigned char *e, size_t elen,
		const unsigned char *m, size_t mlen)
{
	static uint32_t mm[2 + 4096 / 31], xx[2 + 4096 / 31], tmp[6 * (2 + 4096 / 31)];
	uint32_t m0i;
	if (mlen == 0 || mlen > 512 || !(m[mlen - 1] & 1) || memcmp(x, m, mlen) >= 0)
		return -1;
	memcpy(out, x, mlen);
	if (tls_rsa_accel && tls_rsa_accel(out, mlen, m, mlen, e, elen)) {
		modexp_by = "DSP";
		return 0;
	}
#ifdef HAVE_DSP_MODEXP
	/* a longer exponent (tls_rsa_accel takes 23 bits): rsa.a56's streamed one */
	memcpy(out, x, mlen);
	if (elen > 3 && falcon_dsp_trusted() && dsp_modexp(out, mlen, m, mlen, e, elen)) {
		modexp_by = "DSP";
		return 0;
	}
#endif
#ifdef TLS_030
	memcpy(out, x, mlen);
	if (rsa030_public(out, mlen, m, mlen, e, elen)) {
		modexp_by = "68030";
		return 0;
	}
#endif
	br_i31_decode(mm, m, mlen);
	m0i = br_i31_ninv31(mm[1]);
	memset(xx, 0, sizeof xx);
	xx[0] = mm[0];			/* br_i31_zero: the size word kept */
	if (!br_i31_decode_mod(xx, x, mlen, mm))
		return -1;
	if (!br_i31_modpow_opt(xx, e, elen, mm, m0i, tmp, sizeof tmp / sizeof tmp[0]))
		return -1;
	br_i31_encode(out, mlen, xx);
	modexp_by = "C";
	return 0;
}

/* ---- PBKDF2-HMAC-SHA512 in steps (one output block: dkLen 64) ---- */

typedef struct {
	br_sha512_context in, out;	/* HMAC's two states, the key absorbed */
	unsigned char u[64], t[64];
	unsigned long left;
} PB;

typedef char pb_fits[sizeof(PB) <= sizeof(TLSC_PBKDF2) ? 1 : -1];

static void hmac(const PB *p, const void *d, size_t n, const void *d2, size_t n2, unsigned char mac[64])
{
	br_sha512_context c = p->in;
	unsigned char h[64];
	br_sha512_update(&c, d, n);
	if (d2)
		br_sha512_update(&c, d2, n2);
	br_sha512_out(&c, h);
	c = p->out;
	br_sha512_update(&c, h, 64);
	br_sha512_out(&c, mac);
}

void tlsc_pbkdf2_begin(TLSC_PBKDF2 *j, const void *pass, size_t plen, const void *salt, size_t slen,
		       unsigned long iterations)
{
	PB *p = (PB *)j;
	unsigned char key[128], pad[128];
	static const unsigned char one[4] = { 0, 0, 0, 1 };
	int i;
	memset(key, 0, sizeof key);
	if (plen > 128)
		tlsc_sha512(pass, plen, key);
	else
		memcpy(key, pass, plen);
	for (i = 0; i < 128; i++)
		pad[i] = key[i] ^ 0x36;
	br_sha512_init(&p->in);
	br_sha512_update(&p->in, pad, 128);
	for (i = 0; i < 128; i++)
		pad[i] = key[i] ^ 0x5c;
	br_sha512_init(&p->out);
	br_sha512_update(&p->out, pad, 128);
	hmac(p, salt, slen, one, 4, p->u);	/* U1 = HMAC(P, S || INT(1)) */
	memcpy(p->t, p->u, 64);
	p->left = iterations ? iterations - 1 : 0;
	memset(key, 0, sizeof key);
	memset(pad, 0, sizeof pad);
}

unsigned long tlsc_pbkdf2_step(TLSC_PBKDF2 *j, unsigned long iterations)
{
	PB *p = (PB *)j;
	int i;
	while (iterations-- && p->left) {
		hmac(p, p->u, 64, 0, 0, p->u);
		for (i = 0; i < 64; i++)
			p->t[i] ^= p->u[i];
		p->left--;
	}
	return p->left;
}

void tlsc_pbkdf2_end(TLSC_PBKDF2 *j, unsigned char out[64])
{
	PB *p = (PB *)j;
	memcpy(out, p->t, 64);
	memset(p, 0, sizeof *p);
}

/* ---- ChaCha20-Poly1305 (RFC 8439): BearSSL's ChaCha20 and Poly1305 ---- */

int tlsc_aead(const unsigned char key[32], const unsigned char nonce[12], const void *aad, size_t alen,
	      unsigned char *data, size_t n, unsigned char tag[16], int seal)
{
	unsigned char t[16];
	unsigned diff = 0;
	int i;
	if (seal) {
		br_poly1305_ctmul_run(key, nonce, data, n, aad, alen, tag, br_chacha20_ct_run, 1);
		return 0;
	}
	/* (the tag is over the sealed bytes: worked out as they are opened) */
	br_poly1305_ctmul_run(key, nonce, data, n, aad, alen, t, br_chacha20_ct_run, 0);
	for (i = 0; i < 16; i++)
		diff |= (unsigned)(t[i] ^ tag[i]);
	if (diff) {
		memset(data, 0, n);
		return -1;
	}
	return 0;
}
