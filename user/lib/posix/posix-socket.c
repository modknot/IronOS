/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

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

static struct posix_socket sockets[OPEN_MAX];

static struct posix_socket *sock_get(int fd)
{
	long handle = 0;
	int kind = posix_fd_kind(fd, &handle);

	if (kind != POSIX_FD_SOCKET || handle < 0 || handle >= OPEN_MAX)
		return 0;
	if (!sockets[handle].refs)
		return 0;
	return &sockets[handle];
}

static int sock_alloc(int domain, int type, int protocol)
{
	int fd = posix_fd_install(3, POSIX_FD_SOCKET, -1);
	struct posix_socket *s;

	if (fd < 0) {
		errno = EMFILE;
		return -1;
	}
	(void)posix_fd_assign(fd, POSIX_FD_SOCKET, fd);
	s = &sockets[fd];
	memset(s, 0, sizeof(*s));
	s->refs = 1;
	s->domain = domain;
	s->type = type;
	s->protocol = protocol;
	s->native_fd = -1;
	s->unix_rd = -1;
	s->unix_wr = -1;
	s->state = SOCK_INIT;
	return fd;
}

static int unix_addr_path(const struct sockaddr *addr, socklen_t len,
			  char out[UNIX_PATH_MAX])
{
	const struct sockaddr_un *un = (const struct sockaddr_un *)addr;
	socklen_t off = (socklen_t)offsetof(struct sockaddr_un, sun_path);
	socklen_t raw;

	if (!addr || len < off)
		return -EINVAL;
	if (un->sun_family != AF_UNIX)
		return -EAFNOSUPPORT;
	raw = len - off;
	if (raw == 0)
		return -EINVAL;
	if (raw > UNIX_PATH_MAX)
		raw = UNIX_PATH_MAX;
	if (un->sun_path[0] == '\0')
		return -EOPNOTSUPP;
	memset(out, 0, UNIX_PATH_MAX);
	memcpy(out, un->sun_path, raw);
	out[UNIX_PATH_MAX - 1] = '\0';
	return 0;
}

static void fill_unix_addr(struct sockaddr *addr, socklen_t *len,
			   const char *path)
{
	struct sockaddr_un un;
	size_t n;
	socklen_t copy;

	if (!addr || !len)
		return;
	memset(&un, 0, sizeof(un));
	un.sun_family = AF_UNIX;
	n = strlen(path);
	if (n >= UNIX_PATH_MAX)
		n = UNIX_PATH_MAX - 1;
	memcpy(un.sun_path, path, n);
	copy = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + n + 1);
	if (*len > copy) {
		memset(addr, 0, *len - copy);
		memcpy(addr, &un, copy);
		*len = copy;
	} else {
		memcpy(addr, &un, *len);
	}
}

int posix_socket_release(long handle)
{
	struct posix_socket *s;

	if (handle < 0 || handle >= OPEN_MAX)
		return -1;
	s = &sockets[handle];
	if (!s->refs)
		return -1;
	if (--s->refs > 0)
		return 0;
	if (s->domain == AF_UNIX) {
		if (s->state == SOCK_LISTEN && s->native_fd >= 0)
			(void)ironos_unix_listener_close(s->native_fd);
		if (s->unix_rd >= 0)
			(void)ironos_file_close(s->unix_rd);
		if (s->unix_wr >= 0)
			(void)ironos_file_close(s->unix_wr);
	} else if (s->native_fd >= 0) {
		if (s->type == SOCK_DGRAM)
			(void)ironos_net_udp_close(s->native_fd);
		else
			(void)ironos_net_close(s->native_fd);
	}
	memset(s, 0, sizeof(*s));
	s->native_fd = -1;
	s->unix_rd = -1;
	s->unix_wr = -1;
	return 0;
}

int posix_socket_addref(long handle)
{
	if (handle < 0 || handle >= OPEN_MAX || !sockets[handle].refs)
		return -1;
	sockets[handle].refs++;
	return 0;
}

int posix_socket_getflags(long handle)
{
	if (handle < 0 || handle >= OPEN_MAX || !sockets[handle].refs)
		return 0;
	return sockets[handle].flags;
}

long posix_socket_native(long handle)
{
	if (handle < 0 || handle >= OPEN_MAX || !sockets[handle].refs)
		return -1;
	return sockets[handle].native_fd;
}

