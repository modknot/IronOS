/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/mexi.h>
#include <ironos/io/memory.h>
#include <ironos/io/net.h>
#include <ironos/io/print.h>
#include <ironos/io/auth.h>
#include <ironos/io/crypto.h>
#include <ironos/io/string.h>
#include <ironos/io/crypto.h>

#include "shell.h"

#define FETCH_URL_MAX 512
#define FETCH_HOST_MAX 127
#define FETCH_PATH_MAX 384
#define FETCH_HEADER_MAX 1024
#define FETCH_TIMEOUT_MS 120000

struct fetch_url {
	char host[FETCH_HOST_MAX + 1];
	char host_header[FETCH_HOST_MAX + 8];
	char path[FETCH_PATH_MAX + 1];
	char filename[IO_NAME_MAX + 1];
	int https;
	u32 ip;
	u16 port;
};

struct http_download {
	struct io_node *file;
	struct iron_sha256_ctx sha;
	u8 expected_sha[32];
	char headers[FETCH_HEADER_MAX + 1];
	u32 header_len;
	u64 content_length;
	u64 body_received;
	int headers_done;
	int has_content_length;
	int status;
	int redirect;
	char location[FETCH_PATH_MAX + 1];
	int chunked;
	int chunk_state;
	u64 chunk_left;
	u32 chunk_digits;
};

static int parse_port(const char *text, const char *end, u16 *port)
{
	u32 value = 0;

	if (text >= end)
		return -EINVAL;
	while (text < end) {
		if (*text < '0' || *text > '9')
			return -EINVAL;
		value = value * 10 + (u32)(*text++ - '0');
		if (value > 65535)
			return -EINVAL;
	}
	if (!value)
		return -EINVAL;
	*port = (u16)value;
	return 0;
}

static int safe_filename(const char *name)
{
	size_t length = strlen(name);
	size_t i;

	if (!length || length > IO_NAME_MAX || length < 6 ||
	    (strcmp(name + length - 5, ".mexi") &&
	     strcmp(name + length - 5, ".meta")))
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+'))
			return 0;
	}
	return strcmp(name, ".mexi") != 0;
}

static int parse_url(const char *url, struct fetch_url *parsed)
{
	const char *authority;
	const char *path;
	const char *authority_end;
	const char *colon = NULL;
	const char *p;
	size_t host_len;
	size_t path_len;
	size_t filename_len;
	u16 port;
	int https = 0;

	if (!strncmp(url, "http://", 7)) {
		authority = url + 7;
		port = 80;
	} else if (!strncmp(url, "https://", 8)) {
		authority = url + 8;
		port = 443;
		https = 1;
	} else {
		return -EINVAL;
	}
	if (strlen(url) >= FETCH_URL_MAX)
		return -EINVAL;
	path = strchr(authority, '/');
	if (!path)
		return -EINVAL;
	authority_end = path;
	for (p = authority; p < authority_end; p++) {
		if (*p == '@' || *p == '#' || *p <= 0x20 || *p >= 0x7f)
			return -EINVAL;
		if (*p == ':') {
			if (colon)
				return -EINVAL;
			colon = p;
		}
	}
	host_len = (size_t)((colon ? colon : authority_end) - authority);
	if (!host_len || host_len > FETCH_HOST_MAX)
		return -EINVAL;
	memcpy(parsed->host, authority, host_len);
	parsed->host[host_len] = '\0';
	for (p = parsed->host; *p; p++) {
		if (!( (*p >= 'a' && *p <= 'z') ||
		       (*p >= 'A' && *p <= 'Z') ||
		       (*p >= '0' && *p <= '9') || *p == '.' || *p == '-'))
			return -EINVAL;
	}
	if (colon && parse_port(colon + 1, authority_end, &port) < 0)
		return -EINVAL;
	parsed->port = port;
	parsed->https = https;

	path_len = strlen(path);
	if (!path_len || path_len > FETCH_PATH_MAX)
		return -EINVAL;
	for (p = path; *p; p++) {
		if (*p <= 0x20 || *p >= 0x7f || *p == '#')
			return -EINVAL;
	}
	memcpy(parsed->path, path, path_len + 1);

	{
		const char *end = strchr(path, '?');
		const char *name = path;

		if (end)
			path_len = (size_t)(end - path);
		name = path + path_len;
		while (name > path && name[-1] != '/')
			name--;
		filename_len = (size_t)(path + path_len - name);
		if (!filename_len || filename_len > IO_NAME_MAX)
			return -EINVAL;
		memcpy(parsed->filename, name, filename_len);
		parsed->filename[filename_len] = '\0';
	}
	if (!safe_filename(parsed->filename))
		return -EINVAL;

	if (colon &&
	    !((https && port == 443) || (!https && port == 80)))
		snprintf(parsed->host_header, sizeof(parsed->host_header),
			 "%s:%u", parsed->host, port);
	else
		strcpy(parsed->host_header, parsed->host);

	if (net_parse_ip(parsed->host, &parsed->ip) < 0 &&
	    net_dns_lookup(parsed->host, &parsed->ip, 5000) < 0)
		return -ENOENT;
	return 0;
}

