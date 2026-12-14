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

#ifndef _REDIRECT_H_
#define _REDIRECT_H_

#include <extras.h>
#include <limits.h>

#define MAX_REDIRECTIONS    6

typedef enum { REDIR_READ, REDIR_WRITE, REDIR_APPEND, REDIR_DUP } redir_kind_t;

typedef struct {
    int fd;                     // 0, 1 or 2
    redir_kind_t kind;
    int from;                   // REDIR_DUP: the fd it becomes the same as
    char path[PATH_MAX];
} redirection_t;

typedef struct {
    int count;
    redirection_t list[MAX_REDIRECTIONS];
} redirections_t;

struct vfile;

typedef struct {
    struct vfile *file[3];      // what fds 0-2 were
    bool_t taken[3];
    bool_t out_redirected, in_redirected;
} redirect_saved_t;

int redirect_parse(char *line, redirections_t *r);
int redirect_apply(const redirections_t *r, redirect_saved_t *saved);
void redirect_restore(redirect_saved_t *saved);

bool_t redirect_stdout(void);
bool_t redirect_stdin(void);

#endif
