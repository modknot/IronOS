/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mexi.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/sha256.h>
#include <kernel/string.h>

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
	char filename[NAME_MAX + 1];
	u32 ip;
	u16 port;
};

struct http_download {
	struct inode *file;
	struct iron_sha256_ctx sha;
	u8 expected_sha[32];
	char headers[FETCH_HEADER_MAX + 1];
	u32 header_len;
	u64 content_length;
	u64 body_received;
	int headers_done;
	int has_content_length;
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

	if (!length || length > NAME_MAX || length < 6 ||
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
	u16 port = 80;

	if (strncmp(url, "http://", 7) || strlen(url) >= FETCH_URL_MAX)
		return -EINVAL;
	authority = url + 7;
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
		if (!filename_len || filename_len > NAME_MAX)
			return -EINVAL;
		memcpy(parsed->filename, name, filename_len);
		parsed->filename[filename_len] = '\0';
	}
	if (!safe_filename(parsed->filename))
		return -EINVAL;

	if (colon)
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

static int parse_http_headers(struct http_download *download)
{
	char *line = download->headers;
	char *line_end = strstr(line, "\r\n");
	int status_ok;

	if (!line_end)
		return -EINVAL;
	*line_end = '\0';
	status_ok = (!strncmp(line, "HTTP/1.0 ", 9) ||
		     !strncmp(line, "HTTP/1.1 ", 9)) &&
		    !strncmp(line + 9, "200", 3) &&
		    (line[12] == ' ' || line[12] == '\0');
	if (!status_ok)
		return -EINVAL;
	line = line_end + 2;
	while (*line) {
		char *colon;
		char *value;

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
		if (ascii_equal(line, "content-length")) {
			if (download->has_content_length ||
			    parse_content_length(value,
						 &download->content_length) < 0)
				return -EINVAL;
			download->has_content_length = 1;
		} else if (ascii_equal(line, "transfer-encoding")) {
			return -ENOTSUP;
		} else if (ascii_equal(line, "content-encoding") &&
			   !ascii_equal(value, "identity")) {
			return -ENOTSUP;
		}
		line = line_end + 2;
	}
	return download->has_content_length ? 0 : -EINVAL;
}

static int consume_body(struct http_download *download,
			const u8 *data, u32 len)
{
	if (!download->headers_done ||
	    download->body_received > download->content_length ||
	    len > download->content_length - download->body_received)
		return -EFBIG;
	if (vfs_write(download->file, data, len,
		      download->body_received) != (ssize_t)len)
		return -EIO;
	iron_sha256_update(&download->sha, data, len);
	download->body_received += len;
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
	if (download->headers_done && i < len)
		return consume_body(download, data + i, len - i);
	return 0;
}

int pkg_fetch_to(const char *url, const char *sha256_text,
		 const char *target)
{
	struct fetch_url parsed;
	struct http_download download;
	struct inode *file;
	char request[1024];
	char generated_target[NAME_MAX + sizeof("/iron/work/")];
	u8 digest[32];
	u8 difference = 0;
	u32 i;
	int request_len;
	int ret;

	if (security_current_cred()->uid != 0) {
		printk("pkg: fetch requires root\n");
		return -EPERM;
	}
	memset(&parsed, 0, sizeof(parsed));
	if (sha256_text) {
		ret = parse_sha256(sha256_text, digest);
		if (ret < 0) {
			printk("pkg: SHA-256 must be 64 hexadecimal characters\n");
			return ret;
		}
	}
	ret = parse_url(url, &parsed);
	if (ret < 0) {
		printk("pkg: invalid HTTP package URL (%d)\n", ret);
		return ret;
	}
	if (!target) {
		snprintf(generated_target, sizeof(generated_target),
			 "/iron/work/%s", parsed.filename);
		target = generated_target;
	}
	if (vfs_lookup_path(target, ramfs_root())) {
		printk("pkg: %s already exists\n", target);
		return -EEXIST;
	}
	if (!vfs_lookup_path("/iron/work", ramfs_root())) {
		ret = vfs_mkdir(ramfs_root(), "/iron/work");
		if (ret < 0 && ret != -EEXIST) {
			printk("pkg: temporary storage unavailable (%d)\n", ret);
			return ret;
		}
	}
	file = vfs_create_file(ramfs_root(), target);
	if (!file) {
		printk("pkg: cannot create %s\n", target);
		return -EIO;
	}
	if (vfs_chmod(file, 0600) < 0 ||
	    vfs_set_label(file, "system_conf_t") < 0) {
		(void)vfs_unlink(ramfs_root(), target);
		printk("pkg: cannot protect temporary download\n");
		return -EIO;
	}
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
	ret = net_tcp_request_stream(parsed.ip, parsed.port, request,
				     (u32)request_len, http_receive, &download,
				     FETCH_TIMEOUT_MS);
	if (ret < 0 || !download.headers_done ||
	    download.body_received != download.content_length) {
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
	if (vfs_chmod(file, 0600) < 0 ||
	    vfs_set_label(file, "public_content_t") < 0) {
		ret = -EIO;
		goto failed;
	}
	printk("pkg: downloaded and SHA-256 verified %s\n", target);
	return 0;

failed:
	(void)vfs_unlink(ramfs_root(), target);
	printk("pkg: download rejected or failed (%d)\n", ret);
	return ret;
}

void cmd_pkg_fetch(const char *url, const char *sha256_text)
{
	(void)pkg_fetch_to(url, sha256_text, NULL);
}
