/* parse.c - the Measurements box parser (ARCHITECTURE 8.4). */
#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include "port/ed_port.h"
#include "doc/model.h"
#include "vcb/vcb.h"

typedef struct {
    const char *p;
    int units;
} lex;

static void ws(lex *L)
{
    while (*L->p == ' ' || *L->p == '\t')
        L->p++;
}

double ed_unit_mm(int units)
{
    switch (units) {
    case ED_UNIT_CM: return 10.0;
    case ED_UNIT_M:  return 1000.0;
    case ED_UNIT_IN: return 25.4;
    case ED_UNIT_FT: return 304.8;
    }
    return 1.0;
}

/* An unsigned decimal number; returns 0 if there is none. */
static int number(lex *L, double *out)
{
    const char *s = L->p;
    char buf[64];
    int n = 0, dot = 0;

    while ((isdigit((unsigned char)*s) || (*s == '.' && !dot)) && n < 60) {
        dot |= *s == '.';
        buf[n++] = *s++;
    }
    if (n == 0 || (n == 1 && buf[0] == '.'))
        return 0;
    buf[n] = '\0';
    *out = atof(buf);
    L->p = s;
    return 1;
}

/* "n/d" right after a number: a fraction only if digits follow */
static int fraction(lex *L, double *v)
{
    lex save = *L;
    double d;

    if (*L->p != '/')
        return 0;
    L->p++;
    if (!isdigit((unsigned char)*L->p) || !number(L, &d) || d == 0.0) {
        *L = save;
        return 0;
    }
    *v /= d;
    return 1;
}

static int word(lex *L, const char *w)
{
    size_t k = strlen(w), i;

    for (i = 0; i < k; i++)
        if (tolower((unsigned char)L->p[i]) != w[i])
            return 0;
    /* "m" must not eat the "m" of "mm" */
    if (isalpha((unsigned char)L->p[k]) && w[0] != '"')
        return 0;
    L->p += k;
    return 1;
}

/* A unit after a number: mm per unit, or 0 if none. */
static double unit(lex *L)
{
    ws(L);
    if (word(L, "mm")) return 1.0;
    if (word(L, "cm")) return 10.0;
    if (word(L, "m"))  return 1000.0;
    if (word(L, "in")) return 25.4;
    if (word(L, "ft")) return 304.8;
    if (*L->p == '"') {
        L->p++;
        return 25.4;
    }
    return 0.0;
}

/* One value (no list separators).  Returns 1, or 0 on a syntax error. */
static int value(lex *L, ed_vval *v)
{
    double x = 0.0, y, u, sign = 1.0;
    int has;

    memset(v, 0, sizeof *v);
    ws(L);
    if (*L->p == ',' || *L->p == '\0' || *L->p == ']' || *L->p == '>') {
        v->kind = ED_VV_NONE;
        return 1;
    }
    if (*L->p == '/' || *L->p == '*' || tolower((unsigned char)*L->p) == 'x') {
        int div = *L->p == '/';

        L->p++;
        ws(L);
        if (!number(L, &x))
            return 0;
        v->kind = div ? ED_VV_DIV : ED_VV_MULT;
        v->v = v->raw = x;
        return 1;
    }
    if (*L->p == '-' || *L->p == '+') {
        sign = *L->p == '-' ? -1.0 : 1.0;
        L->p++;
        ws(L);
    }
    has = number(L, &x);
    if (!has)
        return 0;
    fraction(L, &x);
    v->raw = sign * x;
    ws(L);

    /* suffixes that make it something other than a length */
    if (tolower((unsigned char)*L->p) == 's' &&
        !isalpha((unsigned char)L->p[1])) {
        L->p++;
        v->kind = ED_VV_SEGS;
        v->v = v->raw;
        return 1;
    }
    if (*L->p == '*' || (tolower((unsigned char)*L->p) == 'x' &&
                         !isalpha((unsigned char)L->p[1]))) {
        L->p++;
        v->kind = ED_VV_MULT;
        v->v = v->raw;
        return 1;
    }
    if (*L->p == '/') {                 /* "5/" divides */
        L->p++;
        v->kind = ED_VV_DIV;
        v->v = v->raw;
        return 1;
    }
    if (*L->p == ':') {
        L->p++;
        ws(L);
        if (!number(L, &y) || y == 0.0)
            return 0;
        v->kind = ED_VV_RATIO;
        v->v = v->raw / y;
        return 1;
    }
    if (word(L, "deg")) {
        v->kind = ED_VV_ANGLE;
        v->v = v->raw;
        return 1;
    }

    /* a length: feet-inches, a whole and a fraction, or number [unit] */
    v->kind = ED_VV_LEN;
    if (*L->p == '\'') {                /* 5'  5'6  5' 6"  5'6 1/2" */
        L->p++;
        x *= 12.0;
        ws(L);
        if (number(L, &y)) {
            if (!fraction(L, &y)) {
                lex save = *L;
                double f;

                ws(L);
                if (number(L, &f) && fraction(L, &f))
                    y += f;
                else
                    *L = save;
            }
            x += y;
            ws(L);
            if (*L->p == '"')
                L->p++;
        }
        v->unit = 1;
        v->v = sign * x * 25.4;
    } else {
        lex save = *L;
        double f;

        /* "1 1/2"": a whole number, a space, a fraction */
        if (number(L, &f) && fraction(L, &f)) {
            x += f;
            v->raw = sign * x;
        } else {
            *L = save;
        }
        u = unit(L);
        if (u > 0.0) {
            v->unit = 1;
            v->v = sign * x * u;
        } else {
            v->v = sign * x * ed_unit_mm(L->units);
        }
    }
    ws(L);
    if (tolower((unsigned char)*L->p) == 'r' &&
        !isalpha((unsigned char)L->p[1])) {
        L->p++;
        v->kind = ED_VV_RADIUS;
    }
    return 1;
}

int ed_vcb_parse(const char *s, int units, ed_vcb *out)
{
    lex L;
    char close = 0;

    memset(out, 0, sizeof *out);
    L.p = s;
    L.units = units;
    ws(&L);
    if (*L.p == '\0')
        return 0;
    if (*L.p == '[' || *L.p == '<') {
        out->kind = *L.p == '[' ? ED_VCB_ABS : ED_VCB_REL;
        close = *L.p == '[' ? ']' : '>';
        L.p++;
    }
    for (;;) {
        if (out->n == ED_VCB_MAX || !value(&L, &out->v[out->n]))
            return 0;
        out->n++;
        ws(&L);
        if (*L.p != ',')
            break;
        L.p++;
    }
    if (close) {
        if (*L.p != close || out->n != 3)
            return 0;
        L.p++;
        ws(&L);
    }
    return *L.p == '\0';
}
