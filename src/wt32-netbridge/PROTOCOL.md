# WT32-ETH01 network bridge

Firmware that lets Mega-DOS programs fetch things from the network through
SER2. The WT32-ETH01 does all the networking (DHCP, DNS, TCP, TLS, HTTP
redirects and chunked encoding) and sends the result back to the 68030 in
small, CRC-checked frames that the 68030 acknowledges one at a time.

The first user is `wget` (`src/diskimages/src/wget`).

## Building and flashing

Open this folder in VS Code with PlatformIO and build the `wt32-eth01`
environment, or from a shell:

    pio run -t upload
    pio device monitor        # log output, from UART0

As with `wt32-ppp-router`, flash through the IO1/IO3 header with a 3.3V
USB-serial adapter, and hold IO0 low at power-up to get into the bootloader.
The log (requests, HTTP status, retries) comes out of UART0 at 115200.

## Wiring

| WT32-ETH01 | SBC SER2 | |
|---|---|---|
| IO17 (TXD) | RxD | |
| IO5 (RXD) | TxD | 3.3V only |
| IO15 (CTS) | RTS (DUART OP1) | 3.3V only, strongly recommended |
| GND | GND | |

### Status display (optional)

An SH1107 128x128 OLED on I2C, the same card as on SBC-3, shows the
bridge's IP address and the last request as it runs (host, HTTP status,
bytes so far). The code is in `src/wt32-common`. Without a display the
bridge runs as normal; the log just says it didn't find one.

| WT32-ETH01 | OLED card |
|---|---|
| IO33 (485_EN) | SDA |
| IO32 (CFG) | SCL |
| 3V3 | VCC |
| GND | GND |

This is the same wiring as the PPP router, so one cable does for both.

SER2 has only a 16-byte receive buffer, and the DUART driver drops RTS
when 10 bytes are waiting. With CTS wired, the ESP32's UART stops sending
within a byte or two. Without it the protocol still recovers, but you'll
see a lot of resends. Set `NB_USE_CTS` to 0 in `src/main.c` if you haven't
wired it.

The ESP32 isn't 5V-tolerant, so if SER2's signals are 5V TTL, put a
divider on IO5 and IO15. If SER2 is at RS-232 levels, use a MAX3232.
IO15 is a strapping pin, but only for boot-time logging, so it's fine as
an input.

Both ends run at 230400 baud (`NB_BAUD`), which is what Mega-DOS sets
SER2 to at boot.

## Protocol (version 1)

### Requests (68030 → bridge)

Text lines: `#` + verb + optional argument + CR.

    #GET https://example.com/file.bin\r
    #INFO\r

The bridge ignores everything outside a `#...\r` line. That matters
because a program's stderr also goes to SER2. A CAN byte (0x18) also
abandons any request in progress.

### Frames (bridge → 68030)

    SOH(0x01) type seq len_hi len_lo payload[len] crc_hi crc_lo

* `seq` starts at 0 for each request and goes up by one per frame,
  wrapping at 256.
* `len` is at most 1024.
* The CRC is CRC-16/XMODEM (poly 0x1021, init 0) over `type` through the
  end of the payload.

| Type | Payload |
|---|---|
| `H` header | HTTP status (2 bytes, BE), body length (4 bytes, BE; 0xFFFFFFFF = unknown) |
| `D` data | 1–1024 bytes of the body |
| `E` end | total body bytes sent (4 bytes, BE) |
| `X` error | ASCII message; ends the request |
| `I` info | ASCII text; ends the request |

A GET sends either `H`, then zero or more `D` frames, then `E`; or `X`.

### Answers (68030 → bridge)

| Bytes | Meaning |
|---|---|
| `ACK seq` (0x06, seq) | frame `seq` received and dealt with: send the next one |
| `NAK` (0x15) | resend the current frame |
| `CAN` (0x18) | abandon the request (an HTTP error status, Ctrl-C, disk full...) |

The host writes each data frame to disk **before** it ACKs, so a slow
disk just slows the transfer down.

### Recovery

* The bridge clears its receive buffer before sending each frame, so an
  old NAK or stray stderr text can't be taken as the answer.
* The bridge resends a frame on NAK, or if no ACK for it arrives within
  3s. It gives up after 10 tries.
* The host NAKs a frame that has a bad CRC, a bad length, or a gap of
  more than 1s between bytes. A repeated `seq` means its ACK was lost, so
  the host ACKs it again without writing it twice.
* The host waits 60s for the header (connecting, TLS, redirects) and 30s
  between later frames. After a NAK goes unanswered for another 30s, it
  decides the bridge has given up.

### Adding requests

Add a verb in `handle_request()` that answers with `I`, `X`, or a
`H`/`D`/`E` sequence. Possible additions: `#TIME` (SNTP time for the RTC),
`#POST`, `#PING`.
