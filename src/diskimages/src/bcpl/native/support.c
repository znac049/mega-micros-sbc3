/*
 * Mega-DOS support for natively compiled BCPL programs: the console, and
 * what clib.c needs that isn't in libmega. (The Cintcode system has the
 * same things in ../kblib.c and ../megados.c.)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <extras.h>

#include "bcpl.h"

/* The console is a serial port that gives raw characters, with no echo
 * or line editing (BCPL does its own). Enter arrives as CR. */
int Readch(void)
{ char ch;
  if (read(STDIN_FILENO, &ch, 1) != 1) return -1;   /* EOF */
  if (ch=='\r') ch = '\n';
  return (unsigned char)ch;
}

int pollReadch(void)
{ if (!char_available()) return -3; /* pollingch */
  return Readch();
}

int init_keyb(void)  { return 0; }
int close_keyb(void) { return 0; }
int intflag(void)    { return 0; }

/* CPU time, in ms (TICKS_PER_SEC is 1000): Mega-DOS runs one program, so
 * elapsed time will do */
long clock(void)
{ static int started = 0;
  static uint32_t start;
  if (!started) { start = ticks(); started = 1; }
  return (long)(ticks() - start);
}

/* A program can't run Mega-DOS commands */
int system(const char *command)
{ (void)command;
  printf("Shell commands aren't available under Mega-DOS\n");
  return -1;
}

/*
 * BCPLROOT, BCPLPATH, BCPLHDRS and BCPLSCRIPTS, unless they're already
 * set: the BCPL system is the bcpl directory beside the one the program
 * is in, so for /cf0/bin/bcpl2sial they are /cf0/bcpl, /cf0/bcpl/cin, ...
 * (bcpl2sial looks for headers in BCPLHDRS.)
 */
void megados_setenv(char *argv0)
{ static char root[256];
  static char path[300];
  char *slash;

  if (getenv("BCPLROOT") == NULL) {
    if ((argv0 == NULL) || (strlen(argv0) >= sizeof(root) - 8) ||
        (strchr(argv0, '/') == NULL)) {
      strcpy(root, "/cf0/bcpl");
    } else {
      strcpy(root, argv0);
      slash = strrchr(root, '/');           /* .../bin/prog -> .../bin */
      *slash = 0;
      slash = strrchr(root, '/');           /* .../bin -> ... */
      if (slash == NULL) slash = root + strlen(root);
      strcpy(slash, "/bcpl");
    }
    setenv("BCPLROOT", root, 1);
  }

  strcpy(root, getenv("BCPLROOT"));

#define DEFAULT(name, sub) \
  if (getenv(name) == NULL) { snprintf(path, sizeof(path), "%s/%s", root, sub); setenv(name, path, 1); }

  DEFAULT("BCPLPATH", "cin")
  DEFAULT("BCPLHDRS", "g")
  DEFAULT("BCPLSCRIPTS", "s")
}
