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

#pragma once
#ifndef __MEGA_UNISTD_H		// for compilers without #pragma once (vbcc)
#define __MEGA_UNISTD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ctype.h>
#include <sys/types.h>      // uid_t, gid_t, useconds_t

// The usual values: some code (NetHack, for one) writes 0 for SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

// access() modes
// The standard file descriptors
#define STDIN_FILENO    0
#define STDOUT_FILENO   1
#define STDERR_FILENO   2

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4


int chdir(const char *path);
int close(int fd);
void exit(int);
char *getcwd(char *buf, size_t size);
pid_t getpid(void);
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
unsigned int sleep(unsigned int seconds);
int usleep(useconds_t usec);
int access(const char *pathname, int mode);

extern char **environ;
ssize_t getdents(int fd, void *dirp, size_t count);
int isatty(int fd);
off_t lseek(int fd, off_t offset, int whence);
ssize_t read(int fd, void *buf, size_t count);
int rmdir(const char *pathname);
ssize_t write(int fd, void *buf, size_t count);
int syscall(int number, int p1, int p2, int p3);

// getopt.c: command line options
extern char *optarg;
extern int optind, opterr, optopt;
int getopt(int argc, char *const argv[], const char *optstring);
int unlink(const char *pathname);

// Mega-DOS: run another program, and carry on when it ends (spawn.c)
int spawnv(const char *path, char *const argv[]);
int spawnl(const char *path, const char *arg0, ...);

#ifdef __cplusplus
}
#endif

#endif // __MEGA_UNISTD_H