long posix_socket_poll(long handle)
{
	struct posix_socket *s;

	if (handle < 0 || handle >= OPEN_MAX || !sockets[handle].refs)
		return -1;
	s = &sockets[handle];
	if (s->domain == AF_UNIX) {
		long ev = 0;
		long r;

		if (s->state == SOCK_LISTEN) {
			if (s->native_fd < 0)
				return -1;
			r = ironos_unix_listener_poll(s->native_fd);
			if (r < 0)
				return -1;
			return r & 1;
		}
		if (s->unix_rd >= 0) {
			r = ironos_file_poll(s->unix_rd);
			if (r < 0)
				return -1;
			if (r & 1)
				ev |= 1;
			if (r & 4)
				ev |= 4;
		}
		if (s->unix_wr >= 0) {
			r = ironos_file_poll(s->unix_wr);
			if (r < 0)
				return -1;
			if (r & 2)
				ev |= 2;
			if (r & 4)
				ev |= 4;
		}
		return ev;
	}
	if (s->native_fd < 0)
		return -1;
	if (s->type == SOCK_DGRAM) {
		long ev = ironos_net_udp_poll(s->native_fd);

		if (ev < 0)
			return -1;
		return (ev & 1) | 2;
	}
	return ironos_net_poll(s->native_fd);
}

int posix_socket_setflags(long handle, int flags)
{
	if (handle < 0 || handle >= OPEN_MAX || !sockets[handle].refs)
		return -1;
	sockets[handle].flags = flags & O_NONBLOCK;
	return 0;
}

int socket(int domain, int type, int protocol)
{
	int base = type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC);
	int fd;

	if (domain == AF_UNIX) {
		if (base != SOCK_STREAM) {
			errno = EOPNOTSUPP;
			return -1;
		}
		if (protocol != 0) {
			errno = EPROTONOSUPPORT;
			return -1;
		}
		fd = sock_alloc(AF_UNIX, SOCK_STREAM, 0);
		if (fd < 0)
			return -1;
		if (type & SOCK_NONBLOCK)
			sockets[fd].flags |= O_NONBLOCK;
		return fd;
	}
	if (domain != AF_INET) {
		errno = EAFNOSUPPORT;
		return -1;
	}
	if (base == SOCK_DGRAM) {
		long id;

		if (protocol && protocol != IPPROTO_UDP) {
			errno = EPROTONOSUPPORT;
			return -1;
		}
		fd = sock_alloc(domain, base, IPPROTO_UDP);
		if (fd < 0)
			return -1;
		id = ironos_net_udp_socket();
		if (id < 0) {
			(void)posix_socket_release(fd);
			errno = (int)(-id);
			return -1;
		}
		sockets[fd].native_fd = (int)id;
		if (type & SOCK_NONBLOCK)
			sockets[fd].flags |= O_NONBLOCK;
		return fd;
	}
	if (base != SOCK_STREAM) {
		errno = EOPNOTSUPP;
		return -1;
	}
	if (protocol && protocol != IPPROTO_TCP) {
		errno = EPROTONOSUPPORT;
		return -1;
	}
	fd = sock_alloc(domain, base, IPPROTO_TCP);
	if (fd < 0)
		return -1;
	if (type & SOCK_NONBLOCK)
		sockets[fd].flags |= O_NONBLOCK;
	return fd;
}

