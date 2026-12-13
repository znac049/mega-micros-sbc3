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
 * Lines can also control what runs (each keyword starts its own line):
 *
 *   if <command>           the lines up to the next elif, else or endif run
 *   elif <command>         if the command worked (its status is 0); test,
 *   else                   not, true and false are for this
 *   endif (or fi)
 *
 *   while <command>        the lines up to endwhile run, again and again,
 *   endwhile (or done)     while the command works
 *
 *   for <name> in <word> ...   the lines up to endfor run once for each
 *   endfor (or done)           word, with the variable <name> set to it;
 *                              a word with wildcards is the files that match
 *
 *   break, continue        leave the loop, or go round again
 *   exit [<status>]        stop the script: its status is <status> (0: it
 *                          worked), or the last command's
 *
 * The whole script is read, and its ifs and loops checked, before any of
 * it runs, so a missing endif is found before it matters. A break (on the
 * console) stops every script, loops included.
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
#define MAX_NESTING         32      // ifs and loops inside each other

typedef enum {
    K_NONE,                 // a command (or nothing: blank, or a comment)
    K_IF, K_ELIF, K_ELSE, K_ENDIF,
    K_WHILE, K_FOR, K_END_LOOP,
    K_BREAK, K_CONTINUE, K_EXIT
} keyword_t;

static const struct {
    const char *word;
    keyword_t keyword;
} keywords[] = {
    {"if", K_IF}, {"elif", K_ELIF}, {"else", K_ELSE}, {"endif", K_ENDIF}, {"fi", K_ENDIF},
    {"while", K_WHILE}, {"for", K_FOR},
    {"endwhile", K_END_LOOP}, {"endfor", K_END_LOOP}, {"done", K_END_LOOP},
    {"break", K_BREAK}, {"continue", K_CONTINUE}, {"exit", K_EXIT},
};

typedef struct {
    char *text;             // the line, without leading blanks; NULL if there's nothing to run
    keyword_t keyword;
    const char *word;       // the keyword as written (for messages)
    const char *rest;       // after the keyword: the condition, the for's list, ...
    int next;               // if, elif: the elif, else or endif to go to if it's false
    int end;                // elif, else: the endif; while, for: its end; an end: its while or for;
                            // break, continue: the while or for they're in
    // A for loop, while it runs
    char **words;
    int count, index;
} script_line_t;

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

static keyword_t find_keyword(const char *text, const char **word, const char **rest) {
    const size_t len = strcspn(text, " \t");

    for (unsigned int i=0; i<(sizeof(keywords) / sizeof(keywords[0])); i++) {
        if ((strlen(keywords[i].word) == len) && (strncmp(text, keywords[i].word, len) == 0)) {
            const char *r = text + len;

            while (isspace((unsigned char)*r)) {
                r++;
            }
            *word = keywords[i].word;
            *rest = r;
            return keywords[i].keyword;
        }
    }
    *word = NULL;
    *rest = text;
    return K_NONE;
}

/*
 * A for line's "<name> in": the name (into name, which has room for
 * MAX_LINE), and where the words start. NULL if it isn't that.
 */
static const char *for_words(const char *rest, char *name) {
    const size_t len = strcspn(rest, " \t");
    const char *p = rest + len;

    if ((len == 0) || (len >= MAX_LINE) || (env_valid_name(rest, len) != YES)) {
        return NULL;
    }
    memcpy(name, rest, len);
    name[len] = EOS;

    while (isspace((unsigned char)*p)) {
        p++;
    }
    if ((strncmp(p, "in", 2) != 0) || ((p[2] != EOS) && !isspace((unsigned char)p[2]))) {
        return NULL;
    }
    p += 2;
    while (isspace((unsigned char)*p)) {
        p++;
    }
    return p;
}

static const char *end_word(const script_line_t *l) {
    return (l->keyword == K_IF) ? "endif" : (l->keyword == K_WHILE) ? "endwhile" : "endfor";
}

// An end that doesn't go with the if or loop that's open
static void unended(const script_line_t *open, int open_index, const script_line_t *l, int i, const char *script) {
    printk("%s:%d: '%s', but the '%s' at line %d needs its '%s' first\n", script, i + 1, l->word,
           open->word, open_index + 1, end_word(open));
}

/*
 * Match up the ifs and loops. OK, or NOT_OK having said what's wrong (with
 * the line it's on).
 */
