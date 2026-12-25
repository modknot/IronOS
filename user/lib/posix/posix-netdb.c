/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
	const char *name;
	uint16_t port;
} service_names[] = {
	{ "ftp", 21 }, { "ssh", 22 }, { "telnet", 23 }, { "smtp", 25 },
	{ "domain", 53 }, { "http", 80 }, { "pop3", 110 }, { "ntp", 123 },
	{ "imap", 143 }, { "https", 443 }, { "submission", 587 },
	{ "imaps", 993 }, { "pop3s", 995 },
};

static int parse_service(const char *service, uint16_t *port, int numeric)
{
	unsigned int v = 0;

	if (!service) {
		*port = 0;
		return 0;
	}
	if (!*service)
		return -1;
	for (const char *p = service; *p; p++) {
		if (*p < '0' || *p > '9') {
			if (numeric)
				return -1;
			for (size_t i = 0; i < sizeof(service_names) /
					     sizeof(service_names[0]); i++) {
				if (strcmp(service, service_names[i].name) == 0) {
					*port = service_names[i].port;
					return 0;
				}
			}
			return -1;
		}
		v = v * 10 + (unsigned int)(*p - '0');
		if (v > 65535)
			return -1;
	}
	*port = (uint16_t)v;
	return 0;
}

static struct addrinfo *mk_ai(int family, int socktype, int protocol,
			      const void *addr, uint16_t port, const char *canon,
			      int canonical)
{
	struct addrinfo *ai = calloc(1, sizeof(*ai));
	socklen_t alen;

	if (!ai)
		return 0;
	alen = family == AF_INET6 ? sizeof(struct sockaddr_in6) :
				    sizeof(struct sockaddr_in);
	ai->ai_addr = calloc(1, alen);
	if (!ai->ai_addr) {
		free(ai);
		return 0;
	}
	if (family == AF_INET6) {
		struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)ai->ai_addr;

		sin6->sin6_family = AF_INET6;
		sin6->sin6_port = htons(port);
		memcpy(&sin6->sin6_addr, addr, 16);
	} else {
		struct sockaddr_in *sin = (struct sockaddr_in *)ai->ai_addr;

		sin->sin_family = AF_INET;
		sin->sin_port = htons(port);
		memcpy(&sin->sin_addr, addr, 4);
	}
	if (canonical && canon) {
		ai->ai_canonname = strdup(canon);
		if (!ai->ai_canonname) {
			free(ai->ai_addr);
			free(ai);
			return 0;
		}
	}
	ai->ai_family = family;
	ai->ai_socktype = socktype;
	ai->ai_protocol = protocol;
	ai->ai_addrlen = alen;
	return ai;
}

static int add_family(struct addrinfo **head, struct addrinfo **tail,
		      int family, const void *addr, uint16_t port,
		      int socktype, int protocol, const char *canon,
		      int canonical)
{
	int types[2];
	int ntypes = 0;

	if (socktype) {
		types[ntypes++] = socktype;
	} else if (protocol == IPPROTO_TCP) {
		types[ntypes++] = SOCK_STREAM;
	} else if (protocol == IPPROTO_UDP) {
		types[ntypes++] = SOCK_DGRAM;
	} else {
		types[ntypes++] = SOCK_STREAM;
		types[ntypes++] = SOCK_DGRAM;
	}
	for (int i = 0; i < ntypes; i++) {
		int proto = protocol;

		if (!proto)
			proto = types[i] == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP;
		struct addrinfo *ai = mk_ai(family, types[i], proto, addr, port,
					    canon, canonical && *head == 0);

		if (!ai)
			return EAI_MEMORY;
		if (*tail)
			(*tail)->ai_next = ai;
		else
			*head = ai;
		*tail = ai;
	}
	return 0;
}

