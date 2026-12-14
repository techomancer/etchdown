/*
 * facefind.c - face finding (ARCHITECTURE 4.6, UX_SPEC 9.1).
 *
 * For one plane, gather the edges that lie in it around the changed
 * edges: connected through the plane, plus every loop of every face in
 * the plane that they touch or that contains a new edge.  Build the
 * planar arrangement of those edges and decide, for each region:
 *   - inside an old face: it stays a face (that face is split, gets a
 *     hole, or merges with its neighbor);
 *   - new, and bounded by a new edge: a new face;
 *   - otherwise: no face.
 * An edge with the same region on both sides (a dangling edge, a bridge
 * to a hole) belongs to no loop; it stays as a loose edge on the face.
 * Old faces whose loops come out unchanged are kept as they are.
 *
 * Every topological decision is made in the plane's 2D projection that
 * drops the dominant axis of its normal.  That projection is exact, so
 * orient2d on it is exact as well (ARCHITECTURE 4.4).
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/pred.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

#define PARALLEL 1e-9           /* 1 - |cos| for parallel normals */

typedef struct {
    ed_h *a;
    int   n, cap;
} hvec;

typedef struct {
    ed_h e, from, to;
} dedge;

typedef struct {                /* a simple loop of the arrangement */
    int    first, len;          /* half-edges lh[first .. first+len-1] */
    double area;                /* > 0: counterclockwise */
    int    cyc;
    int    hole_of;             /* CW loop: its region (a CCW loop), -1 */
} aloop;

typedef struct {
    ed_eset *s;
    ed_plane pl;
    int      ax, flip;          /* the projection */
    double   tol;
    hvec     ed, fa;            /* involved edges and faces */
    int     *eix;               /* per edge: index in ed + 1; -1 = left out */
    ed_u8   *fmk, *seed;        /* per face: involved; per edge: a seed */
    int     *vloc;              /* per vertex: local index + 1 */
    hvec     vh;                /* local index -> vertex */
    double  *xy;
    int      capxy;
    int     *hfrom, *act, *rot, *rstart, *rdeg, *pos, *nxt, *cyc, *cnt;
    int     *lh, nlh;
    aloop   *lp;
    int      nlp, caplp;
    hvec     made;              /* faces made by this pass */
} arr;

static void hpush(hvec *v, ed_h h)
{
    if (v->n == v->cap) {
        v->cap = v->cap ? 2 * v->cap : 32;
        v->a = (ed_h *)ed_realloc(v->a, (size_t)v->cap * sizeof(ed_h));
    }
    v->a[v->n++] = h;
}

/* ---- projection ----------------------------------------------------- */

static double comp(ed_v3 p, int i)
{
    return i == 0 ? p.x : (i == 1 ? p.y : p.z);
}

static void p2(const arr *A, ed_v3 p, double *o)
{
    int u = (A->ax + 1) % 3, v = (A->ax + 2) % 3, t;

    if (A->flip) {
        t = u;
        u = v;
        v = t;
    }
    o[0] = comp(p, u);
    o[1] = comp(p, v);
}

static void setproj(arr *A, const ed_plane *pl)
{
    double x = fabs(pl->n.x), y = fabs(pl->n.y), z = fabs(pl->n.z);

    A->pl = *pl;
    if (z >= x && z >= y) {
        A->ax = 2;
        A->flip = pl->n.z < 0.0;
    } else if (x >= y) {
        A->ax = 0;
        A->flip = pl->n.x < 0.0;
    } else {
        A->ax = 1;
        A->flip = pl->n.y < 0.0;
    }
}

/* ---- what lies in the plane ----------------------------------------- */

static int on_plane(const arr *A, ed_h v)
{
    ed_eset *s = A->s;

    return fabs(ed_plane_dist(&A->pl, GV(v)->p)) < A->tol;
}

static int edge_in(const arr *A, ed_h e)
{
    ed_eset *s = A->s;

    return on_plane(A, GE(e)->v[0]) && on_plane(A, GE(e)->v[1]);
}

static int face_in(const arr *A, ed_h f)
{
    ed_eset *s = A->s;
    ed_h l = GF(f)->l, c0 = GL(l)->c, c = c0;

    if (1.0 - fabs(ed_v3_dot(GF(f)->pl.n, A->pl.n)) > PARALLEL)
        return 0;
    do {
        if (!on_plane(A, ed_g_cfrom(s, c)))
            return 0;
        c = GC(c)->n;
    } while (c != c0);
    return 1;
}

