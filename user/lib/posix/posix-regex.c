/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <ctype.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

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

static struct re_node *new_node(enum node_type type)
{
	struct re_node *n = calloc(1, sizeof(*n));

	if (n)
		n->type = type;
	return n;
}

static void free_node(struct re_node *n)
{
	if (!n)
		return;
	free_node(n->left);
	free_node(n->right);
	free_node(n->sub);
	free(n);
}

static struct re_node *parse_alt(struct re_parser *ps);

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

static struct re_node *parse_alt(struct re_parser *ps)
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

/* --- NFA compiler --- */

enum inst_op {
	I_CHAR, I_ANY, I_CLASS, I_BOL, I_EOL, I_SAVE, I_SPLIT, I_JMP, I_MATCH
};

struct re_inst {
	int op;
	int ch;
	unsigned char cls[32];
	int negate;
	int x;
	int y;
	int slot;
};

struct re_prog {
	struct re_inst *v;
	int n;
	int cap;
	int err;
};

struct re_frag {
	int start;
	int empty;
	int *outs;
	int nouts;
	int capouts;
};

static int prog_emit(struct re_prog *pr, int op)
{
	if (pr->n >= pr->cap) {
		int nc = pr->cap ? pr->cap * 2 : 32;
		struct re_inst *nv = realloc(pr->v, (size_t)nc * sizeof(*nv));

		if (!nv) {
			pr->err = REG_ESPACE;
			return -1;
		}
		pr->v = nv;
		pr->cap = nc;
	}
	memset(&pr->v[pr->n], 0, sizeof(pr->v[pr->n]));
	pr->v[pr->n].op = op;
	return pr->n++;
}

static int frag_add_out(struct re_frag *f, int idx)
{
	if (f->nouts >= f->capouts) {
		int nc = f->capouts ? f->capouts * 2 : 8;
		int *nv = realloc(f->outs, (size_t)nc * sizeof(int));

		if (!nv)
			return -1;
		f->outs = nv;
		f->capouts = nc;
	}
	f->outs[f->nouts++] = idx;
	return 0;
}

static void frag_free(struct re_frag *f)
{
	free(f->outs);
	f->outs = 0;
	f->nouts = 0;
	f->capouts = 0;
}

static int frag_patch(struct re_prog *pr, struct re_frag *f, int target)
{
	for (int i = 0; i < f->nouts; i++) {
		struct re_inst *in = &pr->v[f->outs[i]];

		if (in->op == I_SPLIT)
			in->y = target;
		else
			in->x = target;
	}
	return 0;
}

static int frag_append(struct re_prog *pr, struct re_frag *acc,
		       struct re_frag *next)
{
	if (next->empty) {
		frag_free(next);
		return 0;
	}
	if (acc->empty) {
		frag_free(acc);
		*acc = *next;
		return 0;
	}
	frag_patch(pr, acc, next->start);
	acc->nouts = 0;
	for (int i = 0; i < next->nouts; i++) {
		if (frag_add_out(acc, next->outs[i]) < 0) {
			pr->err = REG_ESPACE;
			frag_free(next);
			return -1;
		}
	}
	frag_free(next);
	return 0;
}

static struct re_frag gen_node(struct re_prog *pr, struct re_node *n);

static struct re_frag gen_empty(struct re_prog *pr)
{
	struct re_frag f;

	memset(&f, 0, sizeof(f));
	f.empty = 1;
	f.start = pr->n;
	return f;
}

static struct re_frag gen_star(struct re_prog *pr, struct re_node *sub)
{
	struct re_frag f, body;
	int sp, jmp;

	sp = prog_emit(pr, I_SPLIT);
	if (sp < 0)
		return gen_empty(pr);
	memset(&f, 0, sizeof(f));
	f.start = sp;
	pr->v[sp].x = pr->n;
	body = gen_node(pr, sub);
	if (pr->err) {
		frag_free(&body);
		frag_free(&f);
		return gen_empty(pr);
	}
	jmp = prog_emit(pr, I_JMP);
	if (jmp < 0) {
		frag_free(&body);
		frag_free(&f);
		pr->err = REG_ESPACE;
		return gen_empty(pr);
	}
	pr->v[jmp].x = sp;
	frag_patch(pr, &body, jmp);
	frag_free(&body);
	if (frag_add_out(&f, sp) < 0) {
		pr->err = REG_ESPACE;
		frag_free(&f);
	}
	return f;
}