int socketpair(int domain, int type, int protocol, int sv[2])
{
	int base = type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC);
	int k1[2];
	int k2[2];
	int a;
	int b;

	if (!sv) {
		errno = EFAULT;
		return -1;
	}
	if (domain != AF_UNIX) {
		errno = EAFNOSUPPORT;
		return -1;
	}
	if (base != SOCK_STREAM) {
		errno = EOPNOTSUPP;
		return -1;
	}
	if (protocol != 0) {
		errno = EPROTONOSUPPORT;
		return -1;
	}
	if (ironos_pipe(k1) < 0 || ironos_pipe(k2) < 0) {
		errno = EMFILE;
		return -1;
	}
	a = sock_alloc(AF_UNIX, base, protocol);
	if (a < 0) {
		(void)ironos_file_close(k1[0]);
		(void)ironos_file_close(k1[1]);
		(void)ironos_file_close(k2[0]);
		(void)ironos_file_close(k2[1]);
		return -1;
	}
	b = sock_alloc(AF_UNIX, base, protocol);
	if (b < 0) {
		(void)posix_socket_release(a);
		(void)ironos_file_close(k1[0]);
		(void)ironos_file_close(k1[1]);
		(void)ironos_file_close(k2[0]);
		(void)ironos_file_close(k2[1]);
		return -1;
	}
	/* k1: a writes -> b reads; k2: b writes -> a reads. */
	sockets[a].unix_rd = k2[0];
	sockets[a].unix_wr = k1[1];
	sockets[b].unix_rd = k1[0];
	sockets[b].unix_wr = k2[1];
	sockets[a].state = SOCK_CONNECTED;
	sockets[b].state = SOCK_CONNECTED;
	if (type & SOCK_NONBLOCK) {
		sockets[a].flags |= O_NONBLOCK;
		sockets[b].flags |= O_NONBLOCK;
	}
	sv[0] = a;
	sv[1] = b;
	return 0;
}

int bind(int fd, const struct sockaddr *addr, socklen_t len)
{
	struct posix_socket *s = sock_get(fd);
	const struct sockaddr_in *in = (const struct sockaddr_in *)addr;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		int ret;

		if (!addr) {
			errno = EINVAL;
			return -1;
		}
		if (s->state != SOCK_INIT) {
			errno = EINVAL;
			return -1;
		}
		if (s->type != SOCK_STREAM) {
			errno = EOPNOTSUPP;
			return -1;
		}
		ret = unix_addr_path(addr, len, s->unix_path);
		if (ret < 0) {
			errno = -ret;
			return -1;
		}
		s->state = SOCK_BOUND;
		return 0;
	}
	if (!addr || len < sizeof(*in)) {
		errno = EINVAL;
		return -1;
	}
	if (in->sin_family != AF_INET) {
		errno = EAFNOSUPPORT;
		return -1;
	}
	if (s->state != SOCK_INIT) {
		errno = EINVAL;
		return -1;
	}
	if (s->type == SOCK_DGRAM) {
		long ret = ironos_net_udp_bind(s->native_fd,
					       ntohs(in->sin_port));

		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		s->local_ip = in->sin_addr.s_addr;
		s->local_port = (uint16_t)ret;
		s->state = SOCK_BOUND;
		return 0;
	}
	s->local_ip = in->sin_addr.s_addr;
	s->local_port = ntohs(in->sin_port);
	s->state = SOCK_BOUND;
	return 0;
}

int listen(int fd, int backlog)
{
	struct posix_socket *s = sock_get(fd);
	long lfd;

	(void)backlog;
	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->type != SOCK_STREAM) {
		errno = EOPNOTSUPP;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		if (s->state != SOCK_BOUND) {
			errno = EINVAL;
			return -1;
		}
		lfd = ironos_unix_listen(s->unix_path, backlog);
		if (lfd < 0) {
			errno = (int)(-lfd);
			return -1;
		}
		s->native_fd = (int)lfd;
		s->state = SOCK_LISTEN;
		return 0;
	}
	if (s->state != SOCK_BOUND && s->state != SOCK_INIT) {
		errno = EINVAL;
		return -1;
	}
	if (s->local_port == 0) {
		for (int port = 42000 + (fd % 1000); port < 43000; port++) {
			lfd = ironos_net_listen((unsigned int)port);

			if (lfd >= 0) {
				s->local_port = (uint16_t)port;
				goto got;
			}
		}
		errno = EADDRINUSE;
		return -1;
	}
	lfd = ironos_net_listen(s->local_port);
	if (lfd < 0) {
		errno = EADDRINUSE;
		return -1;
	}
got:
	s->native_fd = (int)lfd;
	s->state = SOCK_LISTEN;
	return 0;
}

