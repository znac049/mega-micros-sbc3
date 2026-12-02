/* Just what musl's math.h and endian.h need from bits/alltypes.h, for
 * gcc with -msoft-float (FLT_EVAL_METHOD 0) */
#if defined(__NEED_float_t) && !defined(__DEFINED_float_t)
typedef float float_t;
#define __DEFINED_float_t
#endif

#if defined(__NEED_double_t) && !defined(__DEFINED_double_t)
typedef double double_t;
#define __DEFINED_double_t
#endif
