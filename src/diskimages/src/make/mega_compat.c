/*
 * What pdpmake needs that Mega-DOS's library doesn't have: see
 * mega_compat.h. Public domain, like pdpmake.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <fnmatch.h>
#include <sys/stat.h>
#include "compat/glob.h"

int clock_gettime(int clock, struct timespec *ts) {
    (void)clock;
    ts->tv_sec = time(NULL);
    ts->tv_nsec = 0;
    return 0;
}

/*
 * Make a file's modification time now (whatever times asks for: make -t
 * only ever asks for now): write its first byte back over itself, or, if
 * it's empty, truncate it again.
 */
int utimensat(int dirfd, const char *path, const struct timespec times[2], int flags) {
    struct stat st;
    char c;
    int fd;

    (void)dirfd;
    (void)times;
    (void)flags;

    if (stat(path, &st) != 0) {
        return -1;                      // errno ENOENT: make creates it
    }

    if (st.st_size == 0) {
        fd = open(path, O_WRONLY | O_TRUNC);
        if (fd < 0) {
            return -1;
        }
        close(fd);
        return 0;
    }

    fd = open(path, O_RDWR);
    if (fd < 0) {
        return -1;
    }
    if ((read(fd, &c, 1) != 1) || (lseek(fd, 0, SEEK_SET) != 0) || (write(fd, &c, 1) != 1)) {
        close(fd);
        return -1;
    }
    return close(fd);
}

int sigemptyset(sigset_t *set) {
    *set = 0;
    return 0;
}

/* Only the handler: Mega-DOS's signals have no masks or flags */
int sigaction(int sig, const struct sigaction *act, struct sigaction *old) {
    sighandler_t prev;

    if (act == NULL) {
        // Just asking: set it to something, to find out, and put it back
        prev = signal(sig, SIG_DFL);
        if (prev == SIG_ERR) {
            return -1;
        }
        signal(sig, prev);
    }
    else {
        prev = signal(sig, act->sa_handler);
        if (prev == SIG_ERR) {
            return -1;
        }
    }

    if (old != NULL) {
        old->sa_handler = prev;
        old->sa_mask = 0;
        old->sa_flags = 0;
    }
    return 0;
}

/*
 * glob(): wildcards (fnmatch) in the last part of the path only, which is
 * what Makefiles need ("*.c", or "src/" then "*.o"). No matches is GLOB_NOMATCH.
 */
static int add_path(glob_t *g, const char *dir, const char *name) {
    size_t len = (dir ? strlen(dir) + 1 : 0) + strlen(name) + 1;
    char *p = malloc(len);
    char **v = realloc(g->gl_pathv, (g->gl_pathc + 2) * sizeof(char *));

    if ((p == NULL) || (v == NULL)) {
        free(p);
        if (v != NULL) {
            g->gl_pathv = v;
        }
        return GLOB_NOSPACE;
    }

    if (dir) {
        strcpy(p, dir);
        strcat(p, "/");
        strcat(p, name);
    }
    else {
        strcpy(p, name);
    }

    g->gl_pathv = v;
    g->gl_pathv[g->gl_pathc++] = p;
    g->gl_pathv[g->gl_pathc] = NULL;
    return 0;
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

int glob(const char *pattern, int flags, int (*errfunc)(const char *, int), glob_t *g) {
    char dirbuf[256];
    const char *slash = strrchr(pattern, '/');
    const char *dir = NULL;
    const char *pat = pattern;
    DIR *d;
    struct dirent *de;
    int res = 0;

    (void)errfunc;
    g->gl_pathc = 0;
    g->gl_pathv = NULL;
    g->gl_offs = 0;

    if (slash != NULL) {
        size_t n = slash - pattern;

        if (n >= sizeof(dirbuf)) {
            return GLOB_NOMATCH;
        }
        memcpy(dirbuf, pattern, n);
        dirbuf[n] = '\0';
        dir = (n == 0) ? "" : dirbuf;
        pat = slash + 1;
    }

    // Wildcards in the directory part aren't supported
    if (dir && (strpbrk(dir, "*?[") != NULL)) {
        return GLOB_NOMATCH;
    }

    d = opendir(dir ? (dir[0] ? dir : "/") : ".");
    if (d == NULL) {
        return GLOB_NOMATCH;
    }

    while ((de = readdir(d)) != NULL) {
        if ((strcmp(de->d_name, ".") == 0) || (strcmp(de->d_name, "..") == 0) ||
            ((de->d_name[0] == '.') && (pat[0] != '.'))) {
            continue;                   // as the shell: no hidden files
        }
        if (fnmatch(pat, de->d_name, 0) == 0) {
            res = add_path(g, dir, de->d_name);
            if (res != 0) {
                break;
            }
        }
    }
    closedir(d);

    if (res != 0) {
        globfree(g);
        return res;
    }
    if (g->gl_pathc == 0) {
        return GLOB_NOMATCH;
    }
    if (!(flags & GLOB_NOSORT)) {
        qsort(g->gl_pathv, g->gl_pathc, sizeof(char *), by_name);
    }
    return 0;
}

void globfree(glob_t *g) {
    for (size_t i = 0; i < g->gl_pathc; i++) {
        free(g->gl_pathv[i]);
    }
    free(g->gl_pathv);
    g->gl_pathv = NULL;
    g->gl_pathc = 0;
}

FILE *popen(const char *command, const char *mode) {
    (void)command;
    (void)mode;
    errno = ENOSYS;
    return NULL;
}

int pclose(FILE *stream) {
    (void)stream;
    return -1;
}

char *stpcpy(char *dest, const char *src) {
    size_t n = strlen(src);

    memcpy(dest, src, n + 1);
    return dest + n;
}

size_t confstr(int name, char *buf, size_t len) {
    const char *val = (name == _CS_PATH) ? "/bin" : "";
    size_t n = strlen(val) + 1;

    if ((buf != NULL) && (len > 0)) {
        strncpy(buf, val, len - 1);
        buf[len - 1] = '\0';
    }
    return n;
}

char *strndup(const char *s, size_t n) {
    size_t len = 0;
    char *p;

    while ((len < n) && (s[len] != '\0')) {
        len++;
    }
    p = malloc(len + 1);

    if (p != NULL) {
        memcpy(p, s, len);
        p[len] = '\0';
    }
    return p;
}
