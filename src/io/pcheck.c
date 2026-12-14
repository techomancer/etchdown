/*
 * pcheck.c - is an export mesh good to 3D print (see pcheck.h).
 *
 * In order: points in one place become one point (as a slicer reads an
 * STL); duplicate triangles go (a pair that faces both ways cancels, as
 * where two parts touch); interior faces go; then the edges tell holes,
 * non-manifold edges and flipped faces, and join the triangles into
 * shapes.  Each shape is turned the way most of it faces.  Faces that
 * pass through each other mark their shapes as crossing.  Last, the
 * winding number of each closed shape, at points of the others, tells
 * which shape is inside which, and which overlap.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "io/pcheck.h"

#define SAMPLES 32          /* points of a shape tried against another */
#define FLAT    1e-6        /* 1 - cos of the angle between: one plane */
#define TINY    1e-12       /* mm2, twice the area of a triangle: none */

typedef struct {
    int a, b;               /* point ids, a < b */
    int t;                  /* the triangle */
    int d;                  /* 1: it runs from a to b */
} erec;

typedef struct {
    const ed_xmesh *x;
    double  tol;
    int     nt;
    double *q;              /* 3 per point id: where */
    int    *T;              /* 3 per triangle: point ids */
    double *nv;             /* 3 per triangle: its unit normal */
    double *ar;             /* triangle areas */
    ed_u8  *use;            /* 1: in the mesh the checks see */
    erec   *e;              /* the edges of the triangles asked for */
    int     ne;
    int    *up;             /* union-find, one per triangle */
} pctx;

static const float *s_key;  /* for qsort, which has no context */
static const int   *s_grp;
static const int   *s_tri;
static const double *s_bb;

/* ---- small things ---------------------------------------------------- */

static double dot3(const double *a, const double *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void sub3(const double *a, const double *b, double *r)
{
    r[0] = a[0] - b[0];
    r[1] = a[1] - b[1];
    r[2] = a[2] - b[2];
}

static void cross3(const double *a, const double *b, double *r)
{
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
}

static const double *P(const pctx *c, int t, int j)
{
    return c->q + 3 * c->T[3 * t + j];
}

static int root(int *up, int i)
{
    while (up[i] != i) {
        up[i] = up[up[i]];
        i = up[i];
    }
    return i;
}

static void join(int *up, int a, int b)
{
    a = root(up, a);
    b = root(up, b);
    if (a < b)
        up[b] = a;
    else if (b < a)
        up[a] = b;
}

static void uf_init(pctx *c)
{
    int t;

    for (t = 0; t < c->nt; t++)
        c->up[t] = t;
}

static int flat(const pctx *c, int s, int t)
{
    return dot3(c->nv + 3 * s, c->nv + 3 * t) > 1.0 - FLAT;
}

/* ---- edges ----------------------------------------------------------- */

static int ecmp(const void *pa, const void *pb)
{
    const erec *a = (const erec *)pa, *b = (const erec *)pb;

    if (a->a != b->a)
        return a->a < b->a ? -1 : 1;
    if (a->b != b->b)
        return a->b < b->b ? -1 : 1;
    return a->t < b->t ? -1 : a->t > b->t;
}

/* c->e: the edges of the triangles in mask, an edge's records together */
static void edges(pctx *c, const ed_u8 *mask)
{
    int t, j, u, v;
    erec *r;

    c->ne = 0;
    for (t = 0; t < c->nt; t++) {
        if (!mask[t])
            continue;
        for (j = 0; j < 3; j++) {
            u = c->T[3 * t + j];
            v = c->T[3 * t + (j + 1) % 3];
            r = &c->e[c->ne++];
            r->a = u < v ? u : v;
            r->b = u < v ? v : u;
            r->t = t;
            r->d = u < v;
        }
    }
    if (c->ne > 0)
        qsort(c->e, (size_t)c->ne, sizeof(erec), ecmp);
}

/* the end of the edge whose records start at i */
static int run(const pctx *c, int i)
{
    int j = i + 1;

    while (j < c->ne && c->e[j].a == c->e[i].a && c->e[j].b == c->e[i].b)
        j++;
    return j;
}

/* How many faces the triangles in mask make: runs in one plane joined at
   edges.  Uses c->e and c->up. */
static int faces(pctx *c, const ed_u8 *mask)
{
    int i, j, t, n = 0;

    edges(c, mask);
    uf_init(c);
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i == 2 && fabs(dot3(c->nv + 3 * c->e[i].t,
                                    c->nv + 3 * c->e[i + 1].t)) >
            1.0 - FLAT)
            join(c->up, c->e[i].t, c->e[i + 1].t);
    }
    for (t = 0; t < c->nt; t++)
        if (mask[t] && root(c->up, t) == t)
            n++;
    return n;
}

