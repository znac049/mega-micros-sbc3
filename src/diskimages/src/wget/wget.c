/*
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

/*
 * wget - fetch a URL over HTTP, over the PPP link on SER1 (libnet)
 *
 *   wget [-q] [-v] [-O file] [-b baud] [-p port] <url>
 *
 * HTTP/1.1, with Content-Length, chunked or to-the-end bodies, and up to
 * MAX_REDIRECTS redirects. No HTTPS: TLS's sums take a 68030 too long.
 * Ctrl-C or Esc on the console stops a transfer; a file that wasn't
 * finished is removed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <fcntl.h>
#include <unistd.h>
#include <bios.h>
#include <extras.h>

#include <net.h>

#define CONSOLE_PORT    0
#define MAX_REDIRECTS   5
#define CONNECT_MS      15000
#define DATA_MS         30000   /* with nothing arriving, give up */
#define PROGRESS_EVERY  16384
#define MAX_HOST        128
#define MAX_PATH_LEN    512

typedef struct {
    char host[MAX_HOST];
    uint16_t port;
    char path[MAX_PATH_LEN];    /* from the '/' on, with any query */
} url_t;

typedef struct {
    int quiet, verbose;
    const char *file;           /* where it goes; "-" for the console */
    int fd;
    uint32_t length;            /* 0xffffffff: not known */
    uint32_t received;
    uint32_t next_progress;
    uint32_t start_ms;
} transfer_t;

#define UNKNOWN_LEN     0xffffffffu

/* ---- Bits ---------------------------------------------------------------- */

/* Ctrl-C or Esc on the console? */
static int user_abort(void) {
    while (syscall(BIOS_CHAR_AVAILABLE, CONSOLE_PORT, 0, 0) > 0) {
        const int c = syscall(BIOS_GETCHAR, CONSOLE_PORT, 0, 0) & 0xff;

        if ((c == 0x03) || (c == 0x1b)) {
            return 1;
        }
    }
    return 0;
}

static int write_all(int fd, const uint8_t *buf, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, (void *)buf, len);   /* (libmega's write() isn't const) */

        if (n <= 0) {
            return -1;
        }
        buf += n;
        len -= (size_t)n;
    }
    return 0;
}

static void show_progress(transfer_t *t) {
    if (t->quiet || (t->fd == STDOUT_FILENO)) {
        return;
    }
    if ((t->length != UNKNOWN_LEN) && (t->length > 0)) {
        printf("\r  %u of %u bytes (%u%%)   ", (unsigned)t->received, (unsigned)t->length,
               (unsigned)(((uint64_t)t->received * 100) / t->length));
    }
    else {
        printf("\r  %u bytes   ", (unsigned)t->received);
    }
    fflush(stdout);
}

/* The last part of the URL's path (up to any '?' or '#'), or index.htm */
static void url_filename(const char *path, char *out, size_t size) {
    const char *end = path + strcspn(path, "?#");
    const char *start = end;
    size_t n;

    while ((start > path) && (start[-1] != '/')) {
        start--;
    }
    if (start < end) {
        n = (size_t)(end - start);
        if (n >= size) {
            n = size - 1;
        }
        memcpy(out, start, n);
        out[n] = '\0';
        return;
    }
    strncpy(out, "index.htm", size - 1);
    out[size - 1] = '\0';
}

/*
 * A URL: "http://host[:port][/path]", or, for a redirect, a path ("/x",
 * or "x", beside base's) on base's server. 0, or -1 with why printed.
 */