static int check_structure(script_line_t *lines, int count, const char *script) {
    int stack[MAX_NESTING];         // the if, while or for each level started with
    int clause[MAX_NESTING];        // for an if: its last if, elif or else
    int depth = 0;
    char name[MAX_LINE];

    for (int i=0; i<count; i++) {
        script_line_t *l = &lines[i];
        script_line_t *top = (depth > 0) ? &lines[stack[depth - 1]] : NULL;

        switch (l->keyword) {
            case K_NONE:
                break;

            case K_IF:
            case K_WHILE:
            case K_FOR:
                if (*l->rest == EOS) {
                    printk("%s:%d: '%s' needs %s\n", script, i + 1, l->word,
                           (l->keyword == K_FOR) ? "<name> in <word> ..." : "a command");
                    return NOT_OK;
                }
                if ((l->keyword == K_FOR) && (for_words(l->rest, name) == NULL)) {
                    printk("%s:%d: 'for' needs <name> in <word> ...\n", script, i + 1);
                    return NOT_OK;
                }
                if (depth == MAX_NESTING) {
                    printk("%s:%d: ifs and loops more than %d deep\n", script, i + 1, MAX_NESTING);
                    return NOT_OK;
                }
                stack[depth] = i;
                clause[depth] = i;
                depth++;
                break;

            case K_ELIF:
            case K_ELSE:
            case K_ENDIF:
                if (top == NULL) {
                    printk("%s:%d: '%s' without an 'if'\n", script, i + 1, l->word);
                    return NOT_OK;
                }
                if (top->keyword != K_IF) {
                    unended(top, stack[depth - 1], l, i, script);
                    return NOT_OK;
                }
                if (lines[clause[depth - 1]].keyword == K_ELSE) {
                    if (l->keyword != K_ENDIF) {
                        printk("%s:%d: '%s' after the 'else' (line %d)\n", script, i + 1, l->word, clause[depth - 1] + 1);
                        return NOT_OK;
                    }
                }
                if ((l->keyword == K_ELIF) && (*l->rest == EOS)) {
                    printk("%s:%d: 'elif' needs a command\n", script, i + 1);
                    return NOT_OK;
                }
                if ((l->keyword != K_ELIF) && (*l->rest != EOS)) {
                    printk("%s:%d: nothing goes after '%s'\n", script, i + 1, l->word);
                    return NOT_OK;
                }

                lines[clause[depth - 1]].next = i;
                clause[depth - 1] = i;

                if (l->keyword == K_ENDIF) {
                    // Each elif and else jumps here when the branch before it has run
                    for (int c = lines[stack[depth - 1]].next; c != i; c = lines[c].next) {
                        lines[c].end = i;
                    }
                    depth--;
                }
                break;

            case K_END_LOOP:
                if (top == NULL) {
                    printk("%s:%d: '%s' without a '%s'\n", script, i + 1, l->word,
                           (strcmp(l->word, "endfor") == 0) ? "for" :
                           (strcmp(l->word, "endwhile") == 0) ? "while" : "while' or 'for");
                    return NOT_OK;
                }
                if ((top->keyword == K_IF) ||
                    ((strcmp(l->word, "endwhile") == 0) && (top->keyword != K_WHILE)) ||
                    ((strcmp(l->word, "endfor") == 0) && (top->keyword != K_FOR))) {
                    unended(top, stack[depth - 1], l, i, script);
                    return NOT_OK;
                }
                if (*l->rest != EOS) {
                    printk("%s:%d: nothing goes after '%s'\n", script, i + 1, l->word);
                    return NOT_OK;
                }
                top->end = i;
                l->end = stack[depth - 1];
                depth--;
                break;

            case K_BREAK:
            case K_CONTINUE:
                l->end = -1;
                for (int d = depth - 1; d >= 0; d--) {
                    if (lines[stack[d]].keyword != K_IF) {
                        l->end = stack[d];
                        break;
                    }
                }
                if (l->end < 0) {
                    printk("%s:%d: '%s' isn't in a loop\n", script, i + 1, l->word);
                    return NOT_OK;
                }
                if (*l->rest != EOS) {
                    printk("%s:%d: nothing goes after '%s'\n", script, i + 1, l->word);
                    return NOT_OK;
                }
                break;

            case K_EXIT:
                break;
        }
    }

    if (depth > 0) {
        const script_line_t *l = &lines[stack[depth - 1]];

        printk("%s:%d: '%s' without an '%s'\n", script, stack[depth - 1] + 1, l->word, end_word(l));
        return NOT_OK;
    }
    return OK;
}

static void free_words(script_line_t *l) {
    for (int i=0; i<l->count; i++) {
        free(l->words[i]);
    }
    free(l->words);
    l->words = NULL;
    l->count = l->index = 0;
}

/*
 * A for line's words, as a command's arguments would be: variables
 * replaced, split at spaces (quotes keep them together), and wildcards
 * turned into the files they match (none, if nothing does)
 */
