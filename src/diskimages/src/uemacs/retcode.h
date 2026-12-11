#ifndef __RETCODE_H__
#define __RETCODE_H__

#ifdef	__MEGA_DOS__
/* libmega's ctype.h defines them too (as 1 and 0, the same) */
#undef	FALSE
#undef	TRUE
#endif

#ifdef	FALSE
#error "FALSE shouldn't be defined"
#undef	FALSE
#endif
#ifdef	TRUE
#error "TRUE shouldn't be defined"
#undef	TRUE
#endif

typedef enum {
	FALSE,			/* 0, false, no, bad, etc.		*/
	TRUE			/* 1, true, yes, good, etc.		*/
} boolean ;

#define ABORT 2		/* 2, death, ^G, abort, etc.	*/

#endif
