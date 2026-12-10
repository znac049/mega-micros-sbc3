# wget - fetch a file from the network

## Synopsis

```
wget [-q] [-O <file>] <url>
wget --info
```

## Description

**wget** fetches **_<url>_** and saves it. The SBC-3 has no network of its
own: the fetching is done by a WT32-ETH01 Ethernet board running the
**netbridge** firmware (`src/wt32-netbridge`), connected to **SER2**. It
handles DHCP, DNS, HTTP and HTTPS, redirects and chunked transfers, and sends
the body to the board in small CRC-checked frames. Each frame is written to
the file before it's acknowledged, so a slow disk never loses data, and a
damaged frame is simply sent again.

Without **-O**, the file is named after the last part of the URL's path (up
to any `?` or `#`), or **index.htm** if the path has none. It's written in
the current directory, which must be writable, so not on the ROM disk.

Progress is shown as it goes (every 16 KB), and the time taken and speed at
the end. `Ctrl-C` or `Esc` on the console stops a transfer. A transfer that
fails or is stopped leaves no partial file behind.

It's on the ROM disk (**/rom0/bin**) and the tools disk.

## Options

| Option | |
|---|---|
| `-O` *file* | save to *file*; `-O -` writes it to the console |
| `-q` | quiet: no progress or timing |
| `--info` | show the bridge's version and network state: link, IP address, mask, gateway and DNS server |

## Examples

```
wget http://example.com/notes.txt
wget -O index.html https://example.com/
wget -O - http://example.com/motd.txt
wget --info
```

## Notes

Both ends run at 230400 baud, which Mega-DOS sets SER2 to at startup. Wire
the bridge's CTS to SER2's RTS: without it, the transfer still works, but
many frames are sent again. The wiring and the protocol are described in
`src/wt32-netbridge/PROTOCOL.md`.

Nothing is written to stderr, as that's SER2, the bridge's port.

## Exit status

0 if the file was fetched (or the information shown), and 1 otherwise,
including a reply from the server that isn't a 2xx: **server said HTTP**
*n* is printed.

## See also

**megados** (**ser2**).
