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

#include <string.h>
#include "micromon.h"

/*
 * echo [-n] [<word> ...]: print the words, separated by single spaces,
 * then a new line (not with -n). For scripts and Makefiles.
 */
void handle_echo_command(int argc, char *argv[]) {
    bool_t newline = YES;
    int first = 1;

    if ((argc >= 2) && (strcmp(argv[1], "-n") == 0)) {
        newline = NO;
        first = 2;
    }

    for (int i=first; i<argc; i++) {
        printk("%s%s", (i > first) ? " " : "", argv[i]);
    }
    if (newline) {
        printk("\n");
    }
}