static struct re_frag gen_node(struct re_prog *pr, struct re_node *n)
{
	struct re_frag f;

	memset(&f, 0, sizeof(f));
	if (!n)
		return gen_empty(pr);
	switch (n->type) {
	case N_EMPTY:
		return gen_empty(pr);
	case N_CHAR:
	case N_ANY:
	case N_CLASS:
	case N_BOL:
	case N_EOL: {
		int idx = prog_emit(pr, n->type == N_CHAR ? I_CHAR :
				    n->type == N_ANY ? I_ANY :
				    n->type == N_CLASS ? I_CLASS :
				    n->type == N_BOL ? I_BOL : I_EOL);

		if (idx < 0)
			return gen_empty(pr);
		f.start = idx;
		f.empty = 0;
		pr->v[idx].ch = n->ch;
		if (n->type == N_CLASS) {
			memcpy(pr->v[idx].cls, n->cls, 32);
			pr->v[idx].negate = n->negate;
		}
		return f;
	}
	case N_CONCAT: {
		struct re_frag l = gen_node(pr, n->left);
		struct re_frag r = gen_node(pr, n->right);

		if (pr->err) {
			frag_free(&l);
			frag_free(&r);
			return gen_empty(pr);
		}
		if (frag_append(pr, &l, &r) < 0)
			return gen_empty(pr);
		return l;
	}
	case N_ALT: {
		struct re_frag l, r, jl, jr;
		int sp;

		sp = prog_emit(pr, I_SPLIT);
		if (sp < 0)
			return gen_empty(pr);
		memset(&f, 0, sizeof(f));
		f.start = sp;
		pr->v[sp].x = pr->n;
		l = gen_node(pr, n->left);
		if (pr->err) {
			frag_free(&l);
			return gen_empty(pr);
		}
		memset(&jl, 0, sizeof(jl));
		jl.start = prog_emit(pr, I_JMP);
		if (jl.start < 0) {
			frag_free(&l);
			pr->err = REG_ESPACE;
			return gen_empty(pr);
		}
		frag_patch(pr, &l, jl.start);
		frag_free(&l);
		pr->v[sp].y = pr->n;
		r = gen_node(pr, n->right);
		if (pr->err) {
			frag_free(&r);
			frag_free(&f);
			return gen_empty(pr);
		}
		memset(&jr, 0, sizeof(jr));
		jr.start = prog_emit(pr, I_JMP);
		if (jr.start < 0) {
			frag_free(&r);
			frag_free(&f);
			pr->err = REG_ESPACE;
			return gen_empty(pr);
		}
		frag_patch(pr, &r, jr.start);
		frag_free(&r);
		if (frag_add_out(&f, jl.start) < 0 ||
		    frag_add_out(&f, jr.start) < 0) {
			pr->err = REG_ESPACE;
			frag_free(&f);
		}
		return f;
	}
	case N_GROUP: {
		int s0 = prog_emit(pr, I_SAVE);
		int s1;
		struct re_frag body;

		if (s0 < 0)
			return gen_empty(pr);
		pr->v[s0].slot = (n->group - 1) * 2 + 2;
		body = gen_node(pr, n->sub);
		if (pr->err) {
			frag_free(&body);
			return gen_empty(pr);
		}
		s1 = prog_emit(pr, I_SAVE);
		if (s1 < 0) {
			frag_free(&body);
			return gen_empty(pr);
		}
		frag_patch(pr, &body, s1);
		frag_free(&body);
		pr->v[s1].slot = (n->group - 1) * 2 + 3;
		f.start = s0;
		f.empty = 0;
		return f;
	}
	case N_REPEAT: {
		struct re_frag acc;
		int min = n->min;
		int max = n->max;

		memset(&acc, 0, sizeof(acc));
		acc.empty = 1;
		acc.start = pr->n;
		for (int i = 0; i < min; i++) {
			struct re_frag one = gen_node(pr, n->sub);

			if (pr->err) {
				frag_free(&one);
				frag_free(&acc);
				return gen_empty(pr);
			}
			if (frag_append(pr, &acc, &one) < 0) {
				frag_free(&acc);
				return gen_empty(pr);
			}
		}
		if (max < 0) {
			struct re_frag st = gen_star(pr, n->sub);

			if (pr->err) {
				frag_free(&st);
				frag_free(&acc);
				return gen_empty(pr);
			}
			if (frag_append(pr, &acc, &st) < 0) {
				frag_free(&acc);
				return gen_empty(pr);
			}
		} else {
			/* Greedy: all optional copies are independent. */
			for (int i = min; i < max; i++) {
				struct re_frag sub;
				struct re_frag q;
				int sp;

				sp = prog_emit(pr, I_SPLIT);
				if (sp < 0) {
					frag_free(&acc);
					pr->err = REG_ESPACE;
					return gen_empty(pr);
				}
				memset(&q, 0, sizeof(q));
				q.start = sp;
				pr->v[sp].x = pr->n;
				sub = gen_node(pr, n->sub);
				if (pr->err) {
					frag_free(&sub);
					frag_free(&acc);
					return gen_empty(pr);
				}
				if (frag_append(pr, &q, &sub) < 0) {
					frag_free(&q);
					frag_free(&acc);
					pr->err = REG_ESPACE;
					return gen_empty(pr);
				}
				if (frag_add_out(&q, sp) < 0) {
					pr->err = REG_ESPACE;
					frag_free(&q);
					frag_free(&acc);
					return gen_empty(pr);
				}
				if (frag_append(pr, &acc, &q) < 0) {
					frag_free(&acc);
					return gen_empty(pr);
				}
			}
		}
		if (acc.empty) {
			acc.empty = 0;
			acc.start = pr->n;
		}
		return acc;
	}
	}
	return gen_empty(pr);
}

