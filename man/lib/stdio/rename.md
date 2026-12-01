% rename(3) Version 1.0 | Library Functions Manual
***

## NAME

**rename** — rename or move a file or directory

### LIBRARY

libmega C library (-lmega)

### SYNOPSIS

```
#include <stdio.h>

int rename(const char *oldpath, const char *newpath);
```

### DESCRIPTION
**rename()** gives the file or directory **oldpath** the name **newpath**, moving it to another directory if need be. Nothing is copied, so it is quick whatever the size, and a file that is open can be renamed.

Both names must be on the same filesystem. If something is already called **newpath**, it is replaced, as long as it is the same kind of thing: a file for a file, or an empty directory for a directory.


### RETURN VALUE
0 on success; -1 on failure, with **errno** set.


### ERRORS
**rename()** can fail with the following errors:

* **EXDEV**: the names are on different filesystems. Copy the file, then delete the original (the **rename** command does this).
* **ENOENT**: **oldpath** doesn't exist, or a directory in **newpath** doesn't.
* **EISDIR**: **newpath** is a directory and **oldpath** isn't.
* **ENOTDIR**: **oldpath** is a directory and **newpath** isn't, or part of a path isn't a directory.
* **ENOTEMPTY**: **newpath** is a directory with something in it.
* **EINVAL**: a directory would be moved inside itself.
* **EBUSY**: one of the names is the top directory of a mount, or **newpath** is open.
* **EROFS**: the filesystem is read-only.
* **ENAMETOOLONG**: a name is too long.

### NOTES

On FAT, a change of case alone ("readme.txt" to "ReadMe.txt") is a rename.

### BUGS

See GitHub Issues: <https://github.com/znac049/mega-micros-sbc3/issues>

### AUTHOR

Bob Green <bob@chippers.org.uk>

### SEE ALSO

unlink(3), rmdir(3), remove(3)