/* ---- points in one place --------------------------------------------- */

static int same(int a, int b)
{
    return s_grp[a] == s_grp[b] && s_key[3 * a] == s_key[3 * b] &&
           s_key[3 * a + 1] == s_key[3 * b + 1] &&
           s_key[3 * a + 2] == s_key[3 * b + 2];
}

static int pcmp(const void *pa, const void *pb)
{
    int a = *(const int *)pa, b = *(const int *)pb, k;

    if (s_grp[a] != s_grp[b])
        return s_grp[a] < s_grp[b] ? -1 : 1;
    for (k = 0; k < 3; k++)
        if (s_key[3 * a + k] != s_key[3 * b + k])
            return s_key[3 * a + k] < s_key[3 * b + k] ? -1 : 1;
    return a < b ? -1 : a > b;
}

/* c->q and c->T: a point id for each place (in float, as an STL keeps
   it).  Returns the duplicate vertices: places a shape has twice. */
static int ids(pctx *c, int merge)
{
    const ed_xmesh *x = c->x;
    int np = x->np, i, k, p, ob = 0, nid = 0, dup = 0;
    int *ord, *grp, *obj, *id;
    float *key;

    key = (float *)ed_malloc((size_t)np * 3 * sizeof(float));
    ord = (int *)ed_malloc((size_t)np * sizeof(int));
    grp = (int *)ed_malloc((size_t)np * sizeof(int));
    obj = (int *)ed_malloc((size_t)np * sizeof(int));
    id = (int *)ed_malloc((size_t)np * sizeof(int));
    for (i = 0; i < np; i++) {
        while (x->op != NULL && ob + 1 < x->nob && i >= x->op[ob + 1])
            ob++;
        obj[i] = ob;
        grp[i] = merge ? 0 : ob;
        for (k = 0; k < 3; k++)
            key[3 * i + k] = (float)x->p[3 * i + k];
        ord[i] = i;
    }
    s_key = key;
    s_grp = grp;
    qsort(ord, (size_t)np, sizeof(int), pcmp);
    c->q = (double *)ed_malloc((size_t)np * 3 * sizeof(double));
    for (i = 0; i < np; i++) {
        p = ord[i];
        if (i > 0 && same(ord[i - 1], p)) {
            id[p] = nid - 1;
            if (obj[ord[i - 1]] == obj[p])
                dup++;
            continue;
        }
        for (k = 0; k < 3; k++)
            c->q[3 * nid + k] = (double)key[3 * p + k];
        id[p] = nid++;
    }
    for (i = 0; i < 3 * c->nt; i++)
        c->T[i] = id[x->t[i]];
    ed_free(key);
    ed_free(ord);
    ed_free(grp);
    ed_free(obj);
    ed_free(id);
    return dup;
}

static void shape_tris(pctx *c)
{
    double u[3], v[3], n[3], l;
    int t, *T;

    for (t = 0; t < c->nt; t++) {
        T = c->T + 3 * t;
        sub3(P(c, t, 1), P(c, t, 0), u);
        sub3(P(c, t, 2), P(c, t, 0), v);
        cross3(u, v, n);
        l = sqrt(dot3(n, n));
        c->ar[t] = l / 2.0;
        c->use[t] = l > TINY && T[0] != T[1] && T[1] != T[2] &&
                    T[0] != T[2];
        if (l > 0.0)
            l = 1.0 / l;
        c->nv[3 * t] = n[0] * l;
        c->nv[3 * t + 1] = n[1] * l;
        c->nv[3 * t + 2] = n[2] * l;
    }
}

/* ---- duplicate faces ------------------------------------------------- */

static int tcmp(const void *pa, const void *pb)
{
    const int *a = s_tri + 4 * *(const int *)pa;
    const int *b = s_tri + 4 * *(const int *)pb;
    int k;

    for (k = 0; k < 3; k++)
        if (a[k] != b[k])
            return a[k] < b[k] ? -1 : 1;
    return 0;
}