static int hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int parse_sha256(const char *text, u8 digest[32])
{
	u32 i;

	if (strlen(text) != 64)
		return -EINVAL;
	for (i = 0; i < 32; i++) {
		int high = hex_value(text[i * 2]);
		int low = hex_value(text[i * 2 + 1]);

		if (high < 0 || low < 0)
			return -EINVAL;
		digest[i] = (u8)((high << 4) | low);
	}
	return 0;
}

static int ascii_equal(const char *a, const char *b)
{
	while (*a && *b) {
		char x = *a++;
		char y = *b++;

		if (x >= 'A' && x <= 'Z')
			x = (char)(x - 'A' + 'a');
		if (y >= 'A' && y <= 'Z')
			y = (char)(y - 'A' + 'a');
		if (x != y)
			return 0;
	}
	return *a == *b;
}

static int parse_content_length(char *value, u64 *length)
{
	u64 result = 0;

	if (!*value)
		return -EINVAL;
	while (*value) {
		u32 digit;

		if (*value < '0' || *value > '9')
			return -EINVAL;
		digit = (u32)(*value++ - '0');
		if (result > (~(u64)0 - digit) / 10)
			return -EFBIG;
		result = result * 10 + digit;
	}
	if (!result)
		return -EINVAL;
	*length = result;
	return 0;
}

static int header_has_chunked(const char *value)
{
	while (*value) {
		if (ascii_equal(value, "chunked"))
			return 1;
		value++;
	}
	return 0;
}

