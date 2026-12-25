/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_GETOPT_H
#define _POSIX_GETOPT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <unistd.h>

struct option {
	const char *name;
	int has_arg;
	int *flag;
	int val;
};

#define no_argument 0
#define required_argument 1
#define optional_argument 2

int getopt_long(int argc, char *const argv[], const char *optstring,
		const struct option *longopts, int *longindex);
int getopt_long_only(int argc, char *const argv[], const char *optstring,
		     const struct option *longopts, int *longindex);

#ifdef __cplusplus
}
#endif

#endif