/* Is the 2D point q inside face f?  Crossing number over all its loops;
   q is never on f's boundary here. */
static int face_has(const arr *A, ed_h f, const double *q)
{
    ed_eset *s = A->s;
    ed_h l, c0, c;
    double a[2], b[2], x;
    int in = 0;

    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            p2(A, GV(ed_g_cfrom(s, c))->p, a);
            p2(A, GV(ed_g_cto(s, c))->p, b);
            if ((a[1] > q[1]) != (b[1] > q[1])) {
                x = a[0] + (q[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                if (x > q[0])
                    in ^= 1;
            }
            c = GC(c)->n;
        } while (c != c0);
    }
    return in;
}

static void add_edge(arr *A, ed_h e)
{
    if (A->eix[e] != 0)
        return;
    hpush(&A->ed, e);
    A->eix[e] = A->ed.n;
}

static void add_face(arr *A, ed_h f)
{
    ed_eset *s = A->s;
    ed_h l, c0, c;

    if (A->fmk[f])
        return;
    A->fmk[f] = 1;
    hpush(&A->fa, f);
    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            add_edge(A, GC(c)->e);
            c = GC(c)->n;
        } while (c != c0);
    }
}

static void collect(arr *A, const ed_h *seeds, int ns, const ed_h *ff,
                    int nff)
{
    ed_eset *s = A->s;
    ed_h e, e0, e2, v, c0, c, f;
    ed_v3 mid;
    double q[2];
    int i, k, j, nf = ED_GN(s, ED_GF);

    for (i = 0; i < ns; i++) {
        A->seed[seeds[i]] = 1;
        add_edge(A, seeds[i]);
    }
    for (i = 0; i < nff; i++)
        add_face(A, ff[i]);
    /* faces in the plane that a new edge lies on */
    for (i = 0; ns > 0 && i < nf; i++) {
        f = (ed_h)i;
        if (!ed_g_alive(s, ED_GF, f) || A->fmk[f] || !face_in(A, f))
            continue;
        for (j = 0; j < ns; j++) {
            e = seeds[j];
            mid = ed_v3_lerp(GV(GE(e)->v[0])->p, GV(GE(e)->v[1])->p, 0.5);
            p2(A, mid, q);
            if (face_has(A, f, q)) {
                add_face(A, f);
                break;
            }
        }
    }
    /* everything connected through the plane, and the faces it touches */
    for (i = 0; i < A->ed.n; i++) {
        e = A->ed.a[i];
        for (k = 0; k < 2; k++) {
            v = GE(e)->v[k];
            e0 = e2 = GV(v)->e;
            do {
                if (A->eix[e2] == 0 && edge_in(A, e2))
                    add_edge(A, e2);
                e2 = ed_g_dnext(s, e2, v);
            } while (e2 != e0);
        }
        c0 = c = GE(e)->c;
        if (c0 == 0)
            continue;
        do {
            f = ed_g_cface(s, c);
            if (!A->fmk[f] && face_in(A, f))
                add_face(A, f);
            c = GC(c)->rn;
        } while (c != c0);
    }
}

/* ---- the arrangement ------------------------------------------------ */

static void locals(arr *A)
{
    ed_eset *s = A->s;
    int i, k, ne = A->ed.n;
    ed_h v;

    A->hfrom = (int *)ed_malloc((size_t)(2 * ne + 1) * sizeof(int));
    for (i = 0; i < ne; i++)
        for (k = 0; k < 2; k++) {
            v = GE(A->ed.a[i])->v[k];
            if (A->vloc[v] == 0) {
                hpush(&A->vh, v);
                A->vloc[v] = A->vh.n;
                if (2 * A->vh.n > A->capxy) {
                    A->capxy = A->capxy ? 2 * A->capxy : 64;
                    while (A->capxy < 2 * A->vh.n)
                        A->capxy *= 2;
                    A->xy = (double *)ed_realloc(A->xy,
                                (size_t)A->capxy * sizeof(double));
                }
                p2(A, GV(v)->p, &A->xy[2 * (A->vh.n - 1)]);
            }
            A->hfrom[2 * i + k] = A->vloc[v] - 1;
        }
}

#define FROM(A, h) (&(A)->xy[2 * (A)->hfrom[h]])
#define TO(A, h)   (&(A)->xy[2 * (A)->hfrom[(h) ^ 1]])