int accept4(int fd, struct sockaddr *addr, socklen_t *len, int flags)
{
	struct posix_socket *s = sock_get(fd);
	long afd;
	int nfd;
	int nonblock;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->state != SOCK_LISTEN || s->native_fd < 0) {
		errno = EINVAL;
		return -1;
	}
	nonblock = (s->flags & O_NONBLOCK) || (flags & SOCK_NONBLOCK);
	if (s->domain == AF_UNIX) {
		struct timespec req = { 0, 2000000 };
		int kfds[2];
		long ret;

		for (;;) {
			ret = ironos_unix_accept(s->native_fd, kfds);
			if (ret == 0)
				break;
			if (ret == -EAGAIN && !nonblock) {
				(void)nanosleep(&req, 0);
				continue;
			}
			errno = ret == -EAGAIN ? EAGAIN : (int)(-ret);
			return -1;
		}
		nfd = sock_alloc(AF_UNIX, SOCK_STREAM, 0);
		if (nfd < 0) {
			(void)ironos_file_close(kfds[0]);
			(void)ironos_file_close(kfds[1]);
			return -1;
		}
		sockets[nfd].unix_rd = kfds[0];
		sockets[nfd].unix_wr = kfds[1];
		memcpy(sockets[nfd].unix_path, s->unix_path, UNIX_PATH_MAX);
		memcpy(sockets[nfd].unix_peer, s->unix_path, UNIX_PATH_MAX);
		sockets[nfd].state = SOCK_CONNECTED;
		if (flags & SOCK_NONBLOCK)
			sockets[nfd].flags |= O_NONBLOCK;
		if (addr && len)
			fill_unix_addr(addr, len, s->unix_path);
		return nfd;
	}
	afd = ironos_net_accept(s->native_fd, nonblock ? 1 : 30000);
	if (afd < 0) {
		errno = nonblock ? EAGAIN : ETIMEDOUT;
		return -1;
	}
	nfd = sock_alloc(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (nfd < 0) {
		(void)ironos_net_close(afd);
		return -1;
	}
	sockets[nfd].native_fd = (int)afd;
	sockets[nfd].state = SOCK_CONNECTED;
	sockets[nfd].local_ip = s->local_ip;
	sockets[nfd].local_port = s->local_port;
	if (flags & SOCK_NONBLOCK)
		sockets[nfd].flags |= O_NONBLOCK;
	if (addr && len) {
		struct sockaddr_in peer;

		memset(&peer, 0, sizeof(peer));
		peer.sin_family = AF_INET;
		if (*len > sizeof(peer)) {
			memcpy(addr, &peer, sizeof(peer));
			*len = sizeof(peer);
		} else {
			memcpy(addr, &peer, *len);
		}
	}
	return nfd;
}

int accept(int fd, struct sockaddr *addr, socklen_t *len)
{
	return accept4(fd, addr, len, 0);
}

int connect(int fd, const struct sockaddr *addr, socklen_t len)
{
	struct posix_socket *s = sock_get(fd);
	const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
	long nfd;
	uint32_t timeout_ms;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		char path[UNIX_PATH_MAX];
		int kfds[2];
		int ret;

		if (s->type != SOCK_STREAM) {
			errno = EOPNOTSUPP;
			return -1;
		}
		if (s->state == SOCK_CONNECTED) {
			errno = EISCONN;
			return -1;
		}
		if (s->state == SOCK_LISTEN) {
			errno = EINVAL;
			return -1;
		}
		ret = unix_addr_path(addr, len, path);
		if (ret < 0) {
			errno = -ret;
			return -1;
		}
		ret = (int)ironos_unix_connect(path, kfds);
		if (ret < 0) {
			errno = -ret;
			return -1;
		}
		s->unix_rd = kfds[0];
		s->unix_wr = kfds[1];
		memcpy(s->unix_peer, path, UNIX_PATH_MAX);
		s->state = SOCK_CONNECTED;
		return 0;
	}
	if (!addr || len < sizeof(*in)) {
		errno = EINVAL;
		return -1;
	}
	if (in->sin_family != AF_INET) {
		errno = EAFNOSUPPORT;
		return -1;
	}
	if (s->type == SOCK_DGRAM) {
		long ret;

		if (s->native_fd < 0) {
			errno = EBADF;
			return -1;
		}
		if (!s->local_port) {
			ret = ironos_net_udp_bind(s->native_fd, 0);
			if (ret < 0) {
				errno = (int)(-ret);
				return -1;
			}
			s->local_port = (uint16_t)ret;
		}
		s->peer_ip = in->sin_addr.s_addr;
		s->peer_port = ntohs(in->sin_port);
		s->state = SOCK_CONNECTED;
		return 0;
	}
	if (s->state == SOCK_LISTEN) {
		errno = EISCONN;
		return -1;
	}
	if (s->state == SOCK_CONNECTED) {
		errno = EISCONN;
		return -1;
	}
	timeout_ms = (s->flags & O_NONBLOCK) ? 1000 : 30000;
	nfd = ironos_net_connect(in->sin_addr.s_addr, ntohs(in->sin_port),
				 timeout_ms);
	if (nfd < 0) {
		errno = ETIMEDOUT;
		return -1;
	}
	s->native_fd = (int)nfd;
	s->peer_ip = in->sin_addr.s_addr;
	s->peer_port = ntohs(in->sin_port);
	s->state = SOCK_CONNECTED;
	return 0;
}

