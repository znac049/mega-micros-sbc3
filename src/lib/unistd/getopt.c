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
 * int getopt(int argc, char *const argv[], const char *optstring);
 * extern char *optarg; extern int optind, opterr, optopt;
 *
 * POSIX getopt(): the options in argv, one at a time. optstring lists the
 * option letters; one followed by ':' takes an argument (the rest of the
 * word, or the next word), left in optarg. Returns the letter, '?' for an
 * unknown one or a missing argument (':' instead, for a missing argument,
 * if optstring starts with ':'), or -1 at the first word that isn't an
 * option, or after "--". optind is the index of the next word to look at.
 *
 * Messages for errors go to stderr unless opterr is 0 or optstring starts
 * with ':'. A leading '+' in optstring (GNU's "stop at the first
 * non-option") is allowed and ignored: that's what this does anyway.
 * Setting optind to 0 (as GNU's does) or 1 starts again from the start.
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>

char *optarg = NULL;
int optind = 1;
int opterr = 1;
int optopt = 0;

static int next_char = 0;           // where we are in argv[optind], 0: start of a word

int getopt(int argc, char *const argv[], const char *optstring) {
    const char *spec;
    const char *word;
    int quiet;
    int c;

    if (optind == 0) {
        optind = 1;
        next_char = 0;
    }

    if (*optstring == '+') {
        optstring++;
    }
    quiet = (*optstring == ':');
    if (quiet) {
        optstring++;
    }

    optarg = NULL;

    if (next_char == 0) {
        if ((optind >= argc) || (argv[optind] == NULL) ||
            (argv[optind][0] != '-') || (argv[optind][1] == '\0')) {
            return -1;
        }
        if (strcmp(argv[optind], "--") == 0) {
            optind++;
            return -1;
        }
        next_char = 1;
    }

    word = argv[optind];
    c = (unsigned char)word[next_char++];
    spec = (c == ':') ? NULL : strchr(optstring, c);

    if (spec == NULL) {
        optopt = c;
        if (opterr && !quiet) {
            fprintf(stderr, "%s: unknown option '-%c'\n", argv[0], c);
        }
        if (word[next_char] == '\0') {
            optind++;
            next_char = 0;
        }
        return '?';
    }

    if (spec[1] == ':') {
        if (word[next_char] != '\0') {
            optarg = (char *)&word[next_char];     // -fvalue
            optind++;
        }
        else if (optind + 1 < argc) {
            optarg = argv[optind + 1];              // -f value
            optind += 2;
        }
        else {
            optopt = c;
            optind++;
            next_char = 0;
            if (quiet) {
                return ':';
            }
            if (opterr) {
                fprintf(stderr, "%s: option '-%c' needs an argument\n", argv[0], c);
            }
            return '?';
        }
        next_char = 0;
        return c;
    }

    if (word[next_char] == '\0') {
        optind++;
        next_char = 0;
    }
    return c;
}
