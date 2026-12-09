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
 * Environment variables: the monitor's own, the ones commands run for a
 * program see, and $NAME and ${NAME} in command lines. See env.h.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#include "micromon.h"
#include "env.h"

static char *no_vars[1] = { NULL };

// The monitor's own, which the prompt uses
static env_t monitor_env = { no_vars, 0, 0 };

// The one commands see now: the monitor's, or a program's (in its system())
static env_t *cur_env = &monitor_env;

bool_t env_valid_name(const char *name, size_t len) {
    if ((len == 0) || !(isalpha((unsigned char)name[0]) || (name[0] == '_'))) {
        return NO;
    }

    for (size_t i=1; i<len; i++) {
        if (!(isalnum((unsigned char)name[i]) || (name[i] == '_'))) {
            return NO;
        }
    }

    return YES;
}

static int find_var(env_t *env, const char *name, size_t len) {
    for (int i=0; i<env->count; i++) {
        if ((strncmp(env->vars[i], name, len) == 0) && (env->vars[i][len] == '=')) {
            return i;
        }
    }

    return -1;
}

static int count_vars(char **vars) {
    int n = 0;

    while ((vars != NULL) && (vars[n] != NULL)) {
        n++;
    }

    return n;
}

static char *copy_str(const char *s) {
    char *p = malloc(strlen(s) + 1);

    if (p != NULL) {
        strcpy(p, s);
    }

    return p;
}

static void free_env(env_t *env) {
    if (env->room == 0) {
        return;
    }

    for (int i=0; i<env->count; i++) {
        free(env->vars[i]);
    }
    free(env->vars);

    env->vars = no_vars;
    env->count = 0;
    env->room = 0;
}

/*
 * Make env the monitor's to change, with room for one more: a program's
 * environment is copied (it's still the program's), strings and all
 */
static int make_room(env_t *env) {
    char **vars;
    int room;

    if ((env->room != 0) && (env->count + 1 < env->room)) {
        return OK;
    }

    room = (env->count + 1) * 2;
    if (room < 16) {
        room = 16;
    }

    vars = malloc(room * sizeof(char *));
    if (vars == NULL) {
        errno = ENOMEM;
        return NOT_OK;
    }

    for (int i=0; i<env->count; i++) {
        if (env->room != 0) {
            vars[i] = env->vars[i];
        }
        else if ((vars[i] = copy_str(env->vars[i])) == NULL) {
            while (--i >= 0) {
                free(vars[i]);
            }
            free(vars);
            errno = ENOMEM;
            return NOT_OK;
        }
    }
    vars[env->count] = NULL;

    if (env->room != 0) {
        free(env->vars);
    }

    env->vars = vars;
    env->room = room;

    return OK;
}

const char *env_get(const char *name) {
    int i = find_var(cur_env, name, strlen(name));

    return (i < 0) ? NULL : (cur_env->vars[i] + strlen(name) + 1);
}

int env_set(const char *name, const char *value) {
    size_t len = strlen(name);
    char *var;
    int i;

    if (env_valid_name(name, len) == NO) {
        errno = EINVAL;
        return NOT_OK;
    }

    if (make_room(cur_env) != OK) {
        return NOT_OK;
    }

    var = malloc(len + strlen(value) + 2);
    if (var == NULL) {
        errno = ENOMEM;
        return NOT_OK;
    }
    memcpy(var, name, len);
    var[len] = '=';
    strcpy(var + len + 1, value);

    i = find_var(cur_env, name, len);
    if (i >= 0) {
        free(cur_env->vars[i]);
        cur_env->vars[i] = var;
    }
    else {
        cur_env->vars[cur_env->count++] = var;
        cur_env->vars[cur_env->count] = NULL;
    }

    return OK;
}

