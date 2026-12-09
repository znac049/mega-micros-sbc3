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
 * Splitting a command line into its arguments, with quotes:
 *
 *   'text'      exactly as it is: spaces, $ and \ included
 *   "text"      spaces kept ($NAME has already been replaced)
 *   \" \' \     a quote or a space that's just a character
 *
 * Other backslashes are left as they are, for the wildcard code's \x41
 * and \\. Variables are replaced before the line is split (env_expand()),
 * so "$X" stays one argument and $X, with spaces in its value, doesn't.
 */

#include <stddef.h>
#include <string.h>

#include "micromon.h"

static bool_t is_space(char c) {
    return ((c == ' ') || (c == '\t')) ? YES : NO;
}

/*
 * Copy one word from *rp to *wp (which never gets ahead of it), taking out
 * its quotes. With keep_spaces, spaces outside quotes don't end it. Returns
 * OK, or NOT_OK for a quote that isn't closed.
 */
static int take_word(char **rp, char **wp, bool_t keep_spaces) {
    char *r = *rp;
    char *w = *wp;
    char quote = EOS;

    while (*r != EOS) {
        char c = *r;

        if (quote == '\'') {
            if (c == '\'') {
                quote = EOS;
            }
            else {
                *w++ = c;
            }
            r++;
            continue;
        }

        if ((c == '\\') && (r[1] != EOS)) {
            char n = r[1];

            if ((n == '"') || (n == '\'') || ((quote == EOS) && is_space(n))) {
                *w++ = n;
            }
            else {
                *w++ = c;
                *w++ = n;
            }
            r += 2;
            continue;
        }

        if (quote == '"') {
            if (c == '"') {
                quote = EOS;
            }
            else {
                *w++ = c;
            }
            r++;
            continue;
        }

        if ((c == '"') || (c == '\'')) {
            quote = c;
            r++;
            continue;
        }

        if ((is_space(c) == YES) && (keep_spaces == NO)) {
            break;
        }

        *w++ = c;
        r++;
    }

    *rp = r;
    *wp = w;

    if (quote != EOS) {
        printk("no closing %c\n", quote);
        return NOT_OK;
    }

    return OK;
}

/*
 * Split line (changing it) into at most max arguments, in argv. Returns
 * how many, or NOT_OK, with a message, for an unclosed quote or (unless
 * first_only, which wants just the first) too many arguments.
 */
int split_args(char *line, char *argv[], int max, bool_t first_only) {
    char *r = line;
    int argc = 0;

    for (;;) {
        char *w;

        while (is_space(*r) == YES) {
            r++;
        }
        if (*r == EOS) {
            break;
        }

        if (argc == max) {
            if (first_only == YES) {
                break;
            }
            printk("too many arguments (at most %d)\n", max - 1);
            return NOT_OK;
        }

        w = r;
        argv[argc++] = w;
        if (take_word(&r, &w, NO) != OK) {
            return NOT_OK;
        }

        if (*r != EOS) {
            r++;                        // the space after it
        }
        *w = EOS;                       // never past r - 1, or at its EOS

        if ((first_only == YES) && (argc == max)) {
            break;
        }
    }

    return argc;
}

/*
 * Take the quotes out of s, keeping its spaces: for a value that's the
 * rest of a line (set NAME "a b"). OK, or NOT_OK for an unclosed quote.
 */
int unquote(char *s) {
    char *r = s;
    char *w = s;
    int res = take_word(&r, &w, YES);

    *w = EOS;
    return res;
}

/*
 * Copy value to out (room bytes) with \ before each quote, so a variable's
 * value is just characters, not quotes, once it's in a command line.
 * Returns how many characters went in, or NOT_OK if it didn't fit.
 */
int escape_quotes(const char *value, char *out, size_t room) {
    size_t n = 0;

    for (const char *v = value; *v != EOS; v++) {
        if ((*v == '"') || (*v == '\'')) {
            if (n + 1 >= room) {
                return NOT_OK;
            }
            out[n++] = '\\';
        }
        if (n + 1 >= room) {
            return NOT_OK;
        }
        out[n++] = *v;
    }

    return (int)n;
}
