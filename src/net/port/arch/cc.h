/*
 * lwIP's architecture header for Mega-DOS (68030, gcc, libmega), and for the
 * host build used to test the library (test/), which defines NET_HOST.
 */
#ifndef NET_ARCH_CC_H
#define NET_ARCH_CC_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

#ifdef NET_HOST
#include <stdio.h>
#include <inttypes.h>
#else
/* libmega has no <inttypes.h>: lwIP's printf formats, by hand */
#define LWIP_NO_INTTYPES_H  1
#define X8_F    "02x"
#define U16_F   "u"
#define S16_F   "d"
#define X16_F   "x"
#define U32_F   "u"
#define S32_F   "d"
#define X32_F   "x"
#define SZT_F   "u"
#endif

#ifndef BYTE_ORDER                     /* (the host's C library may have said) */
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define BYTE_ORDER  LITTLE_ENDIAN
#else
#define BYTE_ORDER  BIG_ENDIAN          /* the 68030 */
#endif
#endif

/* No errno values from lwIP: the sockets API (which wants them) is off */
#define LWIP_ERRNO_INCLUDE  <errno.h>

/* Diagnostics and assertions (net_port.c) */
void net_port_diag(const char *fmt, ...);
void net_port_assert(const char *msg, const char *file, int line);

#define LWIP_PLATFORM_DIAG(x)       do { net_port_diag x; } while (0)
#define LWIP_PLATFORM_ASSERT(x)     net_port_assert((x), __FILE__, __LINE__)

/* PPP's magic numbers, and the DNS client's query IDs and ports */
uint32_t net_port_rand(void);
#define LWIP_RAND()                 net_port_rand()

#endif