int env_unset(const char *name) {
    int i = find_var(cur_env, name, strlen(name));

    if (i < 0) {
        return OK;
    }

    if (make_room(cur_env) != OK) {
        return NOT_OK;
    }

    free(cur_env->vars[i]);
    for (; i<cur_env->count; i++) {
        cur_env->vars[i] = cur_env->vars[i + 1];
    }
    cur_env->count--;

    return OK;
}

// The environment to give a program started now
char **env_vars(void) {
    return cur_env->vars;
}

env_t *env_enter(env_t *tmp, char **vars) {
    env_t *was = cur_env;

    tmp->vars = (vars != NULL) ? vars : no_vars;
    tmp->count = count_vars(tmp->vars);
    tmp->room = 0;
    cur_env = tmp;

    return was;
}

void env_leave(env_t *tmp, env_t *was) {
    free_env(tmp);
    cur_env = was;
}

void env_init(void) {
    if (env_get("PATH") == NULL) {
        env_set("PATH", DEFAULT_PATH);
    }
}

/*
 * Replace $NAME, ${NAME} and $? (the last command's status) in a command
 * line. A variable that isn't set is replaced by nothing. As $ also starts
 * a hex number, $NAME is only a variable if NAME isn't all hex digits:
 * $PATH is one, but $C0DE and $CC are numbers (use ${CC}). \$ is a $ that
 * isn't replaced, and nothing in '...' is. Quotes in a value are escaped
 * (\"), so they're kept as characters when the line is split into its
 * arguments (split_args()). Returns OK, or NOT_OK (with a message) if the
 * line is wrong or too long for out.
 */
int env_expand(const char *in, char *out, size_t size, int last_status) {
    size_t n = 0;
    char num[12];
    char quote = EOS;

    for (const char *p = in; *p != EOS; p++) {
        const char *value = NULL;
        const char *name;
        size_t len;

        // In '...', nothing is replaced
        if (quote == '\'') {
            if (n + 1 >= size) {
                goto too_long;
            }
            out[n++] = *p;
            if (*p == '\'') {
                quote = EOS;
            }
            continue;
        }

        if ((p[0] == '\\') && (p[1] == '$')) {
            if (n + 1 >= size) {
                goto too_long;
            }
            out[n++] = '$';
            p++;
            continue;
        }

        if ((p[0] == '\\') && (p[1] != EOS)) {
            // Left as it is: \\ and \x41 (for wildcards), \" and \' (for
            // split_args()), so \\$X still has its $X
            if (n + 2 >= size) {
                goto too_long;
            }
            out[n++] = *p++;
            out[n++] = *p;
            continue;
        }

        if (p[0] != '$') {
            if (n + 1 >= size) {
                goto too_long;
            }
            out[n++] = *p;

            if (*p == '"') {
                quote = (quote == '"') ? EOS : '"';
            }
            else if ((*p == '\'') && (quote == EOS)) {
                quote = '\'';
            }
            continue;
        }

        if (p[1] == '?') {
            snprintf(num, sizeof(num), "%d", last_status);
            value = num;
            p++;
        }
        else if (p[1] == '{') {
            const char *end = strchr(p + 2, '}');

            name = p + 2;
            if (end == NULL) {
                printk("no '}' after '${'\n");
                return NOT_OK;
            }
            len = end - name;

            if ((len == 1) && (name[0] == '?')) {
                snprintf(num, sizeof(num), "%d", last_status);
                value = num;
            }
            else if (env_valid_name(name, len) == YES) {
                char var[64];

                if (len >= sizeof(var)) {
                    printk("'%.*s': name too long\n", (int)len, name);
                    return NOT_OK;
                }
                memcpy(var, name, len);
                var[len] = EOS;
                value = env_get(var);
            }
            else {
                printk("'${%.*s}': not a variable's name\n", (int)len, name);
                return NOT_OK;
            }
            p = end;
        }
        else if (isalpha((unsigned char)p[1]) || (p[1] == '_')) {
            bool_t all_hex = YES;

            name = p + 1;
            for (len = 0; isalnum((unsigned char)name[len]) || (name[len] == '_'); len++) {
                if (!isxdigit((unsigned char)name[len])) {
                    all_hex = NO;
                }
            }

            if (all_hex == YES) {
                // A hex number, such as $AA0000
                if (n + 1 >= size) {
                    goto too_long;
                }
                out[n++] = '$';
                continue;
            }
            else {
                char var[64];

                if (len >= sizeof(var)) {
                    printk("'%.*s': name too long\n", (int)len, name);
                    return NOT_OK;
                }
                memcpy(var, name, len);
                var[len] = EOS;
                value = env_get(var);
                p += len;
            }
        }
        else {
            // A $ on its own, or before a number
            if (n + 1 >= size) {
                goto too_long;
            }
            out[n++] = '$';
            continue;
        }

        if (value != NULL) {
            int vlen = escape_quotes(value, &out[n], size - n);

            if (vlen < 0) {
                goto too_long;
            }
            n += vlen;
        }
    }

    out[n] = EOS;
    return OK;

too_long:
    printk("the line is too long once its variables are replaced\n");
    return NOT_OK;
}

