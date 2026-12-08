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
 * int system(const char *command);
 *
 * Run a program, with arguments, and carry on when it ends: command is
 * split into words at spaces and tabs (a word in double quotes can hold
 * them), and the first names the program, found as spawnv() finds it.
 * Only programs can be run this way, not the monitor's built-in commands
 * or scripts.
 *
 * Returns the program's exit status, or -1 (errno set) if it couldn't be
 * run. system(NULL) returns 1: programs can be run.
 */

#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>

#define MAX_SYSTEM_ARGS     32
#define MAX_SYSTEM_LINE     256

#if !defined(BAREMETAL)

int system(const char *command) {
    char line[MAX_SYSTEM_LINE];
    char *argv[MAX_SYSTEM_ARGS + 1];
    int argc = 0;
    char *p = line;

    if (command == NULL) {
        return 1;
    }

    if (strlen(command) >= sizeof(line)) {
        errno = E2BIG;
        return -1;
    }
    strcpy(line, command);

    while (*p != '\0') {
        char *word;

        while ((*p == ' ') || (*p == '\t')) {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        if (argc == MAX_SYSTEM_ARGS) {
            errno = E2BIG;
            return -1;
        }

        if (*p == '"') {
            word = ++p;
            while ((*p != '\0') && (*p != '"')) {
                p++;
            }
        }
        else {
            word = p;
            while ((*p != '\0') && (*p != ' ') && (*p != '\t')) {
                p++;
            }
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
        argv[argc++] = word;
    }
    argv[argc] = NULL;

    if (argc == 0) {
        errno = EINVAL;
        return -1;
    }

    return spawnv(argv[0], argv);
}

#endif
