/* sbuf.c - growable strings (test dumps, status text). */
#include <string.h>
#include <stdarg.h>
#include "port/ed_port.h"

static void need(ed_sbuf *b, size_t more)
{
    size_t cap = b->cap ? b->cap : 64;

    if (b->n + more + 1 <= b->cap)
        return;
    while (cap < b->n + more + 1)
        cap *= 2;
    b->s = (char *)ed_realloc(b->cap ? b->s : NULL, cap);
    if (b->cap == 0)
        b->s[0] = '\0';
    b->cap = cap;
}

void ed_sb_init(ed_sbuf *b)
{
    b->s = (char *)"";
    b->n = 0;
    b->cap = 0;
}

void ed_sb_free(ed_sbuf *b)
{
    if (b->cap)
        ed_free(b->s);
    ed_sb_init(b);
}

void ed_sb_clear(ed_sbuf *b)
{
    b->n = 0;
    if (b->cap)
        b->s[0] = '\0';
}

void ed_sb_add(ed_sbuf *b, const char *s)
{
    size_t k = strlen(s);

    need(b, k);
    memcpy(b->s + b->n, s, k + 1);
    b->n += k;
}

void ed_sb_printf(ed_sbuf *b, const char *fmt, ...)
{
    va_list ap;
    char small[256];
    int k;

    va_start(ap, fmt);
    k = ed_vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (k < 0)
        return;
    if ((size_t)k < sizeof small) {
        ed_sb_add(b, small);
        return;
    }
    need(b, (size_t)k);
    va_start(ap, fmt);
    ed_vsnprintf(b->s + b->n, (size_t)k + 1, fmt, ap);
    va_end(ap);
    b->n += (size_t)k;
}

void ed_sb_mem(ed_sbuf *b, const void *p, size_t n)
{
    need(b, n);
    memcpy(b->s + b->n, p, n);
    b->n += n;
    b->s[b->n] = '\0';
}

void ed_sb_words(ed_sbuf *b, const char *s, const char *indent, int width)
{
    size_t in = strlen(indent), col = 0, k;
    int any = 0;

    while (s != NULL && *s != '\0') {
        while (*s == ' ')
            s++;
        for (k = 0; s[k] != '\0' && s[k] != ' '; k++)
            ;
        if (k == 0)
            break;
        if (col > 0 && col + 1 + k > (size_t)width) {
            ed_sb_add(b, "\n");
            col = 0;
        }
        if (col == 0) {
            ed_sb_add(b, indent);
            col = in;
        } else {
            ed_sb_add(b, " ");
            col++;
        }
        ed_sb_mem(b, s, k);
        col += k;
        s += k;
        any = 1;
    }
    if (!any) {
        ed_sb_add(b, indent);
        ed_sb_add(b, "(none)");
    }
    ed_sb_add(b, "\n");
}