static int compare_vars(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void list_vars(void) {
    int n = cur_env->count;
    char **sorted;

    if (n == 0) {
        return;
    }

    sorted = malloc(n * sizeof(char *));
    if (sorted == NULL) {
        for (int i=0; i<n; i++) {
            printk("%s\n", cur_env->vars[i]);
        }
        return;
    }

    memcpy(sorted, cur_env->vars, n * sizeof(char *));
    qsort(sorted, n, sizeof(char *), compare_vars);
    for (int i=0; i<n; i++) {
        printk("%s\n", sorted[i]);
    }
    free(sorted);
}

/*
 * Set a variable from "NAME=value" or "NAME value" (the value is the rest
 * of the line, and can have spaces in it, or be empty, with its quotes
 * taken out: X="a  b" keeps both spaces). s is changed.
 */
static void assign(char *s, const char *who) {
    char *value;
    size_t len = strcspn(s, "= ");

    value = s + len;
    if (*value != EOS) {
        value++;                        // past the '=' or the space
    }
    if (s[len] == ' ') {
        while (*value == ' ') {
            value++;
        }
    }

    if (env_valid_name(s, len) == NO) {
        command_failed();
        printk("%s: '%.*s' isn't a variable's name (letters, digits and _)\n", who, (int)len, s);
        return;
    }

    s[len] = EOS;
    if (unquote(value) != OK) {
        command_failed();
        return;
    }
    if (env_set(s, value) != OK) {
        command_failed();
        printk("%s: out of memory\n", who);
    }
}

/*
 * Is the line "NAME=value"? Then set it, and say so. (A line typed at the
 * prompt, or in a script, as in a Unix shell.)
 */
bool_t env_assignment(char *line) {
    size_t len = strcspn(line, "= ");

    if ((line[len] != '=') || (env_valid_name(line, len) == NO)) {
        return NO;
    }

    assign(line, "set");
    return YES;
}

/*
 * set                     list the variables
 * set NAME=value          set one
 * set NAME value
 */
void handle_set_command(char *cmdline) {
    char *s = cmdline;

    // Past "set" and the spaces after it
    while ((*s != EOS) && (*s != ' ')) {
        s++;
    }
    while (*s == ' ') {
        s++;
    }

    if (*s == EOS) {
        list_vars();
        return;
    }

    assign(s, "set");
}

void handle_unset_command(int argc, char *argv[]) {
    if (argc < 2) {
        command_failed();
        printk("usage: unset <name> ...\n");
        return;
    }

    for (int i=1; i<argc; i++) {
        if (env_valid_name(argv[i], strlen(argv[i])) == NO) {
            command_failed();
            printk("unset: '%s' isn't a variable's name\n", argv[i]);
            continue;
        }
        env_unset(argv[i]);
    }
}
