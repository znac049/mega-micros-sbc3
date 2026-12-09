/*
 * What pdpmake needs that Mega-DOS's library doesn't have (or has
 * differently). Included before everything else (-include, in Makefile);
 * the code is in mega_compat.c.
 */
#ifndef MEGA_COMPAT_H
#define MEGA_COMPAT_H

#include <time.h>
#include <signal.h>
#include <fcntl.h>

#define __MEGA_DOS__ 1

/* Times: Mega-DOS keeps them to the second */
struct timespec {
    time_t tv_sec;
    long   tv_nsec;
};

#define CLOCK_REALTIME  0
int clock_gettime(int clock, struct timespec *ts);

/* Setting a file's time (make -t): Mega-DOS can only make it "now" */
#define AT_FDCWD        (-100)
#define UTIME_NOW       ((1L << 30) - 1)
#define UTIME_OMIT      ((1L << 30) - 2)
int utimensat(int dirfd, const char *path, const struct timespec times[2], int flags);

/* sigaction(), on top of signal() */
typedef int sigset_t;
struct sigaction {
    void (*sa_handler)(int);
    sigset_t sa_mask;
    int sa_flags;
};
int sigemptyset(sigset_t *set);
int sigaction(int sig, const struct sigaction *act, struct sigaction *old);

/*
 * Commands' output can't be captured on Mega-DOS (no pipes), so popen()
 * always fails: "VAR != command" and $(shell command) come out empty
 */
#include <stdio.h>
FILE *popen(const char *command, const char *mode);

char *stpcpy(char *dest, const char *src);
char *strndup(const char *s, size_t n);

/* exit() doesn't come back (the library doesn't say so) */
#include <stdlib.h>
void exit(int status) __attribute__((noreturn));

/* Where make looks for a shell, for $(SHELL): Mega-DOS has none */
#define _CS_PATH        1
size_t confstr(int name, char *buf, size_t len);
int pclose(FILE *stream);

#endif
