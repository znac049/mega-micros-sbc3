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

#include <stdio.h>
#include <stddef.h>

/*
 * Files are written through a buffer of their own (stdio/buffer.c), so a
 * buffer given here isn't used: these only turn buffering off (_IONBF, or
 * a NULL buf for setbuf()) or back on. _IOLBF is the same as _IOFBF.
 */
void setbuf(FILE *stream, char *buf) {
    (void)setvbuf(stream, buf, (buf == NULL) ? _IONBF : _IOFBF, BUFSIZ);
}

int setvbuf(FILE *stream, char *buf, int mode, size_t size) {
    (void)buf;
    (void)size;

    if ((stream == NULL) || ((mode != _IOFBF) && (mode != _IOLBF) && (mode != _IONBF))) {
        return -1;
    }

    if (_stdio_flush(stream) != 0) {
        return -1;
    }

#if defined(BAREMETAL)
    stream->buffered = NO;
#else
    stream->buffered = (mode == _IONBF) ? NO : YES;
#endif

    return 0;
}
