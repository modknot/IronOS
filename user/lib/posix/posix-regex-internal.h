/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_REGEX_INTERNAL_H
#define _POSIX_REGEX_INTERNAL_H

#include <stddef.h>

#define RE_MAX_GROUPS 10
#define RE_MAX_CAPS (RE_MAX_GROUPS * 2)

enum node_type {
	N_EMPTY, N_CHAR, N_ANY, N_CLASS, N_BOL, N_EOL, N_CONCAT, N_ALT,
	N_REPEAT, N_GROUP
};

struct re_node {
	enum node_type type;
	int ch;
	unsigned char cls[32];
	int negate;
	int min;
	int max; /* -1 = unbounded */
	int group;
	struct re_node *left;
	struct re_node *right;
	struct re_node *sub;
};

struct re_parser {
	const char *p;
	int ere;
	int icase;
	int err;
	int ngroups;
};

struct re_node *parse_alt(struct re_parser *ps);
void free_node(struct re_node *n);

#endif
