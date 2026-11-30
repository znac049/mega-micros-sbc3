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
 * rm, rmdir, mkdir and chmod: delete files and empty directories, make
 * directories, and set permissions. rm understands wildcards.
 */

#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <dirent.h>
#include <fnmatch.h>

#include "micromon.h"

/*
 * Turn \xNN into the character it stands for, as dir shows characters
 * that don't print, so a name with them in can be typed. With
 * keep_escapes, other backslashes are left for fnmatch(); otherwise \\
 * is a backslash.
 */
static void unescape(const char *in, char *out, size_t size, bool_t keep_escapes) {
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
static bool_t has_wildcards(const char *s) {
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

/*
 * Delete the files that match a pattern. Only the last part of the path
 * can have wildcards in it: rm /cf0/src/x*.o, say. A name starting with '.'
 * only matches a pattern that starts with one. Returns the number deleted,
 * or NOT_OK.
 */
static int remove_matching(const char *arg) {
    char pattern[PATH_MAX];
    char dir[PATH_MAX];
    char full[PATH_MAX];
    const char *leaf;
    char **names = NULL;
    int count = 0;
    int room = 0;
    int removed = 0;
    struct dirent *ent;
    DIR *d;

    unescape(arg, pattern, sizeof(pattern), YES);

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
        printk("rm: %s: %s\n", dir, strerror(errno));
        return NOT_OK;
    }

    // Find them all first: deleting while reading the directory isn't safe
    while ((ent = readdir(d)) != NULL) {
        if ((strcmp(ent->d_name, ".") == 0) || (strcmp(ent->d_name, "..") == 0) ||
            (fnmatch(leaf, ent->d_name, FNM_PERIOD) != 0)) {
            continue;
        }

        if (count == room) {
            int new_room = (room == 0)?16:(room * 2);
            char **bigger = realloc(names, new_room * sizeof(char *));

            if (bigger == NULL) {
                break;
            }

            names = bigger;
            room = new_room;
        }

        names[count] = strdup(ent->d_name);
        if (names[count] == NULL) {
            break;
        }

        count++;
    }

    closedir(d);

    if (count == 0) {
        free(names);
        printk("rm: %s: no match\n", arg);
        errno = ENOENT;
        return NOT_OK;
    }

    for (int i=0; i<count; i++) {
        char shown[PATH_MAX];

        snprintf(full, sizeof(full), (strcmp(dir, "/") == 0)?"/%s":"%s/%s",
                 (strcmp(dir, "/") == 0)?names[i]:dir, names[i]);

        if (bios_unlink(full) == OK) {
            removed++;
        }
        else {
            // Show any hidden characters, as dir does
            size_t n = 0;

            for (const unsigned char *p = (const unsigned char *)names[i]; (*p != EOS) && (n + 5 < sizeof(shown)); p++) {
                if ((*p < ' ') || (*p >= 0x7f)) {
                    n += snprintf(&shown[n], sizeof(shown) - n, "\\x%02x", *p);
                }
                else {
                    shown[n++] = *p;
                }
            }
            shown[n] = EOS;

            printk("rm: %s: %s\n", shown, strerror(errno));
        }

        free(names[i]);
    }

    free(names);

    return (removed == count)?removed:NOT_OK;
}

/*
 * rm <file> ...: a name can have wildcards in its last part (*, ? and
 * [...], as in a Unix shell), and \xNN for a character that doesn't
 * print, as dir shows it.
 */
void handle_rm_command(int argc, char *argv[]) {
    if (argc < 2) {
        command_failed();
        printk("usage: rm <file> [<file> ...]\n");
        return;
    }

    for (int i=1; i<argc; i++) {
        char name[PATH_MAX];

        if (has_wildcards(argv[i]) == YES) {
            if (remove_matching(argv[i]) == NOT_OK) {
                command_failed();
            }

            continue;
        }

        unescape(argv[i], name, sizeof(name), NO);

        if (bios_unlink(name) != OK) {
            command_failed();
            printk("rm: %s: %s\n", argv[i], strerror(errno));
        }
    }
}

void handle_rmdir_command(int argc, char *argv[]) {
    if (argc < 2) {
        command_failed();
        printk("usage: rmdir <directory> [<directory> ...]\n");
        return;
    }

    for (int i=1; i<argc; i++) {
        if (bios_rmdir(argv[i]) != OK) {
            command_failed();
            printk("rmdir: %s: %s\n", argv[i], strerror(errno));
        }
    }
}

#define MKDIR_MODE  0755

/*
 * Make each directory in turn: with -p, its parents too where they're
 * missing, and one that's already there isn't an error.
 */
static int make_parents(char *path) {
    struct stat st;

    // Each '/' after the first character ends a parent
    for (char *p = path + 1; *p != EOS; p++) {
        if (*p != '/') {
            continue;
        }

        *p = EOS;
        if ((bios_stat(path, &st) != OK) && (bios_mkdir(path, MKDIR_MODE) != OK)) {
            *p = '/';
            return NOT_OK;
        }
        *p = '/';
    }

    return OK;
}

void handle_mkdir_command(int argc, char *argv[]) {
    bool_t parents = NO;
    int first = 1;

    if ((argc >= 2) && (strcmp(argv[1], "-p") == 0)) {
        parents = YES;
        first = 2;
    }

    if (argc <= first) {
        command_failed();
        printk("usage: mkdir [-p] <directory> [<directory> ...]\n");
        return;
    }

    for (int i=first; i<argc; i++) {
        struct stat st;

        if (parents == YES) {
            if (make_parents(argv[i]) != OK) {
                command_failed();
                printk("mkdir: %s: %s\n", argv[i], strerror(errno));
                continue;
            }

            if ((bios_stat(argv[i], &st) == OK) && S_ISDIR(st.st_mode)) {
                continue;
            }
        }

        if (bios_mkdir(argv[i], MKDIR_MODE) != OK) {
            command_failed();
            printk("mkdir: %s: %s\n", argv[i], strerror(errno));
        }
    }
}

// The mode is octal, as for the Unix command: 755, 0644, ...
void handle_chmod_command(int argc, char *argv[]) {
    mode_t mode = 0;
    const char *p = (argc >= 2)?argv[1]:"";

    if ((argc < 3) || (*p == EOS) || (strlen(p) > 4)) {
        command_failed();
        printk("usage: chmod <octal mode> <file> [<file> ...]\n");
        return;
    }

    for (; *p != EOS; p++) {
        if ((*p < '0') || (*p > '7')) {
            command_failed();
            printk("chmod: '%s' isn't an octal mode\n", argv[1]);
            return;
        }

        mode = (mode << 3) | (mode_t)(*p - '0');
    }

    for (int i=2; i<argc; i++) {
        if (bios_chmod(argv[i], mode) != OK) {
            command_failed();
            printk("chmod: %s: %s\n", argv[i], strerror(errno));
        }
    }
}
