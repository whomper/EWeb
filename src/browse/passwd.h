/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * passwd.h - saved passwords (DESIGN.md, Saved passwords): each site's
 * logins in passwords.dat next to EWEB.PRG, a user name and its password
 * sealed together with ChaCha20-Poly1305 (common's tlscrypto, TLS.OVL)
 * under a key made from the master password by PBKDF2-HMAC-SHA512, the
 * site (its origin) in the clear and bound to them as the seal's extra
 * data. The key is made once a session and is never written anywhere.
 *
 *   EWEB PASSWORDS 1
 *   K salt iterations nonce tag        the master password's check
 *   L origin nonce sealed tag           a login: user NUL password, sealed
 *   N origin                            never offer to save for this site
 *
 * (hex for the bytes). Not in the ST edition.
 */
#ifndef EW_PASSWD_H
#define EW_PASSWD_H

#define PW_USER 256			/* the longest user name, with its NUL */
#define PW_PASS 256			/* the longest password, with its NUL */
#define PW_ORIGIN 256

/* the file: read once (pw_file), its path kept for each save */
void pw_file(const char *path);
void pw_free(void);
/* a master password set (the file has its K line) */
int pw_has_master(void);
/* the key made (pw_unlock_end said yes): logins can be read and saved */
int pw_unlocked(void);
/* forget the key (the session's end) */
void pw_lock(void);

/* making the key from the master password, a job of steps (a GEM turn
   between): begin (create: a new master password, a new salt and the
   iterations; else the file's), step until it answers 0, then end: 1 the
   key is the master password's (or made new), 0 it isn't, -1 no
   tlscrypto (TLS.OVL missing or older than 1.27), no memory, or (opening)
   stopped before the steps' end. A new master password's job may end
   early: its iterations are as many as were done by then, so that the
   front end gives it a time (about a second and a half on the machine
   it is made on) */
int pw_unlock_begin(const char *master, int create);
unsigned long pw_unlock_step(unsigned long n);
int pw_unlock_end(void);
/* the most a new master password gets (the tests make it small) */
extern unsigned long pw_iterations;

/* an address's origin, "scheme://host[:port]" lowercased: 1, else 0 */
int pw_origin(const char *url, char *out, int size);

/* the logins, in the file's order: how many, and each one's origin */
int pw_count(void);
const char *pw_site(int i);
/* the i-th login's user name and password (either may be NULL): 1, or 0
   when locked or it doesn't open */
int pw_get(int i, char *user, int usize, char *pass, int psize);
/* the first login for origin's site (its domain: pw_find matches
   www.example.co.uk's at forum.example.co.uk) at or after `from`, -1 none */
int pw_find(const char *origin, int from);
/* the login for origin with this user name, -1 none (needs the key) */
int pw_find_user(const char *origin, const char *user);
/* saved as new, or the password changed for that user: 1, 0 failed
   (locked, no memory, the file not written) */
int pw_save(const char *origin, const char *user, const char *pass);
int pw_remove(int i);

/* a mark of the i-th login (its site and seal), so that a link that
   removes it removes that one only; and of the i-th site never offered */
unsigned long pw_mark(int i);
unsigned long pw_never_mark(int i);

/* sites never offered */
int pw_never(const char *origin);
int pw_set_never(const char *origin);
int pw_never_count(void);
const char *pw_never_site(int i);
int pw_never_remove(int i);

/* a file of logins from another browser (Chrome's and Safari's CSV: a
   header naming url, username and password, in any order): each one
   saved (a user's login there replaced); answers how many were taken,
   -1 when it isn't such a file or nothing could be saved */
int pw_import_csv(const char *data, long len);

#endif
