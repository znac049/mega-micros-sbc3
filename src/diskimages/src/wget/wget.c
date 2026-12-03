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
 * wget - fetch a URL through the WT32-ETH01 network bridge on SER2.
 *
 *   wget [-q] [-O file] <url>      save the body (to - for the console)
 *   wget --info                    show the bridge's network state
 *
 * The bridge (src/wt32-netbridge) does the networking, including HTTPS,
 * and sends the body back in CRC-checked frames that are each written to
 * the file before they're acknowledged, so a slow disk never loses data.
 * Ctrl-C or ESC on the console stops a transfer.
 *
 * Nothing goes to stderr: it's on SER2, which is the bridge's port.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <bios.h>
#include <extras.h>

#include "netbridge_proto.h"

#define NB_PORT             1       /* SER2 */
#define CONSOLE_PORT        0

#define HEADER_WAIT_MS      60000   /* connect + TLS + redirects */
#define FRAME_WAIT_MS       30000   /* bridge's HTTP timeout is 20s */
#define BYTE_WAIT_MS        1000    /* within a frame */
#define MAX_RETRIES         10
#define MAX_TIMEOUTS        1       /* FRAME_WAIT_MS periods of silence */

#define PROGRESS_EVERY      16      /* frames, so every 16KB */

typedef struct {
    uint8_t type;
    uint8_t seq;
    uint16_t len;
    uint8_t data[NB_MAX_PAYLOAD + 1];   /* +1 so text can be terminated */
} frame_t;

typedef enum { RF_OK, RF_TIMEOUT, RF_BAD, RF_ABORT } rf_result_t;

static frame_t frame;


/* ---- Serial ---------------------------------------------------------- */

static int ser_avail(int port) {
    return syscall(BIOS_CHAR_AVAILABLE, port, 0, 0);
}

static int ser_getc(int port) {
    return syscall(BIOS_GETCHAR, port, 0, 0) & 0xff;
}

static void ser_putc(int port, int c) {
    syscall(BIOS_PUTCHAR, port, c, 0);
}

/* A byte from the bridge, or -1 after timeout_ms */
static int nb_getc_timeout(uint32_t timeout_ms) {
    uint32_t start = ticks();

    while (!ser_avail(NB_PORT)) {
        if ((uint32_t)(ticks() - start) >= timeout_ms) {
            return -1;
        }
    }

    return ser_getc(NB_PORT);
}

/* Throw away whatever the bridge has sent, until it's quiet for quiet_ms */
static void nb_drain(uint32_t quiet_ms) {
    while (nb_getc_timeout(quiet_ms) >= 0) {
    }
}

static void nb_send_ack(uint8_t seq) {
    ser_putc(NB_PORT, NB_ACK);
    ser_putc(NB_PORT, seq);
}

static void nb_send_cancel(void) {
    ser_putc(NB_PORT, NB_CAN);
    ser_putc(NB_PORT, NB_CAN);
}

/* Has the user asked to stop (Ctrl-C or ESC on the console)? */
static int user_abort(void) {
    if (ser_avail(CONSOLE_PORT)) {
        int c = ser_getc(CONSOLE_PORT);

        return (c == 0x03) || (c == 0x1b);
    }

    return 0;
}


/* ---- Frames ---------------------------------------------------------- */

static uint16_t crc16_update(uint16_t crc, uint8_t b) {
    crc ^= (uint16_t)b << 8;

    for (int i = 0; i < 8; i++) {
        crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }

    return crc;
}

static uint32_t get_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static rf_result_t recv_frame(frame_t *f, uint32_t wait_ms) {
    uint8_t hdr[4];
    uint16_t crc = 0;
    uint32_t start = ticks();
    int c;

    // Wait for the start of a frame, skipping anything else
    for (;;) {
        if (ser_avail(NB_PORT)) {
            if (ser_getc(NB_PORT) == NB_SOH) {
                break;
            }
        }
        else if (user_abort()) {
            return RF_ABORT;
        }
        else if ((uint32_t)(ticks() - start) >= wait_ms) {
            return RF_TIMEOUT;
        }
    }

    for (int i = 0; i < 4; i++) {
        if ((c = nb_getc_timeout(BYTE_WAIT_MS)) < 0) {
            return RF_BAD;
        }
        hdr[i] = (uint8_t)c;
        crc = crc16_update(crc, hdr[i]);
    }

    f->type = hdr[0];
    f->seq = hdr[1];
    f->len = (uint16_t)((hdr[2] << 8) | hdr[3]);

    if (f->len > NB_MAX_PAYLOAD) {
        return RF_BAD;
    }

    for (uint16_t i = 0; i < f->len; i++) {
        if ((c = nb_getc_timeout(BYTE_WAIT_MS)) < 0) {
            return RF_BAD;
        }
        f->data[i] = (uint8_t)c;
        crc = crc16_update(crc, (uint8_t)c);
    }

    for (int i = 0; i < 2; i++) {
        if ((c = nb_getc_timeout(BYTE_WAIT_MS)) < 0) {
            return RF_BAD;
        }
        hdr[i] = (uint8_t)c;
    }

    if ((uint16_t)((hdr[0] << 8) | hdr[1]) != crc) {
        return RF_BAD;
    }

    return RF_OK;
}


