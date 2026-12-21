/* Forced into every file of the PS3 build (-include). PSL1GHT has sockets, poll, select and
 * gethostbyname, but not the rest of what libjuice and CoopNet expect from a POSIX system:
 * fcntl/ioctl on sockets, getaddrinfo, getnameinfo, pthreads. Those live in ps3compat.c. */
#ifndef PS3COMPAT_H
#define PS3COMPAT_H

#include <sys/types.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netdb.h>

/* Socket descriptors carry SOCKET_FD_MASK (0x40000000) on PS3, which would index far past an
 * fd_set. select() strips it from nfds; strip it here from the bits too. */
#define PS3_FD(fd) ((fd) & ~0x40000000)
#undef FD_SET
#undef FD_CLR
#undef FD_ISSET
#define FD_SET(n, p)   ((p)->fds_bits[PS3_FD(n) / NFDBITS] |= (1u << (PS3_FD(n) % NFDBITS)))
#define FD_CLR(n, p)   ((p)->fds_bits[PS3_FD(n) / NFDBITS] &= ~(1u << (PS3_FD(n) % NFDBITS)))
#define FD_ISSET(n, p) ((p)->fds_bits[PS3_FD(n) / NFDBITS] & (1u << (PS3_FD(n) % NFDBITS)))

#ifndef EAI_FAIL
#define EAI_AGAIN    -3
#define EAI_FAIL     -4
#define EAI_FAMILY   -6
#define EAI_MEMORY   -10
#define EAI_NONAME   -2
#define EAI_SERVICE  -8
#define EAI_SOCKTYPE -7
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef IPPROTO_IPV6
#define IPPROTO_IPV6 41
#endif

#ifdef __cplusplus
extern "C" {
#endif

int ps3_fcntl(int fd, int cmd, ...);
int ps3_ioctl(int fd, unsigned long request, ...);
int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res);
void freeaddrinfo(struct addrinfo *res);
int getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host, socklen_t hostlen,
                char *serv, socklen_t servlen, int flags);
const char *gai_strerror(int err);

#ifdef __cplusplus
}
#endif

#define fcntl ps3_fcntl
#define ioctl ps3_ioctl

#endif