static int parse_http_headers(struct http_download *download)
{
	char *line = download->headers;
	char *line_end = strstr(line, "\r\n");
	int code;

	if (!line_end)
		return -EINVAL;
	*line_end = '\0';
	if (strncmp(line, "HTTP/1.0 ", 9) && strncmp(line, "HTTP/1.1 ", 9))
		return -EINVAL;
	if (line[9] < '1' || line[9] > '5' || line[10] < '0' || line[10] > '9' ||
	    line[11] < '0' || line[11] > '9')
		return -EINVAL;
	code = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
	download->status = code;
	if (code == 301 || code == 302 || code == 303 || code == 307 ||
	    code == 308)
		download->redirect = 1;
	else if (code != 200)
		return -EINVAL;
	line = line_end + 2;
	while (*line) {
		char *colon;
		char *value;
		char *end;

		line_end = strstr(line, "\r\n");
		if (!line_end)
			return -EINVAL;
		if (line_end == line)
			break;
		*line_end = '\0';
		if (*line == ' ' || *line == '\t')
			return -EINVAL;
		colon = strchr(line, ':');
		if (!colon)
			return -EINVAL;
		*colon = '\0';
		value = colon + 1;
		while (*value == ' ' || *value == '\t')
			value++;
		end = value + strlen(value);
		while (end > value && (end[-1] == ' ' || end[-1] == '\t'))
			*--end = '\0';
		if (ascii_equal(line, "content-length")) {
			if (download->has_content_length ||
			    parse_content_length(value,
						 &download->content_length) < 0)
				return -EINVAL;
			download->has_content_length = 1;
		} else if (ascii_equal(line, "transfer-encoding")) {
			if (!header_has_chunked(value))
				return -ENOTSUP;
			download->chunked = 1;
		} else if (ascii_equal(line, "location") && download->redirect) {
			if (!*value || strlen(value) > FETCH_PATH_MAX)
				return -EINVAL;
			strcpy(download->location, value);
		} else if (ascii_equal(line, "content-encoding") &&
			   !ascii_equal(value, "identity")) {
			return -ENOTSUP;
		}
		line = line_end + 2;
	}
	if (download->redirect)
		return download->location[0] ? 0 : -EINVAL;
	if (download->chunked)
		return 0;
	return download->has_content_length ? 0 : 0;
}

static int consume_body(struct http_download *download,
			const u8 *data, u32 len)
{
	if (!download->headers_done)
		return -EINVAL;
	if (download->has_content_length &&
	    (download->body_received > download->content_length ||
	     len > download->content_length - download->body_received))
		return -EFBIG;
	if (io_fs_write_at(download->file, data, len,
		      download->body_received) != (ssize_t)len)
		return -EIO;
	iron_sha256_update(&download->sha, data, len);
	download->body_received += len;
	return 0;
}

static int consume_chunked(struct http_download *download, const u8 *data,
			   u32 len)
{
	u32 i = 0;

	while (i < len) {
		if (download->chunk_state == 3)
			return 0;
		if (download->chunk_state == 0) {
			while (i < len) {
				char c = (char)data[i++];

				if (c == '\n') {
					if (download->chunk_left == 0) {
						download->chunk_state = 3;
					} else {
						download->chunk_state = 1;
					}
					break;
				}
				if (c == ';') {
					download->chunk_digits |= 0x80000000u;
					continue;
				}
				if (!(download->chunk_digits & 0x80000000u) &&
				    hex_value(c) >= 0 &&
				    download->chunk_digits < 12) {
					download->chunk_left = download->chunk_left * 16 +
							      (u64)hex_value(c);
					download->chunk_digits++;
				}
			}
		} else if (download->chunk_state == 1) {
			u32 take = len - i;
			int rc;

			if ((u64)take > download->chunk_left)
				take = (u32)download->chunk_left;
			rc = consume_body(download, data + i, take);
			if (rc < 0)
				return rc;
			i += take;
			download->chunk_left -= take;
			if (download->chunk_left == 0)
				download->chunk_state = 2;
		} else if (download->chunk_state == 2) {
			while (i < len) {
				char c = (char)data[i++];

				if (c == '\n') {
					download->chunk_state = 0;
					download->chunk_left = 0;
					download->chunk_digits = 0;
					break;
				}
			}
		}
	}
	return 0;
}

static int http_receive(const u8 *data, u32 len, void *arg)
{
	struct http_download *download = arg;
	u32 i = 0;

	if (!download->headers_done) {
		while (i < len) {
			if (download->header_len == FETCH_HEADER_MAX)
				return -E2BIG;
			download->headers[download->header_len++] = (char)data[i++];
			if (download->header_len >= 4 &&
			    !memcmp(download->headers + download->header_len - 4,
				    "\r\n\r\n", 4)) {
				download->headers[download->header_len] = '\0';
				if (parse_http_headers(download) < 0)
					return -EINVAL;
				download->headers_done = 1;
				break;
			}
		}
	}
	if (!download->headers_done || download->redirect || i >= len)
		return 0;
	if (download->chunked)
		return consume_chunked(download, data + i, len - i);
	return consume_body(download, data + i, len - i);
}

