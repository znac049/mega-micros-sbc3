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
 * Redirection: a command's standard input, output and errors to and from
 * files (or devices), as in a Unix shell.
 *
 *   < file         standard input (fd 0) from file
 *   > file         standard output (fd 1) to file, emptying it first
 *   >> file        ... adding to the end of it
 *   2> file        errors (fd 2) to file; 2>> adds to it
 *   2>&1           errors to wherever standard output goes now; >&2 or
 *                  1>&2 the other way round
 *   n< n> n>>      the same for fd n (0, 1 or 2)
 *
 * They can go anywhere in the line, and are done in the order written, so
 * "> log 2>&1" puts both in log. Quotes or a backslash make < and > just
 * characters again: test ${a} "<" ${b}, eval "1<<4", echo a\>b.
 *
 * Programs get the files as their fds. The monitor's own commands print
 * through the console (printk, BIOS port 0), so while standard output is
 * redirected, what they print goes to fd 1 instead (without the '\r's the
 * console needs), and they read from fd 0 if standard input is. The
 * monitor doesn't tell its messages from its errors: they all go with
 * standard output.
 */

#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <extras.h>

#include "micromon.h"
#include "filesystems.h"
#include "redirect.h"

#define CREATE_MODE     0644

// What's redirected now (nested commands, as in scripts, save and restore it)
static bool_t out_redirected = NO;
static bool_t in_redirected = NO;

bool_t redirect_stdout(void) {
    return out_redirected;
}

bool_t redirect_stdin(void) {
    return in_redirected;
}

static bool_t is_space(char c) {
    return ((c == ' ') || (c == '\t')) ? YES : NO;
}

/*
 * The file name after an operator: from *rp, up to a space that isn't
 * quoted, without its quotes, into name (room bytes). OK, or NOT_OK having
 * said what's wrong.
 */
static int take_name(char **rp, char *name, size_t room, const char *op) {
    char *r = *rp;
    char quote = EOS;
    size_t n = 0;

    while (is_space(*r) == YES) {
        r++;
    }

    while (*r != EOS) {
        char c = *r;

        if (quote != EOS) {
            if (c == quote) {
                quote = EOS;
                r++;
                continue;
            }
            if ((quote == '"') && (c == '\\') && ((r[1] == '"') || (r[1] == '\\'))) {
                c = *++r;
            }
        }
        else if ((c == '"') || (c == '\'')) {
            quote = c;
            r++;
            continue;
        }
        else if ((c == '\\') && (r[1] != EOS)) {
            c = *++r;
        }
        else if ((is_space(c) == YES) || (c == '<') || (c == '>')) {
            break;
        }

        if (n + 1 >= room) {
            printk("%s: the file name is too long\n", op);
            return NOT_OK;
        }
        name[n++] = c;
        r++;
    }
    name[n] = EOS;

    if (quote != EOS) {
        printk("no closing %c\n", quote);
        return NOT_OK;
    }
    if (n == 0) {
        printk("%s: no file name after it\n", op);
        return NOT_OK;
    }

    *rp = r;
    return OK;
}

/*
 * Take the redirections out of line (changing it), into r. OK, or NOT_OK
 * having said what's wrong.
 */