static int parse_url(const char *s, url_t *u, const url_t *base) {
    const char *p, *host_end, *path;
    size_t n;

    if (strncasecmp(s, "https://", 8) == 0) {
        printf("wget: no HTTPS, only HTTP (try http://%s)\n", s + 8);
        return -1;
    }
    if (strncasecmp(s, "http://", 7) != 0) {
        if ((base == NULL) || (strstr(s, "://") != NULL)) {
            printf("wget: '%s' isn't an http:// URL\n", s);
            return -1;
        }
        /* Somewhere else on the same server */
        *u = *base;
        if (s[0] == '/') {
            n = strlen(s);
            if (n >= sizeof(u->path)) {
                printf("wget: the URL's too long\n");
                return -1;
            }
            memcpy(u->path, s, n + 1);
        }
        else {
            char *slash = strrchr(u->path, '/');
            size_t keep = (slash != NULL) ? (size_t)(slash - u->path) + 1 : 0;

            if (keep + strlen(s) >= sizeof(u->path)) {
                printf("wget: the URL's too long\n");
                return -1;
            }
            strcpy(u->path + keep, s);
        }
        return 0;
    }

    p = s + 7;
    path = p + strcspn(p, "/?#");
    host_end = p + strcspn(p, ":/?#");
    n = (size_t)(host_end - p);
    if ((n == 0) || (n >= sizeof(u->host))) {
        printf("wget: no server in '%s'\n", s);
        return -1;
    }
    memcpy(u->host, p, n);
    u->host[n] = '\0';

    u->port = 80;
    if (*host_end == ':') {
        long port = strtol(host_end + 1, NULL, 10);

        if ((port <= 0) || (port > 65535)) {
            printf("wget: bad port in '%s'\n", s);
            return -1;
        }
        u->port = (uint16_t)port;
    }

    if (*path == '/') {
        n = strlen(path);
        if (n >= sizeof(u->path)) {
            printf("wget: the URL's too long\n");
            return -1;
        }
        memcpy(u->path, path, n + 1);
    }
    else {
        /* No path: "/", and any "?..." after it */
        n = strcspn(path, "#");
        if (n + 2 > sizeof(u->path)) {
            printf("wget: the URL's too long\n");
            return -1;
        }
        u->path[0] = '/';
        memcpy(u->path + 1, path, n);
        u->path[n + 1] = '\0';
    }
    /* (A '#' is only for the browser) */
    u->path[strcspn(u->path, "#")] = '\0';
    return 0;
}

/* ---- Reading the connection ----------------------------------------------- */

static net_sock_t *sock;
static uint8_t rbuf[1024];
static int rpos, rlen;

/* More into rbuf: >0, 0 at the end, or <0 (an error, printed) */
static int fill(void) {
    const uint32_t start = ticks();

    for (;;) {
        int n;

        if (user_abort()) {
            printf("\nwget: stopped\n");
            return -2;
        }
        n = net_recv(sock, rbuf, sizeof(rbuf), 250);
        if (n > 0) {
            rpos = 0;
            rlen = n;
            return n;
        }
        if (n == 0) {
            return 0;
        }
        if (n != NET_ETIMEDOUT) {
            printf("\nwget: %s\n", net_strerror(n));
            return n;
        }
        if ((uint32_t)(ticks() - start) >= DATA_MS) {
            printf("\nwget: nothing from the server for %u s\n", DATA_MS / 1000);
            return -1;
        }
    }
}

/* A line, without its "\r\n": its length, or -1 (at the end, or an error) */
static int read_line(char *line, size_t size) {
    size_t n = 0;

    for (;;) {
        if (rpos == rlen) {
            if (fill() <= 0) {
                return -1;
            }
        }
        const char c = (char)rbuf[rpos++];

        if (c == '\n') {
            if ((n > 0) && (line[n - 1] == '\r')) {
                n--;
            }
            line[n] = '\0';
            return (int)n;
        }
        if (n < size - 1) {
            line[n++] = c;
        }
    }
}

/* ---- The body ----------------------------------------------------------------- */

