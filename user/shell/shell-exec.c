/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/print.h>
#include <ironos/io/process.h>
#include <ironos/io/string.h>

#include "shell.h"

#define SHELL_TOK_MAX 96
#define SHELL_STAGE_MAX 8
#define SHELL_CMD_MAX 512

enum shell_tok_kind {
	TOK_WORD = 0,
	TOK_PIPE,
	TOK_REDIR_OUT,
	TOK_REDIR_APPEND,
	TOK_REDIR_IN,
};

struct shell_token {
	u8 kind;
	char *text;
};

struct shell_stage {
	char *argv[SHELL_ARG_MAX + 1];
	int argc;
	char *in_path;
	char *out_path;
	int append;
};

int shell_noninteractive;
int shell_last_status;

static int shell_is_operator(char c)
{
	return c == '|' || c == '>' || c == '<';
}

static int shell_lex(char *line, struct shell_token *tokens, int max)
{
	static char text[SHELL_LINE_MAX * 2];
	char *r = line;
	char *w = text;
	char *wend = text + sizeof(text) - 1;
	int count = 0;

	while (*r) {
		char *start;
		int quoted = 0;

		while (*r == ' ' || *r == '\t')
			r++;
		if (!*r)
			break;
		if (*r == '#')
			break;
		if (count >= max)
			return -E2BIG;
		if (*r == '|') {
			tokens[count].kind = TOK_PIPE;
			tokens[count++].text = 0;
			r++;
			continue;
		}
		if (*r == '>') {
			if (r[1] == '>') {
				tokens[count].kind = TOK_REDIR_APPEND;
				r += 2;
			} else {
				tokens[count].kind = TOK_REDIR_OUT;
				r++;
			}
			tokens[count++].text = 0;
			continue;
		}
		if (*r == '<') {
			tokens[count].kind = TOK_REDIR_IN;
			tokens[count++].text = 0;
			r++;
			continue;
		}
		start = w;
		while (*r && *r != ' ' && *r != '\t' && !shell_is_operator(*r)) {
			if (*r == '\'' || *r == '"') {
				char q = *r++;

				quoted = 1;
				while (*r && *r != q) {
					if (q == '"' && *r == '\\' && r[1])
						r++;
					if (w >= wend)
						return -E2BIG;
					*w++ = *r++;
				}
				if (*r == q)
					r++;
				continue;
			}
			if (*r == '\\' && r[1])
				r++;
			if (w >= wend)
				return -E2BIG;
			*w++ = *r++;
		}
		if (w == start && !quoted) {
			r++;
			continue;
		}
		*w++ = '\0';
		tokens[count].kind = TOK_WORD;
		tokens[count++].text = start;
	}
	return count;
}

static int shell_parse_stages(struct shell_token *tokens, int count,
			      struct shell_stage *stages, int max)
{
	int nstages = 0;
	int i = 0;

	while (i < count && nstages < max) {
		struct shell_stage *stage = &stages[nstages];

		memset(stage, 0, sizeof(*stage));
		while (i < count && tokens[i].kind != TOK_PIPE) {
			u8 kind = tokens[i].kind;

			if (kind == TOK_WORD) {
				if (stage->argc < SHELL_ARG_MAX)
					stage->argv[stage->argc++] = tokens[i].text;
			} else {
				if (i + 1 >= count ||
				    tokens[i + 1].kind != TOK_WORD)
					return -EINVAL;
				if (kind == TOK_REDIR_IN) {
					if (stage->in_path)
						return -EINVAL;
					stage->in_path = tokens[i + 1].text;
				} else {
					if (stage->out_path)
						return -EINVAL;
					stage->out_path = tokens[i + 1].text;
					stage->append = kind == TOK_REDIR_APPEND;
				}
				i++;
			}
			i++;
		}
		if (!stage->argc)
			return -EINVAL;
		stage->argv[stage->argc] = 0;
		nstages++;
		if (i < count && tokens[i].kind == TOK_PIPE) {
			i++;
			if (i >= count)
				return -EINVAL;
		}
	}
	if (i < count)
		return -E2BIG;
	return nstages ? nstages : -EINVAL;
}

static int shell_quote_argv(char **argv, int argc, char *out, size_t size)
{
	size_t used = 0;
	int i;

	for (i = 0; i < argc; i++) {
		const char *a = argv[i];
		int quote = 0;
		const char *p;

		for (p = a; *p; p++) {
			if (*p == ' ' || *p == '\t' || *p == '"' ||
			    *p == '\\' || *p == '|' || *p == '>' || *p == '<' ||
			    *p == '\'' || *p == '\0') {
				quote = 1;
				break;
			}
		}
		if (i) {
			if (used + 1 >= size)
				return -E2BIG;
			out[used++] = ' ';
		}
		if (!quote) {
			size_t n = strlen(a);

			if (used + n >= size)
				return -E2BIG;
			memcpy(out + used, a, n);
			used += n;
		} else if (!strchr(a, '\'')) {
			if (used + 1 >= size)
				return -E2BIG;
			out[used++] = '\'';
			for (p = a; *p; p++) {
				if (used + 1 >= size)
					return -E2BIG;
				out[used++] = *p;
			}
			if (used + 2 >= size)
				return -E2BIG;
			out[used++] = '\'';
			out[used++] = '\'';
			used--;
		} else {
			if (used + 1 >= size)
				return -E2BIG;
			out[used++] = '"';
			for (p = a; *p; p++) {
				if (*p == '"' || *p == '\\') {
					if (used + 2 >= size)
						return -E2BIG;
					out[used++] = '\\';
				} else if (used + 1 >= size) {
					return -E2BIG;
				}
				out[used++] = *p;
			}
			if (used + 2 >= size)
				return -E2BIG;
			out[used++] = '"';
		}
	}
	out[used] = '\0';
	return 0;
}

