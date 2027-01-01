/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static struct passwd pw;
static char pw_name[32];
static char pw_passwd[8];
static char pw_gecos[32];
static char pw_dir[32];
static char pw_shell[32];

static void fill_pw(uid_t uid)
{
	uid_t me = getuid();

	memset(&pw, 0, sizeof(pw));
	strcpy(pw_passwd, "x");
	strcpy(pw_shell, "/bin/sh");
	if (uid == 0) {
		strcpy(pw_name, "overlord");
		strcpy(pw_gecos, "overlord");
		strcpy(pw_dir, "/overlord");
	} else if (uid == me) {
		strcpy(pw_name, "user");
		strcpy(pw_gecos, "IronOS User");
		strcpy(pw_dir, "/home/user");
	} else {
		strcpy(pw_name, "nobody");
		strcpy(pw_gecos, "nobody");
		strcpy(pw_dir, "/");
	}
	pw.pw_name = pw_name;
	pw.pw_passwd = pw_passwd;
	pw.pw_uid = uid;
	pw.pw_gid = uid;
	pw.pw_gecos = pw_gecos;
	pw.pw_dir = pw_dir;
	pw.pw_shell = pw_shell;
}

struct passwd *getpwuid(uid_t uid)
{
	fill_pw(uid);
	return &pw;
}

struct passwd *getpwnam(const char *name)
{
	uid_t me = getuid();

	if (!name)
		return 0;
	if (strcmp(name, "overlord") == 0)
		return getpwuid(0);
	if (strcmp(name, "user") == 0 || strcmp(name, "nobody") == 0)
		return getpwuid(strcmp(name, "nobody") == 0 ? (uid_t)65534 : me);
	return 0;
}

int getpwuid_r(uid_t uid, struct passwd *pwd, char *buf, size_t buflen,
	       struct passwd **result)
{
	struct passwd *src = getpwuid(uid);
	size_t need = strlen(src->pw_name) + strlen(src->pw_passwd) +
		      strlen(src->pw_gecos) + strlen(src->pw_dir) +
		      strlen(src->pw_shell) + 5;
	char *p = buf;

	if (!pwd || !buf || !result)
		return EINVAL;
	if (buflen < need) {
		*result = 0;
		return ERANGE;
	}
	*pwd = *src;
	pwd->pw_name = p;
	strcpy(p, src->pw_name); p += strlen(p) + 1;
	pwd->pw_passwd = p;
	strcpy(p, src->pw_passwd); p += strlen(p) + 1;
	pwd->pw_gecos = p;
	strcpy(p, src->pw_gecos); p += strlen(p) + 1;
	pwd->pw_dir = p;
	strcpy(p, src->pw_dir); p += strlen(p) + 1;
	pwd->pw_shell = p;
	strcpy(p, src->pw_shell);
	*result = pwd;
	return 0;
}

int getpwnam_r(const char *name, struct passwd *pwd, char *buf, size_t buflen,
	       struct passwd **result)
{
	struct passwd *src = getpwnam(name);
	size_t need;
	char *p = buf;

	if (!pwd || !buf || !result || !name)
		return EINVAL;
	if (!src) {
		*result = 0;
		return ENOENT;
	}
	need = strlen(src->pw_name) + strlen(src->pw_passwd) +
	       strlen(src->pw_gecos) + strlen(src->pw_dir) +
	       strlen(src->pw_shell) + 5;
	if (buflen < need) {
		*result = 0;
		return ERANGE;
	}
	*pwd = *src;
	pwd->pw_name = p;
	strcpy(p, src->pw_name); p += strlen(p) + 1;
	pwd->pw_passwd = p;
	strcpy(p, src->pw_passwd); p += strlen(p) + 1;
	pwd->pw_gecos = p;
	strcpy(p, src->pw_gecos); p += strlen(p) + 1;
	pwd->pw_dir = p;
	strcpy(p, src->pw_dir); p += strlen(p) + 1;
	pwd->pw_shell = p;
	strcpy(p, src->pw_shell);
	*result = pwd;
	return 0;
}

void setpwent(void) {}
void endpwent(void) {}
struct passwd *getpwent(void) { return 0; }

static struct group gr;
static char gr_name[32];
static char gr_passwd[8];
static char *gr_members[2] = { 0, 0 };

static void fill_gr(gid_t gid)
{
	memset(&gr, 0, sizeof(gr));
	strcpy(gr_passwd, "x");
	if (gid == 0)
		strcpy(gr_name, "overlord");
	else if (gid == getgid())
		strcpy(gr_name, "users");
	else
		strcpy(gr_name, "nogroup");
	gr.gr_name = gr_name;
	gr.gr_passwd = gr_passwd;
	gr.gr_gid = gid;
	gr.gr_mem = gr_members;
}

struct group *getgrgid(gid_t gid)
{
	fill_gr(gid);
	return &gr;
}

struct group *getgrnam(const char *name)
{
	if (!name)
		return 0;
	if (strcmp(name, "overlord") == 0)
		return getgrgid(0);
	if (strcmp(name, "users") == 0)
		return getgrgid(getgid());
	if (strcmp(name, "nogroup") == 0)
		return getgrgid((gid_t)65534);
	return 0;
}

int getgrgid_r(gid_t gid, struct group *grp, char *buf, size_t buflen,
	       struct group **result)
{
	struct group *src = getgrgid(gid);
	size_t need;

	if (!grp || !buf || !result)
		return EINVAL;
	need = strlen(src->gr_name) + strlen(src->gr_passwd) + 2;
	if (buflen < need) {
		*result = 0;
		return ERANGE;
	}
	*grp = *src;
	grp->gr_name = buf;
	strcpy(buf, src->gr_name);
	grp->gr_passwd = buf + strlen(buf) + 1;
	strcpy(grp->gr_passwd, src->gr_passwd);
	grp->gr_mem = gr_members;
	*result = grp;
	return 0;
}

int getgrnam_r(const char *name, struct group *grp, char *buf, size_t buflen,
	       struct group **result)
{
	struct group *src = getgrnam(name);

	if (!grp || !buf || !result || !name)
		return EINVAL;
	if (!src) {
		*result = 0;
		return ENOENT;
	}
	return getgrgid_r(src->gr_gid, grp, buf, buflen, result);
}

void setgrent(void) {}
void endgrent(void) {}
struct group *getgrent(void) { return 0; }

int getgrouplist(const char *user, gid_t group, gid_t *groups, int *ngroups)
{
	(void)user;
	if (!ngroups)
		return -1;
	if (!groups || *ngroups < 1) {
		*ngroups = 1;
		return -1;
	}
	groups[0] = group;
	*ngroups = 1;
	return 1;
}
