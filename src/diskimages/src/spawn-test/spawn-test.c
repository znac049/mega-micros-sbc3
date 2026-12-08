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
 * spawn-test: checks that a program can run another (spawnv, spawnl,
 * system) and carry on when it ends. It runs copies of itself:
 *
 *   spawn-test              the tests
 *   spawn-test child <n>    (run by the tests) a copy n programs deep:
 *                           runs one more below it if n < 3, mallocs and
 *                           doesn't free, then exits with 40 + n
 *   spawn-test deep <n>     (run by the tests) runs copies until the
 *                           BIOS says no; exits with how deep it got
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

static int failures;

static void check(int ok, const char *what) {
    printf("  %s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        failures++;
    }
}

static int child(const char *self, int depth) {
    char *junk = malloc(1000);      // left for Mega-DOS to free
    char arg[8];

    printf("    child %d: running at $%08lx, %s\n", depth,
           (unsigned long)(uintptr_t)&child, junk ? "malloc ok" : "malloc failed");

    if (depth < 3) {
        int st;

        snprintf(arg, sizeof(arg), "%d", depth + 1);
        st = spawnl(self, self, "child", arg, (char *)NULL);
        if (st != 41 + depth) {
            printf("    child %d: its child returned %d (errno %d)\n", depth, st, errno);
            return 99;
        }
    }

    return 40 + depth;              // as exit(), from main
}

static int deep(const char *self, int depth) {
    char arg[8];
    int st;

    snprintf(arg, sizeof(arg), "%d", depth + 1);
    st = spawnl(self, self, "deep", arg, (char *)NULL);
    if (st < 0) {
        return depth;               // as deep as it goes (errno EAGAIN)
    }
    return st;
}

int main(int argc, char *argv[]) {
    const char *self = argv[0];
    char *mine;
    int st;

    if ((argc == 3) && (strcmp(argv[1], "child") == 0)) {
        return child(self, atoi(argv[2]));
    }
    if ((argc == 3) && (strcmp(argv[1], "deep") == 0)) {
        return deep(self, atoi(argv[2]));
    }

    printf("spawn-test: %s, running at $%08lx\n", self, (unsigned long)(uintptr_t)&main);

    mine = malloc(4096);
    if (mine != NULL) {
        memset(mine, 0x5a, 4096);
    }

    printf("Three programs deep, each running the next:\n");
    st = spawnl(self, self, "child", "1", (char *)NULL);
    check(st == 41, "the child's exit status comes back (41)");
    check(errno == 0, "errno is 0 after a program ran");

    {
        int intact = (mine != NULL);

        for (int i = 0; intact && i < 4096; i++) {
            intact = (mine[i] == 0x5a);
        }
        check(intact, "this program's malloc'd memory survived");
    }

    {
        char *again = malloc(64 * 1024);

        check(again != NULL, "memory the children left behind was freed");
        free(again);
    }

    st = spawnv("no-such-program", NULL);
    check((st == -1) && (errno == ENOENT), "a missing program gives -1, ENOENT");

    st = spawnl(self, self, "deep", "1", (char *)NULL);
    printf("  (programs can nest %d deep, counting this one)\n", st);
    check(st >= 4, "programs nest at least 4 deep, and the limit is reported");

    st = system(NULL);
    check(st != 0, "system(NULL) says programs can be run");

    printf("Through system():\n");
    {
        char cmd[300];

        snprintf(cmd, sizeof(cmd), "%s child 3", self);
        st = system(cmd);
    }
    check(st == 43, "system() runs a program and returns its status (43)");

    free(mine);

    printf("spawn-test: %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
