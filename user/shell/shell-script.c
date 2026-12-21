/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/memory.h>
#include <ironos/io/print.h>
#include <ironos/io/string.h>

#include "shell.h"

#define SCRIPT_MAX_LEN 65536
#define SCRIPT_MAX_LINES 1024
#define SHELL_VAR_MAX 24
#define SHELL_VAR_NAME 24
#define SHELL_VAR_VAL 96

struct shell_var {
	char name[SHELL_VAR_NAME];
	char value[SHELL_VAR_VAL];
	int used;
};

static struct shell_var shell_vars[SHELL_VAR_MAX];

static int var_name_char(char c, int first)
{
	if (c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
		return 1;
	return !first && c >= '0' && c <= '9';
}

static const char *shell_var_get(const char *name, size_t len)
{
	int i;

	for (i = 0; i < SHELL_VAR_MAX; i++)
		if (shell_vars[i].used && strlen(shell_vars[i].name) == len &&
		    !strncmp(shell_vars[i].name, name, len))
			return shell_vars[i].value;
	return "";
}

static void shell_var_set_n(const char *name, size_t len, const char *value)
{
	int i;
	int free_slot = -1;

	if (!len || len >= SHELL_VAR_NAME)
		return;
	for (i = 0; i < SHELL_VAR_MAX; i++) {
		if (!shell_vars[i].used) {
			if (free_slot < 0)
				free_slot = i;
			continue;
		}
		if (strlen(shell_vars[i].name) == len &&
		    !strncmp(shell_vars[i].name, name, len)) {
			strncpy(shell_vars[i].value, value ? value : "",
				SHELL_VAR_VAL - 1);
			shell_vars[i].value[SHELL_VAR_VAL - 1] = '\0';
			return;
		}
	}
	if (free_slot < 0)
		return;
	memset(&shell_vars[free_slot], 0, sizeof(shell_vars[free_slot]));
	memcpy(shell_vars[free_slot].name, name, len);
	shell_vars[free_slot].name[len] = '\0';
	strncpy(shell_vars[free_slot].value, value ? value : "",
		SHELL_VAR_VAL - 1);
	shell_vars[free_slot].used = 1;
}

static void shell_var_unset(const char *name, size_t len)
{
	int i;

	for (i = 0; i < SHELL_VAR_MAX; i++)
		if (shell_vars[i].used && strlen(shell_vars[i].name) == len &&
		    !strncmp(shell_vars[i].name, name, len))
			shell_vars[i].used = 0;
}

static int expand_append(char *out, size_t size, size_t *used, char c)
{
	if (*used + 1 >= size)
		return -E2BIG;
	out[(*used)++] = c;
	out[*used] = '\0';
	return 0;
}

static int expand_append_str(char *out, size_t size, size_t *used, const char *s)
{
	while (*s)
		if (expand_append(out, size, used, *s++))
			return -E2BIG;
	return 0;
}

static int shell_expand_line(const char *in, char *out, size_t size)
{
	size_t used = 0;
	int quote = 0;

	out[0] = '\0';
	while (*in) {
		char c = *in++;

		if (quote == '\'') {
			if (expand_append(out, size, &used, c))
				return -E2BIG;
			if (c == '\'')
				quote = 0;
			continue;
		}
		if (c == '\\' && *in) {
			if (expand_append(out, size, &used, c) ||
			    expand_append(out, size, &used, *in++))
				return -E2BIG;
			continue;
		}
		if (c == '\'') {
			quote = '\'';
			if (expand_append(out, size, &used, c))
				return -E2BIG;
			continue;
		}
		if (c == '"') {
			quote = quote == '"' ? 0 : '"';
			if (expand_append(out, size, &used, c))
				return -E2BIG;
			continue;
		}
		if (c != '$') {
			if (expand_append(out, size, &used, c))
				return -E2BIG;
			continue;
		}
		if (*in == '?') {
			char num[16];

			in++;
			snprintf(num, sizeof(num), "%d", shell_last_status);
			if (expand_append_str(out, size, &used, num))
				return -E2BIG;
			continue;
		}
		if (*in == '{') {
			const char *p = ++in;
			const char *name = p;

			while (*p && *p != '}')
				p++;
			if (*p == '}') {
				if (p > name && !var_name_char(*name, 1)) {
					if (expand_append_str(out, size, &used, "$"))
						return -E2BIG;
					continue;
				}
				if (expand_append_str(out, size, &used,
						      shell_var_get(name, (size_t)(p - name))))
					return -E2BIG;
				in = p + 1;
				continue;
			}
			if (expand_append(out, size, &used, '$'))
				return -E2BIG;
			continue;
		}
		if (var_name_char(*in, 1)) {
			const char *name = in;

			while (var_name_char(*in, 0))
				in++;
			if (expand_append_str(out, size, &used,
					      shell_var_get(name, (size_t)(in - name))))
				return -E2BIG;
			continue;
		}
		if (expand_append(out, size, &used, '$'))
			return -E2BIG;
		if (*in && expand_append(out, size, &used, *in++))
			return -E2BIG;
	}
	return 0;
}

/* Returns 1 when the line was a variable assignment or unset, 0 for a command. */
int shell_prepare_line(const char *line, char *out, size_t size)
{
	const char *p = line;
	const char *name;
	const char *eq;
	const char *rhs;
	char value[SHELL_VAR_VAL];
	size_t len;

	while (*p == ' ' || *p == '\t')
		p++;
	if (!strncmp(p, "export ", 7)) {
		p += 7;
		while (*p == ' ' || *p == '\t')
			p++;
	}
	if (!strncmp(p, "unset ", 6)) {
		const char *n = p + 6;

		while (*n == ' ' || *n == '\t')
			n++;
		name = n;
		while (var_name_char(*n, n == name))
			n++;
		while (*n == ' ' || *n == '\t')
			n++;
		if (n > name && !*n) {
			const char *e = name;

			while (e < n && var_name_char(*e, e == name))
				e++;
			shell_var_unset(name, (size_t)(e - name));
			return 1;
		}
	}
	name = p;
	if (!var_name_char(*name, 1))
		return 0;
	while (var_name_char(*name, name == p))
		name++;
	if (*name != '=') {
		if (shell_expand_line(line, out, size) < 0)
			return -E2BIG;
		return 0;
	}
	eq = name;
	rhs = eq + 1;
	if (shell_expand_line(rhs, value, sizeof(value)) < 0)
		return -E2BIG;
	len = (size_t)(eq - p);
	while (eq > p && (eq[-1] == ' ' || eq[-1] == '\t'))
		len--;
	shell_var_set_n(p, len, value);
	return 1;
}

int shell_cmd_test(int argc, char **argv)
{
	int negate = 0;

	if (argc > 1 && !strcmp(argv[0], "[")) {
		if (strcmp(argv[argc - 1], "]")) {
			shell_last_status = 2;
			return 2;
		}
		argc--;
	}
	if (argc > 1 && !strcmp(argv[1], "!")) {
		negate = 1;
		argc--;
		argv++;
	}
	if (argc == 1) {
		shell_last_status = argv[0] && argv[0][0] ? 0 : 1;
	} else if (argc == 2) {
		const char *op = argv[0];
		const char *arg = argv[1];
		struct io_node *node;

		if (!strcmp(op, "-n"))
			shell_last_status = arg[0] ? 0 : 1;
		else if (!strcmp(op, "-z"))
			shell_last_status = arg[0] ? 1 : 0;
		else if (!strcmp(op, "-e") || !strcmp(op, "-f") ||
			 !strcmp(op, "-d")) {
			node = io_fs_lookup(arg, shell_cwd);
			if (!node)
				shell_last_status = 1;
			else if (!strcmp(op, "-f"))
				shell_last_status = IO_IS_FILE(node->mode) ? 0 : 1;
			else if (!strcmp(op, "-d"))
				shell_last_status = IO_IS_DIR(node->mode) ? 0 : 1;
			else
				shell_last_status = 0;
		} else {
			shell_last_status = 2;
		}
	} else if (argc == 3) {
		const char *a = argv[0];
		const char *op = argv[1];
		const char *b = argv[2];

		if (!strcmp(op, "=") || !strcmp(op, "=="))
			shell_last_status = strcmp(a, b) ? 1 : 0;
		else if (!strcmp(op, "!="))
			shell_last_status = strcmp(a, b) ? 0 : 1;
		else if (!strcmp(op, "-eq") || !strcmp(op, "-ne") ||
			 !strcmp(op, "-lt") || !strcmp(op, "-le") ||
			 !strcmp(op, "-gt") || !strcmp(op, "-ge")) {
			u32 x, y;

			if (shell_parse_uint(a, &x) < 0 ||
			    shell_parse_uint(b, &y) < 0)
				shell_last_status = 2;
			else if (!strcmp(op, "-eq"))
				shell_last_status = x == y ? 0 : 1;
			else if (!strcmp(op, "-ne"))
				shell_last_status = x != y ? 0 : 1;
			else if (!strcmp(op, "-lt"))
				shell_last_status = x < y ? 0 : 1;
			else if (!strcmp(op, "-le"))
				shell_last_status = x <= y ? 0 : 1;
			else if (!strcmp(op, "-gt"))
				shell_last_status = x > y ? 0 : 1;
			else
				shell_last_status = x >= y ? 0 : 1;
		} else {
			shell_last_status = 2;
		}
	} else {
		shell_last_status = 2;
	}
	if (negate && shell_last_status < 2)
		shell_last_status = shell_last_status ? 0 : 1;
	return (int)shell_last_status;
}

static const char *line_word(const char *line, const char **rest)
{
	static char word[24];
	size_t n = 0;
	const char *p = line;

	while (*p == ' ' || *p == '\t')
		p++;
	while (*p && *p != ' ' && *p != '\t' && *p != ';' && n + 1 < sizeof(word))
		word[n++] = *p++;
	word[n] = '\0';
	while (*p == ' ' || *p == '\t')
		p++;
	if (rest)
		*rest = p;
	return word;
}

static int run_line(char *line, int depth);

enum {
	STOP_NONE = 0,
	STOP_DONE,
	STOP_FI,
	STOP_ELIF,
	STOP_ELSE,
};

struct stop_set {
	int done;
	int fi;
	int elif;
	int else_;
};

static int stop_match(const char *w, const struct stop_set *stops)
{
	if (stops->fi && !strcmp(w, "fi"))
		return STOP_FI;
	if (stops->done && !strcmp(w, "done"))
		return STOP_DONE;
	if (stops->elif && !strcmp(w, "elif"))
		return STOP_ELIF;
	if (stops->else_ && !strcmp(w, "else"))
		return STOP_ELSE;
	return STOP_NONE;
}

static int skip_branch(char **lines, int count, int *pc,
		       const struct stop_set *stops)
{
	int depth = 0;

	while (*pc < count) {
		const char *rest;
		const char *w = line_word(lines[*pc], &rest);
		int hit;

		(void)rest;
		if (!strcmp(w, "if") || !strcmp(w, "while") ||
		    !strcmp(w, "for")) {
			depth++;
		} else if (!strcmp(w, "fi") || !strcmp(w, "done")) {
			if (!depth) {
				hit = stop_match(w, stops);
				if (hit)
					return hit;
			} else {
				depth--;
			}
		} else if (!depth && (hit = stop_match(w, stops))) {
			return hit;
		}
		(*pc)++;
	}
	return STOP_NONE;
}

static int eval_condition(const char *text, int depth)
{
	char work[SHELL_LINE_MAX + 1];

	strncpy(work, text, SHELL_LINE_MAX);
	work[SHELL_LINE_MAX] = '\0';
	if (!work[0])
		return 1;
	if (run_line(work, depth) < 0)
		return 1;
	return shell_last_status == 0;
}

static void skip_done(char **lines, int count, int *pc)
{
	struct stop_set stops = { .done = 1 };

	(void)skip_branch(lines, count, pc, &stops);
	if (*pc < count && !strcmp(line_word(lines[*pc], 0), "done"))
		(*pc)++;
}

static void skip_fi(char **lines, int count, int *pc)
{
	struct stop_set stops = { .fi = 1 };

	(void)skip_branch(lines, count, pc, &stops);
	if (*pc < count && !strcmp(line_word(lines[*pc], 0), "fi"))
		(*pc)++;
}

static int run_block(char **lines, int count, int *pc,
		     const struct stop_set *stops, int depth);

static int script_if(const char *cond, char **lines, int count, int *pc,
		     int depth)
{
	int ok = eval_condition(cond, depth);
	struct stop_set stops = { .fi = 1, .elif = 1, .else_ = 1 };

	for (;;) {
		int stop;

		if (!ok) {
			stop = skip_branch(lines, count, pc, &stops);
			if (stop == STOP_ELIF) {
				const char *rest;
				const char *w = line_word(lines[*pc], &rest);

				(void)w;
				(*pc)++;
				ok = eval_condition(rest, depth);
				continue;
			}
			if (stop == STOP_ELSE) {
				(*pc)++;
				if (run_block(lines, count, pc, &stops, depth + 1) != STOP_FI)
					; /* caller continues at EOF */
				if (*pc < count && !strcmp(line_word(lines[*pc], 0), "fi"))
					(*pc)++;
				return 0;
			}
			if (stop == STOP_FI)
				(*pc)++;
			return 0;
		}
		stop = run_block(lines, count, pc, &stops, depth + 1);
		if (stop == STOP_FI) {
			(*pc)++;
			return 0;
		}
		if (stop == STOP_ELIF || stop == STOP_ELSE) {
			skip_fi(lines, count, pc);
			return 0;
		}
		return 0;
	}
}

static int script_while(const char *cond, char **lines, int count, int *pc,
			int depth)
{
	int body = *pc;
	struct stop_set stops = { .done = 1 };
	int guard = 0;

	while (eval_condition(cond, depth)) {
		if (++guard > 100000)
			break;
		*pc = body;
		if (run_block(lines, count, pc, &stops, depth + 1) == STOP_DONE)
			;
		*pc = body;
	}
	*pc = body;
	skip_done(lines, count, pc);
	return 0;
}

static int script_for(const char *rest, char **lines, int count, int *pc,
		      int depth)
{
	char var[SHELL_VAR_NAME];
	char items[SHELL_LINE_MAX + 1];
	char *argv[SHELL_ARG_MAX + 1];
	const char *p = rest;
	size_t vlen = 0;
	int argc;
	int i;
	int body = *pc;
	struct stop_set stops = { .done = 1 };

	while (*p == ' ' || *p == '\t')
		p++;
	while (var_name_char(*p, p == rest + vlen) && vlen + 1 < sizeof(var))
		var[vlen++] = *p++;
	var[vlen] = '\0';
	if (!vlen) {
		skip_done(lines, count, pc);
		return -EINVAL;
	}
	while (*p == ' ' || *p == '\t')
		p++;
	if (strncmp(p, "in", 2) || (p[2] && p[2] != ' ' && p[2] != '\t')) {
		skip_done(lines, count, pc);
		return -EINVAL;
	}
	p += 2;
	{
		char raw[SHELL_LINE_MAX + 1];

		strncpy(raw, p, SHELL_LINE_MAX);
		raw[SHELL_LINE_MAX] = '\0';
		if (shell_expand_line(raw, items, sizeof(items)) < 0)
			items[0] = '\0';
	}
	argc = 0;
	{
		char *q = items;

		while (*q && argc < SHELL_ARG_MAX) {
			while (*q == ' ' || *q == '\t')
				q++;
			if (!*q)
				break;
			argv[argc++] = q;
			while (*q && *q != ' ' && *q != '\t')
				q++;
			if (*q)
				*q++ = '\0';
		}
	}
	for (i = 0; i < argc; i++) {
		shell_var_set_n(var, vlen, argv[i]);
		*pc = body;
		(void)run_block(lines, count, pc, &stops, depth + 1);
	}
	*pc = body;
	skip_done(lines, count, pc);
	return 0;
}

static int handle_script_line(const char *line, char **lines, int count,
			      int *pc, int depth)
{
	const char *rest;
	const char *w = line_word(line, &rest);
	struct stop_set stops = { .fi = 1, .elif = 1, .else_ = 1 };
	(void)stops;
	(*pc)++;
	if (!w[0] || w[0] == '#')
		return 0;
	if (!strcmp(w, "if"))
		return script_if(rest, lines, count, pc, depth);
	if (!strcmp(w, "while"))
		return script_while(rest, lines, count, pc, depth);
	if (!strcmp(w, "for"))
		return script_for(rest, lines, count, pc, depth);
	if (!strcmp(w, "then") || !strcmp(w, "do") ||
	    !strcmp(w, "fi") || !strcmp(w, "done") ||
	    !strcmp(w, "else") || !strcmp(w, "elif"))
		return 0;
	if (!strcmp(w, "break") || !strcmp(w, "continue"))
		return 0;
	run_line((char *)line, depth);
	return 0;
}

static int run_block(char **lines, int count, int *pc,
		     const struct stop_set *stops, int depth)
{
	while (*pc < count) {
		const char *rest;
		const char *w = line_word(lines[*pc], &rest);
		int hit;

		(void)rest;
		if (!strcmp(w, "then") || !strcmp(w, "do")) {
			(*pc)++;
			continue;
		}
		hit = stop_match(w, stops);
		if (hit)
			return hit;
		if (!strcmp(w, "if") || !strcmp(w, "while") ||
		    !strcmp(w, "for") || !strcmp(w, "fi") || !strcmp(w, "done")) {
			handle_script_line(lines[*pc], lines, count, pc, depth);
			continue;
		}
		{
			char *src = lines[*pc];

			(*pc)++;
			run_line(src, depth);
		}
	}
	return STOP_NONE;
}

static int run_line(char *line, int depth)
{
	(void)depth;
	return shell_exec_line(line);
}

int shell_run_script(const char *path)
{
	struct io_node *inode = io_fs_lookup(path, shell_cwd);
	char *buffer;
	char *lines[SCRIPT_MAX_LINES];
	int nlines = 0;
	int pc = 0;
	u64 pos = 0;
	int ret = 0;

	if (!inode || !IO_IS_FILE(inode->mode)) {
		io_print("sh: %s: no such script\n", path);
		return -ENOENT;
	}
	if (inode->size > SCRIPT_MAX_LEN) {
		io_print("sh: %s: script too large\n", path);
		return -E2BIG;
	}
	buffer = io_mem_alloc(SCRIPT_MAX_LEN + 1);
	if (!buffer)
		return -ENOMEM;
	while (pos < inode->size) {
		ssize_t n = io_fs_read_at(inode, buffer + pos, SCRIPT_MAX_LEN - pos,
					  pos);

		if (n <= 0)
			break;
		pos += (u64)n;
	}
	buffer[pos] = '\0';
	{
		char *p = buffer;
		char *end = buffer + pos;

		while (p < end && nlines < SCRIPT_MAX_LINES) {
			char *start = p;

			while (p < end && *p != '\n')
				p++;
			if (p < end)
				*p++ = '\0';
			{
				char *e = start;

				while (*e && *e != '\r')
					e++;
				*e = '\0';
			}
			lines[nlines++] = start;
		}
	}
	while (pc < nlines)
		handle_script_line(lines[pc], lines, nlines, &pc, 0);
	io_mem_free(buffer);
	return ret;
}
