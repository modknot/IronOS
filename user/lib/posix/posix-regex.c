/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-regex-internal.h"
#include <ctype.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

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
