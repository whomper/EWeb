/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * pwui.c - saved passwords on the screen (the owner's decisions of 10 Dec
 * 2026; DESIGN.md, Saved passwords; docs/GUIDE.md): the master password
 * asked once a session (common's askpass_said), its key made in steps with
 * a turn of the event loop between (busy_turn); a form sent with a password
 * kept for a moment, then the offer Save / Never / Not now once the page it
 * goes to is shown (a changed password offered as an update); a page of a
 * site with saved logins filled at once with one, or a list under the user
 * name field with several, a snapshot's too and after a press, and by hand
 * from a field's Fill saved login... (12 Dec 2026); File > Import passwords... (Chrome's and
 * Safari's CSV), then the offer to delete the file; about:passwords' lock.
 * The passwords themselves never in the log (7.3). A file of its own,
 * linked last: EWEB.PRG's code stays where the speed rig had it. Not in
 * the ST edition.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tos.h"
#include "gem.h"
#include "ui.h"
#include "plat.h"
#include "util.h"
#include "alert.h"
#include "askpass.h"
#include "filepick.h"
#include "passwd.h"
#include "form.h"
extern short _is_acc;

#define CREATE_MS 1500L		/* a new master password's key: this long on the machine it is made on */
#define TURN_MS 40L		/* a turn of the event loop at least this often while it is made */

static char sent_origin[PW_ORIGIN], sent_user[PW_USER], sent_pass[PW_PASS];
static int pw_ready;		/* pw_file read */
static int declined;		/* the master password not given this session: not asked again for a fill */

static void pw_open(void)
{
	char p[256];
	if (pw_ready)
		return;
	pw_ready = 1;
	path_join(p, sizeof p, opt.workdir, "passwords.dat");
	pw_file(p);
}

static void forget_sent(void)
{
	askpass_wipe(sent_user, sizeof sent_user);
	askpass_wipe(sent_pass, sizeof sent_pass);
	sent_origin[0] = 0;
}

/* the key made, its steps in turns of the event loop: 1, 0 wrong, -1 not
   made (stopped, or no TLS.OVL of 1.27 or later) */
static int make_key(const char *master, int create)
{
	unsigned long t0 = pf_ms(), turn = t0;
	int r;
	if (pw_unlock_begin(master, create) != 0) {
		alert(1, "[3][Saved passwords need|TLS.OVL 1.27 or later|beside EWEB.PRG.][ OK ]");
		return -1;
	}
	graf_mouse(BUSYBEE, 0);
	win_status(create ? "Making the key for the master password..." : "Opening the saved passwords...");
	for (;;) {
		unsigned long left = pw_unlock_step(8);
		if (left == 0 || (create && (long) (pf_ms() - t0) >= CREATE_MS))
			break;
		if ((long) (pf_ms() - turn) >= TURN_MS) {
			if (busy_turn())
				break;		/* (Esc: opening stops; a new one ends with what was done) */
			turn = pf_ms();
		}
	}
	r = pw_unlock_end();
	graf_mouse(ARROW, 0);
	win_status("");
	log_event("passwords %s %s %lu ms", create ? "made" : "opened", r == 1 ? "yes" : r == 0 ? "wrong" : "no",
		  pf_ms() - t0);
	return r;
}

/* the master password asked for (made, the first time): 1 the logins can
   be read and saved, 0 not */
static int unlock(void)
{
	char m[128], again[128];
	int r = 0, tries;
	pw_open();
	if (pw_unlocked())
		return 1;
	if (!pw_has_master()) {
		log_event("passwords ask new");
		if (askpass_said("EWeb", "Saved passwords: a new master", "password, asked once a session:", m,
				 sizeof m) != 1 || !m[0])
			goto out;
		log_event("passwords ask again");
		if (askpass_said("EWeb", "Saved passwords: the new master", "password again:", again, sizeof again) != 1)
			goto out;
		if (strcmp(m, again) != 0) {
			alert(1, "[1][The two weren't the same:|no master password made.][ OK ]");
			goto out;
		}
		r = make_key(m, 1) == 1;
		goto out;
	}
	for (tries = 0; tries < 3; tries++) {
		int k;
		log_event("passwords ask");
		if (askpass_said("EWeb", tries ? "That wasn't it. Saved passwords:" : "Saved passwords:",
				 "the master password", m, sizeof m) != 1 || !m[0])
			break;
		k = make_key(m, 0);
		if (k != 0) {
			r = k == 1;
			break;
		}
	}
out:
	askpass_wipe(m, sizeof m);
	askpass_wipe(again, sizeof again);
	if (!r)
		declined = 1;
	return r;
}

/* the password field of a login form and its user name field (the text
   field before it in the same form), in the documents shown */
static fctl *login_fields(fctl **user, int empty_only)
{
	const doc *d;
	int i;
	for (i = 0; (d = br_doc(&br, i)) != NULL; i++) {
		fctl *c, *u = NULL;
		for (c = d->ctls; c != NULL; c = c->next) {
			if (c->disabled || c->readonly)
				continue;
			if (c->kind == FC_TEXT && (c->n == NULL || !dn_attr(c->n, "type") ||
						   strcmp(dn_attr(c->n, "type"), "search") != 0))
				u = c;
			else if (c->kind == FC_PASSWORD) {
				if (empty_only && c->len > 0)
					return NULL;
				if (u != NULL && u->form != c->form)
					u = NULL;
				*user = u;
				return c;
			}
		}
	}
	return NULL;
}

static void fill_login(fctl *uf, fctl *pf, int i)
{
	char u[PW_USER], p[PW_PASS];
	if (!pw_get(i, u, sizeof u, p, sizeof p))
		return;
	if (uf != NULL) {
		form_set(uf, u, (long) strlen(u));
		win_ctl_filled(uf);
		ctl_event(uf, "input");
		ctl_event(uf, "change");
	}
	form_set(pf, p, (long) strlen(p));
	win_ctl_filled(pf);
	ctl_event(pf, "input");
	ctl_event(pf, "change");
	askpass_wipe(u, sizeof u);
	askpass_wipe(p, sizeof p);
	log_event("passwords filled");
}

/* a page shown: its login form filled from the logins saved for its site;
   asked (the field's menu, Fill saved login...): its fields filled even
   when they have something in them, the master password asked for again
   if it was declined, and said when the site has none. A snapshot's form
   too (the owner, 12 Dec 2026): it is EWeb's fields, sent by the
   Gateway's browser as if typed */
static void fill_page(int asked)
{
	char origin[PW_ORIGIN];
	fctl *uf = NULL, *pf;
	int i, n = 0;
	if (br.d == NULL || !pw_origin(br.url, origin, sizeof origin))
		return;
	if (login_fields(&uf, !asked) == NULL)
		return;	/* (no login form: passwords.dat not read, 6.5) */
	pw_open();
	if (pw_find(origin, 0) < 0) {
		if (asked) {
			char site[40];
			atari_text(strstr(origin, "://") + 3, site, sizeof site);
			alert(1, "[1][No login is saved|for %.30s.][ OK ]", site);
		}
		return;
	}
	if (asked)
		declined = 0;
	if (!pw_unlocked() && (declined || !unlock()))
		return;
	if ((pf = login_fields(&uf, !asked)) == NULL)	/* (the page may have changed meanwhile) */
		return;
	for (i = -1; (i = pw_find(origin, i + 1)) >= 0;)
		n++;
	if (n == 1) {
		fill_login(uf, pf, pw_find(origin, 0));
	} else {
		/* several: a list of their user names under the user name field */
		const char *items[16];
		char (*lab)[48] = malloc(16 * sizeof *lab);
		int at[16], k = 0;
		short r;
		if (lab == NULL)
			return;
		for (i = -1; k < 16 && (i = pw_find(origin, i + 1)) >= 0;) {
			char u[PW_USER];
			if (!pw_get(i, u, sizeof u, NULL, 0))
				continue;
			atari_text(u[0] ? u : "(no user name)", lab[k], sizeof lab[k]);
			items[k] = lab[k];
			at[k++] = i;
		}
		r = k ? win_ctl_list(uf != NULL ? uf : pf, items, (short) k) : -1;
		if (r >= 0 && r < k)
			fill_login(uf, pf, at[r]);
		free(lab);
	}
}

/* a form about to be sent: its password and user name kept for the offer */
void pw_submit(struct fctl *from, struct fctl *by)
{
	const doc *d;
	struct fctl *c, *u = NULL, *f = by ? by : from;
	int i;
	forget_sent();
	if (f == NULL || !pw_origin(br.url, sent_origin, sizeof sent_origin)) {
		sent_origin[0] = 0;
		return;
	}

	for (i = 0; (d = br_doc(&br, i)) != NULL; i++)
		for (c = d->ctls; c != NULL; c = c->next) {
			if (c->form != f->form)
				continue;
			if (c->kind == FC_TEXT)
				u = c;
			else if (c->kind == FC_PASSWORD && c->len > 0 && c->len < PW_PASS) {
				memcpy(sent_pass, c->v, (size_t) c->len);
				sent_pass[c->len] = 0;
				if (u != NULL && u->len < PW_USER) {
					memcpy(sent_user, u->v, (size_t) u->len);
					sent_user[u->len] = 0;
				}
				pw_open();	/* (read only for a form with a password: 6.5) */
				if (pw_never(sent_origin))
					forget_sent();
				return;
			}
		}
	sent_origin[0] = 0;
}

/* a page shown (or the load ended): the offer for what a form sent, then
   the page's login form filled */
void pw_loaded(int shown)
{
	if (sent_origin[0] && shown) {
		char site[40], user[40];
		int i, k;
		short a;
		{
			/* the same as saved: nothing to ask */
			if (pw_unlocked() && (i = pw_find_user(sent_origin, sent_user)) >= 0) {
				char p[PW_PASS];
				k = pw_get(i, NULL, 0, p, sizeof p) && strcmp(p, sent_pass) == 0;
				askpass_wipe(p, sizeof p);
				if (k) {
					forget_sent();
					goto filled;
				}
			} else {
				i = -1;
			}
			atari_text(strstr(sent_origin, "://") + 3, site, sizeof site);
			atari_text(sent_user[0] ? sent_user : "this login", user, sizeof user);
			log_event("passwords offer %s", i >= 0 ? "update" : "save");	/* (the rigs' cue) */
			a = i >= 0 ? alert(1, "[2][Update the saved password|for %.30s|at %.30s?][Update|Not now]", user, site)
				   : alert(1, "[2][Save the password|for %.30s|at %.30s?][Save|Never|Not now]", user, site);
			if (a == 1) {
				if (unlock() && !pw_save(sent_origin, sent_user, sent_pass))
					alert(1, "[3][EWeb can't write|passwords.dat: is the disk|locked or full?][ OK ]");
				log_event("passwords saved");
			} else if (a == 2 && i < 0) {
				pw_set_never(sent_origin);
				log_event("passwords never for a site");
			}
		}
		forget_sent();
	}
filled:
	if (!shown)
		return;
	fill_page(0);
}

/* a snapshot's press drawn (what it changed put in the page: a login box
   a script opened): its login form filled as a page's is */
void pw_changed(void)
{
	fill_page(0);
}

/* the page's menu (win.c's context_menu, its n items and room for two
   more): on a text or password field of a login form, Fill saved login...
   (the owner, 12 Dec 2026), the site's saved logins into it, one chosen
   from a list when there are several; done here, so -1 for it. Here, not
   in win.c: win.c's code stays where the speed rig had it */
short pw_popup(short x, short y, const char **items, short n)
{
	fctl *fc = br.p ? page_ctl_at(br.p, x - cur->r_page.x + cur->left,
				      y - cur->r_page.y + cur->top, NULL) : NULL, *uf;
	const char *all[12];	/* (win.c's and these: xl_popup adds one more) */
	short r;
	if (n > 8)
		n = 8;
	memcpy(all, items, (size_t) n * sizeof *all);
	if (fc != NULL && (fc->kind == FC_TEXT || fc->kind == FC_PASSWORD)
	    && br.d != NULL && login_fields(&uf, 0) != NULL) {
		all[n] = "-";
		all[n + 1] = "Fill saved login...";
		if ((r = xl_popup(x, y, all, (short) (n + 2))) != n + 1)
			return r;
		log_event("passwords fill asked");
		fill_page(1);
		return -1;
	}
	return xl_popup(x, y, all, n);
}

/* about:passwords asked for while locked: the master password, then the page */
void pw_page_unlock(void)
{
	declined = 0;
	go(unlock() ? "about:passwords" : "about:passwords?locked");
}

/* the session's end (Quit, the accessory's window closed): the key forgotten */
void pw_session_end(void)
{
	forget_sent();
	pw_free();
	pw_ready = 0;
	declined = 0;
}

/* ---------------------------------------------------------------- File > Import passwords... */

static char im_dir[FP_PATH], im_recent[FP_RECENT][FP_PATH], im_path[FP_PATH + 16];

static void take(const char *path)
{
	str_copy(im_path, path, sizeof im_path);
}

void passwords_import(void)
{
	static DL_TYPE types[2];
	FP_SPEC spec;
	char *data;
	long len;
	int n;
	types[0].name = "Exported passwords";
	types[0].exts = "CSV";
	types[1].name = "All files";
	types[1].exts = "";
	memset(&spec, 0, sizeof spec);
	spec.title = "Import passwords";
	spec.ok = "Import";
	spec.none = "No folder imported from yet";
	spec.log = "EWEB";
	spec.types = types;
	spec.ntypes = 2;
	im_path[0] = 0;
	if (!im_dir[0])
		str_copy(im_dir, opt.workdir, sizeof im_dir);
	filepick_system = opt.sysfsel;
	if (filepick_run(&spec, im_dir, im_recent, take, NULL) <= 0 || !im_path[0])
		return;
	declined = 0;
	if (!unlock())
		return;
	if ((data = pf_load(im_path, &len)) == NULL) {
		alert(1, "[3][EWeb can't read that file.][ OK ]");
		return;
	}
	graf_mouse(BUSYBEE, 0);
	n = pw_import_csv(data, len);
	graf_mouse(ARROW, 0);
	askpass_wipe(data, len);
	free(data);
	log_event("passwords imported %d", n);
	if (n < 0) {
		alert(1, "[1][That isn't a file of passwords|from Chrome or Safari, or|passwords.dat can't be written.][ OK ]");
		return;
	}
	/* the file holds every password in clear text: offered to go */
	if (alert(2, "[2][%d passwords taken. The file|has them all in clear text:|delete it now?][Delete|Keep]", n) == 1
	    && pf_remove(im_path) != 0)
		alert(1, "[3][EWeb can't delete the file:|is the disk locked?][ OK ]");
}
