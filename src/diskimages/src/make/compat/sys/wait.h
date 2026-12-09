/* Mega-DOS: system() returns the command's status itself (see mega_compat.h) */
#pragma once
#define WIFEXITED(s)    1
#define WEXITSTATUS(s)  ((s) & 0xff)
#define WIFSIGNALED(s)  0
#define WTERMSIG(s)     0
