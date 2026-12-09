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

#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>
#include <unistd.h>
#include <bios.h>

/*
 * The environment: "NAME=value" strings. A program starts with a copy of
 * the environment of whatever ran it (the prompt's, or another program's),
 * and can change its own with setenv(), putenv() and unsetenv(). The
 * programs and commands it runs (spawnv(), system()) get it as it is then.
 *
 * The strings it starts with are the monitor's, so they're never changed
 * or freed here: the first change makes a new environ of its own.
 */
static char *no_vars[1] = { NULL };
char **environ = no_vars;

static int env_count;           // entries in environ
static int env_room;            // room in it, if it's from malloc()

#if !defined(BAREMETAL)

// Before main() (and C++ constructors, being in a library): what it was given
__attribute__((constructor(101)))
static void env_start(void) {
    int vars = syscall(BIOS_ENVIRON, 0, 0, 0);

    // 0, or -1 from a monitor without BIOS_ENVIRON: none
    if ((vars != 0) && (vars != -1)) {
        environ = (char **)vars;
        env_room = 0;
        for (env_count = 0; environ[env_count] != NULL; env_count++) {
        }
    }
}

#endif

// Where 'name' is in environ, or -1
static int find_var(const char *name, size_t len) {
    for (int i=0; i<env_count; i++) {
        if ((strncmp(environ[i], name, len) == 0) && (environ[i][len] == '=')) {
            return i;
        }
    }

    return -1;
}

static int valid_name(const char *name) {
    return (name != NULL) && (name[0] != '\0') && (strchr(name, '=') == NULL);
}

char *getenv(const char *name) {
    int i;

    if (!valid_name(name)) {
        return NULL;
    }

    i = find_var(name, strlen(name));

    return (i < 0)?NULL:(environ[i] + strlen(name) + 1);
}

/*
 * Make environ this program's own, with room for one more: the one it
 * starts with is the monitor's, so isn't changed
 */
static int make_room(void) {
    if (env_count + 1 >= env_room) {
        int room = (env_count + 1) * 2;
        char **bigger;

        if (room < 16) {
            room = 16;
        }

        bigger = malloc(room * sizeof(char *));

        if (bigger == NULL) {
            errno = ENOMEM;
            return -1;
        }

        for (int j=0; j<env_count; j++) {
            bigger[j] = environ[j];
        }
        bigger[env_count] = NULL;

        if (env_room != 0) {
            free(environ);
        }

        environ = bigger;
        env_room = room;
    }

    return 0;
}

// Make the string 'var' ("NAME=value") part of the environment, as it is
static int put_var(char *var, size_t name_len) {
    int i;

    if (make_room() != 0) {
        return -1;
    }

    i = find_var(var, name_len);
    if (i >= 0) {
        environ[i] = var;
        return 0;
    }

    environ[env_count++] = var;
    environ[env_count] = NULL;

    return 0;
}

int putenv(char *string) {
    char *eq = (string != NULL)?strchr(string, '='):NULL;

    if ((eq == NULL) || (eq == string)) {
        errno = EINVAL;
        return -1;
    }

    return put_var(string, (size_t)(eq - string));
}

int setenv(const char *name, const char *value, int overwrite) {
    size_t name_len, value_len;
    char *var;

    if (!valid_name(name)) {
        errno = EINVAL;
        return -1;
    }

    if (value == NULL) {
        value = "";
    }

    name_len = strlen(name);
    if (!overwrite && (find_var(name, name_len) >= 0)) {
        return 0;
    }

    value_len = strlen(value);
    var = malloc(name_len + value_len + 2);
    if (var == NULL) {
        errno = ENOMEM;
        return -1;
    }

    memcpy(var, name, name_len);
    var[name_len] = '=';
    memcpy(var + name_len + 1, value, value_len + 1);

    // (A string it replaces may be the caller's, from putenv(), so isn't freed)
    if (put_var(var, name_len) != 0) {
        free(var);
        return -1;
    }

    return 0;
}

int unsetenv(const char *name) {
    int i;

    if (!valid_name(name)) {
        errno = EINVAL;
        return -1;
    }

    i = find_var(name, strlen(name));
    if (i >= 0) {
        if (make_room() != 0) {
            return -1;
        }

        for (; i<env_count; i++) {
            environ[i] = environ[i + 1];
        }

        env_count--;
    }

    return 0;
}
