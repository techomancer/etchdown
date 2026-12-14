/* mem.c - checked allocation and diagnostics. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "port/ed_port.h"

void *ed_malloc(size_t n)
{
    void *p = malloc(n ? n : 1);

    if (p == NULL)
        ed_die("out of memory (%lu bytes)", (unsigned long)n);
    return p;
}

void *ed_calloc(size_t n, size_t size)
{
    void *p = calloc(n ? n : 1, size ? size : 1);

    if (p == NULL)
        ed_die("out of memory (%lu x %lu bytes)",
               (unsigned long)n, (unsigned long)size);
    return p;
}

void *ed_realloc(void *p, size_t n)
{
    void *q;

    if (p == NULL)
        return ed_malloc(n);
    q = realloc(p, n ? n : 1);
    if (q == NULL)
        ed_die("out of memory (%lu bytes)", (unsigned long)n);
    return q;
}

void ed_free(void *p)
{
    if (p != NULL)
        free(p);
}

static void vmsg(const char *fmt, va_list ap)
{
    char buf[1024];

    ed_vsnprintf(buf, sizeof buf, fmt, ap);
    fprintf(stderr, "etchdown: %s\n", buf);
    fflush(stderr);
}

void ed_warn(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vmsg(fmt, ap);
    va_end(ap);
}

void ed_die(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vmsg(fmt, ap);
    va_end(ap);
    exit(1);
}
