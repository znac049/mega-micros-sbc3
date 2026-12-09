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
 * Run another program, and carry on when it ends: Mega-DOS's BIOS_EXEC.
 *
 *   int spawnv(const char *path, char *const argv[]);
 *   int spawnl(const char *path, const char *arg0, ..., (char *)NULL);
 *
 * path is the program's file, or, if it has no '/' in it, a name looked
 * for as the prompt does (the current directory, then /bin on each mount).
 * argv (or arg0 and the rest) are its arguments, ending with NULL; by
 * convention the first is its name. A NULL argv gives it just its path.
 *
 * Returns the program's exit status. If it couldn't be run, returns -1
 * with errno set: ENOENT (not found), ENOEXEC (not a program, or one that
 * can't be moved: it must be relocatable), ENOMEM (no room), EAGAIN
 * (programs nested too deeply). errno is 0 after a program has run, so a
 * program that exits with -1 can be told apart.
 *
 * Not available in ROM (BAREMETAL) programs.
 */

#include <stdarg.h>
#include <stddef.h>
#include <errno.h>
#include <unistd.h>
#include <bios.h>

#define MAX_SPAWNL_ARGS     32

#if !defined(BAREMETAL)

int spawnv(const char *path, char *const argv[]) {
    int status = -1;

    // It gets this program's environment, as it is now
    syscall(BIOS_ENVIRON, (int)environ, 0, 0);

    if (syscall(BIOS_EXEC, (int)path, (int)argv, (int)&status) == NOT_OK) {
        return -1;
    }

    return status;
}

int spawnl(const char *path, const char *arg0, ...) {
    const char *argv[MAX_SPAWNL_ARGS + 1];
    int argc = 0;
    va_list ap;

    va_start(ap, arg0);
    for (const char *a = arg0; a != NULL; a = va_arg(ap, const char *)) {
        if (argc == MAX_SPAWNL_ARGS) {
            va_end(ap);
            errno = E2BIG;
            return -1;
        }
        argv[argc++] = a;
    }
    va_end(ap);
    argv[argc] = NULL;

    return spawnv(path, (char *const *)argv);
}

#endif