/* Triangles with the same three points.  A pair that faces both ways
   goes: two parts touch there, and both faces are inside what prints
   (*touch gets them, as interior faces).  Copies that face one way are
   kept once.  Returns the duplicate faces. */
static int dup_faces(pctx *c, int *touch)
{
    int nt = c->nt, i, j, k, t, m = 0, pos, neg, keep, n;
    int *srt, *ord, *T;
    ed_u8 *rep, *two;

    srt = (int *)ed_malloc((size_t)nt * 4 * sizeof(int));
    ord = (int *)ed_malloc((size_t)nt * sizeof(int));
    rep = (ed_u8 *)ed_calloc((size_t)nt, 1);
    two = (ed_u8 *)ed_calloc((size_t)nt, 1);
    for (t = 0; t < nt; t++) {
        if (!c->use[t])
            continue;
        T = c->T + 3 * t;
        k = T[0] < T[1] ? (T[0] < T[2] ? 0 : 2) : (T[1] < T[2] ? 1 : 2);
        srt[4 * t] = T[k];
        srt[4 * t + 1] = T[(k + 1) % 3];
        srt[4 * t + 2] = T[(k + 2) % 3];
        srt[4 * t + 3] = srt[4 * t + 1] < srt[4 * t + 2];  /* the way */
        if (!srt[4 * t + 3]) {
            k = srt[4 * t + 1];
            srt[4 * t + 1] = srt[4 * t + 2];
            srt[4 * t + 2] = k;
        }
        ord[m++] = t;
    }
    s_tri = srt;
    if (m > 0)
        qsort(ord, (size_t)m, sizeof(int), tcmp);
    for (i = 0; i < m; i = j) {
        for (j = i + 1; j < m && tcmp(&ord[i], &ord[j]) == 0; j++)
            ;
        if (j - i < 2)
            continue;
        pos = neg = 0;
        for (k = i; k < j; k++)
            if (srt[4 * ord[k] + 3])
                pos++;
            else
                neg++;
        keep = -1;
        for (k = i; k < j; k++) {
            if (pos != neg && keep < 0 &&
                srt[4 * ord[k] + 3] == (pos > neg))
                keep = ord[k];
            else
                c->use[ord[k]] = 0;
        }
        if (pos > 0 && neg > 0)
            two[ord[i]] = 1;
        if (pos - neg > 1 || neg - pos > 1)
            rep[ord[i]] = 1;
    }
    n = faces(c, rep);
    *touch = 2 * faces(c, two);
    ed_free(srt);
    ed_free(ord);
    ed_free(rep);
    ed_free(two);
    return n;
}

/* ---- interior faces -------------------------------------------------- */

/* Faces each of whose edges is on 3 or more faces: walls inside.  They
   leave the mesh.  Returns how many. */
static int interior(pctx *c)
{
    int i, j, k, t, n = 0;
    ed_u8 *ok;

    edges(c, c->use);
    uf_init(c);
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i == 2 && c->e[i].d != c->e[i + 1].d &&
            flat(c, c->e[i].t, c->e[i + 1].t))
            join(c->up, c->e[i].t, c->e[i + 1].t);
    }
    ok = (ed_u8 *)ed_malloc((size_t)c->nt);
    memset(ok, 1, (size_t)c->nt);
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i == 2 && root(c->up, c->e[i].t) ==
            root(c->up, c->e[i + 1].t))
            continue;               /* inside one face */
        if (j - i < 3)
            for (k = i; k < j; k++)
                ok[root(c->up, c->e[k].t)] = 0;
    }
    for (t = 0; t < c->nt; t++)
        if (c->use[t] && root(c->up, t) == t && ok[t])
            n++;
    for (t = 0; t < c->nt; t++)
        if (c->use[t] && ok[root(c->up, t)])
            c->use[t] = 0;
    ed_free(ok);
    return n;
}

/* ---- shapes, and which way they face --------------------------------- */

/* Counts the edges into r; sh: each triangle's shape (a triangle);
   cl: 1 on a shape whose every edge is on two faces. */