static int build_prog(struct re_prog *pr, struct re_node *ast, int *out_start)
{
	struct re_frag body;
	int s0, s1, m;

	s0 = prog_emit(pr, I_SAVE);
	if (s0 < 0)
		return -1;
	pr->v[s0].slot = 0;
	body = gen_node(pr, ast);
	if (pr->err) {
		frag_free(&body);
		return -1;
	}
	s1 = prog_emit(pr, I_SAVE);
	if (s1 < 0) {
		frag_free(&body);
		pr->err = REG_ESPACE;
		return -1;
	}
	pr->v[s1].slot = 1;
	m = prog_emit(pr, I_MATCH);
	if (m < 0) {
		frag_free(&body);
		pr->err = REG_ESPACE;
		return -1;
	}
	frag_patch(pr, &body, s1);
	frag_free(&body);
	*out_start = s0;
	return 0;
}

struct re_compiled {
	struct re_prog pr;
	int start;
};

/* --- NFA execution --- */

struct re_thread {
	int pc;
	int caps[RE_MAX_CAPS];
};

struct re_run {
	struct re_prog *pr;
	int start_pc;
	const unsigned char *str;
	int len;
	int icase;
	int newline;
	int notbol;
	int noteol;
	int *seen;
	int gen;
	int oom;
	struct re_thread *list;
	int nlist;
	int maxlist;
};

static int thread_add(struct re_run *r, int pc, const int caps[RE_MAX_CAPS],
		      int pos)
{
	struct re_inst *in;
	struct re_thread *t;
	int mycaps[RE_MAX_CAPS];

again:
	if (pc < 0 || pc >= r->pr->n)
		return 0;
	if (r->seen[pc] == r->gen)
		return 0;
	r->seen[pc] = r->gen;
	in = &r->pr->v[pc];
	switch (in->op) {
	case I_JMP:
		pc = in->x;
		goto again;
	case I_SPLIT:
		thread_add(r, in->x, caps, pos);
		pc = in->y;
		goto again;
	case I_SAVE:
		memcpy(mycaps, caps, sizeof(mycaps));
		mycaps[in->slot] = pos;
		if (in->slot == 1 || 1) {
			/* Fall through to next instruction. */
			caps = mycaps;
			pc = pc + 1;
			goto again;
		}
		break;
	case I_BOL:
		if (pos == 0) {
			if (r->notbol && pos == 0)
				return 0;
			pc++;
			goto again;
		}
		if (r->newline && r->str[pos - 1] == '\n') {
			pc++;
			goto again;
		}
		return 0;
	case I_EOL:
		if (pos == r->len) {
			if (r->noteol && pos == r->len)
				return 0;
			pc++;
			goto again;
		}
		if (r->newline && r->str[pos] == '\n') {
			pc++;
			goto again;
		}
		return 0;
	default:
		break;
	}
	if (r->nlist >= r->maxlist)
		return 0;
	t = &r->list[r->nlist++];
	t->pc = pc;
	memcpy(t->caps, caps, sizeof(t->caps));
	return 0;
}

