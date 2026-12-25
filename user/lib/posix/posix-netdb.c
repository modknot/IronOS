/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>

static int parse_service(const char *service, uint16_t *port)
{
	unsigned int v = 0;

	if (!service) {
		*port = 0;
		return 0;
	}
	if (!*service)
		return -1;
	for (const char *p = service; *p; p++) {
		if (*p < '0' || *p > '9')
			return -1;
		v = v * 10 + (unsigned int)(*p - '0');
		if (v > 65535)
			return -1;
	}
	*port = (uint16_t)v;
	return 0;
}

int getaddrinfo(const char *node, const char *service,
		const struct addrinfo *hints, struct addrinfo **result)
{
	int flags = hints ? hints->ai_flags : 0;
	int family = hints ? hints->ai_family : AF_UNSPEC;
	int socktype = hints ? hints->ai_socktype : 0;
	int protocol = hints ? hints->ai_protocol : 0;
	uint32_t ip = 0;
	uint16_t port = 0;
	struct addrinfo *ai;
	struct sockaddr_in *sin;
	int numeric = 0;

	if (!result)
		return EAI_FAIL;
	*result = 0;
	if (flags & ~(AI_PASSIVE | AI_CANONNAME | AI_NUMERICHOST |
		      AI_NUMERICSERV | AI_ADDRCONFIG))
		return EAI_BADFLAGS;
	if (family != AF_UNSPEC && family != AF_INET)
		return EAI_FAMILY;
	if (socktype && socktype != SOCK_STREAM)
		return EAI_SOCKTYPE;
	if (protocol && protocol != IPPROTO_TCP)
		return EAI_SOCKTYPE;
	if (service && !(flags & AI_NUMERICSERV)) {
		if (parse_service(service, &port) < 0)
			return EAI_SERVICE;
	} else if (parse_service(service, &port) < 0) {
		return EAI_SERVICE;
	}
	if (!node) {
		ip = (flags & AI_PASSIVE) ? 0 : 0x0100007fU;
	} else {
		struct in_addr in;

		if (inet_pton(AF_INET, node, &in) == 1) {
			ip = in.s_addr;
			numeric = 1;
		} else if (flags & AI_NUMERICHOST) {
			return EAI_NONAME;
		} else if (strcmp(node, "localhost") == 0) {
			ip = 0x0100007fU;
		} else {
			unsigned int resolved;

			if (ironos_net_dns(node, &resolved) < 0)
				return EAI_NONAME;
			ip = resolved;
		}
	}
	(void)numeric;
	ai = calloc(1, sizeof(*ai));
	if (!ai)
		return EAI_MEMORY;
	sin = calloc(1, sizeof(*sin));
	if (!sin) {
		free(ai);
		return EAI_MEMORY;
	}
	sin->sin_family = AF_INET;
	sin->sin_port = htons(port);
	sin->sin_addr.s_addr = ip;
	ai->ai_family = AF_INET;
	ai->ai_socktype = socktype ? socktype : SOCK_STREAM;
	ai->ai_protocol = protocol ? protocol : IPPROTO_TCP;
	ai->ai_addrlen = sizeof(*sin);
	ai->ai_addr = (struct sockaddr *)sin;
	ai->ai_next = 0;
	*result = ai;
	return 0;
}

void freeaddrinfo(struct addrinfo *result)
{
	while (result) {
		struct addrinfo *next = result->ai_next;

		free(result->ai_addr);
		free(result->ai_canonname);
		free(result);
		result = next;
	}
}

const char *gai_strerror(int code)
{
	switch (code) {
	case 0: return "Success";
	case EAI_BADFLAGS: return "Bad value for ai_flags";
	case EAI_NONAME: return "Name or service not known";
	case EAI_AGAIN: return "Temporary failure in name resolution";
	case EAI_FAIL: return "Non-recoverable failure in name resolution";
	case EAI_FAMILY: return "ai_family not supported";
	case EAI_SOCKTYPE: return "ai_socktype not supported";
	case EAI_SERVICE: return "Servname not supported for ai_socktype";
	case EAI_MEMORY: return "Memory allocation failure";
	case EAI_SYSTEM: return "System error";
	case EAI_OVERFLOW: return "Argument buffer overflow";
	default: return "Unknown error";
	}
}

struct hostent *gethostbyname(const char *name)
{
	static struct hostent he;
	static char *aliases[1];
	static unsigned char addr4[4];
	static char *addr_list[2];
	static char hostname[256];

	if (!name || strlen(name) >= sizeof(hostname))
		return 0;
	if (inet_pton(AF_INET, name, addr4) != 1) {
		unsigned int ip;

		if (strcmp(name, "localhost") == 0) {
			addr4[0] = 127;
			addr4[1] = 0;
			addr4[2] = 0;
			addr4[3] = 1;
		} else if (ironos_net_dns(name, &ip) < 0) {
			return 0;
		} else {
			memcpy(addr4, &ip, 4);
		}
	}
	strcpy(hostname, name);
	he.h_name = hostname;
	aliases[0] = 0;
	he.h_aliases = aliases;
	he.h_addrtype = AF_INET;
	he.h_length = 4;
	addr_list[0] = (char *)addr4;
	addr_list[1] = 0;
	he.h_addr_list = addr_list;
	return &he;
}
