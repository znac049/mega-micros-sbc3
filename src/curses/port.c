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
 * The terminal, for the rest of curses: output (buffered, then written to
 * the console a buffer at a time), keys, and the time. Porting curses to
 * something else means changing this file.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <extras.h>

#include "curses_priv.h"

#define OUT_SIZE    512

static char out_buf[OUT_SIZE];
static int out_len;

void _cur_flush(void) {
    int done = 0;

    while (done < out_len) {
        int n = (int)write(1, out_buf + done, (size_t)(out_len - done));

        if (n <= 0) {
            break;
        }
        done += n;
    }
    out_len = 0;
}

void _cur_out(const char *s, int n) {
    while (n > 0) {
        int room = OUT_SIZE - out_len;
        int k = (n < room) ? n : room;

        memcpy(out_buf + out_len, s, (size_t)k);
        out_len += k;
        s += k;
        n -= k;

        if (out_len == OUT_SIZE) {
            _cur_flush();
        }
    }
}

void _cur_outs(const char *s) {
    _cur_out(s, (int)strlen(s));
}

int _cur_read(void) {
    return getchar();
}

bool _cur_ready(void) {
    return char_available() ? TRUE : FALSE;
}

unsigned long _cur_ms(void) {
    return ticks();
}

const char *_cur_getenv(const char *name) {
    return getenv(name);
}