static int sock_ready_locked(struct posix_socket *s, int flags)
{
	if (s->native_fd < 0) {
		errno = ENOTCONN;
		return -1;
	}
	if ((s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT)) {
		long ev = ironos_net_poll(s->native_fd);

		if (ev < 0) {
			errno = ECONNRESET;
			return -1;
		}
	}
	return 0;
}

ssize_t send(int fd, const void *buf, size_t len, int flags)
{
	struct posix_socket *s = sock_get(fd);
	long ret;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (!buf && len) {
		errno = EFAULT;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		size_t chunk = len;
		long ev;

		if (s->state != SOCK_CONNECTED || s->unix_wr < 0) {
			errno = EPIPE;
			return -1;
		}
		if (!len)
			return 0;
		if ((s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT)) {
			ev = ironos_file_poll(s->unix_wr);
			if (ev < 0 || !(ev & 2)) {
				errno = EAGAIN;
				return -1;
			}
			if (chunk > 2048)
				chunk = 2048;
		}
		ret = ironos_file_write(s->unix_wr, buf, chunk);
		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		return (ssize_t)ret;
	}
	if (s->type == SOCK_DGRAM) {
		if (s->native_fd < 0 || s->state != SOCK_CONNECTED) {
			errno = ENOTCONN;
			return -1;
		}
		ret = ironos_net_udp_sendto(s->native_fd, s->peer_ip,
					    s->peer_port, buf, len);
		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		return (ssize_t)ret;
	}
	if (s->native_fd < 0 || s->state != SOCK_CONNECTED) {
		errno = ENOTCONN;
		return -1;
	}
	if ((s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT)) {
		long ev = ironos_net_poll(s->native_fd);

		if (ev < 0) {
			errno = ECONNRESET;
			return -1;
		}
		if (!(ev & 2)) {
			errno = EAGAIN;
			return -1;
		}
	}
	ret = ironos_net_send(s->native_fd, buf, len);
	if (ret < 0) {
		errno = EPIPE;
		return -1;
	}
	return (ssize_t)ret;
}

ssize_t sendto(int fd, const void *buf, size_t len, int flags,
	       const struct sockaddr *addr, socklen_t addrlen)
{
	struct posix_socket *s = sock_get(fd);
	long ret;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (!buf && len) {
		errno = EFAULT;
		return -1;
	}
	if (s->domain == AF_UNIX)
		return send(fd, buf, len, flags);
	if (s->type == SOCK_DGRAM) {
		uint32_t ip;
		uint16_t port;

		if (s->native_fd < 0) {
			errno = EBADF;
			return -1;
		}
		if (!addr) {
			if (s->state != SOCK_CONNECTED) {
				errno = ENOTCONN;
				return -1;
			}
			ip = s->peer_ip;
			port = s->peer_port;
		} else {
			const struct sockaddr_in *in =
				(const struct sockaddr_in *)addr;

			if (addrlen < sizeof(*in)) {
				errno = EINVAL;
				return -1;
			}
			if (in->sin_family != AF_INET) {
				errno = EAFNOSUPPORT;
				return -1;
			}
			ip = in->sin_addr.s_addr;
			port = ntohs(in->sin_port);
		}
		ret = ironos_net_udp_sendto(s->native_fd, ip, port, buf, len);
		if (ret < 0) {
			errno = (int)(-ret);
			return -1;
		}
		return (ssize_t)ret;
	}
	return send(fd, buf, len, flags);
}

static int elapsed_ms(const struct timespec *start)
{
	struct timespec now;

	if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
		return 0;
	return (int)((now.tv_sec - start->tv_sec) * 1000 +
		     (now.tv_nsec - start->tv_nsec) / 1000000);
}