/* ---- Output ---------------------------------------------------------- */

typedef struct {
    const char *path;       /* "-" for the console */
    int fd;
    int quiet;
    uint32_t length;        /* NB_UNKNOWN_LEN if the server didn't say */
    uint32_t received;
    uint32_t frames;
    uint32_t start_ms;
} transfer_t;

static int write_all(int fd, uint8_t *buf, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, buf, len);

        if (n <= 0) {
            return -1;
        }
        buf += n;
        len -= (size_t)n;
    }

    return 0;
}

static void show_progress(transfer_t *t) {
    if (t->quiet || t->fd == STDOUT_FILENO) {
        return;
    }

    if (t->length != NB_UNKNOWN_LEN && t->length > 0) {
        printf("\r  %u of %u bytes (%u%%)   ", t->received, t->length,
               (unsigned)(((uint64_t)t->received * 100) / t->length));
    }
    else {
        printf("\r  %u bytes   ", t->received);
    }
    fflush(stdout);
}

/* The last part of the URL's path, or index.htm */
static void url_filename(const char *url, char *out, size_t size) {
    const char *p = strstr(url, "://");
    const char *path, *end, *start;
    size_t n;

    p = p ? p + 3 : url;
    path = strchr(p, '/');

    if (path != NULL) {
        end = path + strcspn(path, "?#");
        start = end;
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
    }

    strncpy(out, "index.htm", size - 1);
    out[size - 1] = '\0';
}

static void print_text_frame(frame_t *f, const char *prefix) {
    f->data[f->len] = '\0';
    printf("%s%s\n", prefix, (const char *)f->data);
}


/* ---- The request ----------------------------------------------------- */

static void send_request(const char *verb, const char *arg) {
    // Stop anything the bridge was still doing, and clear out the line
    nb_send_cancel();
    nb_drain(50);

    ser_putc(NB_PORT, NB_REQ_START);
    for (const char *p = verb; *p; p++) {
        ser_putc(NB_PORT, *p);
    }
    if (arg != NULL) {
        ser_putc(NB_PORT, ' ');
        for (const char *p = arg; *p; p++) {
            ser_putc(NB_PORT, *p);
        }
    }
    ser_putc(NB_PORT, '\r');
}

/*
 * Run a request, writing a GET's body to t->path. Returns 0 if it worked.
 * Each frame is dealt with (written to the file) before it's acknowledged.
 */
