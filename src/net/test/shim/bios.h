/*
 * The few Mega-DOS BIOS calls ping, ntp and wget make, for building them on
 * the host (shim.c). syscall() becomes megados_syscall(): the host's
 * <unistd.h>, which the programs include first, has a syscall() of its own.
 */
#ifndef SHIM_BIOS_H
#define SHIM_BIOS_H

#define BIOS_GETCHAR        1
#define BIOS_CHAR_AVAILABLE 2
#define BIOS_TIME           24
#define BIOS_SET_TIME       39

int megados_syscall(int number, int p1, int p2, int p3);
#define syscall megados_syscall

#endif