static void topology(pctx *c, ed_pcheck *r, int *sh, ed_u8 *cl)
{
    int i, j, k, t;

    edges(c, c->use);
    uf_init(c);
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i == 1)
            r->n[ED_PC_OPEN]++;
        else if (j - i >= 3)
            r->n[ED_PC_NONMAN]++;
        for (k = i + 1; k < j; k++)
            join(c->up, c->e[i].t, c->e[k].t);
    }
    for (t = 0; t < c->nt; t++) {
        sh[t] = root(c->up, t);
        cl[t] = 1;
    }
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i != 2)
            cl[sh[c->e[i].t]] = 0;
    }
}

/* sg: +1 or -1 for each triangle, the way to read it so it faces as
   most of its shape does; fl: 1 where that is -1.  Uses c->e from
   topology(). */
static void orient(pctx *c, const int *sh, int *sg, ed_u8 *fl)
{
    int nt = c->nt, i, j, t, u, v, k, top, a, b;
    int *adj, *rel, *cnt, *o, *stk;
    double *keep, *turn;

    adj = (int *)ed_malloc((size_t)nt * 3 * sizeof(int));
    rel = (int *)ed_malloc((size_t)nt * 3 * sizeof(int));
    cnt = (int *)ed_calloc((size_t)nt, sizeof(int));
    o = (int *)ed_calloc((size_t)nt, sizeof(int));
    stk = (int *)ed_malloc((size_t)nt * sizeof(int));
    keep = (double *)ed_calloc((size_t)nt, sizeof(double));
    turn = (double *)ed_calloc((size_t)nt, sizeof(double));
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        a = c->e[i].t;
        b = c->e[i + 1 < c->ne ? i + 1 : i].t;
        if (j - i != 2 || a == b || cnt[a] > 2 || cnt[b] > 2)
            continue;
        k = c->e[i].d != c->e[i + 1].d ? 1 : -1;
        adj[3 * a + cnt[a]] = b;
        rel[3 * a + cnt[a]++] = k;
        adj[3 * b + cnt[b]] = a;
        rel[3 * b + cnt[b]++] = k;
    }
    for (t = 0; t < nt; t++) {
        if (!c->use[t] || o[t])
            continue;
        o[t] = 1;
        stk[0] = t;
        top = 1;
        while (top > 0) {
            u = stk[--top];
            if (o[u] > 0)
                keep[sh[u]] += c->ar[u];
            else
                turn[sh[u]] += c->ar[u];
            for (k = 0; k < cnt[u]; k++) {
                v = adj[3 * u + k];
                if (!o[v]) {
                    o[v] = o[u] * rel[3 * u + k];
                    stk[top++] = v;
                }
            }
        }
    }
    for (t = 0; t < nt; t++) {
        sg[t] = keep[sh[t]] >= turn[sh[t]] ? o[t] : -o[t];
        fl[t] = c->use[t] && sg[t] < 0;
    }
    ed_free(adj);
    ed_free(rel);
    ed_free(cnt);
    ed_free(o);
    ed_free(stk);
    ed_free(keep);
    ed_free(turn);
}

/* ---- faces that pass through each other ------------------------------ */

/* Does the segment p q pass through triangle t, clear of its plane at
   both ends, and inside it: clear of its edges, or on an edge inside a
   flat face (fe: 1 there, 3 a triangle)?  Touching is not passing. */
static int pierce(const pctx *c, const double *p, const double *q, int t,
                  const ed_u8 *fe)
{
    const double *n = c->nv + 3 * t, *a = P(c, t, 0);
    double u[3], w[3], x[3], y[3], s, dp, dq, d, l;
    int j;

    sub3(p, a, u);
    dp = dot3(n, u);
    sub3(q, a, u);
    dq = dot3(n, u);
    if (!((dp > c->tol && dq < -c->tol) || (dp < -c->tol && dq > c->tol)))
        return 0;
    s = dp / (dp - dq);
    for (j = 0; j < 3; j++)
        x[j] = p[j] + s * (q[j] - p[j]);
    for (j = 0; j < 3; j++) {
        sub3(P(c, t, (j + 1) % 3), P(c, t, j), u);
        sub3(x, P(c, t, j), w);
        cross3(u, w, y);
        d = dot3(n, y);
        l = c->tol * sqrt(dot3(u, u));
        if (d <= l && (d < -l || !fe[3 * t + j]))
            return 0;
    }
    return 1;
}

static int tri_cross(const pctx *c, int a, int b, const ed_u8 *fe)
{
    int j;

    for (j = 0; j < 3; j++)
        if (pierce(c, P(c, a, j), P(c, a, (j + 1) % 3), b, fe) ||
            pierce(c, P(c, b, j), P(c, b, (j + 1) % 3), a, fe))
            return 1;
    return 0;
}