static int http_transfer(const struct fetch_url *parsed, const char *request,
			 u32 request_len, struct http_download *download)
{
	static u8 buf[2048];
	int tls = parsed->https;
	int cid = -1;

	if (tls) {
		if (tls_connect(parsed->host, parsed->ip, parsed->port, 8000) < 0)
			return -1;
		if (tls_write(request, request_len) < 0) {
			tls_close();
			return -1;
		}
	} else {
		cid = net_tcp_open(parsed->ip, parsed->port, 5000);
		if (cid < 0)
			return -1;
		if (net_tcp_send(cid, request, request_len) < 0) {
			net_tcp_close(cid);
			return -1;
		}
	}
	for (u32 total = 0; total < 32u * 1024u * 1024u;) {
		int n = tls ? tls_read(buf, sizeof(buf), 10000) :
			      net_tcp_recv(cid, buf, sizeof(buf), 10000);
		int rc;

		if (n <= 0)
			break;
		total += (u32)n;
		rc = http_receive(buf, (u32)n, download);
		if (rc < 0) {
			if (tls)
				tls_close();
			else
				net_tcp_close(cid);
			return rc;
		}
		if (download->headers_done &&
		    (download->redirect ||
		     (download->chunked && download->chunk_state == 3) ||
		     (download->has_content_length &&
		      download->body_received == download->content_length)))
			break;
	}
	if (tls)
		tls_close();
	else
		net_tcp_close(cid);
	return 0;
}