/* 0 for directions in [0, pi), 1 for [pi, 2 pi): exact comparisons */
static int half(const double *o, const double *b)
{
    return (b[1] > o[1] || (b[1] == o[1] && b[0] > o[0])) ? 0 : 1;
}

/* Does outgoing half-edge h1 come before h2, counterclockwise from +x? */
static int before(const arr *A, int h1, int h2)
{
    const double *o = FROM(A, h1), *b1 = TO(A, h1), *b2 = TO(A, h2);
    int s1 = half(o, b1), s2 = half(o, b2);
    double r;

    if (s1 != s2)
        return s1 < s2;
    r = ed_orient2d(o, b1, b2);
    if (r != 0.0)
        return r > 0.0;
    return h1 < h2;             /* overlapping edges: never valid */
}

static void rotation(arr *A)
{
    int nv = A->vh.n, ne = A->ed.n, i, h, v, k, j, t, b;

    memset(A->rdeg, 0, (size_t)nv * sizeof(int));
    for (i = 0; i < ne; i++)
        if (A->act[i]) {
            A->rdeg[A->hfrom[2 * i]]++;
            A->rdeg[A->hfrom[2 * i + 1]]++;
        }
    for (v = 0, k = 0; v < nv; v++) {
        A->rstart[v] = k;
        k += A->rdeg[v];
        A->cnt[v] = 0;
    }
    for (h = 0; h < 2 * ne; h++)
        if (A->act[h >> 1]) {
            v = A->hfrom[h];
            A->rot[A->rstart[v] + A->cnt[v]++] = h;
        }
    for (v = 0; v < nv; v++) {
        b = A->rstart[v];
        for (j = 1; j < A->rdeg[v]; j++) {      /* insertion sort */
            t = A->rot[b + j];
            for (k = j - 1; k >= 0 && before(A, t, A->rot[b + k]); k--)
                A->rot[b + k + 1] = A->rot[b + k];
            A->rot[b + k + 1] = t;
        }
        for (j = 0; j < A->rdeg[v]; j++)
            A->pos[A->rot[b + j]] = j;
    }
}

/* The face to the left of h continues with the outgoing half-edge just
   clockwise of h's twin.  Returns the number of cycles. */
static int cycles(arr *A)
{
    int ne = A->ed.n, h, g, v, d, n = 0, guard;

    for (h = 0; h < 2 * ne; h++) {
        A->cyc[h] = -1;
        if (!A->act[h >> 1])
            continue;
        v = A->hfrom[h ^ 1];
        d = A->rdeg[v];
        A->nxt[h] = A->rot[A->rstart[v] + (A->pos[h ^ 1] + d - 1) % d];
    }
    for (h = 0; h < 2 * ne; h++) {
        if (!A->act[h >> 1] || A->cyc[h] >= 0)
            continue;
        g = h;
        guard = 0;
        do {
            A->cyc[g] = n;
            g = A->nxt[g];
        } while (g != h && ++guard <= 2 * ne);
        n++;
    }
    return n;
}

static void emit(arr *A, const int *stk, int k, int n, int cyc)
{
    aloop *L;
    const double *o, *a, *b;
    double area = 0.0;
    int j;

    if (A->nlp == A->caplp) {
        A->caplp = A->caplp ? 2 * A->caplp : 16;
        A->lp = (aloop *)ed_realloc(A->lp, (size_t)A->caplp * sizeof(aloop));
    }
    L = &A->lp[A->nlp++];
    L->first = A->nlh;
    L->len = n - k;
    L->cyc = cyc;
    L->hole_of = -1;
    o = FROM(A, stk[k]);
    for (j = k; j < n; j++) {
        A->lh[A->nlh++] = stk[j];
        a = FROM(A, stk[j]);
        b = TO(A, stk[j]);
        area += (a[0] - o[0]) * (b[1] - o[1]) - (b[0] - o[0]) * (a[1] - o[1]);
    }
    L->area = 0.5 * area;
}

