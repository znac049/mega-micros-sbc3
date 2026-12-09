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
 *   spawn-test env <name> [<value>]
 *                           (run by the tests) exits 0 if the variable
 *                           has that value (or, with no value, isn't set),
 *                           after setting one of its own, CHILD_ONLY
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

// Is the variable as it should be (want NULL: not set)? Exits 0 if so
static int env_child(const char *name, const char *want) {
    const char *got = getenv(name);
    int ok = (want == NULL) ? (got == NULL) : ((got != NULL) && (strcmp(got, want) == 0));

    if (!ok) {
        printf("    env child: %s is %s%s%s, not %s%s%s\n", name,
               got ? "\"" : "", got ? got : "unset", got ? "\"" : "",
               want ? "\"" : "", want ? want : "unset", want ? "\"" : "");
    }

    setenv("CHILD_ONLY", "1", 1);   // shouldn't reach the parent
    return ok ? 0 : 1;
}

static void env_tests(const char *self) {
    char cmd[300];
    const char *path = getenv("PATH");
    char *saved_path = NULL;
    int st;

    printf("Environment:\n");
    check(path != NULL, "PATH comes from the monitor");
    if (path != NULL) {
        printf("    PATH=%s\n", path);
        saved_path = strdup(path);
    }

    setenv("SPAWN_TEST", "hello there", 1);
    st = spawnl(self, self, "env", "SPAWN_TEST", "hello there", (char *)NULL);
    check(st == 0, "a child gets a variable set with setenv()");
    check(getenv("CHILD_ONLY") == NULL, "a variable the child set doesn't come back");

    snprintf(cmd, sizeof(cmd), "%s env SPAWN_TEST $SPAWN_TEST", self);
    st = system(cmd);
    check(st == 0, "system() replaces $SPAWN_TEST, and its program gets it too");

    // Quotes keep a value with spaces (and quotes) in one argument
    setenv("QUOTED", "two  spaces, \"quotes\" and it's", 1);
    snprintf(cmd, sizeof(cmd), "%s env QUOTED \"$QUOTED\"", self);
    st = system(cmd);
    check(st == 0, "\"$QUOTED\" is one argument, spaces and quotes kept");
    snprintf(cmd, sizeof(cmd), "%s env QUOTED 'two  spaces, \"quotes\" and it'\\''s'", self);
    st = system(cmd);
    check(st == 0, "'...' keeps everything, and \\' is a quote");

    st = system("set SYS_ONLY=1");
    check(st == 0, "system() can run set");
    check(getenv("SYS_ONLY") == NULL, "...which doesn't change this program's variables");
    st = spawnl(self, self, "env", "SYS_ONLY", (char *)NULL);
    check(st == 0, "...nor the next program's");

    unsetenv("SPAWN_TEST");
    st = spawnl(self, self, "env", "SPAWN_TEST", (char *)NULL);
    check(st == 0, "unsetenv() takes it away from children too");

    setenv("PATH", "/no/such/dir", 1);
    snprintf(cmd, sizeof(cmd), "%s", strrchr(self, '/') ? strrchr(self, '/') + 1 : self);
    st = spawnl(cmd, cmd, "env", "X", (char *)NULL);
    check((st == -1) && (errno == ENOENT), "a program is looked for on this program's PATH");
    if (saved_path != NULL) {
        setenv("PATH", saved_path, 1);
        free(saved_path);
    }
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
    if ((argc >= 3) && (strcmp(argv[1], "env") == 0)) {
        // A value with spaces comes in pieces from system()'s command line
        char value[200] = "";

        for (int i = 3; i < argc; i++) {
            if (i > 3) {
                strncat(value, " ", sizeof(value) - strlen(value) - 1);
            }
            strncat(value, argv[i], sizeof(value) - strlen(value) - 1);
        }
        return env_child(argv[2], (argc > 3) ? value : NULL);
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

    env_tests(self);

    free(mine);

    printf("spawn-test: %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
