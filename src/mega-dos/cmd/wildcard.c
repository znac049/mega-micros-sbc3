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
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <dirent.h>
#include <fnmatch.h>

#include "micromon.h"

/*
 * Helpers for commands that take file names: escapes, and wildcards in
 * the last part of a name.
 */

/*
 * Turn \xNN into the character it stands for, as dir shows characters
 * that don't print, so a name with them in can be typed. With
 * keep_escapes, other backslashes are left for fnmatch(); otherwise \\
 * is a backslash.
 */
void cmd_unescape(const char *in, char *out, size_t size, bool_t keep_escapes) {
    size_t n = 0;

    while ((*in != EOS) && (n + 1 < size)) {
        if ((in[0] == '\\') && (in[1] == 'x') && isxdigit((unsigned char)in[2]) && isxdigit((unsigned char)in[3])) {
            char hex[3] = { in[2], in[3], EOS };
            char ch = (char)strtol(hex, NULL, 16);

            // A wildcard character given this way means itself
            if ((keep_escapes == YES) && (strchr("*?[]\\", ch) != NULL) && (n + 2 < size)) {
                out[n++] = '\\';
            }

            out[n++] = ch;
            in += 4;
        }
        else if ((in[0] == '\\') && (in[1] != EOS) && (keep_escapes == NO)) {
            out[n++] = in[1];
            in += 2;
        }
        else {
            out[n++] = *in++;
        }
    }

    out[n] = EOS;
}

// Has the name got *, ? or [ in it, not after a backslash?
bool_t cmd_has_wildcards(const char *s) {
    for (; *s != EOS; s++) {
        if ((*s == '\\') && (s[1] != EOS)) {
            s++;
        }
        else if ((*s == '*') || (*s == '?') || (*s == '[')) {
            return YES;
        }
    }

    return NO;
}

// A name as dir would show it: characters that don't print as \xNN
void cmd_shown(const char *name, char *out, size_t size) {
    size_t n = 0;

    for (const unsigned char *p = (const unsigned char *)name; (*p != EOS) && (n + 5 < size); p++) {
        if ((*p < ' ') || (*p >= 0x7f)) {
            n += snprintf(&out[n], size - n, "\\x%02x", *p);
        }
        else {
            out[n++] = *p;
        }
    }

    out[n] = EOS;
}

void cmd_free_names(char **names, int count) {
    for (int i=0; i<count; i++) {
        free(names[i]);
    }

    free(names);
}

static int add_name(char ***names, int *count, int *room, char *name) {
    if (name == NULL) {
        errno = ENOMEM;
        return NOT_OK;
    }

    if (*count == *room) {
        int new_room = (*room == 0)?16:(*room * 2);
        char **bigger = realloc(*names, new_room * sizeof(char *));

        if (bigger == NULL) {
            free(name);
            errno = ENOMEM;
            return NOT_OK;
        }

        *names = bigger;
        *room = new_room;
    }

    (*names)[(*count)++] = name;
    return OK;
}

/*
 * The files an argument names: just itself (with any \xNN escapes
 * turned into characters), or every match if its last part has wildcards
 * in it (*, ? and [...], as in a Unix shell). A name starting with '.'
 * only matches a pattern that starts with one. *names is a list to free
 * with cmd_free_names(). Returns how many there are, or NOT_OK (having
 * said why, starting with cmd).
 */
int cmd_expand(const char *cmd, const char *arg, char ***names) {
    return cmd_expand_quiet(cmd, arg, names, NO);
}

/* The same, but with quiet = YES, nothing is said when nothing matches */
int cmd_expand_quiet(const char *cmd, const char *arg, char ***names, bool_t quiet) {
    char pattern[PATH_MAX];
    char dir[PATH_MAX];
    const char *leaf;
    struct dirent *ent;
    int count = 0, room = 0;
    DIR *d;

    *names = NULL;

    if (cmd_has_wildcards(arg) == NO) {
        cmd_unescape(arg, pattern, sizeof(pattern), NO);

        if (add_name(names, &count, &room, strdup(pattern)) != OK) {
            printk("%s: %s\n", cmd, strerror(errno));
            return NOT_OK;
        }

        return count;
    }

    cmd_unescape(arg, pattern, sizeof(pattern), YES);

    leaf = strrchr(pattern, '/');
    if (leaf == NULL) {
        strcpy(dir, ".");
        leaf = pattern;
    }
    else {
        size_t len = leaf - pattern;

        memcpy(dir, pattern, len);
        dir[len] = EOS;
        if (len == 0) {
            strcpy(dir, "/");
        }
        leaf++;
    }

    d = opendir(dir);
    if (d == NULL) {
        printk("%s: %s: %s\n", cmd, dir, strerror(errno));
        return NOT_OK;
    }

    while ((ent = readdir(d)) != NULL) {
        char full[PATH_MAX];

        if ((strcmp(ent->d_name, ".") == 0) || (strcmp(ent->d_name, "..") == 0) ||
            (fnmatch(leaf, ent->d_name, FNM_PERIOD) != 0)) {
            continue;
        }

        if (strcmp(dir, ".") == 0) {
            snprintf(full, sizeof(full), "%s", ent->d_name);
        }
        else {
            snprintf(full, sizeof(full), (strcmp(dir, "/") == 0)?"/%s":"%s/%s",
                     (strcmp(dir, "/") == 0)?ent->d_name:dir, ent->d_name);
        }

        if (add_name(names, &count, &room, strdup(full)) != OK) {
            closedir(d);
            cmd_free_names(*names, count);
            printk("%s: %s\n", cmd, strerror(errno));
            return NOT_OK;
        }
    }

    closedir(d);

    if (count == 0) {
        free(*names);
        *names = NULL;
        if (!quiet) {
            printk("%s: %s: no match\n", cmd, arg);
        }
        errno = ENOENT;
        return NOT_OK;
    }

    return count;
}
