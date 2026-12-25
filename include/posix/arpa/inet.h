/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_ARPA_INET_H
#define _POSIX_ARPA_INET_H

#ifdef __cplusplus
extern "C" {
#endif

#include <netinet/in.h>

in_addr_t inet_addr(const char *text);
int inet_aton(const char *text, struct in_addr *addr);
char *inet_ntoa(struct in_addr addr);
int inet_pton(int family, const char *text, void *addr);
const char *inet_ntop(int family, const void *addr, char *buf, socklen_t len);

#ifdef __cplusplus
}
#endif

#endif