static ssize_t recv_udp(struct posix_socket *s, void *buf, size_t len, int flags,
			struct sockaddr *addr, socklen_t *addrlen)
{
	struct timespec start;
	unsigned int src_ip = 0;
	unsigned int src_port = 0;
	int nonblock = (s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);

	if (s->native_fd < 0) {
		errno = EBADF;
		return -1;
	}
	if (!buf && len) {
		errno = EFAULT;
		return -1;
	}
	(void)clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		long ret = ironos_net_udp_recvfrom(s->native_fd, buf, len, 0,
						   &src_ip, &src_port);

		if (ret >= 0) {
			s->peer_ip = src_ip;
			s->peer_port = (uint16_t)src_port;
			if (addr && addrlen) {
				struct sockaddr_in from;

				memset(&from, 0, sizeof(from));
				from.sin_family = AF_INET;
				from.sin_addr.s_addr = src_ip;
				from.sin_port = htons((uint16_t)src_port);
				if (*addrlen > sizeof(from)) {
					memcpy(addr, &from, sizeof(from));
					*addrlen = sizeof(from);
				} else {
					memcpy(addr, &from, *addrlen);
				}
			}
			return (ssize_t)ret;
		}
		if (ret != -EAGAIN) {
			errno = (int)(-ret);
			return -1;
		}
		if (nonblock) {
			errno = EAGAIN;
			return -1;
		}
		if (s->rcvtimeo_ms > 0 && elapsed_ms(&start) >= s->rcvtimeo_ms) {
			errno = EAGAIN;
			return -1;
		}
		{
			struct timespec req = { 0, 2000000L };

			(void)nanosleep(&req, 0);
		}
	}
}

static ssize_t recv_unix(struct posix_socket *s, void *buf, size_t len,
			 int flags)
{
	size_t total = 0;
	int nonblock = (s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
	struct timespec start;

	if (!len)
		return 0;
	if (s->unix_rd < 0)
		return 0;
	(void)clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		long ev = ironos_file_poll(s->unix_rd);
		long n;

		if (ev < 0) {
			errno = ECONNRESET;
			return -1;
		}
		if (ev & 1) {
			size_t chunk = len - total;

			if (chunk > 4096)
				chunk = 4096;
			n = ironos_file_read(s->unix_rd, (char *)buf + total,
					     chunk);
			if (n > 0) {
				total += (size_t)n;
				if (!(flags & MSG_WAITALL) || total >= len)
					return (ssize_t)total;
				continue;
			}
			if (n == 0)
				return (ssize_t)total;
			if (total)
				return (ssize_t)total;
			errno = (int)(-n);
			return -1;
		}
		if (nonblock) {
			if (total)
				return (ssize_t)total;
			errno = EAGAIN;
			return -1;
		}
		if (s->rcvtimeo_ms > 0 && elapsed_ms(&start) >= s->rcvtimeo_ms) {
			if (total)
				return (ssize_t)total;
			errno = EAGAIN;
			return -1;
		}
		{
			struct timespec req = { 0, 2000000L };

			(void)nanosleep(&req, 0);
		}
	}
}

ssize_t recv(int fd, void *buf, size_t len, int flags)
{
	struct posix_socket *s = sock_get(fd);
	size_t total = 0;
	int nonblock;
	struct timespec start;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (!buf && len) {
		errno = EFAULT;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		if (s->state != SOCK_CONNECTED) {
			errno = ENOTCONN;
			return -1;
		}
		return recv_unix(s, buf, len, flags);
	}
	if (s->type == SOCK_DGRAM)
		return recv_udp(s, buf, len, flags, 0, 0);
	if (s->native_fd < 0 || s->state != SOCK_CONNECTED) {
		errno = ENOTCONN;
		return -1;
	}
	if (!len)
		return 0;
	nonblock = (s->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
	(void)clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		long ev = ironos_net_poll(s->native_fd);
		long n;

		if (ev < 0) {
			errno = ECONNRESET;
			return -1;
		}
		if (ev & 1) {
			size_t chunk = len - total;

			if (chunk > 4096)
				chunk = 4096;
			n = ironos_net_recv(s->native_fd,
					    (char *)buf + total, chunk, 100);
			if (n > 0) {
				total += (size_t)n;
				if (!(flags & MSG_WAITALL) || total >= len)
					return (ssize_t)total;
				continue;
			}
			if (n == 0)
				return (ssize_t)total;
			if (total)
				return (ssize_t)total;
		}
		if (nonblock) {
			if (total)
				return (ssize_t)total;
			errno = EAGAIN;
			return -1;
		}
		if (s->rcvtimeo_ms > 0 && elapsed_ms(&start) >= s->rcvtimeo_ms) {
			if (total)
				return (ssize_t)total;
			errno = EAGAIN;
			return -1;
		}
		{
			struct timespec req = { 0, 2000000L };

			(void)nanosleep(&req, 0);
		}
	}
}

