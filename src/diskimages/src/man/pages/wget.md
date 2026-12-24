# wget - fetch a file from the network

## Synopsis

```
wget [-q] [-v] [-O <file>] [-b <baud>] [-p <port>] <url>
```

## Description

**wget** fetches **_<url>_** over HTTP and saves it. It brings up a PPP
link on **SER1** to the WT32-ETH01 PPP router (`src/wt32-ppp-router`),
fetches the file, and takes the link down again, using **libnet**, the
TCP/IP library (`src/net`).

Only `http://` URLs work: there's no HTTPS, as TLS's arithmetic would take
the 68030 too long. It follows up to 5 redirects, and takes bodies with a
Content-Length, chunked, or running to the end of the connection.

Without **-O**, the file is named after the last part of the URL's path (up
to any `?` or `#`), or **index.htm** if the path has none. It's written in
the current directory, which must be writable, so not on the ROM disk.

Progress is shown as it goes (every 16 KB), and the time taken and speed at
the end: about 10 KB/s at 115200 baud. `Ctrl-C` or `Esc` on the console stops
a transfer. A transfer that fails or is stopped leaves no partial file
behind.

SER1 can't be the console while it runs: put the console on the screen and
keyboard (the ACRTC MODE jumper open).

It's on the tools disk.

## Options

| Option | |
|---|---|
| `-O` *file* | save to *file*; `-O -` writes it to the console |
| `-q` | quiet: no progress or timing |
| `-v` | show the link coming up, and the server's headers |
| `-b` *baud* | SER1's speed (default 115200, as the router's); 0 leaves it as it is |
| `-p` *port* | 1 for SER1 (the default), 2 for SER2 |

## Examples

```
wget http://example.com/notes.txt
wget -O index.html http://example.com/
wget -O - http://example.com/motd.txt
```

## See also

**ping**, **ntp**, and `src/net/README.md` for the library.
