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
 * Writes to a file opened with fopen() or fdopen() are collected in a
 * buffer and written _STDIO_BUFSIZ bytes (a card block) at a time, rather
 * than a byte at a time: each write the monitor gets goes to the card. The
 * console, and anything else that's a terminal, isn't buffered.
 *
 * The buffer is written out when it's full, and before the stream is read,
 * moved (fseek, ftell, rewind), closed or flushed, and when the program
 * calls exit() (or returns from main).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

extern FILE _stream_table[STREAM_TABLE_SIZE];       // fopen.c

// Write out what's waiting. Returns 0, or EOF if it couldn't all be written
int _stdio_flush(FILE *stream) {
    size_t done = 0;
    int res = 0;

    if ((stream == NULL) || (stream->buf_len == 0)) {
        return 0;
    }

    while (done < stream->buf_len) {
        ssize_t n = write(stream->fd, stream->buf + done, stream->buf_len - done);

        if (n <= 0) {
            stream->error = YES;
            res = EOF;
            break;
        }
        done += (size_t)n;
    }

    stream->buf_len = 0;
    return res;
}

/*
 * Write n bytes to the stream: into its buffer, if it has one, or straight
 * to the file. Returns n, or -1 if they couldn't be written.
 */
int _stdio_write(FILE *stream, const void *data, size_t n) {
    if (stream->buffered && (stream->buf == NULL)) {
        stream->buf = malloc(_STDIO_BUFSIZ);
        if (stream->buf == NULL) {
            stream->buffered = NO;          // no memory: unbuffered, then
        }
    }

    if (!stream->buffered || (n >= _STDIO_BUFSIZ)) {
        // A big write goes straight to the file, after what's waiting
        size_t done = 0;

        if (_stdio_flush(stream) != 0) {
            return -1;
        }
        while (done < n) {
            ssize_t k = write(stream->fd, (char *)data + done, n - done);

            if (k <= 0) {
                stream->error = YES;
                return -1;
            }
            done += (size_t)k;
        }
        return (int)n;
    }

    if ((stream->buf_len + n > _STDIO_BUFSIZ) && (_stdio_flush(stream) != 0)) {
        return -1;
    }

    memcpy(stream->buf + stream->buf_len, data, n);
    stream->buf_len += (uint16_t)n;
    return (int)n;
}

// Write out every stream's buffer (exit(), fflush(NULL))
void _stdio_flush_all(void) {
    for (int i = 0; i < STREAM_TABLE_SIZE; i++) {
        if (_stream_table[i].is_open) {
            (void)_stdio_flush(&_stream_table[i]);
        }
    }
}

// A stream that's been closed gives its buffer back
void _stdio_release(FILE *stream) {
    free(stream->buf);
    stream->buf = NULL;
    stream->buf_len = 0;
    stream->buffered = NO;
}
