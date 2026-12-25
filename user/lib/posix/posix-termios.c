/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios console_termios;
static struct winsize console_winsize;
static int console_ready;

static void termios_defaults(void)
{
	if (console_ready)
		return;
	memset(&console_termios, 0, sizeof(console_termios));
	console_termios.c_iflag = ICRNL | IXON;
	console_termios.c_oflag = OPOST | ONLCR;
	console_termios.c_cflag = CS8 | CREAD | CLOCAL;
	console_termios.c_lflag = ISIG | ICANON | ECHO | ECHOE | ECHOK |
				  ECHOCTL | IEXTEN;
	console_termios.c_cc[VINTR] = 3;
	console_termios.c_cc[VQUIT] = 28;
	console_termios.c_cc[VERASE] = 127;
	console_termios.c_cc[VKILL] = 21;
	console_termios.c_cc[VEOF] = 4;
	console_termios.c_cc[VMIN] = 1;
	console_termios.c_cc[VTIME] = 0;
	console_termios.c_ispeed = B38400;
	console_termios.c_ospeed = B38400;
	console_winsize.ws_row = 25;
	console_winsize.ws_col = 80;
	console_ready = 1;
}

int tcgetattr(int fd, struct termios *termios_p)
{
	if (!termios_p) {
		errno = EFAULT;
		return -1;
	}
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	termios_defaults();
	*termios_p = console_termios;
	return 0;
}

int tcsetattr(int fd, int optional_actions, const struct termios *termios_p)
{
	if (!termios_p) {
		errno = EFAULT;
		return -1;
	}
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	if (optional_actions != TCSANOW && optional_actions != TCSADRAIN &&
	    optional_actions != TCSAFLUSH) {
		errno = EINVAL;
		return -1;
	}
	termios_defaults();
	console_termios = *termios_p;
	return 0;
}

int tcdrain(int fd)
{
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	return 0;
}

int tcflush(int fd, int queue_selector)
{
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	if (queue_selector < TCIFLUSH || queue_selector > TCIOFLUSH) {
		errno = EINVAL;
		return -1;
	}
	return 0;
}

int tcflow(int fd, int action)
{
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	if (action < TCOOFF || action > TCION) {
		errno = EINVAL;
		return -1;
	}
	return 0;
}

void cfmakeraw(struct termios *t)
{
	if (!t)
		return;
	t->c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR |
			ICRNL | IXON);
	t->c_oflag &= ~OPOST;
	t->c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
	t->c_cflag &= ~(CSIZE | PARENB);
	t->c_cflag |= CS8;
	t->c_cc[VMIN] = 1;
	t->c_cc[VTIME] = 0;
}

speed_t cfgetispeed(const struct termios *t)
{
	return t ? t->c_ispeed : 0;
}

speed_t cfgetospeed(const struct termios *t)
{
	return t ? t->c_ospeed : 0;
}

int cfsetispeed(struct termios *t, speed_t speed)
{
	if (!t) {
		errno = EINVAL;
		return -1;
	}
	t->c_ispeed = speed;
	return 0;
}

int cfsetospeed(struct termios *t, speed_t speed)
{
	if (!t) {
		errno = EINVAL;
		return -1;
	}
	t->c_ospeed = speed;
	return 0;
}

int tcsendbreak(int fd, int duration)
{
	(void)duration;
	if (!isatty(fd)) {
		errno = ENOTTY;
		return -1;
	}
	return 0;
}

char *ttyname(int fd)
{
	static char name[] = "/dev/tty";
	int kind = posix_fd_kind(fd, 0);

	if (kind != POSIX_FD_CONSOLE_IN && kind != POSIX_FD_CONSOLE_OUT) {
		errno = kind == POSIX_FD_NONE ? EBADF : ENOTTY;
		return 0;
	}
	return name;
}

int ttyname_r(int fd, char *buf, size_t buflen)
{
	int kind = posix_fd_kind(fd, 0);

	if (kind != POSIX_FD_CONSOLE_IN && kind != POSIX_FD_CONSOLE_OUT)
		return kind == POSIX_FD_NONE ? EBADF : ENOTTY;
	if (!buf || buflen < 9)
		return ERANGE;
	strcpy(buf, "/dev/tty");
	return 0;
}

char *ctermid(char *s)
{
	static char name[] = "/dev/tty";

	if (s) {
		strcpy(s, name);
		return s;
	}
	return name;
}

int ioctl(int fd, unsigned long request, ...)
{
	va_list ap;
	int kind = posix_fd_kind(fd, 0);

	if (kind == POSIX_FD_NONE) {
		errno = EBADF;
		return -1;
	}
	if (request == FIOCLEX || request == FIONCLEX || request == TCXONC ||
	    request == TCFLSH)
		return 0;
	va_start(ap, request);
	if (kind != POSIX_FD_CONSOLE_IN && kind != POSIX_FD_CONSOLE_OUT) {
		va_end(ap);
		errno = ENOTTY;
		return -1;
	}
	termios_defaults();
	switch (request) {
	case TCGETS: {
		struct termios *t = va_arg(ap, struct termios *);

		if (!t) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		*t = console_termios;
		va_end(ap);
		return 0;
	}
	case TCSETS:
	case TCSETSW:
	case TCSETSF: {
		const struct termios *t = va_arg(ap, const struct termios *);

		if (!t) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		console_termios = *t;
		va_end(ap);
		return 0;
	}
	case TIOCGWINSZ: {
		struct winsize *ws = va_arg(ap, struct winsize *);

		if (!ws) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		*ws = console_winsize;
		va_end(ap);
		return 0;
	}
	case TIOCSWINSZ: {
		const struct winsize *ws = va_arg(ap, const struct winsize *);

		if (!ws) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		console_winsize = *ws;
		va_end(ap);
		return 0;
	}
	case FIONREAD: {
		int *avail = va_arg(ap, int *);

		if (!avail) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		*avail = 0;
		va_end(ap);
		return 0;
	}
	case TIOCGPGRP: {
		pid_t *pgrp = va_arg(ap, pid_t *);

		if (!pgrp) {
			errno = EFAULT;
			va_end(ap);
			return -1;
		}
		*pgrp = getpgrp();
		va_end(ap);
		return 0;
	}
	case TIOCSPGRP:
	case TCSBRK:
	case TIOCEXCL:
	case TIOCNXCL:
	case TIOCSCTTY:
		va_end(ap);
		return 0;
	default:
		va_end(ap);
		errno = ENOTTY;
		return -1;
	}
}