int redirect_parse(char *line, redirections_t *r) {
    char *rd = line;
    char *wr = line;
    char quote = EOS;

    r->count = 0;

    while (*rd != EOS) {
        char c = *rd;
        int fd = -1;
        char *op = rd;
        redirection_t *x;

        // Quoted or escaped: just characters
        if (quote != EOS) {
            if (c == quote) {
                quote = EOS;
            }
            else if ((quote == '"') && (c == '\\') && (rd[1] != EOS)) {
                *wr++ = *rd++;
            }
            *wr++ = *rd++;
            continue;
        }
        if ((c == '"') || (c == '\'')) {
            quote = c;
            *wr++ = *rd++;
            continue;
        }
        if (c == '\\') {
            if ((rd[1] == '<') || (rd[1] == '>')) {
                rd++;               // \< and \> are the characters
                *wr++ = *rd++;
            }
            else {
                *wr++ = *rd++;
                if (*rd != EOS) {
                    *wr++ = *rd++;
                }
            }
            continue;
        }

        // A digit is an fd only straight before < or >, at the start of a word
        if ((c >= '0') && (c <= '9') && ((rd[1] == '<') || (rd[1] == '>')) &&
            ((rd == line) || (is_space(rd[-1]) == YES))) {
            fd = c - '0';
            rd++;
            c = *rd;
        }
        else if ((c != '<') && (c != '>')) {
            *wr++ = *rd++;
            continue;
        }

        if (r->count == MAX_REDIRECTIONS) {
            printk("too many redirections\n");
            return NOT_OK;
        }
        x = &r->list[r->count];

        if (c == '<') {
            x->fd = (fd < 0) ? 0 : fd;
            x->kind = REDIR_READ;
            rd++;
        }
        else if (rd[1] == '>') {
            x->fd = (fd < 0) ? 1 : fd;
            x->kind = REDIR_APPEND;
            rd += 2;
        }
        else {
            x->fd = (fd < 0) ? 1 : fd;
            x->kind = REDIR_WRITE;
            rd++;
        }

        if (x->fd > 2) {
            printk("%.*s: only 0, 1 and 2 can be redirected\n", (int)(rd - op), op);
            return NOT_OK;
        }

        // >&n: the same as fd n
        if ((x->kind == REDIR_WRITE) && (*rd == '&')) {
            if ((rd[1] < '0') || (rd[1] > '2') || ((rd[2] != EOS) && (is_space(rd[2]) == NO))) {
                printk("%.*s: >& needs 0, 1 or 2 after it\n", (int)(rd + 2 - op), op);
                return NOT_OK;
            }
            x->kind = REDIR_DUP;
            x->from = rd[1] - '0';
            rd += 2;
        }
        else {
            char opname[4];

            snprintf(opname, sizeof(opname), "%.*s", (int)(rd - op), op);
            if (take_name(&rd, x->path, sizeof(x->path), opname) != OK) {
                return NOT_OK;
            }
        }

        r->count++;
        *wr++ = ' ';                // where it was: still a gap between words
    }
    *wr = EOS;

    // (An unclosed quote: split_args() will say so)
    return OK;
}

/*
 * Do r's redirections, saving what fds 0-2 were in saved. OK, or NOT_OK
 * having said what's wrong (and put everything back).
 */
int redirect_apply(const redirections_t *r, redirect_saved_t *saved) {
    for (int i=0; i<3; i++) {
        saved->file[i] = NULL;
        saved->taken[i] = NO;
    }
    saved->out_redirected = out_redirected;
    saved->in_redirected = in_redirected;

    for (int i=0; i<r->count; i++) {
        const redirection_t *x = &r->list[i];
        int fd;

        // Set aside what was there (the first time this fd is redirected)
        if (saved->taken[x->fd] == NO) {
            saved->file[x->fd] = vfs_take_fd(x->fd);
            saved->taken[x->fd] = YES;
        }
        else {
            vfs_put_fd(x->fd, NULL);        // an earlier redirection of it
        }

        if (x->kind == REDIR_DUP) {
            if (vfs_dup(x->from, x->fd) != OK) {
                printk("%d>&%d: %d isn't open\n", x->fd, x->from, x->from);
                redirect_restore(saved);
                return NOT_OK;
            }
            continue;
        }

        fd = bios_open(x->path,
                       (x->kind == REDIR_READ) ? O_RDONLY :
                       (x->kind == REDIR_APPEND) ? (O_WRONLY | O_CREAT | O_APPEND) :
                                                   (O_WRONLY | O_CREAT | O_TRUNC),
                       CREATE_MODE);
        if (fd < 0) {
            printk("%s: %s\n", x->path, strerror(errno));
            redirect_restore(saved);
            return NOT_OK;
        }

        // It gets the lowest free fd, which should be this one
        if (fd != x->fd) {
            vfile_t *file = vfs_take_fd(fd);

            vfs_put_fd(x->fd, file);
        }
    }

    // The monitor's own output and input follow fds 1 and 0 now
    if (saved->taken[1] == YES) {
        out_redirected = YES;
    }
    if (saved->taken[0] == YES) {
        in_redirected = YES;
    }

    return OK;
}

// Put fds 0-2 back as they were before redirect_apply()
void redirect_restore(redirect_saved_t *saved) {
    for (int i=0; i<3; i++) {
        if (saved->taken[i] == YES) {
            vfs_put_fd(i, saved->file[i]);      // closing the redirection's file
            saved->taken[i] = NO;
        }
    }
    out_redirected = saved->out_redirected;
    in_redirected = saved->in_redirected;
}
