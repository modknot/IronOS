/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-regex-internal.h"
#include <ctype.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

static struct re_node *new_node(enum node_type type)
{
	struct re_node *n = calloc(1, sizeof(*n));

	if (n)
		n->type = type;
	return n;
}

void free_node(struct re_node *n)
{
	if (!n)
		return;
	free_node(n->left);
	free_node(n->right);
	free_node(n->sub);
	free(n);
}

static int set_class_char(unsigned char cls[32], int c, int icase)
{
	if (c < 0 || c > 255)
		return -1;
	cls[c >> 3] |= (unsigned char)(1U << (c & 7));
	if (icase) {
		int lo = tolower(c);
		int up = toupper(c);

		cls[lo >> 3] |= (unsigned char)(1U << (lo & 7));
		cls[up >> 3] |= (unsigned char)(1U << (up & 7));
	}
	return 0;
}

static int class_named(const char *name, size_t len, unsigned char cls[32],
		       int icase)
{
	static const char *names[] = {
		"alnum", "alpha", "blank", "cntrl", "digit", "graph",
		"lower", "print", "punct", "space", "upper", "xdigit", 0
	};
	int id = -1;

	for (int i = 0; names[i]; i++) {
		if (strlen(names[i]) == len && memcmp(names[i], name, len) == 0) {
			id = i;
			break;
		}
	}
	if (id < 0)
		return -1;
	for (int c = 0; c < 256; c++) {
		int hit = 0;

		switch (id) {
		case 0: hit = isalnum(c); break;
		case 1: hit = isalpha(c); break;
		case 2: hit = c == ' ' || c == '\t'; break;
		case 3: hit = iscntrl(c); break;
		case 4: hit = isdigit(c); break;
		case 5: hit = isgraph(c); break;
		case 6: hit = islower(c); break;
		case 7: hit = isprint(c); break;
		case 8: hit = ispunct(c); break;
		case 9: hit = isspace(c); break;
		case 10: hit = isupper(c); break;
		case 11: hit = isxdigit(c); break;
		}
		if (hit) {
			if (icase && (id == 6 || id == 10)) {
				int lo = tolower(c), up = toupper(c);

				cls[lo >> 3] |= (unsigned char)(1U << (lo & 7));
				cls[up >> 3] |= (unsigned char)(1U << (up & 7));
			} else {
				set_class_char(cls, c, 0);
			}
		}
	}
	return 0;
}

static struct re_node *parse_class(struct re_parser *ps)
{
	struct re_node *n = new_node(N_CLASS);
	const char *p = ps->p + 1;
	int first = 1;

	if (!n) {
		ps->err = REG_ESPACE;
		return 0;
	}
	if (*p == '^') {
		n->negate = 1;
		p++;
	}
	while (*p && (*p != ']' || first)) {
		int c;
		first = 0;
		if (*p == '[' && p[1] == ':') {
			const char *end = p + 2;

			while (*end && !(end[0] == ':' && end[1] == ']'))
				end++;
			if (!*end || class_named(p + 2, (size_t)(end - p - 2),
						 n->cls, ps->icase) < 0) {
				ps->err = REG_ECTYPE;
				free_node(n);
				return 0;
			}
			p = end + 2;
			continue;
		}
		c = (unsigned char)*p++;
		if (*p == '-' && p[1] && p[1] != ']') {
			int hi;

			p++;
			hi = (unsigned char)*p++;
			if (hi < c) {
				ps->err = REG_ERANGE;
				free_node(n);
				return 0;
			}
			for (int x = c; x <= hi; x++)
				set_class_char(n->cls, x, ps->icase);
		} else {
			set_class_char(n->cls, c, ps->icase);
		}
	}
	if (*p != ']') {
		ps->err = REG_EBRACK;
		free_node(n);
		return 0;
	}
	ps->p = p + 1;
	return n;
}

static struct re_node *parse_atom(struct re_parser *ps, int at_start)
{
	char c = *ps->p;

