/*
 * fquery.c - questions about faces and polygons: loops as point lists,
 * point in polygon, a point inside, area.  Polygons are tested in the
 * 2D projection that drops the dominant axis of their normal.
 */
#include <math.h>
#include <stdlib.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

static double cmp(ed_v3 p, int i)
{
    return i == 0 ? p.x : (i == 1 ? p.y : p.z);
}

int ed_g_dom(ed_v3 n)
{
    int ax = 0;

    if (fabs(n.y) > fabs(n.x))
        ax = 1;
    if (fabs(n.z) > fabs(cmp(n, ax)))
        ax = 2;
    return ax;
}

int ed_g_floops(ed_eset *s, ed_h f, ed_gloops *L)
{
    ed_h l, c0, c;
    int np = 0, nl = 0, k;

    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        np += ed_g_llen(s, l);
        nl++;
    }
    L->p = (ed_v3 *)ed_malloc((size_t)np * sizeof(ed_v3));
    L->v = (ed_h *)ed_malloc((size_t)np * sizeof(ed_h));
    L->e = (ed_h *)ed_malloc((size_t)np * sizeof(ed_h));
    L->len = (int *)ed_malloc((size_t)nl * sizeof(int));
    L->np = np;
    L->nl = nl;
    k = 0;
    nl = 0;
    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        L->len[nl] = 0;
        c0 = c = GL(l)->c;
        do {
            L->v[k] = ed_g_cfrom(s, c);
            L->p[k] = GV(L->v[k])->p;
            L->e[k] = GC(c)->e;
            k++;
            L->len[nl]++;
            c = GC(c)->n;
        } while (c != c0);
        nl++;
    }
    return L->nl;
}

void ed_g_lfree(ed_gloops *L)
{
    ed_free(L->p);
    ed_free(L->v);
    ed_free(L->e);
    ed_free(L->len);
    L->p = NULL;
    L->v = L->e = NULL;
    L->len = NULL;
    L->np = L->nl = 0;
}

int ed_g_pin(const ed_v3 *pts, int n, int ax, ed_v3 q)
{
    int u = (ax + 1) % 3, w = (ax + 2) % 3, i, j, in = 0;
    double ay, by, x, qx = cmp(q, u), qy = cmp(q, w);

    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        ay = cmp(pts[i], w);
        by = cmp(pts[j], w);
        if ((ay > qy) != (by > qy)) {
            x = cmp(pts[i], u) + (qy - ay) * (cmp(pts[j], u) -
                                              cmp(pts[i], u)) / (by - ay);
            if (x > qx)
                in ^= 1;
        }
    }
    return in;
}

static int dcmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;

    return x < y ? -1 : (x > y ? 1 : 0);
}

int ed_g_psample(const ed_v3 *pts, const int *len, int nl,
                 const ed_plane *pl, ed_v3 *out)
{
    int ax = ed_g_dom(pl->n), u = (ax + 1) % 3, w = (ax + 2) % 3;
    int np = 0, i, j, k, first, nx, ok = 0;
    double *ys, *xs, y, best, bx = 0.0, ay, by, c[3];

    for (i = 0; i < nl; i++)
        np += len[i];
    if (np < 3)
        return 0;
    ys = (double *)ed_malloc((size_t)np * sizeof(double));
    xs = (double *)ed_malloc((size_t)np * sizeof(double));
    for (i = 0; i < np; i++)
        ys[i] = cmp(pts[i], w);
    qsort(ys, (size_t)np, sizeof(double), dcmp);
    /* the widest gap between vertex rows: a row through the inside */
    best = 0.0;
    y = 0.0;
    for (i = 1; i < np; i++)
        if (ys[i] - ys[i - 1] > best) {
            best = ys[i] - ys[i - 1];
            y = 0.5 * (ys[i] + ys[i - 1]);
        }
    if (best <= 0.0)
        goto out;
    nx = 0;
    for (i = 0, first = 0; i < nl; first += len[i], i++)
        for (j = 0; j < len[i]; j++) {
            k = first + (j + 1) % len[i];
            ay = cmp(pts[first + j], w);
            by = cmp(pts[k], w);
            if ((ay > y) != (by > y))
                xs[nx++] = cmp(pts[first + j], u) + (y - ay) *
                           (cmp(pts[k], u) - cmp(pts[first + j], u)) /
                           (by - ay);
        }
    qsort(xs, (size_t)nx, sizeof(double), dcmp);
    best = 0.0;
    for (i = 0; i + 1 < nx; i += 2)
        if (xs[i + 1] - xs[i] > best) {
            best = xs[i + 1] - xs[i];
            bx = 0.5 * (xs[i] + xs[i + 1]);
        }
    if (best <= 0.0)
        goto out;
    /* back onto the plane */
    c[u] = bx;
    c[w] = y;
    c[ax] = -(pl->d + cmp(pl->n, u) * bx + cmp(pl->n, w) * y) /
            cmp(pl->n, ax);
    *out = ed_v3_make(c[0], c[1], c[2]);
    ok = 1;
out:
    ed_free(ys);
    ed_free(xs);
    return ok;
}

int ed_g_fsample(ed_eset *s, ed_h f, ed_v3 *out)
{
    ed_gloops L;
    int ok;

    ed_g_floops(s, f, &L);
    ok = ed_g_psample(L.p, L.len, L.nl, &GF(f)->pl, out);
    ed_g_lfree(&L);
    return ok;
}

int ed_g_fhas(ed_eset *s, ed_h f, ed_v3 q)
{
    ed_gloops L;
    int i, first, in = 0, ax = ed_g_dom(GF(f)->pl.n);

    ed_g_floops(s, f, &L);
    for (i = 0, first = 0; i < L.nl; first += L.len[i], i++)
        in ^= ed_g_pin(L.p + first, L.len[i], ax, q);
    ed_g_lfree(&L);
    return in;
}

/* Area of the face: the outer loop's minus the holes'. */
double ed_g_farea(ed_eset *s, ed_h f)
{
    ed_h l, c0, c;
    ed_v3 n = GF(f)->pl.n, a, o, sum;
    double area = 0.0;

    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        sum = ed_v3_make(0.0, 0.0, 0.0);
        c0 = c = GL(l)->c;
        o = GV(ed_g_cfrom(s, c0))->p;
        do {
            a = ed_v3_cross(ed_v3_sub(GV(ed_g_cfrom(s, c))->p, o),
                            ed_v3_sub(GV(ed_g_cto(s, c))->p, o));
            sum = ed_v3_add(sum, a);
            c = GC(c)->n;
        } while (c != c0);
        area += 0.5 * ed_v3_dot(sum, n);  /* holes run clockwise: < 0 */
    }
    return area;
}