ssize_t recvfrom(int fd, void *buf, size_t len, int flags,
		 struct sockaddr *addr, socklen_t *addrlen)
{
	ssize_t n;

	{
		struct posix_socket *s = sock_get(fd);

		if (s && s->type == SOCK_DGRAM)
			return recv_udp(s, buf, len, flags, addr, addrlen);
	}
	n = recv(fd, buf, len, flags);

	if (n >= 0 && addr && addrlen) {
		struct posix_socket *s = sock_get(fd);
		struct sockaddr_in peer;

		if (s && s->domain == AF_UNIX) {
			struct sockaddr un;

			memset(&un, 0, sizeof(un));
			un.sa_family = AF_UNIX;
			if (*addrlen > sizeof(un)) {
				memcpy(addr, &un, sizeof(un));
				*addrlen = sizeof(un);
			} else {
				memcpy(addr, &un, *addrlen);
			}
			return n;
		}

		memset(&peer, 0, sizeof(peer));
		peer.sin_family = AF_INET;
		if (s) {
			peer.sin_addr.s_addr = s->peer_ip;
			peer.sin_port = htons(s->peer_port);
		}
		if (*addrlen > sizeof(peer)) {
			memcpy(addr, &peer, sizeof(peer));
			*addrlen = sizeof(peer);
		} else {
			memcpy(addr, &peer, *addrlen);
		}
	}
	return n;
}

ssize_t sendmsg(int fd, const struct msghdr *msg, int flags)
{
	size_t total = 0;

	if (!msg) {
		errno = EINVAL;
		return -1;
	}
	for (size_t i = 0; i < msg->msg_iovlen; i++) {
		ssize_t n = send(fd, msg->msg_iov[i].iov_base,
				 msg->msg_iov[i].iov_len, flags);

		if (n < 0)
			return total ? (ssize_t)total : -1;
		total += (size_t)n;
	}
	return (ssize_t)total;
}

ssize_t recvmsg(int fd, struct msghdr *msg, int flags)
{
	size_t total = 0;

	if (!msg) {
		errno = EINVAL;
		return -1;
	}
	for (size_t i = 0; i < msg->msg_iovlen; i++) {
		ssize_t n = recv(fd, msg->msg_iov[i].iov_base,
				 msg->msg_iov[i].iov_len, flags);

		if (n < 0)
			return total ? (ssize_t)total : -1;
		total += (size_t)n;
		if ((size_t)n < msg->msg_iov[i].iov_len)
			break;
	}
	return (ssize_t)total;
}

int shutdown(int fd, int how)
{
	struct posix_socket *s = sock_get(fd);
	long ret;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (how != SHUT_RD && how != SHUT_WR && how != SHUT_RDWR) {
		errno = EINVAL;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		if (s->state != SOCK_CONNECTED) {
			errno = ENOTCONN;
			return -1;
		}
		if ((how == SHUT_RD || how == SHUT_RDWR) && s->unix_rd >= 0) {
			(void)ironos_file_close(s->unix_rd);
			s->unix_rd = -1;
		}
		if ((how == SHUT_WR || how == SHUT_RDWR) && s->unix_wr >= 0) {
			(void)ironos_file_close(s->unix_wr);
			s->unix_wr = -1;
		}
		return 0;
	}
	if (s->type == SOCK_DGRAM) {
		if (s->state != SOCK_CONNECTED) {
			errno = ENOTCONN;
			return -1;
		}
		return 0;
	}
	if (s->native_fd < 0) {
		errno = ENOTCONN;
		return -1;
	}
	ret = ironos_net_shutdown(s->native_fd, how);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	return 0;
}