static int shell_spawn_child(struct shell_stage *stage, int in_fd, int out_fd,
			     int *pid_out)
{
	char command[SHELL_CMD_MAX];
	char *argv[4];
	char *path = (char *)"/bin/sh.apc";
	long pid;
	int ret;

	if (in_fd >= 0 && stage->in_path)
		return -EINVAL;
	if (out_fd >= 0 && stage->out_path)
		return -EINVAL;
	ret = shell_quote_argv(stage->argv, stage->argc, command,
			       sizeof(command));
	if (ret < 0)
		return ret;
	argv[0] = path;
	argv[1] = (char *)"-c";
	argv[2] = command;
	argv[3] = 0;
	pid = io_spawn_io(path, argv, in_fd, out_fd, stage->in_path,
			  stage->out_path, stage->append);
	if (pid < 0)
		return (int)pid;
	*pid_out = (int)pid;
	return 0;
}

int shell_exec_stage(struct shell_stage *stage)
{
	int pid = 0;
	int ret;
	unsigned int code = 0;

	if (!shell_noninteractive && !stage->in_path && !stage->out_path) {
		shell_run_argv(stage->argc, stage->argv);
		return 0;
	}
	ret = shell_spawn_child(stage, -1, -1, &pid);
	if (ret < 0) {
		io_print("sh: cannot start stage (%d)\n", ret);
		return ret;
	}
	if (io_wait(pid, &code) > 0)
		shell_last_status = (int)code;
	return 0;
}

static int shell_exec_pipeline(struct shell_stage *stages, int nstages)
{
	int pipes[SHELL_STAGE_MAX - 1][2];
	int pids[SHELL_STAGE_MAX];
	int i;
	int ret = 0;
	int spawned = 0;

	for (i = 0; i < nstages - 1; i++) {
		if (io_pipe(pipes[i]) < 0)
			return -EIO;
	}
	for (i = 0; i < nstages; i++) {
		int in_fd = i ? pipes[i - 1][0] : -1;
		int out_fd = i + 1 < nstages ? pipes[i][1] : -1;

		ret = shell_spawn_child(&stages[i], in_fd, out_fd, &pids[i]);
		if (ret < 0) {
			io_print("sh: cannot start pipeline stage %d (%d)\n",
				 i, ret);
			break;
		}
		spawned++;
	}
	for (i = 0; i < nstages - 1; i++) {
		(void)io_file_close(pipes[i][0]);
		(void)io_file_close(pipes[i][1]);
	}
	for (i = 0; i < spawned; i++) {
		unsigned int code = 0;

		if (io_wait(pids[i], &code) > 0 && i == spawned - 1)
			shell_last_status = (int)code;
	}
	return ret;
}

int shell_exec_line(char *line)
{
	struct shell_token *tokens;
	struct shell_stage *stages;
	char *copy;
	int count;
	int nstages;
	int ret;

	copy = io_mem_alloc(SHELL_LINE_MAX + 1);
	tokens = io_mem_alloc(sizeof(*tokens) * SHELL_TOK_MAX);
	stages = io_mem_alloc(sizeof(*stages) * SHELL_STAGE_MAX);
	if (!copy || !tokens || !stages) {
		if (copy)
			io_mem_free(copy);
		if (tokens)
			io_mem_free(tokens);
		if (stages)
			io_mem_free(stages);
		io_print("sh: out of memory\n");
		return -ENOMEM;
	}
	ret = shell_prepare_line(line, copy, SHELL_LINE_MAX + 1);
	if (ret < 0) {
		io_print("sh: line too long\n");
		goto out;
	}
	if (ret == 1) {
		ret = 0;
		goto out;
	}
	count = shell_lex(copy, tokens, SHELL_TOK_MAX);
	if (count < 0) {
		io_print("sh: line too complex\n");
		ret = count;
		goto out;
	}
	if (!count) {
		ret = 0;
		goto out;
	}
	nstages = shell_parse_stages(tokens, count, stages, SHELL_STAGE_MAX);
	if (nstages < 0) {
		io_print("sh: syntax error near redirection or pipe\n");
		ret = nstages;
		goto out;
	}
	if (nstages == 1 && !stages[0].in_path && !stages[0].out_path) {
		shell_last_status = 0;
		shell_run_argv(stages[0].argc, stages[0].argv);
		ret = 0;
	} else if (nstages == 1) {
		ret = shell_exec_stage(&stages[0]);
	} else {
		ret = shell_exec_pipeline(stages, nstages);
	}
out:
	io_mem_free(stages);
	io_mem_free(tokens);
	io_mem_free(copy);
	return ret;
}

int shell_init_noninteractive(void)
{
	char cwd[IO_PATH_MAX];

	shell_cwd = io_fs_root();
	if (io_getcwd(cwd, sizeof(cwd)) > 0) {
		struct io_node *node = io_fs_lookup(cwd, io_fs_root());

		if (node)
			shell_cwd = node;
	}
	shell_noninteractive = 1;
	return 0;
}

