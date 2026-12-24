# libnet: TCP/IP for Mega-DOS programs

libnet gives a Mega-DOS program a network connection over PPP on a serial
port, to the WT32-ETH01 PPP router (`src/wt32-ppp-router`), which NATs it out
of Ethernet. It's lwIP 2.2.1 (`lwip/`, unchanged; BSD licence, in
`lwip/COPYING`) with a small API on top (`net.h`). The first program to use
it are **ping**, **ntp** and **wget** (`src/diskimages/src/`), on the tools disk.

## Using it

Link with `EXTRA_LIBS = -lnet` and include `<net.h>`:

```c
#include <net.h>

net_config_t cfg = NET_CONFIG_DEFAULT;      // SER1, 115200 baud, 15s to connect
int err;

if (net_up(&cfg) != NET_OK) { ... }

net_sock_t *s = net_connect_host("example.com", 80, 10000, &err);
if (s != NULL) {
    net_send(s, "GET / HTTP/1.0\r\nHost: example.com\r\n\r\n", 37, 10000);
    while ((n = net_recv(s, buf, sizeof(buf), 10000)) > 0) {
        ...
    }
    net_close(s);
}
net_down();
```

| Call | |
|---|---|
| `net_up(cfg)` | open the serial port and bring the PPP link up |
| `net_down()` | take it down (tells the router), and let the port go |
| `net_poll()` | run the stack: for a program busy elsewhere for more than a second or so |
| `net_local_addr()`, `net_peer_addr()`, `net_dns_server(n)` | the addresses PPP was given |
| `net_addr_str(a)`, `net_addr_parse(s, &a)` | addresses to and from "a.b.c.d" |
| `net_resolve(name, &a, ms)` | DNS (or a dotted address, as it is) |
| `net_ping(a, seq, size, ms, &rtt, &ttl)` | one ICMP echo request and its reply |
| `net_connect(a, port, ms, &err)`, `net_connect_host(name, ...)` | a TCP connection |
| `net_send(s, data, len, ms)` | send it all (waits for room); bytes sent, or an error |
| `net_recv(s, buf, len, ms)` | what's arrived, up to `len`; 0 when the other end has closed |
| `net_close(s)` | close it |
| `net_udp_open(port, &err)` | a UDP socket (port 0: any) |
| `net_udp_sendto(u, a, port, data, len)` | a datagram, up to `NET_UDP_MAX` (1400) bytes |
| `net_udp_recvfrom(u, buf, len, &a, &port, ms)` | the next datagram; a few are kept until read |
| `net_udp_close(u)` | close it |
| `net_strerror(err)` | an error (`NET_E*`, all negative) in words |

Timeouts are in milliseconds; 0 waits for ever. `net_send`'s is for no
progress, not the whole send.

There's no operating system underneath, so nothing happens unless the
program calls in. Every call that waits keeps the stack running while it
does. A program that does something else for a while should call
`net_poll()` now and then: data that arrives meanwhile waits in the serial
port's 1KB buffer, and then RTS holds the router off.

One link, one program: `net_up()` at the start and `net_down()` before it
exits. A program stopped with a break doesn't take the link down; the next
`net_up()` starts again, which the router accepts.

## The serial port

SER1 (the default) can't be the console while a program uses it: put the
console on the screen and keyboard (the ACRTC MODE jumper open). `net_up()`
returns `NET_EBUSY` if it is.

The library reads and writes the port with three BIOS calls added for it,
BIOS_SER_READ, BIOS_SER_WRITE and BIOS_SER_BAUD (36-38): raw bytes, with
nothing added (the `//ser1` device puts `\r` before `\n`, which would corrupt
PPP), and reads that don't wait.

The router runs at 115200 (`PPP_BAUD` in its `main.c`), and `net_up()` sets
the port to `cfg.baud` (0 leaves it as it is). Nothing in the library depends
on the speed: for 230400, change both. The router takes its CTS from the
SBC's RTS; for SER1 that's OP0 (/RTSA), where the router's comments describe
SER2's.

## What's in it

lwIP is built with no operating system (`NO_SYS`), for IPv4 with ICMP, UDP,
TCP and DNS, and PPP over serial with no authentication (as the router asks)
and no compression. The options are in `port/lwipopts.h`, sized for a slow
link: about 80KB of code and 32KB of buffers in a program (a 536-byte TCP
segment size, a 2KB window). `lwip.mk` lists the lwIP files used.

| File | |
|---|---|
| `net.h`, `net.c` | the API, and the PPP link |
| `net_port.h` | what it needs from the machine: a serial port and a clock |
| `net_port_megados.c` | those, for Mega-DOS |
| `port/` | lwIP's options and architecture header |
| `lwip/` | lwIP 2.2.1: the parts used (no IPv6, apps or sockets) |
| `test/` | the host tests |

## Testing on the host

`test/` builds the same library for Linux (`net_port_host.c` instead of the
Mega-DOS one), and runs it against `server.c`: an lwIP PPP server set up as
the router is (10.42.0.1, giving the client 10.42.0.2, no authentication),
with a TCP echo service, a DNS server for names ending `.test`, and ICMP.
`run.py` joins the two with a simulated serial line, at 115200 baud by
default, and can corrupt bytes on it to check PPP and TCP recover:

```
make -C test check              # at 115200
cd test; ./run.py --baud 230400
cd test; ./run.py --noise 5000  # a corrupted byte in 5000
```

The test brings the link up, checks the addresses, pings (with a 1400-byte
one, and one to nobody), looks up a name that exists and one that doesn't,
sends 100 and 20000 bytes through the echo service and checks them, connects
to a closed port, takes the link down and brings it up again.

`programs.py` (run by `make check` too) builds **ping**, **ntp** and **wget**
for the host, with `shim/` standing in for the few BIOS calls they make, and
runs each through its cases against the server, which also answers NTP (from
the host's clock) and HTTP (with lengths, chunked, to-the-end, redirects and
a 404). The shim's RTC is the host's clock, or `NET_TEST_RTC_OFFSET` seconds
from it, and says how close **ntp** set it.

```
cd test; ./programs.py --baud 230400 --noise 5000
```

On a noisy line, a corrupted ping is lost rather than resent, so the odd one
fails; TCP resends, so data gets through, though slowly when the error rate is high.
