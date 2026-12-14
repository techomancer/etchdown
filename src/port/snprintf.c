/*
 * snprintf.c - ed_snprintf / ed_vsnprintf (see ed_port.h).
 *
 * Strings and characters are copied directly.  Each numeric conversion
 * is rebuilt as a small format spec and handed to sprintf() with a
 * bounded temporary buffer, so the libc does the number formatting and
 * this file only does the bounds.  This is the only file allowed to
 * call sprintf().
 */
#include <stdio.h>
#include <string.h>
#include "port/ed_port.h"

#define WIDTH_MAX 200
#define PREC_MAX  60
#define CONV_MAX  512   /* %f of DBL_MAX: 309 digits + '.' + 60 + sign */

typedef struct {
    char  *buf;
    size_t size;        /* capacity, including the NUL */
    size_t len;         /* characters the full output needs */
} sink;

static void put_ch(sink *s, int c)
{
    if (s->size > 0 && s->len < s->size - 1)
        s->buf[s->len] = (char)c;
    s->len++;
}

static void put_mem(sink *s, const char *p, size_t n)
{
    while (n-- > 0)
        put_ch(s, *p++);
}

static void put_pad(sink *s, int c, int n)
{
    while (n-- > 0)
        put_ch(s, c);
}

/* Emit p[0..n) padded to width with spaces, left or right aligned. */
static void put_field(sink *s, const char *p, size_t n, int width, int left)
{
    int pad = width - (int)n;

    if (!left)
        put_pad(s, ' ', pad);
    put_mem(s, p, n);
    if (left)
        put_pad(s, ' ', pad);
}

static int is_digit(int c)
{
    return c >= '0' && c <= '9';
}

int ed_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    sink s;
    char spec[32];
    char tmp[CONV_MAX];
    char flags[8];

    s.buf = buf;
    s.size = size;
    s.len = 0;

    while (*fmt) {
        int left = 0, width = -1, prec = -1, lmod = 0, nflags = 0;
        int conv;
        char *p;
        const char *str;
        size_t n;

        if (*fmt != '%') {
            put_ch(&s, *fmt++);
            continue;
        }
        fmt++;

        /* flags */
        while (*fmt == '-' || *fmt == '+' || *fmt == ' ' ||
               *fmt == '#' || *fmt == '0') {
            if (*fmt == '-')
                left = 1;
            if (nflags < 6)
                flags[nflags++] = *fmt;
            fmt++;
        }

        /* width */
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                width = -width;
                if (!left && nflags < 6)
                    flags[nflags++] = '-';
                left = 1;
            }
            fmt++;
        } else if (is_digit(*fmt)) {
            width = 0;
            while (is_digit(*fmt)) {
                if (width < 10000)
                    width = width * 10 + (*fmt - '0');
                fmt++;
            }
        }
        flags[nflags] = '\0';

        /* precision */
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') {
                prec = va_arg(ap, int);
                if (prec < 0)
                    prec = -1;
                fmt++;
            } else {
                while (is_digit(*fmt)) {
                    if (prec < 10000)
                        prec = prec * 10 + (*fmt - '0');
                    fmt++;
                }
            }
        }

        /* length modifier: h is promoted anyway; l matters */
        if (*fmt == 'l') {
            lmod = 1;
            fmt++;
        } else if (*fmt == 'h') {
            fmt++;
        }

        conv = *fmt;
        if (conv == '\0')
            break;
        fmt++;

        switch (conv) {
        case '%':
            put_ch(&s, '%');
            break;

        case 's':
            str = va_arg(ap, const char *);
            if (str == NULL)
                str = "(null)";
            n = 0;
            while ((prec < 0 || n < (size_t)prec) && str[n] != '\0')
                n++;
            put_field(&s, str, n, width, left);
            break;

        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            put_field(&s, tmp, 1, width, left);
            break;

        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
        case 'f': case 'e': case 'E': case 'g': case 'G': case 'p':
            if (width > WIDTH_MAX)
                width = WIDTH_MAX;
            if (prec > PREC_MAX)
                prec = PREC_MAX;
            p = spec;
            *p++ = '%';
            strcpy(p, flags);
            p += strlen(p);
            if (width >= 0) {
                sprintf(p, "%d", width);
                p += strlen(p);
            }
            if (prec >= 0) {
                sprintf(p, ".%d", prec);
                p += strlen(p);
            }
            if (lmod && conv != 'f' && conv != 'e' && conv != 'E' &&
                conv != 'g' && conv != 'G' && conv != 'p')
                *p++ = 'l';
            *p++ = (char)conv;
            *p = '\0';

            switch (conv) {
            case 'd': case 'i':
                if (lmod)
                    sprintf(tmp, spec, va_arg(ap, long));
                else
                    sprintf(tmp, spec, va_arg(ap, int));
                break;
            case 'u': case 'x': case 'X': case 'o':
                if (lmod)
                    sprintf(tmp, spec, va_arg(ap, unsigned long));
                else
                    sprintf(tmp, spec, va_arg(ap, unsigned int));
                break;
            case 'p':
                sprintf(tmp, spec, va_arg(ap, void *));
                break;
            default:    /* f e E g G */
                sprintf(tmp, spec, va_arg(ap, double));
                break;
            }
            put_mem(&s, tmp, strlen(tmp));
            break;

        default:
            /* Unknown conversion: print it literally. */
            put_ch(&s, '%');
            put_ch(&s, conv);
            break;
        }
    }

    if (s.size > 0)
        s.buf[s.len < s.size ? s.len : s.size - 1] = '\0';
    return (int)s.len;
}

int ed_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = ed_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
