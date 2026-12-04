#ifndef NV_WIN_ARPA_INET_H
#define NV_WIN_ARPA_INET_H

#include <stdint.h>

#ifndef AF_INET
#define AF_INET 2
#endif
#ifndef AF_INET6
#define AF_INET6 23
#endif

struct in_addr {
  uint32_t s_addr;
};

struct in6_addr {
  unsigned char s6_addr[16];
};

uint32_t nv_win_ntohl(uint32_t netlong);
int nv_win_inet_pton(int af, const char *src, void *dst);

#ifndef ntohl
#define ntohl(x) nv_win_ntohl(x)
#endif
#ifndef inet_pton
#define inet_pton(af, src, dst) nv_win_inet_pton((af), (src), (dst))
#endif

#endif
