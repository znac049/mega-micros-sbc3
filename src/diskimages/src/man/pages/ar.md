# ar - make and change libraries

## Synopsis

```
ar -r[cuv] archive file ...
ar -q[cv]  archive file ...
ar -d[v]   archive file ...
ar -t[v]   archive [file ...]
ar -x[v]   archive [file ...]
ar -p[v]   archive [file ...]
```

## Description

**ar** makes, changes and reads archives of files: usually object files,
making a library for the linker. `cc ... -L. -lmine` links with
**libmine.a** from the current directory.

The `-` before the key is optional: `ar rv libmine.a util.o` is the same as
`ar -rv libmine.a util.o`. Members are named after their files, without the
directories.

## Keys

| Key | |
|---|---|
| `r` | add files, replacing members of the same name |
| `q` | add files to the end, even if they're there already |
| `d` | delete members |
| `t` | list the members (all, or those named) |
| `x` | extract the members (all, or those named) into the current directory |
| `p` | write the members to the screen |

and, with them:

| Modifier | |
|---|---|
| `c` | don't say so when a new archive is made |
| `u` | with **r**, only replace a member by a newer file |
| `v` | say what's being done; with **t**, show each member's mode, size and date |
| `s` | accepted, but no symbol index is made: vlink doesn't need one |

## Examples

```
cc -c util.c str.c
ar rv libmine.a util.o str.o
ar tv libmine.a
cc -o prog main.c -L. -lmine
```

## Notes

The archives are the usual Unix ones, as GNU **ar** makes, with names over 15
characters in a `//` member. GNU and BSD archives can be read too. GNU **ld**
(not vlink) needs a symbol index: run **ranlib** on the archive there.

## See also

**cc**, **make**.