/* Split every cycle into simple loops at its repeated vertices. */
static void loops(arr *A, int ncyc)
{
    int ne = A->ed.n, h, c, g, v, k, j, n;
    int *start = (int *)ed_malloc((size_t)(ncyc + 1) * sizeof(int));
    int *stk = (int *)ed_malloc((size_t)(2 * ne + 1) * sizeof(int));
    int *spos = (int *)ed_calloc((size_t)A->vh.n + 1, sizeof(int));

    A->lh = (int *)ed_malloc((size_t)(2 * ne + 1) * sizeof(int));
    for (c = 0; c < ncyc; c++)
        start[c] = -1;
    for (h = 0; h < 2 * ne; h++)
        if (A->act[h >> 1] && start[A->cyc[h]] < 0)
            start[A->cyc[h]] = h;
    for (c = 0; c < ncyc; c++) {
        if (start[c] < 0)
            continue;
        n = 0;
        g = start[c];
        do {
            v = A->hfrom[g];
            if (spos[v]) {
                k = spos[v] - 1;
                emit(A, stk, k, n, c);
                for (j = k; j < n; j++)
                    spos[A->hfrom[stk[j]]] = 0;
                n = k;
            }
            stk[n] = g;
            spos[v] = ++n;
            g = A->nxt[g];
        } while (g != start[c] && n < 2 * ne);
        if (n > 0)
            emit(A, stk, 0, n, c);
        for (j = 0; j < n; j++)
            spos[A->hfrom[stk[j]]] = 0;
    }
    ed_free(start);
    ed_free(stk);
    ed_free(spos);
}

/* Exact crossing-number test of a local vertex against a loop; q must
   not be on the loop. */
static int loop_has(const arr *A, const aloop *L, const double *q)
{
    const double *a, *b;
    double o;
    int j, in = 0;

    for (j = 0; j < L->len; j++) {
        a = FROM(A, A->lh[L->first + j]);
        b = TO(A, A->lh[L->first + j]);
        if ((a[1] > q[1]) != (b[1] > q[1])) {
            o = ed_orient2d(a, b, q);
            if (b[1] > a[1] ? o > 0.0 : o < 0.0)
                in ^= 1;
        }
    }
    return in;
}

static int loop_has_vert(const arr *A, const aloop *L, int v)
{
    int j;

    for (j = 0; j < L->len; j++)
        if (A->hfrom[A->lh[L->first + j]] == v)
            return 1;
    return 0;
}

static void holes(arr *A, double tiny)
{
    int i, j, nccw, best, v;
    double ba;
    aloop *H, *L;

    for (i = 0; i < A->nlp; i++) {
        H = &A->lp[i];
        if (H->area >= -tiny)
            continue;
        /* a hole touching its region's outer loop is in the same cycle */
        nccw = 0;
        best = -1;
        for (j = 0; j < A->nlp; j++)
            if (A->lp[j].cyc == H->cyc && A->lp[j].area > tiny) {
                nccw++;
                best = j;
            }
        if (nccw == 1) {
            H->hole_of = best;
            continue;
        }
        /* else: the smallest counterclockwise loop around it */
        v = A->hfrom[A->lh[H->first]];
        best = -1;
        ba = 0.0;
        for (j = 0; j < A->nlp; j++) {
            L = &A->lp[j];
            if (L->area <= tiny || loop_has_vert(A, L, v))
                continue;
            if (loop_has(A, L, &A->xy[2 * v]) &&
                (best < 0 || L->area < ba)) {
                best = j;
                ba = L->area;
            }
        }
        H->hole_of = best;
    }
}

/* A point well inside region r (its CCW loop and holes): the middle of
   the widest span along a horizontal line between vertex heights. */