static int make_words(script_line_t *l, const char *list, const char *script, int line_num, int last_status) {
    char *buf = malloc(MAX_LINE);
    char *argv[MAX_ARGS];
    int argc, room = 0;
    int res = NOT_OK;

    l->words = NULL;
    l->count = l->index = 0;

    if (buf == NULL) {
        printk("%s:%d: out of memory\n", script, line_num);
        return NOT_OK;
    }
    if (env_expand(list, buf, MAX_LINE, last_status) != OK) {
        goto done;
    }
    argc = split_args(buf, argv, MAX_ARGS, NO);
    if (argc == NOT_OK) {
        goto done;
    }

    for (int i=0; i<argc; i++) {
        char **names;
        int n = cmd_expand_quiet("for", argv[i], &names, YES);

        if (n == NOT_OK) {
            goto done;
        }
        for (int j=0; j<n; j++) {
            if (l->count == room) {
                char **bigger;

                room = (room == 0) ? 16 : (room * 2);
                bigger = realloc(l->words, room * sizeof(char *));
                if (bigger == NULL) {
                    cmd_free_names(names, n);
                    printk("%s:%d: out of memory\n", script, line_num);
                    goto done;
                }
                l->words = bigger;
            }
            l->words[l->count] = strdup(names[j]);
            if (l->words[l->count] == NULL) {
                cmd_free_names(names, n);
                printk("%s:%d: out of memory\n", script, line_num);
                goto done;
            }
            l->count++;
        }
        cmd_free_names(names, n);
    }
    res = OK;

done:
    free(buf);
    if (res != OK) {
        free_words(l);
    }
    return res;
}