/* fe: 1 on each edge (3 a triangle) inside a flat face, between two
   triangles in one plane */
static ed_u8 *flat_edges(pctx *c)
{
    ed_u8 *fe = (ed_u8 *)ed_calloc((size_t)c->nt * 3, 1);
    int i, j, k, t, h;

    edges(c, c->use);
    for (i = 0; i < c->ne; i = j) {
        j = run(c, i);
        if (j - i != 2 || c->e[i].d == c->e[i + 1].d ||
            !flat(c, c->e[i].t, c->e[i + 1].t))
            continue;
        for (h = i; h < j; h++) {
            t = c->e[h].t;
            for (k = 0; k < 3; k++)
                if (c->T[3 * t + k] != c->e[h].a &&
                    c->T[3 * t + k] != c->e[h].b)
                    fe[3 * t + (k + 1) % 3] = 1;
        }
    }
    return fe;
}

static int boxcmp(const void *pa, const void *pb)
{
    double a = s_bb[6 * *(const int *)pa], b = s_bb[6 * *(const int *)pb];

    return a < b ? -1 : a > b;
}

/* cross[s]: 1 on shapes with faces that pass through another face */
static void crossings(pctx *c, const int *sid, ed_u8 *cross)
{
    int nt = c->nt, m = 0, i, j, k, a, b, sh, *ord, *A, *B;
    double *bb, *v, tol = c->tol;
    ed_u8 *fe = flat_edges(c);

    ord = (int *)ed_malloc((size_t)nt * sizeof(int));
    bb = (double *)ed_malloc((size_t)nt * 6 * sizeof(double));
    for (a = 0; a < nt; a++) {
        if (!c->use[a])
            continue;
        ord[m++] = a;
        for (k = 0; k < 3; k++)
            bb[6 * a + k] = bb[6 * a + 3 + k] = P(c, a, 0)[k];
        for (j = 1; j < 3; j++)
            for (k = 0; k < 3; k++) {
                v = c->q + 3 * c->T[3 * a + j];
                if (v[k] < bb[6 * a + k])
                    bb[6 * a + k] = v[k];
                if (v[k] > bb[6 * a + 3 + k])
                    bb[6 * a + 3 + k] = v[k];
            }
    }
    s_bb = bb;
    if (m > 0)
        qsort(ord, (size_t)m, sizeof(int), boxcmp);
    for (i = 0; i < m; i++) {
        a = ord[i];
        for (j = i + 1; j < m && bb[6 * ord[j]] < bb[6 * a + 3] - tol;
             j++) {
            b = ord[j];
            if (bb[6 * b + 1] >= bb[6 * a + 4] - tol ||
                bb[6 * a + 1] >= bb[6 * b + 4] - tol ||
                bb[6 * b + 2] >= bb[6 * a + 5] - tol ||
                bb[6 * a + 2] >= bb[6 * b + 5] - tol)
                continue;
            if (cross[sid[a]] && cross[sid[b]])
                continue;
            A = c->T + 3 * a;
            B = c->T + 3 * b;
            sh = 0;
            for (k = 0; k < 3; k++)
                sh |= A[k] == B[0] || A[k] == B[1] || A[k] == B[2];
            if (!sh && tri_cross(c, a, b, fe))
                cross[sid[a]] = cross[sid[b]] = 1;
        }
    }
    ed_free(ord);
    ed_free(bb);
    ed_free(fe);
}

/* ---- which shape is inside which ------------------------------------- */

/* The winding number of triangles list[0 .. n-1] about p: the solid
   angle they make there over 4 pi (van Oosterom and Strackee). */
static double wind(const pctx *c, const int *list, int n, const int *sg,
                   const double *p)
{
    double a[3], b[3], d[3], bd[3], la, lb, ld, num, den, sum = 0.0;
    int k, t;

    for (k = 0; k < n; k++) {
        t = list[k];
        sub3(P(c, t, 0), p, a);
        sub3(P(c, t, 1), p, b);
        sub3(P(c, t, 2), p, d);
        la = sqrt(dot3(a, a));
        lb = sqrt(dot3(b, b));
        ld = sqrt(dot3(d, d));
        cross3(b, d, bd);
        num = dot3(a, bd);
        den = la * lb * ld + dot3(a, b) * ld + dot3(a, d) * lb +
              dot3(b, d) * la;
        sum += sg[t] * 2.0 * atan2(num, den);
    }
    return sum / (4.0 * 3.14159265358979323846);
}

