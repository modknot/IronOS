/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-socket-internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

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
