/*
 * sunos4.h - SunOS 4.1: the ANSI C prototypes its headers lack, and the
 * three functions its libc lacks.  config/sunos4.mk puts it in front of
 * every file (gcc -include); no other target uses it.
 */
#ifndef ED_SUNOS4_H
#define ED_SUNOS4_H

#include <stdio.h>
#include <sys/types.h>

int    printf(const char *fmt, ...);
int    fprintf(FILE *f, const char *fmt, ...);
int    fputs(const char *s, FILE *f);
int    sscanf(const char *s, const char *fmt, ...);
int    fclose(FILE *f);
int    fflush(FILE *f);
size_t fread(void *p, size_t size, size_t n, FILE *f);
size_t fwrite(const void *p, size_t size, size_t n, FILE *f);
int    remove(const char *path);
int    rename(const char *from, const char *to);
void  *memset(void *p, int c, size_t n);
void  *memcpy(void *d, const void *s, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
void  *memchr(const void *p, int c, size_t n);
double strtod(const char *s, char **end);
long   strtol(const char *s, char **end, int base);
int    tolower(int c);
int    toupper(int c);
struct tm;
size_t strftime(char *s, size_t max, const char *fmt,
                const struct tm *tm);

/* not in libc: bcopy copies overlapping bytes right; the sizes here
   (6 hex digits) fit a long; sys_errlist has the messages */
void   bcopy(const void *s, void *d, size_t n);
extern int   sys_nerr;
extern char *sys_errlist[];
#define memmove(d, s, n)    bcopy((s), (d), (n))
#define strtoul(s, e, b)    ((unsigned long)strtol((s), (e), (b)))
#define strerror(e) \
    ((e) >= 0 && (e) < sys_nerr ? sys_errlist[e] : "unknown error")

#endif