static int in_box(const double *bx, const double *p, double tol)
{
    return p[0] >= bx[0] - tol && p[0] <= bx[3] + tol &&
           p[1] >= bx[1] - tol && p[1] <= bx[4] + tol &&
           p[2] >= bx[2] - tol && p[2] <= bx[5] + tol;
}

static void centroid(const pctx *c, int t, double *p)
{
    int k;

    for (k = 0; k < 3; k++)
        p[k] = (P(c, t, 0)[k] + P(c, t, 1)[k] + P(c, t, 2)[k]) / 3.0;
}

/* For closed shapes A and B: w[A] gets B's winding number where A is,
   if all of A is inside B; cross[] both if some of A is inside B and
   some not. */
static void nest(const pctx *c, const int *first, const int *list,
                 const double *box, const int *sg, int a, int b,
                 int *w, ed_u8 *cross)
{
    int k, m = 0, i = 0, stride, in = 0, out = 0, outside = 0, wr = 0;
    double p[3], x;

    for (k = first[a]; k < first[a + 1]; k++) {
        centroid(c, list[k], p);
        if (in_box(box + 6 * b, p, c->tol))
            m++;
        else
            outside = 1;
    }
    if (m == 0)
        return;
    stride = m / SAMPLES + 1;
    for (k = first[a]; k < first[a + 1]; k++) {
        centroid(c, list[k], p);
        if (!in_box(box + 6 * b, p, c->tol) || i++ % stride != 0)
            continue;
        x = wind(c, list + first[b], first[b + 1] - first[b], sg, p);
        if (fabs(x) > 0.75) {
            in++;
            wr = x > 0.0 ? 1 : -1;
        } else if (fabs(x) < 0.25) {
            out++;
        }
    }
    if (in > 0 && (out > 0 || outside))
        cross[a] = cross[b] = 1;
    else if (in > 0)
        w[a] += wr;
}

/* ---- the check ------------------------------------------------------- */

