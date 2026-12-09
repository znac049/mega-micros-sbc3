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
 * source (or .): run a script, a file of monitor commands, one per line.
 *
 *   source [-e] [-x] <file> [<arg> ...]
 *
 *   -e  stop at the first command that fails
 *   -x  show each command, after substitution, before running it
 *
 * Blank lines, and lines whose first non-blank character is '#', are
 * skipped. In each line, before it runs:
 *
 *   ${0}       the script's name
 *   ${1} ...   its arguments (empty if there aren't that many)
 *   ${#}       how many arguments there are
 *   ${*}       all of them, separated by spaces
 *   ${?}       the status of the last command: 0 if it worked
 *
 * Only ${...} is replaced: a plain '$' is left alone, as the monitor uses
 * it for hex numbers ($40000).
 *
 * Scripts can run scripts, up to MAX_SCRIPT_DEPTH deep. A script's status
 * is that of its last command, or a failure if -e stopped it.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#include "micromon.h"
#include "env.h"

#define MAX_SCRIPT_DEPTH    8

static int script_depth;

/*
 * Expand the ${...}s in line into out, which has room for MAX_LINE
 * characters. Returns OK, or NOT_OK (with a message) if one is bad or the
 * result is too long.
 */
static int substitute(const char *line, char *out, int argc, char *argv[], int last_status,
                      const char *script, int line_num) {
    size_t n = 0;
    char num[12];

    for (const char *p = line; *p != EOS; p++) {
        const char *value = NULL;
        char *end;

        if ((p[0] != '$') || (p[1] != '{')) {
            if (n + 1 >= MAX_LINE) {
                goto too_long;
            }

            out[n++] = *p;
            continue;
        }

        end = strchr(p + 2, '}');
        if (end == NULL) {
            printk("%s:%d: no '}' after '${'\n", script, line_num);
            return NOT_OK;
        }

        if ((end == p + 3) && (p[2] == '#')) {
            snprintf(num, sizeof(num), "%d", argc - 1);
            value = num;
        }
        else if ((end == p + 3) && (p[2] == '?')) {
            snprintf(num, sizeof(num), "%d", last_status);
            value = num;
        }
        else if ((end == p + 3) && (p[2] == '*')) {
            // All the arguments, with a space between each
            for (int i=1; i<argc; i++) {
                int len;

                if (i > 1) {
                    if (n + 2 >= MAX_LINE) {
                        goto too_long;
                    }
                    out[n++] = ' ';
                }

                len = escape_quotes(argv[i], &out[n], MAX_LINE - n);
                if (len < 0) {
                    goto too_long;
                }
                n += len;
            }

            p = end;
            continue;
        }
        else if (env_valid_name(p + 2, (size_t)(end - p - 2)) == YES) {
            // An environment variable: left for handle_command() to replace
            size_t len = (size_t)(end - p + 1);

            if (n + len >= MAX_LINE) {
                goto too_long;
            }

            memcpy(&out[n], p, len);
            n += len;
            p = end;
            continue;
        }
        else {
            int i = 0;
            const char *d;

            for (d = p + 2; (d < end) && isdigit((unsigned char)*d); d++) {
                i = (i * 10) + (*d - '0');

                if (i > MAX_ARGS) {
                    break;
                }
            }

            if ((d != end) || (d == p + 2)) {
                printk("%s:%d: unknown parameter '%.*s'\n", script, line_num, (int)(end - p + 1), p);
                return NOT_OK;
            }

            value = (i < argc)?argv[i]:"";
        }

        {
            // Quotes in an argument are kept as characters
            int len = escape_quotes(value, &out[n], MAX_LINE - n);

            if (len < 0) {
                goto too_long;
            }
            n += len;
        }
        p = end;
    }

    out[n] = EOS;
    return OK;

too_long:
    printk("%s:%d: line too long\n", script, line_num);
    return NOT_OK;
}

void handle_source_command(int argc, char *argv[]) {
    bool_t stop_on_error = NO;
    bool_t trace = NO;
    int first = 1;
    int status = OK;
    int line_num = 0;
    char *line;
    char *expanded;
    FILE *fp;

    // Options first
    while ((first < argc) && (argv[first][0] == '-') && (argv[first][1] != EOS)) {
        for (const char *o = &argv[first][1]; *o != EOS; o++) {
            if (*o == 'e') {
                stop_on_error = YES;
            }
            else if (*o == 'x') {
                trace = YES;
            }
            else {
                command_failed();
                printk("source: unknown option '-%c'\n", *o);
                return;
            }
        }

        first++;
    }

    if (first >= argc) {
        command_failed();
        printk("usage: source [-e] [-x] <file> [<arg> ...]\n");
        return;
    }

    if (script_depth >= MAX_SCRIPT_DEPTH) {
        command_failed();
        printk("%s: scripts nested more than %d deep\n", argv[first], MAX_SCRIPT_DEPTH);
        return;
    }

    fp = fopen(argv[first], "r");
    if (fp == NULL) {
        command_failed();
        printk("%s: %s\n", argv[first], strerror(errno));
        return;
    }

    /*
     * The line buffers come from the heap, as the monitor's stack is small
     * and a script can run a script. The script's own argv (from the
     * command line that ran it) stays valid while it runs: handle_command()
     * gets a copy of each line to work on.
     */
    line = malloc(MAX_LINE);
    expanded = malloc(MAX_LINE);
    if ((line == NULL) || (expanded == NULL)) {
        free(line);
        free(expanded);
        fclose(fp);
        command_failed();
        printk("source: out of memory\n");
        return;
    }

    script_depth++;

    while (fgets(line, MAX_LINE, fp) != NULL) {
        size_t len = strlen(line);
        char *s = line;

        line_num++;

        // A break stops every script (the prompt forgets it)
        if (break_requested == YES) {
            printk("%s:%d: stopped: break\n", argv[first], line_num);
            status = NOT_OK;
            break;
        }

        // A line that didn't fit
        if ((len == MAX_LINE - 1) && (line[len - 1] != '\n')) {
            printk("%s:%d: line too long\n", argv[first], line_num);
            status = NOT_OK;
            break;
        }

        while ((len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r'))) {
            line[--len] = EOS;
        }

        while (isspace((unsigned char)*s)) {
            s++;
        }

        if ((*s == EOS) || (*s == '#')) {
            continue;
        }

        // ${1} is the first argument after the script's name
        if (substitute(s, expanded, argc - first, &argv[first], status, argv[first], line_num) != OK) {
            status = NOT_OK;
        }
        else {
            if (trace == YES) {
                printk("+ %s\n", expanded);
            }

            handle_command(expanded);
            status = command_status;
        }

        if ((status != OK) && (stop_on_error == YES)) {
            printk("%s:%d: stopped: the command failed\n", argv[first], line_num);
            break;
        }
    }

    script_depth--;

    free(line);
    free(expanded);
    fclose(fp);

    // The script's status is its last command's (or the failure that stopped it)
    command_status = status;
}
