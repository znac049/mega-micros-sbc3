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
 * Run a command line, as though it had been typed at Mega-DOS's prompt,
 * and carry on when it's done: a built-in command (rm, copy, mkdir, ...),
 * a script, or a program (which, like spawnv()'s, must be relocatable).
 * Leading white space is skipped and tabs count as spaces.
 *
 * The command, and any program it runs, gets this program's environment
 * (environ); a variable it sets (set NAME=value) is forgotten afterwards.
 *
 * Returns the command's status: 0 if it worked, a program's exit status,
 * or non-zero if it failed. system(NULL) returns 1: commands can be run.
 */

#include <stddef.h>
#include <unistd.h>
#include <bios.h>

#if !defined(BAREMETAL)

int system(const char *command) {
    if (command == NULL) {
        return 1;
    }

    // The command sees this program's environment, as it is now
    syscall(BIOS_ENVIRON, (int)environ, 0, 0);

    return syscall(BIOS_SYSTEM, (int)command, 0, 0);
}

#endif
