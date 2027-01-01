/* SPDX-License-Identifier: GPL-2.0 */
/*
 * RFB 3.8 / 3.3 remote framebuffer server for IronOS.
 * Shares the linear framebuffer and injects keyboard/pointer events through
 * SYS_INPUT_INJECT.  Raw encoding only; optional VNC authentication.
 */
#include "ironos_rt.h"
#include <ironos/io/io.h>
#include <ironos/io/string.h>
#include "vnc-des.h"

#define TILE_W 64
#define TILE_H 32
#define MAX_TILE_LIST 2048

struct client_fmt {
	uint8_t bpp;
	uint8_t big_endian;
	uint8_t true_colour;
	uint16_t rmax, gmax, bmax;
	uint8_t rshift, gshift, bshift;
};

static uint32_t *fb;
static uint32_t *shadow;
static int fb_w, fb_h, fb_stride;
static struct client_fmt fmt = { 32, 0, 1, 255, 255, 255, 16, 8, 0 };

static uint16_t get16(const uint8_t *p)
{
	return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t get32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | p[3];
}

static void put16(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static int send_all(long fd, const void *buf, size_t len)
{
	const uint8_t *p = buf;
	size_t off = 0;

	while (off < len) {
		long n = ironos_net_send(fd, p + off, len - off);

		if (n <= 0)
			return -1;
		off += (size_t)n;
	}
	return 0;
}

static int recv_exact(long fd, void *buf, size_t len, unsigned int timeout_ms)
{
	uint8_t *p = buf;
	size_t off = 0;
	unsigned long deadline = ironos_uptime() + timeout_ms;

	while (off < len) {
		long n = ironos_net_recv(fd, p + off, len - off, 10);

		if (n > 0) {
			off += (size_t)n;
			continue;
		}
		if (n == 0)
			return -1;
		if (ironos_uptime() >= deadline)
			return -1;
	}
	return 0;
}

static void inject_key(uint32_t keysym)
{
	struct ironos_input_event ev;
	int c = -1;

	if (keysym >= 0x20 && keysym <= 0x7e)
		c = (int)keysym;
	else if (keysym == 0xff08)
		c = '\b';
	else if (keysym == 0xff09)
		c = '\t';
	else if (keysym == 0xff0d || keysym == 0xff0a)
		c = '\n';
	else if (keysym == 0xff1b)
		c = 27;
	else if (keysym == 0xffff)
		c = 127;
	if (c < 0)
		return;
	ev.type = IRONOS_INPUT_KEY;
	ev.a = c;
	ev.b = 0;
	ev.c = 0;
	(void)ironos_input_inject(&ev);
}

static void inject_pointer(int x, int y, uint32_t buttons, int wheel)
{
	struct ironos_input_event ev;

	ev.type = IRONOS_INPUT_MOUSE_ABS;
	ev.a = x;
	ev.b = y;
	ev.c = (int32_t)((buttons & 0xff) | ((uint32_t)(signed char)wheel << 8));
	(void)ironos_input_inject(&ev);
}

static int tile_changed(int tx, int ty)
{
	int x = tx * TILE_W;
	int y = ty * TILE_H;
	int w = fb_w - x < TILE_W ? fb_w - x : TILE_W;
	int h = fb_h - y < TILE_H ? fb_h - y : TILE_H;
	int row;

	for (row = 0; row < h; row++) {
		const uint32_t *a = fb + (u64)(y + row) * fb_stride + x;
		const uint32_t *b = shadow + (u64)(y + row) * fb_w + x;

		if (memcmp(a, b, (size_t)w * 4) != 0)
			return 1;
	}
	return 0;
}

static void copy_tile_shadow(int tx, int ty)
{
	int x = tx * TILE_W;
	int y = ty * TILE_H;
	int w = fb_w - x < TILE_W ? fb_w - x : TILE_W;
	int h = fb_h - y < TILE_H ? fb_h - y : TILE_H;
	int row;

	for (row = 0; row < h; row++)
		memcpy(shadow + (u64)(y + row) * fb_w + x,
		       fb + (u64)(y + row) * fb_stride + x, (size_t)w * 4);
}

static void convert_pixel(uint32_t rgb, uint8_t out[4])
{
	if (fmt.bpp == 32 && fmt.true_colour &&
	    fmt.rshift == 16 && fmt.gshift == 8 && fmt.bshift == 0 &&
	    fmt.rmax == 255 && fmt.gmax == 255 && fmt.bmax == 255 &&
	    !fmt.big_endian) {
		out[0] = (uint8_t)(rgb & 0xff);
		out[1] = (uint8_t)((rgb >> 8) & 0xff);
		out[2] = (uint8_t)((rgb >> 16) & 0xff);
		out[3] = 0;
		return;
	}
	if (fmt.bpp == 32 && fmt.true_colour) {
		uint32_t r = (rgb >> 16) & 0xff;
		uint32_t g = (rgb >> 8) & 0xff;
		uint32_t b = rgb & 0xff;
		uint32_t v;

		if (fmt.rmax && fmt.rmax != 255)
			r = (r * fmt.rmax + 127) / 255;
		if (fmt.gmax && fmt.gmax != 255)
			g = (g * fmt.gmax + 127) / 255;
		if (fmt.bmax && fmt.bmax != 255)
			b = (b * fmt.bmax + 127) / 255;
		v = (r << fmt.rshift) | (g << fmt.gshift) | (b << fmt.bshift);
		if (fmt.big_endian) {
			out[0] = (uint8_t)(v >> 24);
			out[1] = (uint8_t)(v >> 16);
			out[2] = (uint8_t)(v >> 8);
			out[3] = (uint8_t)v;
		} else {
			out[0] = (uint8_t)v;
			out[1] = (uint8_t)(v >> 8);
			out[2] = (uint8_t)(v >> 16);
			out[3] = (uint8_t)(v >> 24);
		}
		return;
	}
	out[0] = (uint8_t)(rgb & 0xff);
	out[1] = (uint8_t)((rgb >> 8) & 0xff);
	out[2] = (uint8_t)((rgb >> 16) & 0xff);
	out[3] = 0;
}

static int send_rect(long fd, int x, int y, int w, int h)
{
	static uint8_t rowbuf[TILE_W * 4];
	int row;

	for (row = 0; row < h; row++) {
		const uint32_t *src = fb + (u64)(y + row) * fb_stride + x;
		int col;

		for (col = 0; col < w; col++)
			convert_pixel(src[col] & 0xffffff, rowbuf + col * 4);
		if (send_all(fd, rowbuf, (size_t)w * 4) < 0)
			return -1;
	}
	return 0;
}

static int send_update(long fd, int x0, int y0, int w0, int h0, int full)
{
	uint8_t head[4];
	uint16_t list[MAX_TILE_LIST];
	int count = 0;
	int tx, ty;
	int x1 = x0 + w0;
	int y1 = y0 + h0;
	int i;

	if (x0 < 0)
		x0 = 0;
	if (y0 < 0)
		y0 = 0;
	if (x1 > fb_w)
		x1 = fb_w;
	if (y1 > fb_h)
		y1 = fb_h;
	for (ty = 0; ty * TILE_H < y1; ty++) {
		for (tx = 0; tx * TILE_W < x1; tx++) {
			int tx0 = tx * TILE_W;
			int ty0 = ty * TILE_H;
			int x = tx0 < x0 ? x0 : tx0;
			int y = ty0 < y0 ? y0 : ty0;
			int xe = tx0 + TILE_W > x1 ? x1 : tx0 + TILE_W;
			int ye = ty0 + TILE_H > y1 ? y1 : ty0 + TILE_H;

			if (x >= xe || y >= ye)
				continue;
			if (full || tile_changed(tx, ty)) {
				if (count >= MAX_TILE_LIST)
					break;
				list[count++] = (uint16_t)((ty << 8) | tx);
			}
		}
	}
	if (!count)
		return 0;
	head[0] = 0;
	head[1] = 0;
	put16(head + 2, (uint32_t)count);
	if (send_all(fd, head, 4) < 0)
		return -1;
	for (i = 0; i < count; i++) {
		int txi = list[i] & 0xff;
		int tyi = list[i] >> 8;
		int tx0 = txi * TILE_W;
		int ty0 = tyi * TILE_H;
		int x = tx0 < x0 ? x0 : tx0;
		int y = ty0 < y0 ? y0 : ty0;
		int xe = tx0 + TILE_W > x1 ? x1 : tx0 + TILE_W;
		int ye = ty0 + TILE_H > y1 ? y1 : ty0 + TILE_H;
		int w = xe - x;
		int h = ye - y;
		uint8_t rh[12];

		put16(rh + 0, (uint32_t)x);
		put16(rh + 2, (uint32_t)y);
		put16(rh + 4, (uint32_t)w);
		put16(rh + 6, (uint32_t)h);
		put32(rh + 8, 0);
		if (send_all(fd, rh, 12) < 0)
			return -1;
		if (send_rect(fd, x, y, w, h) < 0)
			return -1;
		if (x == tx0 && y == ty0 &&
		    w == (fb_w - tx0 < TILE_W ? fb_w - tx0 : TILE_W) &&
		    h == (fb_h - ty0 < TILE_H ? fb_h - ty0 : TILE_H))
			copy_tile_shadow(txi, tyi);
	}
	return count;
}

static int vnc_auth(long fd, const char *password, int minor)
{
	uint8_t challenge[16], response[16], expect[16], key[8];
	uint8_t result[4] = { 0, 0, 0, 0 };
	int i;

	if (!password || !password[0])
		return 0;
	for (i = 0; i < 16; i++)
		challenge[i] = (uint8_t)(0xa5 ^ (i * 37) ^
					 (ironos_uptime() >> ((i & 3) * 8)));
	vnc_des_key_from_password(password, key);
	vnc_des_encrypt(key, challenge, expect);
	vnc_des_encrypt(key, challenge + 8, expect + 8);
	if (send_all(fd, challenge, 16) < 0)
		return -1;
	if (recv_exact(fd, response, 16, 5000) < 0)
		return -1;
	if (memcmp(response, expect, 16) != 0) {
		result[3] = 1;
		(void)send_all(fd, result, 4);
		if (minor >= 8) {
			result[3] = 0;
			(void)send_all(fd, result, 4);
		}
		return -1;
	}
	if (send_all(fd, result, 4) < 0)
		return -1;
	return 0;
}

static int handle_client(long fd, const char *password)
{
	static char version[12];
	char server_ver[] = "RFB 003.008\n";
	uint8_t sec[2];
	uint8_t chosen;
	uint8_t client_init;
	uint8_t server_init[24 + 32];
	uint8_t msg[32];
	int minor;
	int pending = 0;
	int full_req = 1;
	int rx = 0, ry = 0, rw = fb_w, rh = fb_h;
	uint32_t last_mask = 0;

	if (send_all(fd, server_ver, 12) < 0)
		return -1;
	if (recv_exact(fd, version, 12, 5000) < 0)
		return -1;
	if (memcmp(version, "RFB ", 4) != 0)
		return -1;
	minor = (version[8] - '0') * 100 + (version[9] - '0') * 10 +
		(version[10] - '0');
	if (minor >= 7) {
		sec[0] = 1;
		sec[1] = (password && password[0]) ? 2 : 1;
		if (send_all(fd, sec, 2) < 0)
			return -1;
		if (recv_exact(fd, &chosen, 1, 5000) < 0)
			return -1;
		if (chosen != sec[1])
			return -1;
	} else {
		uint8_t type[4];

		put32(type, (password && password[0]) ? 2 : 1);
		if (send_all(fd, type, 4) < 0)
			return -1;
	}
	if (password && password[0]) {
		if (vnc_auth(fd, password, minor) < 0)
			return -1;
	} else if (minor >= 8) {
		uint8_t ok[4] = { 0, 0, 0, 0 };

		if (send_all(fd, ok, 4) < 0)
			return -1;
	}
	if (recv_exact(fd, &client_init, 1, 5000) < 0)
		return -1;
	(void)client_init;
	put16(server_init + 0, (uint32_t)fb_w);
	put16(server_init + 2, (uint32_t)fb_h);
	server_init[4] = 32;
	server_init[5] = 24;
	server_init[6] = 0;
	server_init[7] = 1;
	put16(server_init + 8, 255);
	put16(server_init + 10, 255);
	put16(server_init + 12, 255);
	server_init[14] = 16;
	server_init[15] = 8;
	server_init[16] = 0;
	memset(server_init + 17, 0, 3);
	put32(server_init + 20, 9);
	memcpy(server_init + 24, "IronOS VNC", 9);
	if (send_all(fd, server_init, 24 + 9) < 0)
		return -1;

	for (;;) {
		long r = ironos_net_recv(fd, msg, 1, 12);

		if (r == 0)
			break;
		if (r > 0) {
			uint8_t type = msg[0];

			if (type == 0) {
				if (recv_exact(fd, msg, 19, 3000) < 0)
					break;
				if (msg[3] == 32 && msg[6]) {
					fmt.bpp = 32;
					fmt.big_endian = msg[4];
					fmt.true_colour = msg[6];
					fmt.rmax = get16(msg + 7);
					fmt.gmax = get16(msg + 9);
					fmt.bmax = get16(msg + 11);
					fmt.rshift = msg[13];
					fmt.gshift = msg[14];
					fmt.bshift = msg[15];
				}
			} else if (type == 2) {
				uint16_t n;

				if (recv_exact(fd, msg, 3, 3000) < 0)
					break;
				n = get16(msg + 1);
				while (n) {
					uint16_t chunk = n > 16 ? 16 : n;

					if (recv_exact(fd, msg, (size_t)chunk * 4, 3000) < 0)
						return -1;
					n -= chunk;
				}
			} else if (type == 3) {
				if (recv_exact(fd, msg, 9, 3000) < 0)
					break;
				rx = get16(msg + 1);
				ry = get16(msg + 3);
				rw = get16(msg + 5);
				rh = get16(msg + 7);
				if (!msg[0])
					full_req = 1;
				pending = 1;
			} else if (type == 4) {
				if (recv_exact(fd, msg, 7, 3000) < 0)
					break;
				if (msg[0])
					inject_key(get32(msg + 3));
			} else if (type == 5) {
				uint32_t mask;
				int x, y, wheel = 0;
				uint32_t mapped;

				if (recv_exact(fd, msg, 5, 3000) < 0)
					break;
				mask = msg[0];
				x = get16(msg + 1);
				y = get16(msg + 3);
				if ((mask & 8) && !(last_mask & 8))
					wheel = 1;
				if ((mask & 16) && !(last_mask & 16))
					wheel = -1;
				last_mask = mask;
				mapped = 0;
				if (mask & 1)
					mapped |= 1;
				if (mask & 2)
					mapped |= 2;
				if (mask & 4)
					mapped |= 4;
				inject_pointer(x, y, mapped, wheel);
			} else if (type == 6) {
				uint32_t len;

				if (recv_exact(fd, msg, 7, 3000) < 0)
					break;
				len = get32(msg + 3);
				while (len) {
					uint32_t chunk = len > 16 ? 16 : len;

					if (recv_exact(fd, msg, chunk, 3000) < 0)
						return -1;
					len -= chunk;
				}
			} else {
				break;
			}
		}
		if (pending) {
			int sent;

			if (full_req) {
				sent = send_update(fd, rx, ry, rw, rh, 1);
				if (sent < 0)
					break;
				pending = 0;
				full_req = 0;
			} else {
				sent = send_update(fd, rx, ry, rw, rh, 0);
				if (sent < 0)
					break;
				if (sent > 0)
					pending = 0;
			}
		}
	}
	return 0;
}

int ironos_main(int argc, char **argv)
{
	struct ironos_display disp;
	unsigned int port = 5900;
	const char *password = "";
	long listener;
	int i;

	for (i = 1; i < argc; i++) {
		if (!rt_strcmp(argv[i], "-p") && i + 1 < argc)
			password = argv[++i];
		else
			port = (unsigned int)rt_atoi(argv[i]);
	}
	if (!port || port > 65535)
		port = 5900;
	if (ironos_display_info(&disp) < 0 || !disp.width || !disp.height) {
		rt_puts("vnc: no framebuffer\n");
		return 1;
	}
	fb = (uint32_t *)ironos_display_map();
	if (!fb) {
		rt_puts("vnc: display map failed\n");
		return 1;
	}
	fb_w = (int)disp.width;
	fb_h = (int)disp.height;
	fb_stride = disp.stride ? (int)disp.stride : fb_w;
	shadow = ironos_mem_alloc((size_t)fb_w * (size_t)fb_h * 4);
	if (!shadow) {
		rt_puts("vnc: out of memory\n");
		return 1;
	}
	for (i = 0; i < fb_h; i++)
		memcpy(shadow + (size_t)i * fb_w,
		       fb + (size_t)i * fb_stride, (size_t)fb_w * 4);
	listener = ironos_net_listen(port);
	if (listener < 0) {
		rt_printf("vnc: listen on %u failed\n", port);
		return 1;
	}
	rt_printf("vnc: listening on port %u%s (%dx%d)\n", port,
		  password[0] ? " with password" : " without password",
		  fb_w, fb_h);
	for (;;) {
		long cfd = ironos_net_accept(listener, 20);

		if (cfd < 0) {
			ironos_sleep(10);
			continue;
		}
		rt_puts("vnc: client connected\n");
		(void)handle_client(cfd, password);
		ironos_net_close(cfd);
		rt_puts("vnc: client disconnected\n");
	}
	return 0;
}
