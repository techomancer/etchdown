/*
 * tri.c - a face as triangles (see gops.h), for the exporters.
 *
 * The loops are projected onto the plane of the two axes the face's
 * normal is least along (dropping a coordinate: no rounding), turned so
 * the outer loop runs counterclockwise.  Each hole is joined to the
 * outline by a bridge: two copies of a segment from a hole vertex to a
 * vertex it can see.  Then ear clipping cuts off one triangle at a
 * time.  Every test is an exact orientation predicate.
 *
 * Only the face's own vertices are used, so two faces that share an
 * edge share it in the mesh too: a closed solid gives a closed mesh.
 */
#include <math.h>
#include "port/ed_port.h"
#include "math/pred.h"
#include "geom/gops.h"

typedef struct {
    double *p;          /* 2 a point */
    int    *ord;        /* loop k's i-th corner: point ord[off[k] + i] */
    int    *mp;         /* the joined polygon: point indices */
    int     nm, capm;
} tri;

#define CORNER(T, k, i) ((T)->ord[off[k] + (i) % len[k]])

static double orient(const tri *T, int a, int b, int c)
{
    return ed_orient2d(T->p + 2 * a, T->p + 2 * b, T->p + 2 * c);
}

static int same(const tri *T, int a, int b)
{
    return T->p[2 * a] == T->p[2 * b] && T->p[2 * a + 1] == T->p[2 * b + 1];
}

/* b is inside the corner at a (a0 before it, a1 after; the inside on
   the left), not along its sides (O'Rourke) */
static int in_cone(const tri *T, int a0, int a, int a1, int b)
{
    if (orient(T, a, a1, a0) >= 0.0)
        return orient(T, a, b, a0) > 0.0 && orient(T, b, a, a1) > 0.0;
    return !(orient(T, a, b, a1) >= 0.0 && orient(T, b, a, a0) >= 0.0);
}

static int on_seg(const tri *T, int a, int b, int c)  /* c collinear */
{
    const double *A = T->p + 2 * a, *B = T->p + 2 * b, *C = T->p + 2 * c;

    return ED_MIN(A[0], B[0]) <= C[0] && C[0] <= ED_MAX(A[0], B[0]) &&
           ED_MIN(A[1], B[1]) <= C[1] && C[1] <= ED_MAX(A[1], B[1]);
}

/* the closed segments a-b and c-d meet */
static int meet(const tri *T, int a, int b, int c, int d)
{
    double o1 = orient(T, a, b, c), o2 = orient(T, a, b, d);
    double o3 = orient(T, c, d, a), o4 = orient(T, c, d, b);

    if (((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) &&
        ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0)))
        return 1;
    return (o1 == 0.0 && on_seg(T, a, b, c)) ||
           (o2 == 0.0 && on_seg(T, a, b, d)) ||
           (o3 == 0.0 && on_seg(T, c, d, a)) ||
           (o4 == 0.0 && on_seg(T, c, d, b));
}

/* m-q crosses no edge of the polygon or of a hole still to join, but
   for the edges at m and q themselves */
static int clear(const tri *T, int m, int q, const int *len, const int *off,
                 const char *joined, int nl)
{
    int i, a, b, k;

    for (i = 0; i < T->nm; i++) {
        a = T->mp[i];
        b = T->mp[(i + 1) % T->nm];
        if (same(T, a, m) || same(T, b, m) || same(T, a, q) ||
            same(T, b, q))
            continue;
        if (meet(T, m, q, a, b))
            return 0;
    }
    for (k = 1; k < nl; k++) {
        if (joined[k])
            continue;
        for (i = 0; i < len[k]; i++) {
            a = CORNER(T, k, i);
            b = CORNER(T, k, i + 1);
            if (same(T, a, m) || same(T, b, m) || same(T, a, q) ||
                same(T, b, q))
                continue;
            if (meet(T, m, q, a, b))
                return 0;
        }
    }
    return 1;
}

static double dist2(const tri *T, int a, int b)
{
    double dx = T->p[2 * a] - T->p[2 * b];
    double dy = T->p[2 * a + 1] - T->p[2 * b + 1];

    return dx * dx + dy * dy;
}

/* join hole k: the bridge from its vertex mi to polygon position j */
static void bridge(tri *T, int k, int mi, int j, const int *len,
                   const int *off)
{
    int n = len[k] + 2, i;

    if (T->nm + n > T->capm) {
        T->capm = (T->nm + n) * 2;
        T->mp = (int *)ed_realloc(T->mp, (size_t)T->capm * sizeof(int));
    }
    for (i = T->nm - 1; i > j; i--)
        T->mp[i + n] = T->mp[i];
    for (i = 0; i <= len[k]; i++)
        T->mp[j + 1 + i] = CORNER(T, k, mi + i);
    T->mp[j + 1 + len[k] + 1] = T->mp[j];
    T->nm += n;
}

static void join_hole(tri *T, int k, const int *len, const int *off,
                      const char *joined, int nl)
{
    int i, j, m, best_m = -1, best_j = -1, h0, h1, p0, p1;
    double d, bd = -1.0;

    /* the nearest pair (hole vertex, polygon vertex) that can see each
       other; the nearest pair at all if none can (a damaged face) */
    for (i = 0; i < len[k]; i++) {
        m = CORNER(T, k, i);
        h0 = CORNER(T, k, i + len[k] - 1);
        h1 = CORNER(T, k, i + 1);
        for (j = 0; j < T->nm; j++) {
            d = dist2(T, m, T->mp[j]);
            if (bd >= 0.0 && d >= bd)
                continue;
            p0 = T->mp[(j + T->nm - 1) % T->nm];
            p1 = T->mp[(j + 1) % T->nm];
            if (same(T, m, T->mp[j]) ||
                !in_cone(T, p0, T->mp[j], p1, m) ||
                !in_cone(T, h0, m, h1, T->mp[j]) ||
                !clear(T, m, T->mp[j], len, off, joined, nl))
                continue;
            bd = d;
            best_m = i;
            best_j = j;
        }
    }
    if (best_m < 0)
        for (i = 0; i < len[k]; i++)
            for (j = 0; j < T->nm; j++) {
                d = dist2(T, CORNER(T, k, i), T->mp[j]);
                if (bd < 0.0 || d < bd) {
                    bd = d;
                    best_m = i;
                    best_j = j;
                }
            }
    bridge(T, k, best_m, best_j, len, off);
}

