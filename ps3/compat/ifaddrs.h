#pragma once
/* The PS3 cannot list its network interfaces: getifaddrs always fails, so callers fall back
 * to what the socket itself reports (libjuice) or to the default info bits (CoopNet). */
#include <sys/socket.h>
struct ifaddrs {
	struct ifaddrs *ifa_next;
	char *ifa_name;
	unsigned int ifa_flags;
	struct sockaddr *ifa_addr;
	struct sockaddr *ifa_netmask;
	struct sockaddr *ifa_dstaddr;
	void *ifa_data;
};
#ifdef __cplusplus
extern "C" {
#endif
static inline int getifaddrs(struct ifaddrs **ifap) { *ifap = 0; errno = ENOSYS; return -1; }
static inline void freeifaddrs(struct ifaddrs *ifa) { (void)ifa; }
#ifdef __cplusplus
}
#endif
#ifndef IFF_UP
#define IFF_UP 0x1
#define IFF_LOOPBACK 0x8
#endif