static int char_matches(struct re_run *r, struct re_inst *in, unsigned char ch)
{
	if (in->op == I_ANY) {
		if (r->newline && ch == '\n')
			return 0;
		return 1;
	}
	if (in->op == I_CHAR) {
		if (r->icase)
			return tolower(ch) == tolower((unsigned char)in->ch);
		return ch == (unsigned char)in->ch;
	}
	if (in->op == I_CLASS) {
		int hit = (in->cls[ch >> 3] >> (ch & 7)) & 1;

		if (r->icase && !hit) {
			int lo = tolower(ch), up = toupper(ch);

			hit = ((in->cls[lo >> 3] >> (lo & 7)) & 1) ||
			      ((in->cls[up >> 3] >> (up & 7)) & 1);
		}
		if (r->newline && ch == '\n' && in->negate)
			return 0;
		return in->negate ? !hit : hit;
	}
	return 0;
}

static int run_from(struct re_run *r, int start, int *best_caps)
{
	struct re_thread *cur, *next;
	int ncur = 0, nnext = 0;
	int caps[RE_MAX_CAPS];
	int best_end = -1;
	int left = r->pr->n + 1;

	cur = malloc((size_t)(left) * sizeof(*cur));
	next = malloc((size_t)(left) * sizeof(*next));
	if (!cur || !next) {
		free(cur);
		free(next);
		r->oom = 1;
		return -1;
	}
	r->list = cur;
	r->nlist = 0;
	r->maxlist = left;
	for (int i = 0; i < RE_MAX_CAPS; i++)
		caps[i] = -1;
	r->gen++;
	thread_add(r, r->start_pc, caps, start);
	ncur = r->nlist;
	int pos = start;

	while (ncur > 0 && pos <= r->len) {
		nnext = 0;
		r->gen++;
		for (int i = 0; i < ncur; i++) {
			struct re_inst *in = &r->pr->v[cur[i].pc];

			if (in->op == I_MATCH) {
				if (pos > best_end) {
					best_end = pos;
					memcpy(best_caps, cur[i].caps,
					       sizeof(cur[i].caps));
				}
				continue;
			}
			if (pos >= r->len)
				continue;
			if (char_matches(r, in, r->str[pos])) {
				r->list = next;
				r->maxlist = left;
				r->nlist = nnext;
				thread_add(r, cur[i].pc + 1, cur[i].caps,
					   pos + 1);
				nnext = r->nlist;
			}
		}
		{
			struct re_thread *tmp = cur;

			cur = next;
			next = tmp;
		}
		ncur = nnext;
		pos++;
		if (best_end >= 0 && ncur == 0)
			break;
	}
	free(cur);
	free(next);
	r->list = 0;
	return best_end;
}

int regcomp(regex_t *preg, const char *regex, int cflags)
{
	struct re_parser ps;
	struct re_node *ast;
	struct re_prog pr;
	int start = 0;

	if (!preg || !regex)
		return REG_BADPAT;
	memset(preg, 0, sizeof(*preg));
	if (cflags & ~(REG_EXTENDED | REG_ICASE | REG_NOSUB | REG_NEWLINE))
		return REG_BADPAT;
	memset(&ps, 0, sizeof(ps));
	ps.p = regex;
	ps.ere = !!(cflags & REG_EXTENDED);
	ps.icase = !!(cflags & REG_ICASE);
	ast = parse_alt(&ps);
	if (!ps.err && *ps.p)
		ps.err = REG_EPAREN;
	if (ps.err) {
		free_node(ast);
		preg->re_error = ps.err;
		return ps.err;
	}
	memset(&pr, 0, sizeof(pr));
	if (build_prog(&pr, ast, &start) < 0 || pr.err) {
		int e = pr.err ? pr.err : REG_ESPACE;

		free(pr.v);
		free_node(ast);
		preg->re_error = e;
		return e;
	}
	struct re_compiled *c = malloc(sizeof(*c));

	if (!c) {
		free(pr.v);
		free_node(ast);
		preg->re_error = REG_ESPACE;
		return REG_ESPACE;
	}
	c->pr = pr;
	c->start = start;
	preg->re_ast = c;
	preg->re_nsub = (size_t)ps.ngroups;
	preg->re_flags = cflags;
	/* AST is not needed after compilation. */
	free_node(ast);
	return 0;
}

