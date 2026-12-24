# ping - check the network is there

## Synopsis

```
ping [-c <count>] [-s <size>] [-i <ms>] [-W <ms>] [-b <baud>] [-p <port>] [-v] <host>
```

## Description

**ping** brings up a PPP link on **SER1** to the WT32-ETH01 PPP router
(`src/wt32-ppp-router`), sends ICMP echo requests to **_<host>_** (a name or
an address such as `10.42.0.1`), shows each reply and how long it took, and
takes the link down again. It's the first program to use **libnet**, the
TCP/IP library (`src/net`).

SER1 can't be the console while it runs: put the console on the screen and
keyboard (the ACRTC MODE jumper open). **ping** says so if it is.

`Ctrl-C` or `Esc` on the console stops it early, with the statistics so far.
It exits with 0 if any reply came back, and 1 if none did.

It's on the tools disk.

## Options

| Option | |
|---|---|
| `-c` *count* | how many requests to send (default 4); 0 sends until stopped |
| `-s` *size* | data bytes in each (default 56, up to 1400) |
| `-i` *ms* | time between requests (default 1000) |
| `-W` *ms* | how long to wait for each reply (default 2000) |
| `-b` *baud* | SER1's speed (default 115200, as the router's); 0 leaves it as it is |
| `-p` *port* | 1 for SER1 (the default), 2 for SER2 |
| `-v` | show the link coming up, with the addresses PPP was given |

## Examples

```
ping 10.42.0.1
ping -v -c 10 example.com
ping -s 1000 -b 230400 192.168.1.1
```

The first pings the router itself, which needs nothing past it working.

## Notes

The router gives the board 10.42.0.2, is 10.42.0.1 itself, and passes on its
DNS server, so names work as well as addresses. Bringing the link up takes a
second or two.

At 115200 baud a 56-byte ping takes about 16 ms there and back, and a
1400-byte one about 250 ms, just in sending the bytes.

## See also

**ntp**, **wget**, and `src/net/README.md` for the library.