static int resolve_node(const char *node, int family, int flags,
			unsigned char v4[4], unsigned char v6[16],
			int *have4, int *have6, const char **canon)
{
	*have4 = 0;
	*have6 = 0;
	*canon = node;
	if (!node) {
		if (flags & AI_PASSIVE) {
			memset(v4, 0, 4);
			memset(v6, 0, 16);
		} else {
			v4[0] = 127; v4[1] = 0; v4[2] = 0; v4[3] = 1;
			memset(v6, 0, 16);
			v6[15] = 1;
		}
		*have4 = 1;
		*have6 = 1;
		return 0;
	}
	if (inet_pton(AF_INET, node, v4) == 1) {
		*have4 = 1;
		return 0;
	}
	if (inet_pton(AF_INET6, node, v6) == 1) {
		*have6 = 1;
		return 0;
	}
	if (strcmp(node, "localhost") == 0) {
		v4[0] = 127; v4[1] = 0; v4[2] = 0; v4[3] = 1;
		memset(v6, 0, 16);
		v6[15] = 1;
		*have4 = 1;
		*have6 = 1;
		return 0;
	}
	if (flags & AI_NUMERICHOST)
		return EAI_NONAME;
	{
		unsigned int ip4;
		int ok4 = ironos_net_dns(node, &ip4) == 0;
		int ok6 = ironos_net_dns6(node, v6) == 0;

		if (ok4) {
			memcpy(v4, &ip4, 4);
			*have4 = 1;
		}
		if (ok6)
			*have6 = 1;
		if (!ok4 && !ok6)
			return EAI_NONAME;
	}
	(void)family;
	return 0;
}

int getaddrinfo(const char *node, const char *service,
		const struct addrinfo *hints, struct addrinfo **result)
{
	int flags = hints ? hints->ai_flags : 0;
	int family = hints ? hints->ai_family : AF_UNSPEC;
	int socktype = hints ? hints->ai_socktype : 0;
	int protocol = hints ? hints->ai_protocol : 0;
	unsigned char v4[4], v6[16], mapped[16];
	int have4, have6, seen4, seen6;
	const char *canon = 0;
	uint16_t port = 0;
	struct addrinfo *head = 0, *tail = 0;
	int rc;

	if (!result)
		return EAI_FAIL;
	*result = 0;
	if (flags & ~(AI_PASSIVE | AI_CANONNAME | AI_NUMERICHOST |
		      AI_NUMERICSERV | AI_V4MAPPED | AI_ALL | AI_ADDRCONFIG))
		return EAI_BADFLAGS;
	if (family != AF_UNSPEC && family != AF_INET && family != AF_INET6)
		return EAI_FAMILY;
	if (socktype && socktype != SOCK_STREAM && socktype != SOCK_DGRAM)
		return EAI_SOCKTYPE;
	if (protocol && protocol != IPPROTO_TCP && protocol != IPPROTO_UDP)
		return EAI_SOCKTYPE;
	if (protocol == IPPROTO_TCP && socktype == SOCK_DGRAM)
		return EAI_SOCKTYPE;
	if (protocol == IPPROTO_UDP && socktype == SOCK_STREAM)
		return EAI_SOCKTYPE;
	if (parse_service(service, &port, flags & AI_NUMERICSERV) < 0)
		return EAI_SERVICE;
	rc = resolve_node(node, family, flags, v4, v6, &have4, &have6, &canon);
	if (rc)
		return rc;
	seen4 = have4;
	seen6 = have6;
	/* For AI_V4MAPPED requests on AF_INET6, synthesize ::ffff:a.b.c.d. */
	if (family == AF_INET6 && have4) {
		memset(mapped, 0, 10);
		mapped[10] = mapped[11] = 0xff;
		memcpy(mapped + 12, v4, 4);
		if (!have6 || (flags & AI_V4MAPPED))
			memcpy(v6, mapped, 16);
		if (!have6 || (flags & AI_ALL) || (flags & AI_V4MAPPED))
			seen6 = 1;
		if (!have6 && !(flags & AI_V4MAPPED)) {
			seen6 = 0;
			seen4 = 0;
			return EAI_NONAME;
		}
	}
	if (family == AF_INET) {
		if (!have4)
			return EAI_NONAME;
		rc = add_family(&head, &tail, AF_INET, v4, port, socktype,
				protocol, canon, flags & AI_CANONNAME);
		if (rc) {
			freeaddrinfo(head);
			return rc;
		}
	} else if (family == AF_INET6) {
		if (!seen6)
			return EAI_NONAME;
		rc = add_family(&head, &tail, AF_INET6, v6, port, socktype,
				protocol, canon, flags & AI_CANONNAME);
		if (rc) {
			freeaddrinfo(head);
			return rc;
		}
	} else {
		if (seen6) {
			rc = add_family(&head, &tail, AF_INET6, v6, port,
					socktype, protocol, canon,
					flags & AI_CANONNAME);
			if (rc) {
				freeaddrinfo(head);
				return rc;
			}
		}
		if (seen4) {
			rc = add_family(&head, &tail, AF_INET, v4, port,
					socktype, protocol, canon,
					flags & AI_CANONNAME);
			if (rc) {
				freeaddrinfo(head);
				return rc;
			}
		}
	}
	if (!head)
		return EAI_NONAME;
	*result = head;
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

static int service_name_for_port(uint16_t port, int dgram, char *buf, size_t len)
{
	for (size_t i = 0; i < sizeof(service_names) / sizeof(service_names[0]); i++) {
		if (service_names[i].port == port) {
			if (dgram && port == 53 && strcmp(service_names[i].name, "domain") != 0)
				continue;
			snprintf(buf, len, "%s", service_names[i].name);
			return 0;
		}
	}
	return -1;
}

int getnameinfo(const struct sockaddr *addr, socklen_t addrlen,
		char *host, socklen_t hostlen, char *serv, socklen_t servlen,
		int flags)
{
	char hbuf[NI_MAXHOST], sbuf[NI_MAXSERV];
	const char *hp = 0;
	uint16_t port = 0;

	if (!addr)
		return EAI_FAIL;
	if (flags & ~(NI_NOFQDN | NI_NUMERICHOST | NI_NAMEREQD | NI_NUMERICSERV |
		      NI_DGRAM | NI_NUMERICSCOPE))
		return EAI_BADFLAGS;
	if (addr->sa_family == AF_INET) {
		const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;

		if (addrlen < sizeof(*sin))
			return EAI_FAMILY;
		if (!inet_ntop(AF_INET, &sin->sin_addr, hbuf, sizeof(hbuf)))
			return EAI_FAIL;
		port = ntohs(sin->sin_port);
		if (!(flags & NI_NUMERICHOST) &&
		    sin->sin_addr.s_addr == 0x0100007fU)
			hp = "localhost";
		else if (flags & NI_NAMEREQD)
			return EAI_NONAME;
	} else if (addr->sa_family == AF_INET6) {
		const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)addr;

		if (addrlen < sizeof(*sin6))
			return EAI_FAMILY;
		if (!inet_ntop(AF_INET6, &sin6->sin6_addr, hbuf, sizeof(hbuf)))
			return EAI_FAIL;
		port = ntohs(sin6->sin6_port);
		if (!(flags & NI_NUMERICHOST) &&
		    memcmp(&sin6->sin6_addr, &(struct in6_addr){ .s6_addr = { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 } }, 16) == 0)
			hp = "localhost";
		else if (flags & NI_NAMEREQD)
			return EAI_NONAME;
	} else {
		return EAI_FAMILY;
	}
	if (host && hostlen) {
		const char *src = hp ? hp : hbuf;

		if (strlen(src) + 1 > hostlen)
			return EAI_OVERFLOW;
		strcpy(host, src);
	}
	if (serv && servlen) {
		if (flags & NI_NUMERICSERV)
			snprintf(sbuf, sizeof(sbuf), "%u", (unsigned)port);
		else if (service_name_for_port(port, !!(flags & NI_DGRAM),
					      sbuf, sizeof(sbuf)) < 0)
			snprintf(sbuf, sizeof(sbuf), "%u", (unsigned)port);
		if (strlen(sbuf) + 1 > servlen)
			return EAI_OVERFLOW;
		strcpy(serv, sbuf);
	}
	return 0;
}

