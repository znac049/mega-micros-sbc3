/*
 * lwIP's options for Mega-DOS: PPP over a serial port, IPv4, ICMP (ping),
 * UDP, TCP and DNS, with no operating system underneath (NO_SYS: the
 * program calls net_poll(), and the net_* calls do while they wait).
 *
 * Sized for a 115200 baud link (11KB/s at best), not for speed: a few
 * kilobytes of buffers are plenty, and keep a program's BSS small.
 */
#ifndef NET_LWIPOPTS_H
#define NET_LWIPOPTS_H

/* ---- System ------------------------------------------------------------ */
#define NO_SYS                      1
#define SYS_LIGHTWEIGHT_PROT        0       /* one thread, no interrupts in lwIP */
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0
#define LWIP_NETIF_API              0
#define LWIP_TIMERS                 1

/* ---- Memory ------------------------------------------------------------ */
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    (16 * 1024)     /* the heap: outgoing data */
#define MEMP_NUM_PBUF               16
#define MEMP_NUM_RAW_PCB            2
#define MEMP_NUM_UDP_PCB            4
#define MEMP_NUM_TCP_PCB            4
#define MEMP_NUM_TCP_PCB_LISTEN     2
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 2)
#define PBUF_POOL_SIZE              24              /* incoming packets */
#define PBUF_POOL_BUFSIZE           512

/* ---- Protocols --------------------------------------------------------- */
#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_ARP                    0
#define LWIP_ETHERNET               0
#define LWIP_ICMP                   1
#define LWIP_RAW                    1               /* for ping's replies */
#define LWIP_UDP                    1
#define LWIP_TCP                    1
#define LWIP_DNS                    1
#define LWIP_DHCP                   0
#define LWIP_AUTOIP                 0
#define LWIP_IGMP                   0
#define IP_REASSEMBLY               0
#define IP_FRAG                     0
#define IP_DEFAULT_TTL              64

#define TCP_MSS                     536
#define TCP_WND                     (4 * TCP_MSS)
#define TCP_SND_BUF                 (4 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * TCP_SND_BUF) / TCP_MSS)
#define LWIP_TCP_KEEPALIVE          1

#define DNS_TABLE_SIZE              2
#define DNS_MAX_NAME_LENGTH         128
#define DNS_MAX_SERVERS             2

/* ---- PPP over serial --------------------------------------------------- */
#define PPP_SUPPORT                 1
#define PPPOS_SUPPORT               1
#define PPPOE_SUPPORT               0
#define PPPOL2TP_SUPPORT            0
#define PPP_IPV4_SUPPORT            1
#define PPP_IPV6_SUPPORT            0
#define PAP_SUPPORT                 0       /* the router asks for no authentication */
#define CHAP_SUPPORT                0
#define MSCHAP_SUPPORT              0
#define EAP_SUPPORT                 0
#define CCP_SUPPORT                 0
#define MPPE_SUPPORT                0
#define ECP_SUPPORT                 0
#define VJ_SUPPORT                  0
#define LQR_SUPPORT                 0
#define PPP_SERVER                  0
#define PPP_NOTIFY_PHASE            0
#define PRINTPKT_SUPPORT            0
#define PPP_INPROC_IRQ_SAFE         0
#define LWIP_PPP_API                0
#define PPP_MD5_RANDM               0
#define LCP_ECHOINTERVAL            0       /* no echoes: a program may stop polling */
#define PPP_MAXIDLEFLAG             100
#define FSM_DEFTIMEOUT              3       /* LCP/IPCP resends: a serial line's quick */

/* ---- Checks, statistics, debugging ------------------------------------- */
#ifndef LWIP_STATS                          /* (the host test can turn them on) */
#define LWIP_STATS                  0
#define LWIP_STATS_DISPLAY          0
#endif
#define PPP_STATS_SUPPORT           0
#define LWIP_NETIF_STATUS_CALLBACK  0
#define LWIP_NETIF_LINK_CALLBACK    0

#ifdef NET_DEBUG
#define LWIP_DEBUG                  1
#define PPP_DEBUG                   LWIP_DBG_ON
#define TCP_DEBUG                   LWIP_DBG_OFF
#define DNS_DEBUG                   LWIP_DBG_OFF    /* (it wants lwip_strerr(), from api/) */
#endif

#endif
