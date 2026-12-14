/*
 * ed_types.h - fixed-width types and tiny helper macros.
 *
 * int is 32-bit on every target; long and pointers are 64-bit on Alpha
 * (LP64) and on the Linux dev host, 32-bit everywhere else.  Use these
 * types whenever the width matters (file formats, hashes, bit masks).
 */
#ifndef ED_TYPES_H
#define ED_TYPES_H

#include <stddef.h>
#include <limits.h>

/* EtchDown needs a 32-bit int and a 16-bit short: a negative array size
   stops the build if not.  Not #error: IRIX 3's cpp does not know it. */
typedef char ed_chk_int[sizeof(int) == 4 ? 1 : -1];
typedef char ed_chk_short[sizeof(short) == 2 ? 1 : -1];

typedef signed char    ed_i8;
typedef unsigned char  ed_u8;
typedef short          ed_i16;
typedef unsigned short ed_u16;
typedef int            ed_i32;
typedef unsigned int   ed_u32;
typedef float          ed_f32;
typedef double         ed_f64;
typedef int            ed_bool;

#define ED_TRUE  1
#define ED_FALSE 0

/* Silence "unused parameter" for callbacks with fixed signatures. */
#define ED_UNUSED(x) ((void)(x))

#define ED_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define ED_MIN(a, b) ((a) < (b) ? (a) : (b))
#define ED_MAX(a, b) ((a) > (b) ? (a) : (b))

#endif
