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
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>

#include "micromon.h"

/*
 * copy and rename: copying and moving files and directories, on one
 * filesystem or between them.
 */

typedef struct {
    const char *cmd;
    bool_t recursive;
    bool_t verbose;
    dev_t stop_dev;         // a directory not to copy into itself
    ino_t stop_ino;
    bool_t have_stop;
} copy_opts_t;

static void complain(const copy_opts_t *o, const char *path, const char *why) {
    char shown[PATH_MAX];

    cmd_shown(path, shown, sizeof(shown));
    printk("%s: %s: %s\n", o->cmd, shown, why);
}

// dir + "/" + name, in a buffer to free()
static char *join(const char *dir, const char *name) {
    size_t len = strlen(dir);
    char *s = malloc(len + strlen(name) + 2);

    if (s != NULL) {
        strcpy(s, dir);
        if ((len == 0) || (dir[len - 1] != '/')) {
            strcat(s, "/");
        }
        strcat(s, name);
    }

    return s;
}

// The last part of a path, ignoring slashes at the end
static void last_part(const char *path, char *out, size_t size) {
    size_t end = strlen(path);
    size_t start;

    while ((end > 1) && (path[end - 1] == '/')) {
        end--;
    }

    start = end;
    while ((start > 0) && (path[start - 1] != '/')) {
        start--;
    }

    if (end - start >= size) {
        end = start + size - 1;
    }

    memcpy(out, &path[start], end - start);
    out[end - start] = EOS;
}

// The names in a directory, but "." and "..": read first, so nothing stays open
static int list_dir(const char *path, char ***names) {
    struct dirent *ent;
    int count = 0, room = 0;
    DIR *d = opendir(path);

    *names = NULL;
    if (d == NULL) {
        return NOT_OK;
    }

    while ((ent = readdir(d)) != NULL) {
        if ((strcmp(ent->d_name, ".") == 0) || (strcmp(ent->d_name, "..") == 0)) {
            continue;
        }

        if (count == room) {
            int new_room = (room == 0)?16:(room * 2);
            char **bigger = realloc(*names, new_room * sizeof(char *));

            if (bigger == NULL) {
                closedir(d);
                cmd_free_names(*names, count);
                errno = ENOMEM;
                return NOT_OK;
            }

            *names = bigger;
            room = new_room;
        }

        if (((*names)[count] = strdup(ent->d_name)) == NULL) {
            closedir(d);
            cmd_free_names(*names, count);
            errno = ENOMEM;
            return NOT_OK;
        }

        count++;
    }

    closedir(d);
    return count;
}

/*
 * Copy one file. The new file gets the old one's permissions; one that's
 * there already is overwritten.
 */
static int copy_file(copy_opts_t *o, const char *from, const char *to, const struct stat *from_st) {
    static char buf[4096];
    struct stat to_st;
    bool_t existed = NO;
    int in, out, n;
    int res = OK;

    if (stat(to, &to_st) == 0) {
        existed = YES;

        if ((to_st.st_dev == from_st->st_dev) && (to_st.st_ino == from_st->st_ino)) {
            complain(o, to, "is the same file");
            return NOT_OK;
        }

        if (S_ISDIR(to_st.st_mode)) {
            complain(o, to, strerror(EISDIR));
            return NOT_OK;
        }
    }

    if ((in = open(from, O_RDONLY)) < 0) {
        complain(o, from, strerror(errno));
        return NOT_OK;
    }

    if ((out = open(to, O_WRONLY | O_CREAT | O_TRUNC, from_st->st_mode & 07777)) < 0) {
        complain(o, to, strerror(errno));
        close(in);
        return NOT_OK;
    }

    if (o->verbose == YES) {
        printk("%s -> %s\n", from, to);
    }

    while ((n = read(in, buf, sizeof(buf))) > 0) {
        int done = 0;

        while (done < n) {
            int w = write(out, &buf[done], n - done);

            if (w <= 0) {
                complain(o, to, strerror((w < 0)?errno:ENOSPC));
                res = NOT_OK;
                break;
            }

            done += w;
        }

        if (res != OK) {
            break;
        }
    }

    if (n < 0) {
        complain(o, from, strerror(errno));
        res = NOT_OK;
    }

    close(in);
    if (close(out) != 0) {
        if (res == OK) {
            complain(o, to, strerror(errno));
        }
        res = NOT_OK;
    }

    // Don't leave half a new file behind
    if ((res != OK) && (existed == NO)) {
        unlink(to);
    }

    // An existing file keeps its own permissions otherwise
    if ((res == OK) && (existed == YES) && S_ISREG(to_st.st_mode) &&
        ((to_st.st_mode & 07777) != (from_st->st_mode & 07777))) {
        chmod(to, from_st->st_mode & 07777);
    }

    return res;
}