void handle_source_command(int argc, char *argv[]) {
    bool_t stop_on_error = NO;
    bool_t trace = NO;
    bool_t jumped = NO;             // came to this line from an if, elif or loop end
    int first = 1;
    int status = OK;
    int count = 0, room = 0;
    int pc;
    char *line;
    char *expanded;
    char *name;
    script_line_t *lines = NULL;
    const char *script;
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
    script = argv[first];

    if (script_depth >= MAX_SCRIPT_DEPTH) {
        command_failed();
        printk("%s: scripts nested more than %d deep\n", script, MAX_SCRIPT_DEPTH);
        return;
    }

    fp = fopen(script, "r");
    if (fp == NULL) {
        command_failed();
        printk("%s: %s\n", script, strerror(errno));
        return;
    }

    /*
     * The buffers come from the heap, as the monitor's stack is small and a
     * script can run a script. The script's own argv (from the command line
     * that ran it) stays valid while it runs: handle_command() gets a copy
     * of each line to work on.
     */
    line = malloc(MAX_LINE);
    expanded = malloc(MAX_LINE);
    name = malloc(MAX_LINE);
    if ((line == NULL) || (expanded == NULL) || (name == NULL)) {
        status = NOT_OK;
        printk("source: out of memory\n");
        goto finish;
    }

    // The whole script, first
    while (fgets(line, MAX_LINE, fp) != NULL) {
        size_t len = strlen(line);
        script_line_t *l;
        char *s = line;

        // A line that didn't fit
        if ((len == MAX_LINE - 1) && (line[len - 1] != '\n')) {
            printk("%s:%d: line too long\n", script, count + 1);
            status = NOT_OK;
            goto finish;
        }

        while ((len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r'))) {
            line[--len] = EOS;
        }
        while ((len > 0) && isspace((unsigned char)line[len - 1])) {
            line[--len] = EOS;
        }
        while (isspace((unsigned char)*s)) {
            s++;
        }

        if (count == room) {
            script_line_t *bigger;

            room = (room == 0) ? 64 : (room * 2);
            bigger = realloc(lines, room * sizeof(script_line_t));
            if (bigger == NULL) {
                printk("source: out of memory\n");
                status = NOT_OK;
                goto finish;
            }
            lines = bigger;
        }
        l = &lines[count++];
        memset(l, 0, sizeof(*l));
        l->next = l->end = -1;

        if ((*s == EOS) || (*s == '#')) {
            continue;
        }
        l->text = strdup(s);
        if (l->text == NULL) {
            printk("source: out of memory\n");
            status = NOT_OK;
            goto finish;
        }
        l->keyword = find_keyword(l->text, &l->word, &l->rest);
    }

    if (check_structure(lines, count, script) != OK) {
        status = NOT_OK;
        goto finish;
    }

    script_depth++;

    for (pc = 0; pc < count; ) {
        script_line_t *l = &lines[pc];
        const bool_t came_by_jump = jumped;
        const int line_num = pc + 1;
        bool_t condition = NO;

        jumped = NO;

        if (l->text == NULL) {
            pc++;
            continue;
        }

        // A break stops every script (the prompt forgets it)
        if (break_requested == YES) {
            printk("%s:%d: stopped: break\n", script, line_num);
            status = NOT_OK;
            break;
        }

        // An elif or else the branch before has run into: on to the endif
        if (((l->keyword == K_ELIF) || (l->keyword == K_ELSE)) && !came_by_jump) {
            pc = l->end + 1;
            continue;
        }

        switch (l->keyword) {
            case K_NONE:
            case K_IF:
            case K_ELIF:
            case K_WHILE:
                // ${1} is the first argument after the script's name
                if (substitute(l->rest, expanded, argc - first, &argv[first], status, script, line_num) != OK) {
                    status = NOT_OK;
                    if (l->keyword != K_NONE) {
                        goto stop;          // a condition that can't be tested: don't guess
                    }
                }
                else {
                    if (trace == YES) {
                        printk("+ %s%s%s\n", (l->word != NULL) ? l->word : "", (l->word != NULL) ? " " : "", expanded);
                    }

                    handle_command(expanded);
                    status = command_status;
                    condition = (status == OK) ? YES : NO;
                }

                if (l->keyword == K_NONE) {
                    if ((status != OK) && (stop_on_error == YES)) {
                        printk("%s:%d: stopped: the command failed\n", script, line_num);
                        goto stop;
                    }
                    pc++;
                }
                else if (l->keyword == K_WHILE) {
                    if (condition) {
                        pc++;
                    }
                    else {
                        // As in a Unix shell: a loop ending isn't a failure
                        status = OK;
                        pc = l->end + 1;
                    }
                }
                else if (condition) {
                    pc++;
                }
                else {
                    pc = l->next;
                    jumped = YES;
                    if (lines[pc].keyword == K_ENDIF) {
                        status = OK;        // nor is an if with no branch run
                    }
                }
                break;

            case K_ELSE:
            case K_ENDIF:
                if (trace == YES) {
                    printk("+ %s\n", l->word);
                }
                pc++;
                break;

            case K_FOR:
                if (!came_by_jump) {
                    // Starting the loop
                    const char *list = for_words(l->rest, name);

                    if (substitute(list, expanded, argc - first, &argv[first], status, script, line_num) != OK) {
                        status = NOT_OK;
                        goto stop;
                    }
                    if (make_words(l, expanded, script, line_num, status) != OK) {
                        status = NOT_OK;
                        goto stop;
                    }
                }
                else {
                    l->index++;
                }

                if (l->index >= l->count) {
                    free_words(l);
                    pc = l->end + 1;
                    break;
                }

                for_words(l->rest, name);
                if (trace == YES) {
                    printk("+ for %s = %s\n", name, l->words[l->index]);
                }
                if (env_set(name, l->words[l->index]) != OK) {
                    printk("%s:%d: can't set %s\n", script, line_num, name);
                    status = NOT_OK;
                    goto stop;
                }
                pc++;
                break;

            case K_END_LOOP:
                // Back to the while (to test again) or the for (for the next word)
                pc = l->end;
                jumped = YES;
                break;

            case K_CONTINUE:
                if (trace == YES) {
                    printk("+ continue\n");
                }
                pc = lines[l->end].end;     // the loop's end, which goes round again
                break;

            case K_BREAK:
                if (trace == YES) {
                    printk("+ break\n");
                }
                free_words(&lines[l->end]);
                pc = lines[l->end].end + 1;
                break;

            case K_EXIT:
                if (*l->rest != EOS) {
                    char *end;
                    long n;

                    if (substitute(l->rest, expanded, argc - first, &argv[first], status, script, line_num) != OK) {
                        status = NOT_OK;
                        goto stop;
                    }
                    n = strtol(expanded, &end, 0);
                    if ((*expanded == EOS) || (*end != EOS)) {
                        printk("%s:%d: 'exit' needs a number, not '%s'\n", script, line_num, expanded);
                        status = NOT_OK;
                        goto stop;
                    }
                    status = (n == 0) ? OK : NOT_OK;
                }
                if (trace == YES) {
                    printk("+ exit\n");
                }
                goto stop;
        }
    }

stop:
    script_depth--;

finish:
    for (int i=0; i<count; i++) {
        free_words(&lines[i]);
        free(lines[i].text);
    }
    free(lines);
    free(line);
    free(expanded);
    free(name);
    fclose(fp);

    // The script's status is its last command's (or the failure that stopped it)
    command_status = status;
}