void ed_pc_check(const ed_xmesh *x, int merge, double tol, ed_pcheck *r)
{
    pctx c;
    int nt = x->nt, t, s, k, ns = 0, touch;
    int *sh, *sg, *sid, *smap, *first, *list, *w;
    ed_u8 *cl, *fl, *cross, *closed;
    double *vol, *box, a[3], b[3], n[3];

    memset(r, 0, sizeof *r);
    if (nt == 0 || x->np == 0)
        return;
    memset(&c, 0, sizeof c);
    c.x = x;
    c.tol = tol > 0.0 ? tol : 0.001;
    c.nt = nt;
    c.T = (int *)ed_malloc((size_t)nt * 3 * sizeof(int));
    c.nv = (double *)ed_malloc((size_t)nt * 3 * sizeof(double));
    c.ar = (double *)ed_malloc((size_t)nt * sizeof(double));
    c.use = (ed_u8 *)ed_malloc((size_t)nt);
    c.e = (erec *)ed_malloc((size_t)nt * 3 * sizeof(erec));
    c.up = (int *)ed_malloc((size_t)nt * sizeof(int));
    sh = (int *)ed_malloc((size_t)nt * sizeof(int));
    sg = (int *)ed_malloc((size_t)nt * sizeof(int));
    sid = (int *)ed_malloc((size_t)nt * sizeof(int));
    smap = (int *)ed_malloc((size_t)nt * sizeof(int));
    list = (int *)ed_malloc((size_t)nt * sizeof(int));
    cl = (ed_u8 *)ed_malloc((size_t)nt);
    fl = (ed_u8 *)ed_malloc((size_t)nt);

    r->n[ED_PC_DUPV] = ids(&c, merge);
    shape_tris(&c);
    r->n[ED_PC_DUPF] = dup_faces(&c, &touch);
    r->n[ED_PC_INTERIOR] = interior(&c) + touch;
    topology(&c, r, sh, cl);
    orient(&c, sh, sg, fl);

    /* shapes numbered 0 .. ns-1, their triangles together in list */
    for (t = 0; t < nt; t++)
        smap[t] = -1;
    for (t = 0; t < nt; t++)
        if (c.use[t] && smap[sh[t]] < 0)
            smap[sh[t]] = ns++;
    first = (int *)ed_calloc((size_t)ns + 2, sizeof(int));
    w = (int *)ed_calloc((size_t)ns + 1, sizeof(int));
    cross = (ed_u8 *)ed_calloc((size_t)ns + 1, 1);
    closed = (ed_u8 *)ed_calloc((size_t)ns + 1, 1);
    vol = (double *)ed_calloc((size_t)ns + 1, sizeof(double));
    box = (double *)ed_malloc(((size_t)ns + 1) * 6 * sizeof(double));
    for (t = 0; t < nt; t++)
        if (c.use[t]) {
            sid[t] = smap[sh[t]];
            closed[sid[t]] = cl[sh[t]];
            first[sid[t] + 2]++;
        }
    for (s = 0; s < ns; s++)
        first[s + 2] += first[s + 1];
    for (s = 0; s < ns; s++) {
        for (k = 0; k < 3; k++) {
            box[6 * s + k] = 1e300;
            box[6 * s + 3 + k] = -1e300;
        }
    }
    for (t = 0; t < nt; t++) {
        if (!c.use[t])
            continue;
        s = sid[t];
        list[first[s + 1]++] = t;
        cross3(P(&c, t, 1), P(&c, t, 2), n);
        vol[s] += sg[t] * dot3(P(&c, t, 0), n) / 6.0;
        for (k = 0; k < 9; k++) {
            if (P(&c, t, k / 3)[k % 3] < box[6 * s + k % 3])
                box[6 * s + k % 3] = P(&c, t, k / 3)[k % 3];
            if (P(&c, t, k / 3)[k % 3] > box[6 * s + 3 + k % 3])
                box[6 * s + 3 + k % 3] = P(&c, t, k / 3)[k % 3];
        }
    }
    r->n[ED_PC_FLIP] = faces(&c, fl);

    crossings(&c, sid, cross);
    for (s = 0; s < ns; s++)
        for (k = 0; k < ns; k++) {
            if (k == s || !closed[s] || !closed[k])
                continue;
            sub3(box + 6 * s + 3, box + 6 * k, a);
            sub3(box + 6 * k + 3, box + 6 * s, b);
            if (a[0] > tol && a[1] > tol && a[2] > tol &&
                b[0] > tol && b[1] > tol && b[2] > tol)
                nest(&c, first, list, box, sg, s, k, w, cross);
        }
    for (s = 0; s < ns; s++) {
        r->n[ED_PC_CROSS] += cross[s];
        r->closed += closed[s];
        if (!closed[s] || cross[s] || fabs(vol[s]) < TINY)
            continue;
        if (vol[s] > 0.0 && w[s] >= 1)
            r->n[ED_PC_NESTED]++;
        else if (vol[s] < 0.0 && w[s] <= 0)
            r->n[ED_PC_INOUT]++;
    }
    r->shapes = ns;
    for (k = 0; k < ED_PC_KINDS; k++)
        r->bad += r->n[k];

    ed_free(c.q);
    ed_free(c.T);
    ed_free(c.nv);
    ed_free(c.ar);
    ed_free(c.use);
    ed_free(c.e);
    ed_free(c.up);
    ed_free(sh);
    ed_free(sg);
    ed_free(sid);
    ed_free(smap);
    ed_free(list);
    ed_free(cl);
    ed_free(fl);
    ed_free(first);
    ed_free(w);
    ed_free(cross);
    ed_free(closed);
    ed_free(vol);
    ed_free(box);
}

void ed_pc_text(const ed_pcheck *r, char *buf, int size)
{
    static const char *const nm[ED_PC_KINDS] = {
        "open", "nonmanifold", "flipped", "insideout", "nested",
        "interior", "crossing", "dupvert", "dupface"
    };
    int k;
    char one[40];

    if (size <= 0)
        return;
    buf[0] = '\0';
    for (k = 0; k < ED_PC_KINDS; k++) {
        if (r->n[k] == 0)
            continue;
        ed_snprintf(one, sizeof one, "%s%s %d", buf[0] ? " " : "", nm[k],
                    r->n[k]);
        ed_strlcpy(buf + strlen(buf), one, (size_t)size - strlen(buf));
    }
    if (buf[0] == '\0')
        ed_strlcpy(buf, "none", (size_t)size);
}