	if (!c)
		return 0;
	if (ps->ere && c == '(') {
		struct re_node *g = new_node(N_GROUP);

		if (!g) {
			ps->err = REG_ESPACE;
			return 0;
		}
		if (ps->ngroups + 1 >= RE_MAX_GROUPS) {
			ps->err = REG_ESUBREG;
			free_node(g);
			return 0;
		}
		g->group = ++ps->ngroups;
		ps->p++;
		g->sub = parse_alt(ps);
		if (ps->err) {
			free_node(g);
			return 0;
		}
		if (*ps->p != ')') {
			ps->err = REG_EPAREN;
			free_node(g);
			return 0;
		}
		ps->p++;
		return g;
	}
	if (!ps->ere && c == '\\' && ps->p[1] == '(') {
		struct re_node *g = new_node(N_GROUP);

		if (!g) {
			ps->err = REG_ESPACE;
			return 0;
		}
		if (ps->ngroups + 1 >= RE_MAX_GROUPS) {
			ps->err = REG_ESUBREG;
			free_node(g);
			return 0;
		}
		g->group = ++ps->ngroups;
		ps->p += 2;
		g->sub = parse_alt(ps);
		if (ps->err) {
			free_node(g);
			return 0;
		}
		if (ps->p[0] != '\\' || ps->p[1] != ')') {
			ps->err = REG_EPAREN;
			free_node(g);
			return 0;
		}
		ps->p += 2;
		return g;
	}
	if (c == '[')
		return parse_class(ps);
	if (c == '.') {
		ps->p++;
		return new_node(N_ANY);
	}
	if (c == '^' && at_start) {
		ps->p++;
		return new_node(N_BOL);
	}
	if (c == '*' || (ps->ere && (c == '+' || c == '?'))) {
		ps->err = REG_BADRPT;
		return 0;
	}
	if (c == '\\') {
		ps->p++;
		if (!*ps->p) {
			ps->err = REG_EESCAPE;
			return 0;
		}
		if (!ps->ere && *ps->p >= '1' && *ps->p <= '9') {
			int v = *ps->p - '0';

			ps->p++;
			if (v > ps->ngroups) {
				ps->err = REG_ESUBREG;
				return 0;
			}
		}
		c = *ps->p++;
	} else {
		ps->p++;
	}
	{
		struct re_node *n = new_node(N_CHAR);

		if (!n) {
			ps->err = REG_ESPACE;
			return 0;
		}
		n->ch = (unsigned char)c;
		return n;
	}
}

static int parse_bounds(struct re_parser *ps, int *min, int *max)
{
	const char *p = ps->p;
	int lo = 0, hi = 0;
	int has_lo = 0, has_comma = 0, has_hi = 0;

	while (*p >= '0' && *p <= '9') {
		lo = lo * 10 + (*p - '0');
		has_lo = 1;
		if (lo > 255) {
			ps->err = REG_BADBR;
			return -1;
		}
		p++;
	}
	if (!has_lo) {
		ps->err = REG_BADBR;
		return -1;
	}
	if (*p == ',') {
		has_comma = 1;
		p++;
		while (*p >= '0' && *p <= '9') {
			hi = hi * 10 + (*p - '0');
			has_hi = 1;
			if (hi > 255) {
				ps->err = REG_BADBR;
				return -1;
			}
			p++;
		}
	}
	if (!ps->ere) {
		if (p[0] != '\\' || p[1] != '}') {
			ps->err = REG_EBRACE;
			return -1;
		}
		p += 2;
	} else {
		if (*p != '}') {
			ps->err = REG_EBRACE;
			return -1;
		}
		p++;
	}
	if (!has_comma) {
		*max = lo;
	} else if (!has_hi) {
		*max = -1;
	} else {
		if (hi < lo) {
			ps->err = REG_BADBR;
			return -1;
		}
		*max = hi;
	}
	*min = lo;
	ps->p = p;
	return 0;
}

static struct re_node *parse_concat(struct re_parser *ps)
{
	struct re_node *head = 0, *tail = 0;
	int first = 1;
	int count = 0;