static int open_output(transfer_t *t) {
    if (strcmp(t->file, "-") == 0) {
        t->fd = STDOUT_FILENO;
        return 0;
    }
    t->fd = open(t->file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (t->fd < 0) {
        printf("wget: can't create '%s'\n", t->file);
        return -1;
    }
    if (!t->quiet) {
        if (t->length != UNKNOWN_LEN) {
            printf("Saving %u bytes to '%s'\n", (unsigned)t->length, t->file);
        }
        else {
            printf("Saving to '%s'\n", t->file);
        }
    }
    return 0;
}

/* Up to want bytes (or to the end, for UNKNOWN_LEN) to the file */
static int copy_body(transfer_t *t, uint32_t want, int to_end) {
    while (to_end || (want > 0)) {
        uint32_t n;

        if (rpos == rlen) {
            const int r = fill();

            if (r == 0) {
                if (to_end) {
                    return 0;
                }
                printf("\nwget: the connection closed early (%u bytes short)\n", (unsigned)want);
                return -1;
            }
            if (r < 0) {
                return -1;
            }
        }
        n = (uint32_t)(rlen - rpos);
        if (!to_end && (n > want)) {
            n = want;
        }
        if (write_all(t->fd, rbuf + rpos, n) != 0) {
            printf("\nwget: error writing '%s' (disk full?)\n", t->file);
            return -1;
        }
        rpos += (int)n;
        want -= to_end ? 0 : n;
        t->received += n;
        if (t->received >= t->next_progress) {
            show_progress(t);
            t->next_progress += PROGRESS_EVERY;
        }
    }
    return 0;
}

static int chunked_body(transfer_t *t) {
    char line[128];

    for (;;) {
        char *end;
        unsigned long size;

        if (read_line(line, sizeof(line)) < 0) {
            printf("\nwget: the connection closed in the middle\n");
            return -1;
        }
        size = strtoul(line, &end, 16);
        if (end == line) {
            printf("\nwget: a bad chunk from the server\n");
            return -1;
        }
        if (size == 0) {
            /* Any trailers, to the blank line */
            while (read_line(line, sizeof(line)) > 0) {
            }
            return 0;
        }
        if (copy_body(t, (uint32_t)size, 0) != 0) {
            return -1;
        }
        if (read_line(line, sizeof(line)) != 0) {       /* the chunk's "\r\n" */
            printf("\nwget: a bad chunk from the server\n");
            return -1;
        }
    }
}

/* ---- A request ------------------------------------------------------------------ */

/* 0 done, 1 redirected (to *next), -1 failed */
static int get(const url_t *u, transfer_t *t, char *next, size_t next_size) {
    char line[MAX_PATH_LEN + 64];
    char req[MAX_PATH_LEN + MAX_HOST + 160];
    int status, chunked = 0, res, n;
    uint32_t addr;

    t->length = UNKNOWN_LEN;
    next[0] = '\0';

    res = net_resolve(u->host, &addr, 10000);
    if (res != NET_OK) {
        printf("wget: %s: %s\n", u->host, net_strerror(res));
        return -1;
    }
    if (!t->quiet) {
        printf("Connecting to %s (%s):%u...\n", u->host, net_addr_str(addr), u->port);
    }
    sock = net_connect(addr, u->port, CONNECT_MS, &res);
    if (sock == NULL) {
        printf("wget: %s:%u: %s\n", u->host, u->port, net_strerror(res));
        return -1;
    }
    rpos = rlen = 0;

    if (u->port == 80) {
        n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s\r\n", u->path, u->host);
    }
    else {
        n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%u\r\n", u->path, u->host, u->port);
    }
    n += snprintf(req + n, sizeof(req) - (size_t)n,
                  "User-Agent: Mega-DOS wget\r\nAccept: */*\r\nAccept-Encoding: identity\r\n"
                  "Connection: close\r\n\r\n");
    if (net_send(sock, req, (size_t)n, DATA_MS) != n) {
        printf("wget: couldn't send the request\n");
        goto failed;
    }

    /* "HTTP/1.1 200 OK" */
    if (read_line(line, sizeof(line)) < 0) {
        printf("wget: no answer from the server\n");
        goto failed;
    }
    if ((strncmp(line, "HTTP/", 5) != 0) || (strchr(line, ' ') == NULL)) {
        printf("wget: that isn't an HTTP server ('%.40s')\n", line);
        goto failed;
    }
    status = atoi(strchr(line, ' ') + 1);
    if (t->verbose) {
        printf("  %s\n", line);
    }

    /* The headers, to the blank line */
    while ((n = read_line(line, sizeof(line))) > 0) {
        char *value = strchr(line, ':');

        if (t->verbose) {
            printf("  %s\n", line);
        }
        if (value == NULL) {
            continue;
        }
        *value++ = '\0';
        while ((*value == ' ') || (*value == '\t')) {
            value++;
        }
        if (strcasecmp(line, "Content-Length") == 0) {
            t->length = (uint32_t)strtoul(value, NULL, 10);
        }
        else if ((strcasecmp(line, "Transfer-Encoding") == 0) && (strstr(value, "chunked") != NULL)) {
            chunked = 1;
        }
        else if (strcasecmp(line, "Location") == 0) {
            strncpy(next, value, next_size - 1);
            next[next_size - 1] = '\0';
        }
    }
    if (n < 0) {
        printf("wget: the server stopped in its headers\n");
        goto failed;
    }

    if ((status == 301) || (status == 302) || (status == 303) || (status == 307) || (status == 308)) {
        net_close(sock);
        sock = NULL;
        if (next[0] == '\0') {
            printf("wget: HTTP %d, but no Location to go to\n", status);
            return -1;
        }
        if (!t->quiet) {
            printf("HTTP %d: to %s\n", status, next);
        }
        return 1;
    }
    if ((status < 200) || (status > 299)) {
        printf("wget: the server said HTTP %d\n", status);
        goto failed;
    }

    if (open_output(t) != 0) {
        goto failed;
    }
    t->start_ms = ticks();
    t->next_progress = PROGRESS_EVERY;

    if ((status == 204) || (t->length == 0)) {
        res = 0;
    }
    else if (chunked) {
        t->length = UNKNOWN_LEN;
        res = chunked_body(t);
    }
    else if (t->length != UNKNOWN_LEN) {
        res = copy_body(t, t->length, 0);
    }
    else {
        res = copy_body(t, 0, 1);
    }

    net_close(sock);
    sock = NULL;
    return (res == 0) ? 0 : -1;

failed:
    net_close(sock);
    sock = NULL;
    return -1;
}

/* ---- main ------------------------------------------------------------------------ */

static void usage(void) {
    printf("usage: wget [-q] [-v] [-O file] [-b baud] [-p port] <url>\n"
           "  -O file   save to file instead of the URL's name (- for the console)\n"
           "  -q        quiet: no progress\n"
           "  -v        show the link coming up, and the server's headers\n"
           "  -b baud   the serial port's speed (default 115200; 0 leaves it)\n"
           "  -p port   1 for SER1 (the default), 2 for SER2\n"
           "Only http:// URLs: there's no HTTPS.\n");
}

int main(int argc, char *argv[]) {
    static char default_name[64];
    static char next[MAX_PATH_LEN + MAX_HOST];
    net_config_t cfg = NET_CONFIG_DEFAULT;
    transfer_t t;
    url_t url, base;
    int opt, res;

    memset(&t, 0, sizeof(t));
    t.fd = -1;

    while ((opt = getopt(argc, argv, "qvO:b:p:")) != -1) {
        switch (opt) {
            case 'q': t.quiet = 1; break;
            case 'v': t.verbose = 1; cfg.verbose = 1; break;
            case 'O': t.file = optarg; break;
            case 'b': cfg.baud = (uint32_t)atol(optarg); break;
            case 'p': cfg.port = atoi(optarg) - 1; break;
            default:
                usage();
                return 1;
        }
    }
    if ((optind != argc - 1) || (cfg.port < 0) || (cfg.port > 1)) {
        usage();
        return 1;
    }
    if (parse_url(argv[optind], &url, NULL) != 0) {
        return 1;
    }
    if (t.file == NULL) {
        url_filename(url.path, default_name, sizeof(default_name));
        t.file = default_name;
    }

    res = net_up(&cfg);
    if (res != NET_OK) {
        printf("wget: can't bring the link up on SER%d: %s\n", cfg.port + 1, net_strerror(res));
        if (res == NET_EBUSY) {
            printf("(The console's on it: move the console to the screen and keyboard.)\n");
        }
        return 1;
    }

    for (int hops = 0; ; hops++) {
        res = get(&url, &t, next, sizeof(next));
        if (res != 1) {
            break;
        }
        if (hops == MAX_REDIRECTS) {
            printf("wget: more than %d redirects\n", MAX_REDIRECTS);
            res = -1;
            break;
        }
        base = url;
        if (parse_url(next, &url, &base) != 0) {
            res = -1;
            break;
        }
    }

    if ((t.fd >= 0) && (t.fd != STDOUT_FILENO)) {
        if (close(t.fd) != 0) {
            res = -1;
            printf("wget: error closing '%s'\n", t.file);
        }
        if (res != 0) {
            unlink(t.file);
            printf("wget: removed the partial '%s'\n", t.file);
        }
    }

    if ((res == 0) && !t.quiet && (t.fd != STDOUT_FILENO)) {
        const uint32_t ms = (uint32_t)(ticks() - t.start_ms);

        show_progress(&t);
        if (ms > 0) {
            printf("\n  done in %u.%u s, %u bytes/s\n", (unsigned)(ms / 1000), (unsigned)((ms % 1000) / 100),
                   (unsigned)(((uint64_t)t.received * 1000) / ms));
        }
        else {
            printf("\n  done\n");
        }
    }

    net_down();
    return (res == 0) ? 0 : 1;
}
