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


#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <extras.h>
#include <machine.h>

#include "micromon.h"
#include "env.h"
#include "expr.h"
#include "pit.h"

/*
 * Commands for scripts: test, let, true, false and sleep (not is in main.c,
 * as it runs a command).
 */

// A number, as eval takes it (so ${N}+1 is fine). NO, having said so, if it isn't one.
static bool_t number(const char *cmd, const char *s, long *n) {
    int pos;

    if (expr_evaluate(s, n, &pos) != EXPR_OK) {
        printk("%s: '%s' isn't a number\n", cmd, s);
        return NO;
    }
    return YES;
}

/*
 * test <expression>: works (status 0) if it's true, fails if it isn't.
 *
 *   test <string>              it isn't empty
 *   test -z <string>           it's empty; -n: it isn't
 *   test -e <path>             it's there; -f: a file; -d: a directory
 *   test <a> = <b>             the same string; != not
 *   test <a> -eq <b>           numbers (as eval takes them, so ${N}+1 is
 *                              fine): -eq -ne -lt -le -gt -ge, or == < <= > >=
 *                              (which need quotes, or they're redirection)
 */
void handle_test_command(int argc, char *argv[]) {
    bool_t result = NO;

    if (argc == 1) {
        result = NO;
    }
    else if (argc == 2) {
        result = (argv[1][0] != EOS) ? YES : NO;
    }
    else if (argc == 3) {
        const char *op = argv[1];
        struct stat st;

        if (strcmp(op, "-z") == 0) {
            result = (argv[2][0] == EOS) ? YES : NO;
        }
        else if (strcmp(op, "-n") == 0) {
            result = (argv[2][0] != EOS) ? YES : NO;
        }
        else if ((strcmp(op, "-e") == 0) || (strcmp(op, "-f") == 0) || (strcmp(op, "-d") == 0)) {
            if (stat(argv[2], &st) == 0) {
                result = (op[1] == 'e') ? YES :
                         (op[1] == 'f') ? (S_ISREG(st.st_mode) ? YES : NO) :
                                          (S_ISDIR(st.st_mode) ? YES : NO);
            }
        }
        else {
            goto usage;
        }
    }
    else if (argc == 4) {
        const char *op = argv[2];
        long a, b;

        if (strcmp(op, "=") == 0) {
            result = (strcmp(argv[1], argv[3]) == 0) ? YES : NO;
        }
        else if (strcmp(op, "!=") == 0) {
            result = (strcmp(argv[1], argv[3]) != 0) ? YES : NO;
        }
        else {
            static const struct { const char *op, *alt; int kind; } ops[] = {
                {"-eq", "==", 0}, {"-ne", NULL, 1}, {"-lt", "<", 2},
                {"-le", "<=", 3}, {"-gt", ">", 4}, {"-ge", ">=", 5},
            };
            int kind = -1;

            for (unsigned int i=0; i<(sizeof(ops) / sizeof(ops[0])); i++) {
                if ((strcmp(op, ops[i].op) == 0) || ((ops[i].alt != NULL) && (strcmp(op, ops[i].alt) == 0))) {
                    kind = ops[i].kind;
                }
            }
            if (kind < 0) {
                goto usage;
            }
            if (!number("test", argv[1], &a) || !number("test", argv[3], &b)) {
                command_failed();
                return;
            }
            switch (kind) {
                case 0: result = (a == b) ? YES : NO; break;
                case 1: result = (a != b) ? YES : NO; break;
                case 2: result = (a < b) ? YES : NO; break;
                case 3: result = (a <= b) ? YES : NO; break;
                case 4: result = (a > b) ? YES : NO; break;
                default: result = (a >= b) ? YES : NO; break;
            }
        }
    }
    else {
        goto usage;
    }

    if (result == NO) {
        command_failed();
    }
    return;

usage:
    command_failed();
    printk("usage: test <string> | -z|-n <string> | -e|-f|-d <path>\n");
    printk("       | <a> =|!= <b> (strings) | <a> -eq|-ne|-lt|-le|-gt|-ge|==|<|<=|>|>= <b> (numbers)\n");
}

/*
 * let <name> <expression>, or let <name>=<expression>: the variable set to
 * the expression's value (as eval works it out), in decimal
 */
void handle_let_command(int argc, char *argv[]) {
    char name[MAX_LINE];
    char expr[MAX_LINE];
    char value[16];
    const char *eq;
    size_t n = 0;
    long result;
    int pos;

    if (argc < 2) {
        goto usage;
    }

    eq = strchr(argv[1], '=');
    if (eq != NULL) {
        snprintf(name, sizeof(name), "%.*s", (int)(eq - argv[1]), argv[1]);
        n = strlen(eq + 1);
        memcpy(expr, eq + 1, n + 1);
    }
    else {
        snprintf(name, sizeof(name), "%s", argv[1]);
        expr[0] = EOS;
    }

    // The rest of the arguments are the expression (it can have spaces in it)
    for (int i=2; i<argc; i++) {
        const size_t len = strlen(argv[i]);

        if (n + len + 2 > sizeof(expr)) {
            command_failed();
            printk("let: the expression is too long\n");
            return;
        }
        if (n > 0) {
            expr[n++] = ' ';
        }
        memcpy(&expr[n], argv[i], len + 1);
        n += len;
    }

    if ((name[0] == EOS) || (env_valid_name(name, strlen(name)) != YES) || (n == 0)) {
        goto usage;
    }

    if (expr_evaluate(expr, &result, &pos) != EXPR_OK) {
        command_failed();
        printk("let: can't work out '%s'\n", expr);
        return;
    }

    snprintf(value, sizeof(value), "%ld", result);
    if (env_set(name, value) != OK) {
        command_failed();
        printk("let: can't set %s\n", name);
    }
    return;

usage:
    command_failed();
    printk("usage: let <name> <expression>\n");
}

void handle_true_command(int argc, char *argv[]) {
    (void)argc;
    (void)argv;
}

void handle_false_command(int argc, char *argv[]) {
    (void)argc;
    (void)argv;
    command_failed();
}

/*
 * sleep <time>: wait. The time is in milliseconds, or seconds with an s
 * after it (sleep 250, sleep 250ms, sleep 2s). A break on the console ends
 * it early, and it fails then, so the script it's in stops too.
 */
#define SLEEP_MAX_MS    (24UL * 60 * 60 * 1000)     // a day

void handle_sleep_command(int argc, char *argv[]) {
    unsigned long ms;
    uint32_t start;
    char *end;

    if (argc != 2) {
        goto usage;
    }

    ms = strtoul(argv[1], &end, 10);
    if ((end == argv[1]) || (argv[1][0] == '-')) {
        goto usage;
    }
    if (strcmp(end, "s") == 0) {
        if (ms > SLEEP_MAX_MS / 1000) {
            goto too_long;
        }
        ms *= 1000;
    }
    else if ((*end != EOS) && (strcmp(end, "ms") != 0)) {
        goto usage;
    }
    if (ms > SLEEP_MAX_MS) {
        goto too_long;
    }

    start = bios_ticks();
    while ((bios_ticks() - start) < ms) {
        if (break_requested == YES) {
            command_failed();
            return;
        }
    }
    return;

too_long:
    command_failed();
    printk("sleep: at most a day (%lu s)\n", SLEEP_MAX_MS / 1000);
    return;

usage:
    command_failed();
    printk("usage: sleep <milliseconds> | <seconds>s\n");
}