static int sample(const arr *A, int r, double *q)
{
    double *ys, *xs, y0 = 0.0, gap = -1.0, w = -1.0, x;
    const double *a, *b;
    int i, j, k, ny = 0, nx = 0, ok = 0;
    const aloop *L;

    ys = (double *)ed_malloc((size_t)(A->nlh + 1) * sizeof(double));
    xs = (double *)ed_malloc((size_t)(A->nlh + 1) * sizeof(double));
    for (i = 0; i < A->nlp; i++) {
        L = &A->lp[i];
        if (i != r && L->hole_of != r)
            continue;
        for (j = 0; j < L->len; j++)
            ys[ny++] = FROM(A, A->lh[L->first + j])[1];
    }
    for (i = 1; i < ny; i++) {                  /* sort */
        x = ys[i];
        for (k = i - 1; k >= 0 && ys[k] > x; k--)
            ys[k + 1] = ys[k];
        ys[k + 1] = x;
    }
    for (i = 1; i < ny; i++)
        if (ys[i] - ys[i - 1] > gap) {
            gap = ys[i] - ys[i - 1];
            y0 = 0.5 * (ys[i] + ys[i - 1]);
        }
    if (gap > 0.0) {
        for (i = 0; i < A->nlp; i++) {
            L = &A->lp[i];
            if (i != r && L->hole_of != r)
                continue;
            for (j = 0; j < L->len; j++) {
                a = FROM(A, A->lh[L->first + j]);
                b = TO(A, A->lh[L->first + j]);
                if ((a[1] > y0) != (b[1] > y0))
                    xs[nx++] = a[0] + (y0 - a[1]) * (b[0] - a[0]) /
                               (b[1] - a[1]);
            }
        }
        for (i = 1; i < nx; i++) {
            x = xs[i];
            for (k = i - 1; k >= 0 && xs[k] > x; k--)
                xs[k + 1] = xs[k];
            xs[k + 1] = x;
        }
        for (i = 0; i + 1 < nx; i += 2)
            if (xs[i + 1] - xs[i] > w) {
                w = xs[i + 1] - xs[i];
                q[0] = 0.5 * (xs[i] + xs[i + 1]);
                q[1] = y0;
                ok = 1;
            }
    }
    ed_free(ys);
    ed_free(xs);
    return ok;
}

/* ---- deciding and building faces ------------------------------------ */

static int fsign(const arr *A, ed_h f)
{
    ed_eset *s = A->s;

    return ed_v3_dot(GF(f)->pl.n, A->pl.n) > 0.0 ? 1 : -1;
}

/* Does old face f (sign sg) have exactly the loops of region r? */
static int same(const arr *A, ed_h f, int sg, int r, const int *hreg,
                int nhe)
{
    ed_eset *s = A->s;
    ed_h l, c0, c;
    int i, h, n = 0;

    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            i = A->eix[GC(c)->e] - 1;
            if (i < 0 || !A->act[i])
                return 0;
            h = A->hfrom[2 * i] == A->vloc[ed_g_cfrom(s, c)] - 1 ?
                2 * i : 2 * i + 1;
            if (sg < 0)
                h ^= 1;
            if (hreg[h] != r)
                return 0;
            n++;
            c = GC(c)->n;
        } while (c != c0);
    }
    return n == nhe;
}

/* Orientation of a new lone face: +1 along the plane's normal, -1 not. */
static int newsign(const arr *A, int r, const ed_gopt *o)
{
    ed_eset *s = A->s;
    const aloop *L;
    ed_h e, c0, c, from, g;
    ed_v3 q;
    int i, j, h;

    /* match a neighbor face across a boundary edge (consistent solid) */
    for (i = 0; i < A->nlp; i++) {
        L = &A->lp[i];
        if (i != r && L->hole_of != r)
            continue;
        for (j = 0; j < L->len; j++) {
            h = A->lh[L->first + j];
            e = A->ed.a[h >> 1];
            from = A->vh.a[A->hfrom[h]];
            c0 = c = GE(e)->c;
            if (c0 == 0)
                continue;
            do {
                g = ed_g_cface(s, c);
                if (!A->fmk[g] && !face_in(A, g))
                    return ed_g_cfrom(s, c) == from ? -1 : 1;
                c = GC(c)->rn;
            } while (c != c0);
        }
    }
    /* on the ground the back face looks up, as in SketchUp */
    if (1.0 - fabs(A->pl.n.z) < PARALLEL && fabs(A->pl.d) < A->tol)
        return A->pl.n.z > 0.0 ? -1 : 1;
    if (o != NULL && o->has_eye) {
        q = GV(A->vh.a[A->hfrom[A->lh[A->lp[r].first]]])->p;
        return ed_v3_dot(A->pl.n, ed_v3_sub(o->eye, q)) >= 0.0 ? 1 : -1;
    }
    return 1;
}

static void dpush(dedge **d, int *n, int *cap, ed_h e, ed_h from, ed_h to)
{
    if (*n == *cap) {
        *cap = *cap ? 2 * *cap : 64;
        *d = (dedge *)ed_realloc(*d, (size_t)*cap * sizeof(dedge));
    }
    (*d)[*n].e = e;
    (*d)[*n].from = from;
    (*d)[*n].to = to;
    (*n)++;
}

/* Faces in the plane that are not involved but lie inside region r:
   islands, which become holes of a new face.  Returns how many. */