/* nothing of the polygon inside or on triangle a b c, but for copies
   of its own corners */
static int empty(const tri *T, const int *nx, int a, int b, int c)
{
    int k, q;

    for (k = nx[c]; k != a; k = nx[k]) {
        q = T->mp[k];
        if (same(T, q, T->mp[a]) || same(T, q, T->mp[b]) ||
            same(T, q, T->mp[c]))
            continue;
        if (orient(T, T->mp[a], T->mp[b], q) >= 0.0 &&
            orient(T, T->mp[b], T->mp[c], q) >= 0.0 &&
            orient(T, T->mp[c], T->mp[a], q) >= 0.0)
            return 0;
    }
    return 1;
}

static int clip(tri *T, int *t)
{
    int *nx, *pv, n = T->nm, i, k, nt = 0, stall = 0, best;
    double o, bo;

    nx = (int *)ed_malloc((size_t)n * sizeof(int));
    pv = (int *)ed_malloc((size_t)n * sizeof(int));
    for (k = 0; k < n; k++) {
        nx[k] = (k + 1) % n;
        pv[k] = (k + n - 1) % n;
    }
    i = 0;
    while (n > 3) {
        if (orient(T, T->mp[pv[i]], T->mp[i], T->mp[nx[i]]) > 0.0 &&
            empty(T, nx, pv[i], i, nx[i])) {
            stall = 0;
        } else if (++stall <= n) {
            i = nx[i];
            continue;
        } else {
            /* no ear (round-off can't happen; a damaged face can):
               the most convex corner, or any */
            best = i;
            bo = -1.0;
            for (k = nx[i]; ; k = nx[k]) {
                o = orient(T, T->mp[pv[k]], T->mp[k], T->mp[nx[k]]);
                if (o > bo) {
                    bo = o;
                    best = k;
                }
                if (k == i)
                    break;
            }
            i = best;
            stall = 0;
        }
        t[3 * nt] = T->mp[pv[i]];
        t[3 * nt + 1] = T->mp[i];
        t[3 * nt + 2] = T->mp[nx[i]];
        nt++;
        nx[pv[i]] = nx[i];
        pv[nx[i]] = pv[i];
        i = nx[i];
        n--;
    }
    t[3 * nt] = T->mp[pv[i]];
    t[3 * nt + 1] = T->mp[i];
    t[3 * nt + 2] = T->mp[nx[i]];
    nt++;
    ed_free(nx);
    ed_free(pv);
    return nt;
}

static double area(const tri *T, int off, int len)
{
    double a = 0.0;
    int i, j;

    for (i = 0; i < len; i++) {
        j = off + (i + 1) % len;
        a += T->p[2 * (off + i)] * T->p[2 * j + 1] -
             T->p[2 * j] * T->p[2 * (off + i) + 1];
    }
    return a;
}

int ed_g_tri(const ed_v3 *pts, const int *len, int nl, ed_v3 n, int *t)
{
    tri T;
    int *off, np = 0, i, k, ax, u, v, nt;
    char *joined;
    double c[3];

    if (nl < 1 || len[0] < 3)
        return 0;
    for (k = 0; k < nl; k++)
        np += len[k];
    T.p = (double *)ed_malloc((size_t)np * 2 * sizeof(double));
    T.ord = (int *)ed_malloc((size_t)np * sizeof(int));
    off = (int *)ed_malloc((size_t)nl * sizeof(int));
    joined = (char *)ed_calloc((size_t)nl, 1);
    ax = ed_g_dom(n);
    u = (ax + 1) % 3;
    v = (ax + 2) % 3;
    for (i = 0; i < np; i++) {
        c[0] = pts[i].x;
        c[1] = pts[i].y;
        c[2] = pts[i].z;
        T.p[2 * i] = c[u];
        T.p[2 * i + 1] = c[v];
    }
    for (np = 0, k = 0; k < nl; k++) {
        off[k] = np;
        np += len[k];
    }
    for (i = 0; i < np; i++)
        T.ord[i] = i;
    /* the outline counterclockwise: else mirror */
    if (area(&T, 0, len[0]) < 0.0)
        for (i = 0; i < np; i++)
            T.p[2 * i] = -T.p[2 * i];
    T.capm = np + 2 * nl;
    T.mp = (int *)ed_malloc((size_t)T.capm * sizeof(int));
    T.nm = len[0];
    for (i = 0; i < len[0]; i++)
        T.mp[i] = i;
    /* holes go clockwise (the face on their left too): else walk them
       backwards */
    for (k = 1; k < nl; k++)
        if (area(&T, off[k], len[k]) > 0.0)
            for (i = 0; i < len[k]; i++)
                T.ord[off[k] + i] = off[k] + len[k] - 1 - i;
    for (k = 1; k < nl; k++) {
        join_hole(&T, k, len, off, joined, nl);
        joined[k] = 1;
    }
    nt = clip(&T, t);
    ed_free(T.p);
    ed_free(T.ord);
    ed_free(T.mp);
    ed_free(off);
    ed_free(joined);
    return nt;
}
