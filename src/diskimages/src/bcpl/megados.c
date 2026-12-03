/*
 * Mega-DOS support for cintsys: what the Linux build gets from the
 * C library and isn't in libmega, and default settings for the BCPL
 * environment variables.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <extras.h>

#include "cintsys.h"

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
 * set: the BCPL system is the bcpl directory beside the one cintsys is in,
 * so for /cf0/bin/cintsys they are /cf0/bcpl, /cf0/bcpl/cin, ...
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
      slash = strrchr(root, '/');           /* .../bin/cintsys -> .../bin */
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

/* The joystick, SDL, OpenGL and extension interfaces aren't available:
 * the Linux build's sysc/joyfn.c, sdlfn.c, glfn.c and extfn.c also give 0
 * when built without them */
BCPLWORD joyfn(BCPLWORD *args, BCPLWORD *g, BCPLWORD *W)
{ (void)args; (void)g; (void)W; return 0;
}

BCPLWORD sdlfn(BCPLWORD *args, BCPLWORD *g, BCPLWORD *W)
{ (void)args; (void)g; (void)W; return 0;
}

BCPLWORD glfn(BCPLWORD *args, BCPLWORD *g, BCPLWORD *W)
{ (void)args; (void)g; (void)W; return 0;
}

BCPLWORD extfn(BCPLWORD *args, BCPLWORD *g, BCPLWORD *W)
{ (void)args; (void)g; (void)W; return 0;
}