	while (*ps->p) {
		struct re_node *atom, *rep;
		int quant = 0;
		int min = 1, max = 1;
		char c = *ps->p;

		if (ps->ere) {
			if (c == '|' || c == ')')
				break;
		} else {
			if (c == '\\' && (ps->p[1] == '|' || ps->p[1] == ')'))
				break;
		}
		if (c == '$') {
			const char *next = ps->p + 1;
			int end = !*next;

			if (ps->ere) {
				if (*next == '|' || *next == ')')
					end = 1;
			} else if (next[0] == '\\' &&
				   (next[1] == '|' || next[1] == ')')) {
				end = 1;
			}
			if (end) {
				atom = new_node(N_EOL);
				ps->p++;
				rep = atom;
				quant = 0;
				goto quant_done;
			}
		}
		atom = parse_atom(ps, first);
		if (ps->err) {
			free_node(head);
			return 0;
		}
		if (!atom)
			break;
		rep = atom;
		for (;;) {
			if (ps->ere) {
				if (*ps->p == '*') {
					quant = 1; min = 0; max = -1; ps->p++;
				} else if (*ps->p == '+') {
					quant = 2; min = 1; max = -1; ps->p++;
				} else if (*ps->p == '?') {
					quant = 3; min = 0; max = 1; ps->p++;
				} else if (*ps->p == '{') {
					ps->p++;
					if (parse_bounds(ps, &min, &max) < 0) {
						free_node(rep);
						free_node(head);
						return 0;
					}
					quant = 4;
				} else {
					break;
				}
			} else {
				if (*ps->p == '*') {
					quant = 1; min = 0; max = -1; ps->p++;
				} else if (ps->p[0] == '\\' && ps->p[1] == '+') {
					quant = 2; min = 1; max = -1; ps->p += 2;
				} else if (ps->p[0] == '\\' && ps->p[1] == '?') {
					quant = 3; min = 0; max = 1; ps->p += 2;
				} else if (ps->p[0] == '\\' && ps->p[1] == '{') {
					ps->p += 2;
					if (parse_bounds(ps, &min, &max) < 0) {
						free_node(rep);
						free_node(head);
						return 0;
					}
					quant = 4;
				} else {
					break;
				}
			}
			{
				struct re_node *q = new_node(N_REPEAT);

				if (!q) {
					ps->err = REG_ESPACE;
					free_node(rep);
					free_node(head);
					return 0;
				}
				q->min = min;
				q->max = max;
				if (quant <= 1 && quant == 1) {
					q->min = 0;
					q->max = -1;
				}
				q->sub = rep;
				rep = q;
			}
		}
quant_done:
		first = 0;
		(void)quant;
		if (!head) {
			head = tail = rep;
		} else if (rep) {
			struct re_node *cat = new_node(N_CONCAT);

			if (!cat) {
				ps->err = REG_ESPACE;
				free_node(head);
				free_node(rep);
				return 0;
			}
			/* Build a balanced concat on the right to avoid deep chains. */
			cat->left = tail;
			cat->right = rep;
			if (tail == head) {
				head = tail = cat;
			} else {
				/* Append by wrapping existing tree on the left is
				 * quadratic but patterns in build scripts are short.
				 */
				cat->left = head;
				cat->right = rep;
				head = tail = cat;
			}
		}
		count++;
	}
	if (!head) {
		head = new_node(N_EMPTY);
		if (!head) {
			ps->err = REG_ESPACE;
			return 0;
		}
	}
	return head;
}

struct re_node *parse_alt(struct re_parser *ps)
{
	struct re_node *left = parse_concat(ps);

	if (ps->err)
		return 0;
	while ((ps->ere && *ps->p == '|') ||
	       (!ps->ere && ps->p[0] == '\\' && ps->p[1] == '|')) {
		struct re_node *right;
		struct re_node *alt;

		ps->p += ps->ere ? 1 : 2;
		right = parse_concat(ps);
		if (ps->err) {
			free_node(left);
			return 0;
		}
		alt = new_node(N_ALT);
		if (!alt) {
			ps->err = REG_ESPACE;
			free_node(left);
			free_node(right);
			return 0;
		}
		alt->left = left;
		alt->right = right;
		left = alt;
	}
	return left;
}