int regexec(const regex_t *preg, const char *string, size_t nmatch,
	    regmatch_t pmatch[], int eflags)
{
	struct re_compiled *c;
	struct re_run r;
	int caps[RE_MAX_CAPS];
	int start = 0;
	int len;
	int best_start = -1, best_end = -1;
	int best_caps[RE_MAX_CAPS];
	int rc = REG_NOMATCH;

	if (!preg || !preg->re_ast || !string)
		return REG_NOMATCH;
	c = (struct re_compiled *)preg->re_ast;
	len = (int)strlen(string);
	if (eflags & REG_STARTEND) {
		if (!pmatch || nmatch == 0)
			return REG_NOMATCH;
		start = pmatch[0].rm_so;
		len = pmatch[0].rm_eo;
		if (start < 0 || len < start || len > (int)strlen(string))
			return REG_NOMATCH;
	}
	memset(&r, 0, sizeof(r));
	r.pr = &c->pr;
	r.start_pc = c->start;
	r.str = (const unsigned char *)string;
	r.len = len;
	r.icase = !!(preg->re_flags & REG_ICASE);
	r.newline = !!(preg->re_flags & REG_NEWLINE);
	r.notbol = !!(eflags & REG_NOTBOL);
	r.noteol = !!(eflags & REG_NOTEOL);
	r.seen = calloc((size_t)(c->pr.n + 1), sizeof(int));
	if (!r.seen)
		return REG_ESPACE;
	for (int s = start; s <= len; s++) {
		int e = run_from(&r, s, best_caps);

		if (e < 0 && r.oom) {
			free(r.seen);
			return REG_ESPACE;
		}
		if (e >= 0) {
			best_start = s;
			best_end = e;
			break;
		}
	}
	free(r.seen);
	if (best_start < 0)
		return rc;
	caps[0] = best_start;
	caps[1] = best_end;
	memcpy(caps, best_caps, sizeof(caps));
	caps[0] = best_start;
	caps[1] = best_end;
	if (!(preg->re_flags & REG_NOSUB)) {
		for (size_t i = 0; i < nmatch; i++) {
			if (i * 2 + 1 < RE_MAX_CAPS) {
				pmatch[i].rm_so = caps[i * 2];
				pmatch[i].rm_eo = caps[i * 2 + 1];
			} else {
				pmatch[i].rm_so = -1;
				pmatch[i].rm_eo = -1;
			}
		}
	}
	return 0;
}

void regfree(regex_t *preg)
{
	if (!preg || !preg->re_ast)
		return;
	{
		struct re_compiled *c = preg->re_ast;

		free(c->pr.v);
		free(c);
	}
	preg->re_ast = 0;
	preg->re_nsub = 0;
}

size_t regerror(int errcode, const regex_t *preg, char *errbuf,
		size_t errbuf_size)
{
	static const char *msgs[] = {
		"Success", "No match", "Invalid regular expression",
		"Invalid collation character", "Invalid character class name",
		"Trailing backslash", "Invalid back reference",
		"Unmatched [ or [^", "Unmatched ( or \\(",
		"Unmatched \\{", "Invalid content of \\{\\}",
		"Invalid range end", "Memory exhausted", "Invalid preceding regular expression"
	};
	const char *msg = "Unknown error";

	if (errcode >= 0 && errcode < (int)(sizeof(msgs) / sizeof(msgs[0])))
		msg = msgs[errcode];
	(void)preg;
	if (errbuf && errbuf_size) {
		size_t n = strlen(msg);

		if (n >= errbuf_size)
			n = errbuf_size - 1;
		memcpy(errbuf, msg, n);
		errbuf[n] = '\0';
		return n + 1;
	}
	return strlen(msg) + 1;
}