static int islands(arr *A, int r, dedge **d, int *nd, int *capd,
                   int *len, int maxl)
{
    ed_eset *s = A->s;
    int i, j, k, n = 0, nf = ED_GN(s, ED_GF), in, ok;
    ed_h f, c0, c, *cand = NULL, l;
    int nc = 0, capc = 0;
    double q[2], a[2], b[2], x;
    const aloop *L;

    for (i = 1; i < nf; i++) {
        f = (ed_h)i;
        if (!ed_g_alive(s, ED_GF, f) || A->fmk[f] || !face_in(A, f))
            continue;
        for (j = 0; j < A->made.n && A->made.a[j] != f; j++)
            ;
        if (j < A->made.n)
            continue;
        p2(A, GV(ed_g_cfrom(s, GL(GF(f)->l)->c))->p, q);
        ok = 1;
        for (j = 0; j < A->nlp && ok; j++) {
            L = &A->lp[j];
            if (j == r)
                ok = loop_has(A, L, q);
            else if (L->hole_of == r && loop_has(A, L, q))
                ok = 0;
        }
        if (!ok)
            continue;
        if (nc == capc) {
            capc = capc ? 2 * capc : 8;
            cand = (ed_h *)ed_realloc(cand, (size_t)capc * sizeof(ed_h));
        }
        cand[nc++] = f;
    }
    for (i = 0; i < nc; i++) {
        /* skip islands inside another island's outer loop */
        p2(A, GV(ed_g_cfrom(s, GL(GF(cand[i])->l)->c))->p, q);
        ok = 1;
        for (k = 0; k < nc && ok; k++) {
            if (k == i)
                continue;
            in = 0;
            c0 = c = GL(GF(cand[k])->l)->c;
            do {
                p2(A, GV(ed_g_cfrom(s, c))->p, a);
                p2(A, GV(ed_g_cto(s, c))->p, b);
                if ((a[1] > q[1]) != (b[1] > q[1])) {
                    x = a[0] + (q[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                    if (x > q[0])
                        in ^= 1;
                }
                c = GC(c)->n;
            } while (c != c0);
            if (in)
                ok = 0;
        }
        if (!ok || n >= maxl)
            continue;
        /* its outer loop, clockwise in the plane's frame */
        l = GF(cand[i])->l;
        len[n] = ed_g_llen(s, l);
        c0 = c = GL(l)->c;
        if (fsign(A, cand[i]) > 0) {
            c = GC(c0)->p;
            for (j = 0; j < len[n]; j++, c = GC(c)->p)
                dpush(d, nd, capd, GC(c)->e, ed_g_cto(s, c),
                      ed_g_cfrom(s, c));
        } else {
            for (j = 0; j < len[n]; j++, c = GC(c)->n)
                dpush(d, nd, capd, GC(c)->e, ed_g_cfrom(s, c),
                      ed_g_cto(s, c));
        }
        n++;
    }
    ed_free(cand);
    return n;
}

static int planar(const arr *A, const ed_plane *pl, const dedge *d, int n)
{
    ed_eset *s = A->s;
    int i;

    for (i = 0; i < n; i++)
        if (fabs(ed_plane_dist(pl, GV(d[i].from)->p)) >= A->tol)
            return 0;
    return 1;
}

/* Newell's normal of the first loop of d (n0 coedges). */
static ed_v3 newell(const arr *A, const dedge *d, int n0)
{
    ed_eset *s = A->s;
    ed_v3 n = ed_v3_make(0.0, 0.0, 0.0), a, b, o;
    int i;

    o = GV(d[0].from)->p;
    for (i = 0; i < n0; i++) {
        a = ed_v3_sub(GV(d[i].from)->p, o);
        b = ed_v3_sub(GV(d[i].to)->p, o);
        n = ed_v3_add(n, ed_v3_cross(a, b));
    }
    return ed_v3_norm(n);
}

/* Make the face for region r.  With a parent (an old face, already
   deleted) psg, ppl and mat are its sign, plane and material; without,
   ppl is a coplanar old face's plane to share, or NULL. */
static int build(arr *A, int r, int haspar, int psg, const ed_plane *ppl,
                 ed_u32 mat, const ed_gopt *o)
{
    ed_eset *s = A->s;
    dedge *d = NULL, t;
    int nd = 0, capd = 0, len[256], nl = 0, i, j, k, h, sg, first, ok;
    ed_h *ce = NULL, f;
    ed_u8 *rev = NULL;
    ed_plane pl;
    ed_v3 n;
    const aloop *L;

    /* loops in the plane's frame: the region's, then its holes */
    for (k = -1; k < A->nlp && nl < 255; k++) {
        if (k == -1)
            L = &A->lp[r];
        else if (A->lp[k].hole_of == r)
            L = &A->lp[k];
        else
            continue;
        for (j = 0; j < L->len; j++) {
            h = A->lh[L->first + j];
            dpush(&d, &nd, &capd, A->ed.a[h >> 1], A->vh.a[A->hfrom[h]],
                  A->vh.a[A->hfrom[h ^ 1]]);
        }
        len[nl++] = L->len;
    }
    if (haspar) {
        sg = psg;
        pl = *ppl;
        ok = planar(A, &pl, d, nd);
    } else {
        nl += islands(A, r, &d, &nd, &capd, len + nl, 255 - nl);
        sg = newsign(A, r, o);
        ok = 0;
        if (ppl != NULL) {
            pl = *ppl;                  /* share a neighbor's plane */
            if (ed_v3_dot(pl.n, A->pl.n) * sg < 0.0) {
                pl.n = ed_v3_scale(pl.n, -1.0);
                pl.d = -pl.d;
            }
            ok = planar(A, &pl, d, nd);
        }
        if (!ok) {
            n = newell(A, d, len[0]);
            if (ed_v3_dot(n, A->pl.n) * sg < 0.0)
                n = ed_v3_scale(n, -1.0);
            pl = ed_plane_make(GV(d[0].from)->p, n);
            ok = planar(A, &pl, d, nd);
        }
    }
    if (ok && sg < 0) {
        /* reverse every loop: the face's front is the other side */
        for (i = 0, first = 0; i < nl; first += len[i], i++)
            for (j = 0; j < len[i] / 2; j++) {
                t = d[first + j];
                d[first + j] = d[first + len[i] - 1 - j];
                d[first + len[i] - 1 - j] = t;
            }
        for (i = 0; i < nd; i++) {
            ed_h tmp = d[i].from;

            d[i].from = d[i].to;
            d[i].to = tmp;
        }
    }
    if (ok) {
        ce = (ed_h *)ed_malloc((size_t)nd * sizeof(ed_h));
        rev = (ed_u8 *)ed_malloc((size_t)nd);
        for (i = 0; i < nd; i++) {
            ce[i] = d[i].e;
            rev[i] = (ed_u8)(GE(d[i].e)->v[0] != d[i].from);
        }
        f = ed_g_mkface(s, &pl, nl, len, ce, rev);
        GF(f)->mat = mat;
        hpush(&A->made, f);
    }
    ed_free(d);
    ed_free(ce);
    ed_free(rev);
    return ok;
}

int ed_g_reface(ed_eset *s, const ed_plane *pl, const ed_h *seeds, int ns,
                const ed_h *ff, int nff, ed_h xe, const ed_gopt *o)
{
    arr A;
    int ne, i, j, k, h, ncyc, removed, made = 0, nhe, adj, guard;
    int *hreg = NULL, *mk = NULL, *psg = NULL;
    ed_u32 *pmat = NULL;
    ed_h *par = NULL;
    ed_u8 *kept = NULL;
    ed_plane *ppl = NULL, share;
    double q[2], tiny;
    const aloop *L;

    memset(&A, 0, sizeof A);
    A.s = s;
    A.tol = s->tol;
    setproj(&A, pl);
    A.eix = (int *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, sizeof(int));
    A.fmk = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, 1);
    A.seed = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, 1);
    A.vloc = (int *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(int));
    if (xe != 0)
        A.eix[xe] = -1;
    collect(&A, seeds, ns, ff, nff);
    ne = A.ed.n;
    if (ne < 3)
        goto done;
    locals(&A);
    A.act = (int *)ed_malloc((size_t)ne * sizeof(int));
    A.rot = (int *)ed_malloc((size_t)(2 * ne) * sizeof(int));
    A.pos = (int *)ed_malloc((size_t)(2 * ne) * sizeof(int));
    A.nxt = (int *)ed_malloc((size_t)(2 * ne) * sizeof(int));
    A.cyc = (int *)ed_malloc((size_t)(2 * ne) * sizeof(int));
    A.rstart = (int *)ed_malloc((size_t)A.vh.n * sizeof(int));
    A.rdeg = (int *)ed_malloc((size_t)A.vh.n * sizeof(int));
    A.cnt = (int *)ed_malloc((size_t)A.vh.n * sizeof(int));
    for (i = 0; i < ne; i++)
        A.act[i] = 1;

    /* drop dangling edges and bridges: same region on both sides */
    guard = 0;
    do {
        rotation(&A);
        ncyc = cycles(&A);
        removed = 0;
        for (i = 0; i < ne; i++)
            if (A.act[i] && A.cyc[2 * i] == A.cyc[2 * i + 1]) {
                A.act[i] = 0;
                removed++;
            }
    } while (removed > 0 && ++guard < 64);
    loops(&A, ncyc);
    tiny = 0.5 * A.tol * A.tol;
    holes(&A, tiny);

    /* the plane old faces lie in, to share with new ones */
    if (A.fa.n > 0)
        share = ED_GFP(s, A.fa.a[0])->pl;

    hreg = (int *)ed_malloc((size_t)(2 * ne) * sizeof(int));
    mk = (int *)ed_calloc((size_t)A.nlp + 1, sizeof(int));
    par = (ed_h *)ed_calloc((size_t)A.nlp + 1, sizeof(ed_h));
    ppl = (ed_plane *)ed_malloc((size_t)(A.nlp + 1) * sizeof(ed_plane));
    psg = (int *)ed_calloc((size_t)A.nlp + 1, sizeof(int));
    pmat = (ed_u32 *)ed_calloc((size_t)A.nlp + 1, sizeof(ed_u32));
    kept = (ed_u8 *)ed_calloc((size_t)A.fa.n + 1, 1);
    for (h = 0; h < 2 * ne; h++)
        hreg[h] = -1;
    for (i = 0; i < A.nlp; i++) {
        L = &A.lp[i];
        k = L->area > tiny ? i : L->hole_of;
        if (k < 0)
            continue;
        for (j = 0; j < L->len; j++)
            hreg[A.lh[L->first + j]] = k;
    }

    /* decide every region first; change nothing yet */
    for (i = 0; i < A.nlp; i++) {
        L = &A.lp[i];
        if (L->area <= tiny || !sample(&A, i, q))
            continue;
        for (k = 0; k < A.fa.n; k++)
            if (face_has(&A, A.fa.a[k], q)) {
                par[i] = A.fa.a[k];
                ppl[i] = ED_GFP(s, par[i])->pl;
                psg[i] = fsign(&A, par[i]);
                pmat[i] = ED_GFP(s, par[i])->mat;
                break;
            }
        adj = 0;
        nhe = 0;
        for (h = 0; h < 2 * ne; h++)
            if (hreg[h] == i) {
                nhe++;
                if (A.seed[A.ed.a[h >> 1]])
                    adj = 1;
            }
        mk[i] = par[i] != 0 || (ns > 0 && adj);
        if (par[i] != 0 && !kept[k] &&
            same(&A, par[i], psg[i], i, hreg, nhe)) {
            kept[k] = 1;
            mk[i] = 0;                  /* already that face */
        }
    }
    for (k = 0; k < A.fa.n; k++)
        if (!kept[k])
            ed_g_kface(s, A.fa.a[k]);
    for (i = 0; i < A.nlp; i++) {
        if (!mk[i])
            continue;
        if (par[i] != 0)
            made += build(&A, i, 1, psg[i], &ppl[i], pmat[i], o);
        else
            made += build(&A, i, 0, 1, A.fa.n > 0 ? &share : NULL, 0, o);
    }

done:
    ed_free(hreg);
    ed_free(mk);
    ed_free(par);
    ed_free(ppl);
    ed_free(psg);
    ed_free(pmat);
    ed_free(kept);
    ed_free(A.made.a);
    ed_free(A.ed.a);
    ed_free(A.fa.a);
    ed_free(A.eix);
    ed_free(A.fmk);
    ed_free(A.seed);
    ed_free(A.vloc);
    ed_free(A.vh.a);
    ed_free(A.xy);
    ed_free(A.hfrom);
    ed_free(A.act);
    ed_free(A.rot);
    ed_free(A.rstart);
    ed_free(A.rdeg);
    ed_free(A.pos);
    ed_free(A.nxt);
    ed_free(A.cyc);
    ed_free(A.cnt);
    ed_free(A.lh);
    ed_free(A.lp);
    return made;
}