int pkg_fetch_to(const char *url, const char *sha256_text,
		 const char *target)
{
	struct fetch_url parsed;
	static struct http_download download;
	struct io_node *file;
	static char request[1024];
	static char current_url[FETCH_URL_MAX];
	static char next_url[FETCH_URL_MAX];
	char generated_target[IO_NAME_MAX + sizeof("/iron/work/")];
	u8 digest[32];
	u8 difference = 0;
	u32 i;
	int request_len;
	int ret;
	int attempt;
	int final_ok = 0;

	if (io_auth_cred()->uid != 0) {
		io_print("pkg: fetch requires overlord\n");
		return -EPERM;
	}
	memset(&parsed, 0, sizeof(parsed));
	if (sha256_text) {
		ret = parse_sha256(sha256_text, digest);
		if (ret < 0) {
			io_print("pkg: SHA-256 must be 64 hexadecimal characters\n");
			return ret;
		}
	}
	ret = parse_url(url, &parsed);
	if (ret < 0) {
		io_print("pkg: invalid HTTP package URL (%d)\n", ret);
		return ret;
	}
	if (!target) {
		snprintf(generated_target, sizeof(generated_target),
			 "/iron/work/%s", parsed.filename);
		target = generated_target;
	}
	if (io_fs_lookup(target, io_fs_root())) {
		io_print("pkg: %s already exists\n", target);
		return -EEXIST;
	}
	if (!io_fs_lookup("/iron/work", io_fs_root())) {
		ret = io_fs_mkdir(io_fs_root(), "/iron/work");
		if (ret < 0 && ret != -EEXIST) {
			io_print("pkg: temporary storage unavailable (%d)\n", ret);
			return ret;
		}
	}
	file = io_fs_create_file(io_fs_root(), target);
	if (!file) {
		io_print("pkg: cannot create %s\n", target);
		return -EIO;
	}
	if (io_fs_chmod(file, 0600) < 0 ||
	    io_fs_set_label(file, "system_conf_t") < 0) {
		(void)io_fs_unlink(io_fs_root(), target);
		io_print("pkg: cannot protect temporary download\n");
		return -EIO;
	}
	strncpy(current_url, url, sizeof(current_url) - 1);
	current_url[sizeof(current_url) - 1] = 0;
	ret = -EIO;
	for (attempt = 0; attempt < 6; attempt++) {
		memset(&download, 0, sizeof(download));
		download.file = file;
		if (sha256_text)
			memcpy(download.expected_sha, digest, sizeof(digest));
		iron_sha256_init(&download.sha);

		request_len = snprintf(request, sizeof(request),
				       "GET %s HTTP/1.1\r\nHost: %s\r\n"
				       "User-Agent: IronOS/0.2\r\n"
				       "Accept-Encoding: identity\r\n"
				       "Connection: close\r\n\r\n",
				       parsed.path, parsed.host_header);
		if (request_len < 0 || (size_t)request_len >= sizeof(request)) {
			ret = -EINVAL;
			goto failed;
		}
		ret = http_transfer(&parsed, request, (u32)request_len, &download);
		if (download.headers_done && download.redirect) {
			const char *loc = download.location;
			const char *scheme = parsed.https ? "https" : "http";

			if (attempt == 5)
				break;
			if (!strncmp(loc, "http://", 7) ||
			    !strncmp(loc, "https://", 8))
				snprintf(next_url, sizeof(next_url), "%s", loc);
			else if (!strncmp(loc, "//", 2))
				snprintf(next_url, sizeof(next_url), "%s:%s",
					 scheme, loc);
			else if (loc[0] == '/')
				snprintf(next_url, sizeof(next_url), "%s://%s%s",
					 scheme, parsed.host_header, loc);
			else {
				const char *slash = strrchr(parsed.path, '/');
				size_t dir_len = slash ?
					(size_t)(slash - parsed.path + 1) : 1;

				if (dir_len + strlen(loc) >= FETCH_PATH_MAX)
					break;
				snprintf(next_url, sizeof(next_url),
					 "%s://%s%.*s%s", scheme,
					 parsed.host_header, (int)dir_len,
					 parsed.path, loc);
			}
			(void)io_fs_unlink(io_fs_root(), target);
			memset(&parsed, 0, sizeof(parsed));
			if (parse_url(next_url, &parsed) < 0)
				break;
			file = io_fs_create_file(io_fs_root(), target);
			if (!file) {
				ret = -EIO;
				goto failed;
			}
			if (io_fs_chmod(file, 0600) < 0 ||
			    io_fs_set_label(file, "system_conf_t") < 0) {
				(void)io_fs_unlink(io_fs_root(), target);
				ret = -EIO;
				goto failed;
			}
			strcpy(current_url, next_url);
			continue;
		}
		if (ret < 0 || !download.headers_done)
			break;
		if (download.chunked) {
			if (download.chunk_state != 3) {
				ret = -EIO;
				break;
			}
		} else if (download.has_content_length &&
			   download.body_received != download.content_length) {
			ret = -EIO;
			break;
		}
		ret = 0;
		final_ok = 1;
		break;
	}
	if (ret < 0 || !final_ok) {
		if (ret >= 0)
			ret = -EIO;
		goto failed;
	}
	if (sha256_text) {
		iron_sha256_final(&download.sha, digest);
		for (i = 0; i < sizeof(digest); i++)
			difference |= digest[i] ^ download.expected_sha[i];
		if (difference) {
			ret = -EACCES;
			goto failed;
		}
	}
	if (io_fs_chmod(file, 0600) < 0 ||
	    io_fs_set_label(file, "public_content_t") < 0) {
		ret = -EIO;
		goto failed;
	}
	io_print("pkg: downloaded and SHA-256 verified %s\n", target);
	return 0;

failed:
	(void)io_fs_unlink(io_fs_root(), target);
	io_print("pkg: download rejected or failed (%d)\n", ret);
	return ret;
}

void cmd_pkg_fetch(const char *url, const char *sha256_text)
{
	(void)pkg_fetch_to(url, sha256_text, NULL);
}
