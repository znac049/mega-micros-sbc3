# ntp - set the clock from the network

## Synopsis

```
ntp [-n] [-q] [-o <offset>] [-b <baud>] [-p <port>] [-v] [<server>]
```

## Description

**ntp** asks an NTP server (**pool.ntp.org** unless **_<server>_** is given)
the time, over a PPP link on **SER1** to the WT32-ETH01 PPP router, and sets
the board's DS1307 real-time clock from it. It uses **libnet**, the TCP/IP
library (`src/net`).

It works out the time from the server's answer and how long the answer took
to come back, and sets the DS1307 just as the next second begins: the
DS1307 starts its second again when it's set, so the clock is right to
within a few milliseconds rather than just to the second. It says how far
out the clock was.

The RTC keeps UTC unless **-o** says otherwise. Mega-DOS takes what the RTC
says as UTC for files' times, so leave it on UTC unless you'd rather it
showed local time.

SER1 can't be the console while it runs: put the console on the screen and
keyboard (the ACRTC MODE jumper open). It's on the tools disk.

## Options

| Option | |
|---|---|
| `-n` | don't set the clock: just show the time, and how far out the RTC is |
| `-q` | quiet: say nothing unless something's wrong (for **/rom0/etc/rc** or a profile) |
| `-o` *offset* | the RTC's offset from UTC, as `+hh[:mm]` or `-hh[:mm]`: `+1` for the UK in summer, `-5:30`, ... |
| `-b` *baud* | SER1's speed (default 115200, as the router's); 0 leaves it as it is |
| `-p` *port* | 1 for SER1 (the default), 2 for SER2 |
| `-v` | show the link coming up |

## Examples

```
ntp
ntp -n
ntp -q uk.pool.ntp.org
```

## See also

**rtc** (in **man megados**), **ping**, **wget**.