// Copy a directory and everything in it
static int copy_tree(copy_opts_t *o, const char *from, const char *to, const struct stat *from_st) {
    struct stat st;
    char **names;
    int count;
    int res = OK;

    if (stat(to, &st) == 0) {
        if (!S_ISDIR(st.st_mode)) {
            complain(o, to, strerror(ENOTDIR));
            return NOT_OK;
        }
    }
    else if ((mkdir(to, from_st->st_mode & 07777) != 0) || (stat(to, &st) != 0)) {
        complain(o, to, strerror(errno));
        return NOT_OK;
    }
    else if (o->verbose == YES) {
        printk("%s -> %s\n", from, to);
    }

    // The first directory made is the one not to copy into itself
    if (o->have_stop == NO) {
        o->stop_dev = st.st_dev;
        o->stop_ino = st.st_ino;
        o->have_stop = YES;
    }

    count = list_dir(from, &names);
    if (count == NOT_OK) {
        complain(o, from, strerror(errno));
        return NOT_OK;
    }

    for (int i=0; i<count; i++) {
        char *f = join(from, names[i]);
        char *t = join(to, names[i]);
        struct stat fst;

        if ((f == NULL) || (t == NULL)) {
            complain(o, from, strerror(ENOMEM));
            res = NOT_OK;
        }
        else if (stat(f, &fst) != 0) {
            complain(o, f, strerror(errno));
            res = NOT_OK;
        }
        else if (S_ISDIR(fst.st_mode)) {
            if ((fst.st_dev == o->stop_dev) && (fst.st_ino == o->stop_ino)) {
                continue;               // the copy, inside what's being copied
            }

            if (copy_tree(o, f, t, &fst) != OK) {
                res = NOT_OK;
            }
        }
        else if (copy_file(o, f, t, &fst) != OK) {
            res = NOT_OK;
        }

        free(f);
        free(t);
    }

    cmd_free_names(names, count);

    return res;
}

// Delete a directory and everything in it (after moving it elsewhere)
static int remove_tree(copy_opts_t *o, const char *path) {
    char **names;
    int count = list_dir(path, &names);
    int res = OK;

    if (count == NOT_OK) {
        complain(o, path, strerror(errno));
        return NOT_OK;
    }

    for (int i=0; i<count; i++) {
        char *p = join(path, names[i]);
        struct stat st;

        if (p == NULL) {
            res = NOT_OK;
            continue;
        }

        if ((stat(p, &st) == 0) && S_ISDIR(st.st_mode)) {
            if (remove_tree(o, p) != OK) {
                res = NOT_OK;
            }
        }
        else if (unlink(p) != 0) {
            complain(o, p, strerror(errno));
            res = NOT_OK;
        }

        free(p);
    }

    cmd_free_names(names, count);

    if ((res == OK) && (rmdir(path) != 0)) {
        complain(o, path, strerror(errno));
        res = NOT_OK;
    }

    return res;
}

/*
 * Copy (or, with move, rename) one source to its destination. When the
 * destination is a directory, the source goes inside it.
 */
