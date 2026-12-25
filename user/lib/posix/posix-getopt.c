/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <getopt.h>
#include <stdio.h>
#include <string.h>

char *optarg;
int optind = 1;
int opterr = 1;
int optopt;

static char *nextchar;

static int short_parse(int argc, char *const argv[], const char *optstring)
{
	char **av = (char **)argv;
	const char *p;
	int c;
	int leading = 0;
	int colon = 0;

	if (!optstring)
		optstring = "";
	if (optstring[0] == ':') {
		colon = 1;
		optstring++;
	}
	if (optstring[0] == '-') {
		leading = 1;
		optstring++;
		(void)leading;
	}
	if (!nextchar || !*nextchar) {
		if (optind <= 0)
			optind = 1;
		if (optind >= argc)
			return -1;
		while (argv[optind] && (argv[optind][0] != '-' ||
		       argv[optind][1] == '\0')) {
			/* GNU-style permutation: find a later option. */
			int j = optind + 1;
			char *found = 0;

			while (j < argc && argv[j]) {
				if (argv[j][0] == '-' && argv[j][1] != '\0') {
					found = argv[j];
					for (int k = j; k > optind; k--)
						av[k] = av[k - 1];
					av[optind] = found;
					break;
				}
				j++;
			}
			if (!found)
				return -1;
		}
		if (!argv[optind] || argv[optind][0] != '-' ||
		    argv[optind][1] == '\0')
			return -1;
		if (strcmp(argv[optind], "--") == 0) {
			optind++;
			return -1;
		}
		nextchar = argv[optind] + 1;
	}
	c = (unsigned char)*nextchar++;
	if (!*nextchar) {
		nextchar = 0;
		optind++;
	}
	p = strchr(optstring, c);
	if (!p || c == ':') {
		optopt = c;
		if (opterr && !colon)
			fprintf(stderr, "%s: invalid option -- '%c'\n",
				argv[0] ? argv[0] : "getopt", c);
		return '?';
	}
	if (p[1] == ':') {
		if (nextchar && *nextchar) {
			optarg = nextchar;
			nextchar = 0;
			optind++;
		} else if (p[2] == ':') {
			optarg = 0;
		} else if (optind < argc) {
			optarg = argv[optind++];
		} else {
			optopt = c;
			if (colon)
				return ':';
			if (opterr)
				fprintf(stderr,
					"%s: option requires an argument -- '%c'\n",
					argv[0] ? argv[0] : "getopt", c);
			return '?';
		}
	}
	return c;
}

int getopt(int argc, char *const argv[], const char *optstring)
{
	return short_parse(argc, argv, optstring);
}

static int long_match(const char *name, size_t len, const struct option *opts,
		      const char **matched_name)
{
	const struct option *o;
	int found = -1;
	int count = 0;

	for (o = opts; o && o->name; o++) {
		size_t n = strlen(o->name);

		if (n == len && memcmp(o->name, name, len) == 0) {
			*matched_name = o->name;
			return (int)(o - opts);
		}
		if (n > len && memcmp(o->name, name, len) == 0) {
			found = (int)(o - opts);
			*matched_name = o->name;
			count++;
		}
	}
	return count == 1 ? found : -1;
}

static int long_parse(int argc, char *const argv[], const char *optstring,
		      const struct option *longopts, int *longindex,
		      int long_only)
{
	const char *arg;
	const char *eq;
	size_t namelen;
	const char *matched = 0;
	int idx;

	if (optind <= 0)
		optind = 1;
	if (optind >= argc || !argv[optind])
		return -1;
	arg = argv[optind];
	if (arg[0] != '-') {
		/* Find a later option like getopt's permutation. */
		int j = optind + 1;
		char *found = 0;

		while (j < argc && argv[j]) {
			if (argv[j][0] == '-' && argv[j][1] != '\0') {
				char **av = (char **)argv;

				found = argv[j];
				for (int k = j; k > optind; k--)
					av[k] = av[k - 1];
				av[optind] = found;
				break;
			}
			j++;
		}
		if (!found)
			return -1;
		arg = argv[optind];
	}
	if (arg[1] != '-' && !(long_only && arg[1])) {
		return short_parse(argc, argv, optstring);
	}
	if (arg[1] == '-' && arg[2] == '\0') {
		optind++;
		return -1;
	}
	if (arg[1] == '-') {
		arg += 2;
	} else {
		/* long_only: only treat as long if it matches one */
		const char *tmp = arg + 1;

		idx = long_match(tmp, strlen(tmp), longopts, &matched);
		if (idx < 0) {
			if (nextchar && *nextchar)
				return short_parse(argc, argv, optstring);
			if (arg[1] && strchr(optstring, arg[1]))
				return short_parse(argc, argv, optstring);
		}
		arg = tmp;
	}
	eq = strchr(arg, '=');
	namelen = eq ? (size_t)(eq - arg) : strlen(arg);
	idx = long_match(arg, namelen, longopts, &matched);
	if (idx < 0 || !longopts) {
		optopt = 0;
		if (opterr)
			fprintf(stderr, "%s: unrecognized option '%s'\n",
				argv[0] ? argv[0] : "getopt", argv[optind]);
		optind++;
		return '?';
	}
	(void)matched;
	optind++;
	if (longopts[idx].has_arg == no_argument) {
		if (eq) {
			if (opterr)
				fprintf(stderr,
					"%s: option '--%s' doesn't allow an argument\n",
					argv[0] ? argv[0] : "getopt",
					longopts[idx].name);
			return '?';
		}
	} else if (longopts[idx].has_arg == required_argument) {
		if (eq) {
			optarg = (char *)eq + 1;
		} else if (optind < argc) {
			optarg = argv[optind++];
		} else {
			if (opterr)
				fprintf(stderr,
					"%s: option '--%s' requires an argument\n",
					argv[0] ? argv[0] : "getopt",
					longopts[idx].name);
			return optstring && optstring[0] == ':' ? ':' : '?';
		}
	} else {
		optarg = eq ? (char *)eq + 1 : 0;
	}
	if (longindex)
		*longindex = idx;
	if (longopts[idx].flag) {
		*longopts[idx].flag = longopts[idx].val;
		return 0;
	}
	return longopts[idx].val;
}

int getopt_long(int argc, char *const argv[], const char *optstring,
		const struct option *longopts, int *longindex)
{
	if (nextchar && *nextchar)
		return short_parse(argc, argv, optstring);
	return long_parse(argc, argv, optstring, longopts, longindex, 0);
}

int getopt_long_only(int argc, char *const argv[], const char *optstring,
		     const struct option *longopts, int *longindex)
{
	if (nextchar && *nextchar)
		return short_parse(argc, argv, optstring);
	return long_parse(argc, argv, optstring, longopts, longindex, 1);
}