int setsockopt(int fd, int level, int optname, const void *value,
	       socklen_t len)
{
	struct posix_socket *s = sock_get(fd);

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (level != SOL_SOCKET) {
		errno = ENOPROTOOPT;
		return -1;
	}
	if (optname == SO_RCVTIMEO || optname == SO_SNDTIMEO) {
		const struct timeval *tv = value;

		if (!value || len < sizeof(*tv)) {
			errno = EINVAL;
			return -1;
		}
		if (optname == SO_RCVTIMEO)
			s->rcvtimeo_ms = (int)(tv->tv_sec * 1000 + tv->tv_usec / 1000);
		else
			s->sndtimeo_ms = (int)(tv->tv_sec * 1000 + tv->tv_usec / 1000);
		return 0;
	}
	if (optname == SO_REUSEADDR || optname == SO_KEEPALIVE ||
	    optname == SO_BROADCAST || optname == SO_SNDBUF ||
	    optname == SO_RCVBUF)
		return 0;
	errno = ENOPROTOOPT;
	return -1;
}

int getsockopt(int fd, int level, int optname, void *value, socklen_t *len)
{
	struct posix_socket *s = sock_get(fd);
	int iv;

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (!value || !len) {
		errno = EFAULT;
		return -1;
	}
	if (level != SOL_SOCKET) {
		errno = ENOPROTOOPT;
		return -1;
	}
	if (optname == SO_RCVTIMEO || optname == SO_SNDTIMEO) {
		struct timeval tv;
		int ms = optname == SO_RCVTIMEO ? s->rcvtimeo_ms : s->sndtimeo_ms;

		tv.tv_sec = ms / 1000;
		tv.tv_usec = (ms % 1000) * 1000;
		if (*len > sizeof(tv)) {
			memcpy(value, &tv, sizeof(tv));
			*len = sizeof(tv);
		} else {
			memcpy(value, &tv, *len);
		}
		return 0;
	}
	switch (optname) {
	case SO_TYPE:
		iv = s->type;
		break;
	case SO_ERROR:
		iv = s->so_error;
		s->so_error = 0;
		break;
	case SO_REUSEADDR:
	case SO_KEEPALIVE:
	case SO_BROADCAST:
	case SO_SNDBUF:
	case SO_RCVBUF:
		iv = 0;
		break;
	default:
		errno = ENOPROTOOPT;
		return -1;
	}
	if (*len > sizeof(iv)) {
		memcpy(value, &iv, sizeof(iv));
		*len = sizeof(iv);
	} else {
		memcpy(value, &iv, *len);
	}
	return 0;
}

static void fill_addr(struct sockaddr *addr, socklen_t *len, uint32_t ip,
		      uint16_t port)
{
	struct sockaddr_in in;

	if (!addr || !len)
		return;
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	in.sin_addr.s_addr = ip;
	in.sin_port = htons(port);
	if (*len > sizeof(in)) {
		memcpy(addr, &in, sizeof(in));
		*len = sizeof(in);
	} else {
		memcpy(addr, &in, *len);
	}
}

int getsockname(int fd, struct sockaddr *addr, socklen_t *len)
{
	struct posix_socket *s = sock_get(fd);

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		fill_unix_addr(addr, len, s->unix_path);
		return 0;
	}
	if (s->type == SOCK_DGRAM && s->native_fd >= 0 && !s->local_port) {
		long ret = ironos_net_udp_local_port(s->native_fd);

		if (ret > 0)
			s->local_port = (uint16_t)ret;
	}
	fill_addr(addr, len, s->local_ip, s->local_port);
	return 0;
}

int getpeername(int fd, struct sockaddr *addr, socklen_t *len)
{
	struct posix_socket *s = sock_get(fd);

	if (!s) {
		errno = EBADF;
		return -1;
	}
	if (s->state != SOCK_CONNECTED) {
		errno = ENOTCONN;
		return -1;
	}
	if (s->domain == AF_UNIX) {
		fill_unix_addr(addr, len,
			       s->unix_peer[0] ? s->unix_peer : s->unix_path);
		return 0;
	}
	fill_addr(addr, len, s->peer_ip, s->peer_port);
	return 0;
}