static struct hostent *hostent_for(const char *name, int af)
{
	static struct hostent he;
	static char *aliases[1];
	static unsigned char addr6[16];
	static unsigned char addr4[4];
	static char *addr_list[3];
	static char hostname[256];

	if (!name || strlen(name) >= sizeof(hostname))
		return 0;
	if (af == AF_INET6) {
		void *dst = addr6;

		if (inet_pton(AF_INET6, name, dst) != 1) {
			if (strcmp(name, "localhost") == 0) {
				memset(addr6, 0, 16);
				addr6[15] = 1;
			} else if (ironos_net_dns6(name, addr6) < 0) {
				return 0;
			}
		}
		strcpy(hostname, name);
		he.h_name = hostname;
		aliases[0] = 0;
		he.h_aliases = aliases;
		he.h_addrtype = AF_INET6;
		he.h_length = 16;
		addr_list[0] = (char *)addr6;
		addr_list[1] = 0;
		he.h_addr_list = addr_list;
		return &he;
	}
	if (inet_pton(AF_INET, name, addr4) != 1) {
		unsigned int ip;

		if (strcmp(name, "localhost") == 0) {
			addr4[0] = 127; addr4[1] = 0; addr4[2] = 0; addr4[3] = 1;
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

struct hostent *gethostbyname(const char *name)
{
	return hostent_for(name, AF_INET);
}

struct hostent *gethostbyname2(const char *name, int af)
{
	return hostent_for(name, af);
}