static int run_request(transfer_t *t) {
    int retries = 0;
    int timeouts = 0;
    int have_last = 0;
    uint8_t last_seq = 0;
    int got_header = 0;

    for (;;) {
        rf_result_t r = recv_frame(&frame, got_header ? FRAME_WAIT_MS : HEADER_WAIT_MS);

        if (r == RF_ABORT) {
            nb_send_cancel();
            printf("\nwget: stopped\n");
            return -1;
        }

        if (r == RF_TIMEOUT && !got_header && !have_last) {
            nb_send_cancel();
            printf("wget: no answer from the network bridge on SER2\n");
            return -1;
        }

        // Silence after a NAK: the bridge has given up on this request
        if ((r == RF_TIMEOUT) && (++timeouts > MAX_TIMEOUTS)) {
            nb_send_cancel();
            printf("\nwget: the network bridge stopped responding\n");
            return -1;
        }

        if (r != RF_OK) {
            if (++retries > MAX_RETRIES) {
                nb_send_cancel();
                printf("\nwget: too many errors on SER2, giving up\n");
                return -1;
            }
            ser_putc(NB_PORT, NB_NAK);
            continue;
        }

        // The bridge sends a frame again if our ACK went astray
        if (have_last && (frame.seq == last_seq)) {
            nb_send_ack(frame.seq);
            continue;
        }

        if (have_last && (frame.seq != (uint8_t)(last_seq + 1))) {
            ser_putc(NB_PORT, NB_NAK);
            continue;
        }

        retries = 0;
        timeouts = 0;

        switch (frame.type) {
        case NB_F_HEADER: {
            unsigned status;

            if (frame.len != 6) {
                nb_send_cancel();
                printf("wget: bad header from the bridge\n");
                return -1;
            }

            status = (unsigned)((frame.data[0] << 8) | frame.data[1]);
            t->length = get_be32(&frame.data[2]);

            if ((status < 200) || (status > 299)) {
                nb_send_cancel();
                printf("wget: server said HTTP %u\n", status);
                return -1;
            }

            if (strcmp(t->path, "-") == 0) {
                t->fd = STDOUT_FILENO;
            }
            else if ((t->fd = open(t->path, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
                nb_send_cancel();
                printf("wget: can't create '%s'\n", t->path);
                return -1;
            }

            if (!t->quiet && t->fd != STDOUT_FILENO) {
                if (t->length != NB_UNKNOWN_LEN) {
                    printf("Saving %u bytes to '%s'\n", t->length, t->path);
                }
                else {
                    printf("Saving to '%s'\n", t->path);
                }
            }

            got_header = 1;
            t->start_ms = ticks();
            break;
        }

        case NB_F_DATA:
            if (!got_header) {
                nb_send_cancel();
                printf("wget: data before the header\n");
                return -1;
            }

            if (write_all(t->fd, frame.data, frame.len) != 0) {
                nb_send_cancel();
                printf("\nwget: error writing '%s' (disk full?)\n", t->path);
                return -1;
            }

            t->received += frame.len;
            if ((++t->frames % PROGRESS_EVERY) == 0) {
                show_progress(t);
            }
            break;

        case NB_F_END:
            nb_send_ack(frame.seq);

            if ((frame.len == 4) && (get_be32(frame.data) != t->received)) {
                printf("\nwget: size mismatch (%u sent, %u received)\n",
                       get_be32(frame.data), t->received);
                return -1;
            }
            return 0;

        case NB_F_ERROR:
            nb_send_ack(frame.seq);
            if (got_header) {
                printf("\n");
            }
            print_text_frame(&frame, "wget: ");
            return -1;

        case NB_F_INFO:
            nb_send_ack(frame.seq);
            print_text_frame(&frame, "");
            return 0;

        default:
            nb_send_cancel();
            printf("wget: unknown frame type 0x%02x from the bridge\n", frame.type);
            return -1;
        }

        nb_send_ack(frame.seq);
        last_seq = frame.seq;
        have_last = 1;
    }
}


/* ---- main ------------------------------------------------------------ */

static void usage(void) {
    printf("usage: wget [-q] [-O file] <url>\n");
    printf("       wget --info\n");
    printf("  -O file   save to file instead of the URL's name (- for the console)\n");
    printf("  -q        quiet: no progress\n");
    printf("  --info    show the network bridge's state\n");
}

int main(int argc, char *argv[]) {
    static char default_name[64];
    transfer_t t;
    const char *url = NULL;
    int info = 0;
    int res;

    memset(&t, 0, sizeof(t));
    t.fd = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0) {
            t.quiet = 1;
        }
        else if (strcmp(argv[i], "-O") == 0 && (i + 1) < argc) {
            t.path = argv[++i];
        }
        else if (strcmp(argv[i], "--info") == 0) {
            info = 1;
        }
        else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            usage();
            return 1;
        }
        else if (url == NULL) {
            url = argv[i];
        }
        else {
            usage();
            return 1;
        }
    }

    if (info) {
        send_request("INFO", NULL);
        return (run_request(&t) == 0) ? 0 : 1;
    }

    if (url == NULL) {
        usage();
        return 1;
    }

    if (strlen(url) > NB_MAX_REQUEST - 4) {
        printf("wget: URL too long\n");
        return 1;
    }

    if (t.path == NULL) {
        url_filename(url, default_name, sizeof(default_name));
        t.path = default_name;
    }

    send_request("GET", url);
    res = run_request(&t);

    if (t.fd >= 0 && t.fd != STDOUT_FILENO) {
        if (close(t.fd) != 0) {
            res = -1;
            printf("wget: error closing '%s'\n", t.path);
        }

        if (res != 0) {
            unlink(t.path);
            printf("wget: removed the partial '%s'\n", t.path);
        }
    }

    if (res == 0 && !t.quiet && t.fd != STDOUT_FILENO) {
        uint32_t ms = (uint32_t)(ticks() - t.start_ms);

        show_progress(&t);
        if (ms > 0) {
            printf("\n  done in %u.%u s, %u bytes/s\n", ms / 1000, (ms % 1000) / 100,
                   (unsigned)(((uint64_t)t.received * 1000) / ms));
        }
        else {
            printf("\n  done\n");
        }
    }

    return (res == 0) ? 0 : 1;
}
