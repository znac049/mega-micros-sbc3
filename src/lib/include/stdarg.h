#pragma once
#ifndef __MEGA_STDARG_H		// for compilers without #pragma once (vbcc)
#define __MEGA_STDARG_H

#ifdef __cplusplus
extern "C" {
#endif
#ifdef __VBCC__

/*
 * vbcc: the variable arguments are on the stack after the fixed ones, each
 * in a whole number of long words, as gcc's are, so a va_list can be passed
 * between code from the two compilers (to vfprintf(), say). __va_start() is
 * vbcc's: the address of the first variable argument.
 */
typedef char *va_list;
char *__va_start(void);

#define __va_size(type)     ((sizeof(type) + 3) & ~3U)

#define va_start(v, l)      ((v) = __va_start())
#define va_end(v)           ((v) = 0)
/* Big-endian: a value smaller than its slot is at the slot's end */
#define va_arg(v, type)     (*(type *)(((v) += __va_size(type)) - \
                                (sizeof(type) < 4 ? sizeof(type) : __va_size(type))))
#define va_copy(d, s)       ((d) = (s))

#else

#ifndef __GNUC_VA_LIST
#define __GNUC_VA_LIST
typedef __builtin_va_list	__gnuc_va_list;
#endif

#if defined __STDC_VERSION__ && __STDC_VERSION__ > 201710L
#define va_start(v, ...)	__builtin_va_start(v, 0)
#else
#define va_start(v, l)		__builtin_va_start(v, l)
#endif

#define va_end(v)		__builtin_va_end(v)
#define va_arg(v, l)		__builtin_va_arg(v, l)
#define va_copy(d, s)		__builtin_va_copy(d, s)

typedef __gnuc_va_list va_list;

#endif // __VBCC__

#ifdef __cplusplus
}
#endif

#endif // __MEGA_STDARG_H
