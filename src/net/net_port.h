/*
 * What libnet needs from the machine underneath: a serial port, and the
 * time. net_port_megados.c for Mega-DOS; test/net_port_host.c for the host
 * build that tests the library.
 */
#ifndef NET_PORT_H
#define NET_PORT_H

#include <stdint.h>

int net_port_open(int port, uint32_t baud);     /* NET_OK or NET_E* */
void net_port_close(void);
int net_port_read(uint8_t *buf, int max);       /* what's arrived, without waiting */
void net_port_write(const uint8_t *buf, int len);
uint32_t net_port_ms(void);                     /* a millisecond clock */
void net_port_idle(void);                       /* nothing to do just now */

#endif