static int do_one(copy_opts_t *o, const char *from, const char *dest, bool_t dest_is_dir,
                  const struct stat *dest_st, bool_t move) {
    char name[256];
    struct stat st;
    char *to;
    int res;

    if (stat(from, &st) != 0) {
        complain(o, from, strerror(errno));
        return NOT_OK;
    }

    // "rename dir DIR" on FAT is the same directory: just a change of case
    if ((dest_is_dir == YES) && !((dest_st->st_dev == st.st_dev) && (dest_st->st_ino == st.st_ino))) {
        last_part(from, name, sizeof(name));
        to = join(dest, name);
    }
    else {
        to = strdup(dest);
    }

    if (to == NULL) {
        complain(o, from, strerror(ENOMEM));
        return NOT_OK;
    }

    if (S_ISDIR(st.st_mode) && (move == NO) && (o->recursive == NO)) {
        complain(o, from, "is a directory (use -r)");
        free(to);
        return NOT_OK;
    }

    o->have_stop = NO;

    if (move == YES) {
        if (rename(from, to) == 0) {
            if (o->verbose == YES) {
                printk("%s -> %s\n", from, to);
            }
            free(to);
            return OK;
        }

        // Another filesystem: copy it, then delete the original
        if (errno != EXDEV) {
            char shown_from[PATH_MAX], shown_to[PATH_MAX];

            cmd_shown(from, shown_from, sizeof(shown_from));
            cmd_shown(to, shown_to, sizeof(shown_to));
            printk("%s: %s -> %s: %s\n", o->cmd, shown_from, shown_to, strerror(errno));
            free(to);
            return NOT_OK;
        }

        if (S_ISDIR(st.st_mode)) {
            res = copy_tree(o, from, to, &st);
            if (res == OK) {
                res = remove_tree(o, from);
            }
        }
        else {
            res = copy_file(o, from, to, &st);
            if ((res == OK) && (unlink(from) != 0)) {
                complain(o, from, strerror(errno));
                res = NOT_OK;
            }
        }
    }
    else if (S_ISDIR(st.st_mode)) {
        res = copy_tree(o, from, to, &st);
    }
    else {
        res = copy_file(o, from, to, &st);
    }

    free(to);
    return res;
}

/*
 * copy [-r] [-v] <from> <to>
 * copy [-r] [-v] <from> ... <directory>
 * rename [-v] <from> <to>
 * rename [-v] <from> ... <directory>
 */
static void copy_or_move(int argc, char *argv[], bool_t move) {
    copy_opts_t o;
    char dest[PATH_MAX];
    struct stat dest_st;
    bool_t dest_is_dir;
    int first, total = 0;
    char **lists[MAX_ARGS];
    int counts[MAX_ARGS];
    int nlists = 0;

    memset(&o, 0, sizeof(o));
    o.cmd = move?"rename":"copy";

    for (first=1; (first < argc) && (argv[first][0] == '-') && (argv[first][1] != EOS); first++) {
        for (const char *p=&argv[first][1]; *p != EOS; p++) {
            if ((*p == 'r') || (*p == 'R')) {
                o.recursive = YES;
            }
            else if (*p == 'v') {
                o.verbose = YES;
            }
            else {
                argc = 0;           // show the usage
                break;
            }
        }
    }

    if (argc - first < 2) {
        command_failed();
        if (move) {
            printk("usage: rename [-v] <from> <to>\n"
                   "       rename [-v] <from> ... <directory>\n");
        }
        else {
            printk("usage: copy [-r] [-v] <from> <to>\n"
                   "       copy [-r] [-v] <from> ... <directory>\n");
        }
        return;
    }

    cmd_unescape(argv[argc - 1], dest, sizeof(dest), NO);
    dest_is_dir = ((stat(dest, &dest_st) == 0) && S_ISDIR(dest_st.st_mode))?YES:NO;

    for (int i=first; (i < argc - 1) && (nlists < MAX_ARGS); i++) {
        int n = cmd_expand(o.cmd, argv[i], &lists[nlists]);

        if (n == NOT_OK) {
            command_failed();
            continue;
        }

        counts[nlists++] = n;
        total += n;
    }

    if ((total > 1) && (dest_is_dir == NO)) {
        command_failed();
        complain(&o, dest, strerror(ENOTDIR));
        total = 0;
    }

    for (int l=0; l<nlists; l++) {
        for (int i=0; (i < counts[l]) && (total > 0); i++) {
            if (do_one(&o, lists[l][i], dest, dest_is_dir, &dest_st, move) != OK) {
                command_failed();
            }
        }

        cmd_free_names(lists[l], counts[l]);
    }
}

void handle_copy_command(int argc, char *argv[]) {
    copy_or_move(argc, argv, NO);
}

void handle_rename_command(int argc, char *argv[]) {
    copy_or_move(argc, argv, YES);
}
