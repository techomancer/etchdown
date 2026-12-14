/*
 * stlin.c - STL import (see stlin.h).  Binary: an 80-byte header, the
 * triangle count, then 50 bytes a triangle (normal, 3 corners, 2 spare
 * bytes), little-endian floats.  ASCII: "solid", then "vertex x y z"
 * lines, 3 a facet.  A binary file may start with "solid" too: its size
 * tells.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "io/stlin.h"

#define BIG 1e15                /* mm: past this, not a number to use */

static int finite9(const double *t)
{
    int i;

    for (i = 0; i < 9; i++)
        if (t[i] != t[i] || t[i] > BIG || t[i] < -BIG)
            return 0;
    return 1;
}

/* strtod, but "nan" and "inf" (any case, signed) read as a number too
   big to use, on every libc: older ones (HP-UX 9) don't know them */
static double num(const char *w, char **end)
{
    const char *q = w + (*w == '-' || *w == '+');

    if (ed_strcasecmp(q, "nan") == 0 || ed_strcasecmp(q, "inf") == 0 ||
        ed_strcasecmp(q, "infinity") == 0) {
        *end = (char *)w + strlen(w);
        return 2.0 * BIG;
    }
    return strtod(w, end);
}

static long binary(const ed_u8 *p, long n, double **tri)
{
    double *t;
    long i, k = 0;
    int j;

    t = (double *)ed_malloc((size_t)(n > 0 ? n : 1) * 9 * sizeof(double));
    for (i = 0; i < n; i++) {
        for (j = 0; j < 9; j++)
            t[k * 9 + j] = (double)ed_get_f32le(p + 84 + i * 50 + 12 +
                                                j * 4);
        if (finite9(t + k * 9))
            k++;
    }
    *tri = t;
    return k;
}

static int word(const char **pp, const char *end, char *w, size_t wsz)
{
    const char *p = *pp;
    size_t n = 0;

    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' ||
                       *p == '\n'))
        p++;
    if (p >= end)
        return 0;
    while (p < end && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (n + 1 < wsz)
            w[n++] = *p;
        p++;
    }
    w[n] = '\0';
    *pp = p;
    return 1;
}

static long ascii(const char *data, size_t len, double **tri, char *err,
                  size_t esz)
{
    const char *p = data, *end = data + len;
    char w[64], *e;
    double *t = NULL, v[9];
    long k = 0, cap = 0;
    int nv = 0, j;

    while (word(&p, end, w, sizeof w)) {
        if (strcmp(w, "vertex") != 0)
            continue;
        for (j = 0; j < 3; j++) {
            if (!word(&p, end, w, sizeof w)) {
                ed_snprintf(err, esz, "a vertex without 3 numbers");
                ed_free(t);
                return -1;
            }
            v[nv * 3 + j] = num(w, &e);
            if (e == w || *e != '\0') {
                ed_snprintf(err, esz, "\"%s\" is not a number", w);
                ed_free(t);
                return -1;
            }
        }
        if (++nv < 3)
            continue;
        nv = 0;
        if (!finite9(v))
            continue;
        if (k == cap) {
            cap = cap ? cap * 2 : 256;
            t = (double *)ed_realloc(t, (size_t)cap * 9 * sizeof(double));
        }
        memcpy(t + k * 9, v, sizeof v);
        k++;
    }
    if (t == NULL)
        t = (double *)ed_malloc(9 * sizeof(double));
    *tri = t;
    return k;
}

long ed_stl_parse(const char *data, size_t len, double **tri, char *err,
                  size_t esz)
{
    const ed_u8 *p = (const ed_u8 *)data;
    long n;

    *tri = NULL;
    err[0] = '\0';
    if (len >= 84) {
        n = (long)ed_get_u32le(p + 80);
        if (n >= 0 && (size_t)n <= (len - 84) / 50 &&
            84 + (size_t)n * 50 == len)
            return binary(p, n, tri);
    }
    if (len >= 5 && strncmp(data, "solid", 5) == 0)
        return ascii(data, len, tri, err, esz);
    if (len >= 84) {
        n = (long)ed_get_u32le(p + 80);
        if (n >= 0 && (size_t)n <= (len - 84) / 50)
            return binary(p, n, tri);   /* something after: ignored */
    }
    ed_snprintf(err, esz, "not an STL file");
    return -1;
}
