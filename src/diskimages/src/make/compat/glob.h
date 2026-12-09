/* A small glob(3) for Mega-DOS (mega_compat.c): wildcards in the last part of a path */
#pragma once
#include <stddef.h>

#define GLOB_NOSORT     0x01
#define GLOB_NOSPACE    1
#define GLOB_ABORTED    2
#define GLOB_NOMATCH    3

typedef struct {
    size_t gl_pathc;
    char **gl_pathv;
    size_t gl_offs;
} glob_t;

int glob(const char *pattern, int flags, int (*errfunc)(const char *, int), glob_t *g);
void globfree(glob_t *g);
