/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SOCKET_INTERNAL_H
#define _POSIX_SOCKET_INTERNAL_H

#include "posix-internal.h"
#include <sys/socket.h>

#define SOCK_INIT 0
#define SOCK_BOUND 1
#define SOCK_LISTEN 2
#define SOCK_CONNECTED 3

struct posix_socket {
	int refs;
	int domain;
	int type;
	int protocol;
	int flags;
	int state;
	int native_fd;
	long unix_rd;
	long unix_wr;
	char unix_path[UNIX_PATH_MAX];
	char unix_peer[UNIX_PATH_MAX];
	uint32_t local_ip;
	uint16_t local_port;
	uint32_t peer_ip;
	uint16_t peer_port;
	int rcvtimeo_ms;
	int sndtimeo_ms;
	int so_error;
};

extern struct posix_socket sockets[OPEN_MAX];
struct posix_socket *sock_get(int fd);
void fill_unix_addr(struct sockaddr *addr, socklen_t *len, const char *path);
int sock_ready_locked(struct posix_socket *s, int flags);

#endif
