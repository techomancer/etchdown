/*
 * csg.c - Intersect Faces and the Solid Tools (see csg.h).
 *
 * Two faces that cross meet on the line where their planes meet: the
 * cut is the part of that line on both faces.  For two faces in one
 * plane, each one's edges are clipped to the other.  A segment is
 * clipped to a face in the face's plane: breakpoints where it meets the
 * face's edges, then the middle of each piece tells inside or out.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/csg.h"

#define FP(s, h) ED_GFP(s, h)
#define PARA     1e-9       /* 1 - |cos|: planes parallel */
#define SAMEPL   1e-6       /* 1 - |cos|: one plane, for on-surface */

typedef struct {            /* a face, read once */
    ed_gloops L;
    ed_plane  pl;
    ed_v3     lo, hi;       /* the box around it */
} fdat;

/* ---- small things ---------------------------------------------------- */

static void seg_add(ed_gsegs *g, ed_v3 a, ed_v3 b, int to)
{
    if (g->n == g->cap) {
        g->cap = g->cap ? 2 * g->cap : 64;
        g->s = (ed_gseg *)ed_realloc(g->s, (size_t)g->cap *
                                     sizeof(ed_gseg));
    }
    g->s[g->n].a = a;
    g->s[g->n].b = b;
    g->s[g->n].to = to;
    g->n++;
}

void ed_gs_free(ed_gsegs *g)
{
    ed_free(g->s);
    memset(g, 0, sizeof *g);
}

/* p in the plane that drops axis ax */
static void two(ed_v3 p, int ax, double *x, double *y)
{
    if (ax == 0) {
        *x = p.y;
        *y = p.z;
    } else if (ax == 1) {
        *x = p.z;
        *y = p.x;
    } else {
        *x = p.x;
        *y = p.y;
    }
}

/* the distance from p to segment a b; *t: where, 0..1 */
static double seg_dist(ed_v3 p, ed_v3 a, ed_v3 b, double *t)
{
    ed_v3 d = ed_v3_sub(b, a);
    double l2 = ed_v3_dot(d, d), u = 0.0;

    if (l2 > 0.0)
        u = ed_v3_dot(ed_v3_sub(p, a), d) / l2;
    u = u < 0.0 ? 0.0 : u > 1.0 ? 1.0 : u;
    *t = u;
    return ed_v3_dist(p, ed_v3_lerp(a, b, u));
}

static int dcmp(const void *pa, const void *pb)
{
    double a = *(const double *)pa, b = *(const double *)pb;

    return a < b ? -1 : a > b;
}

#define EDGE(L, first, n, j, pa, pb) \
    ((pa) = (L)->p[(first) + (j)], \
     (pb) = (L)->p[(first) + ((j) + 1) % (n)])

/* q on face L (its plane): inside, or on an edge */
static int inside(const ed_gloops *L, int ax, ed_v3 q, double tol)
{
    ed_v3 p0, p1;
    double qx, qy, x0, y0, x1, y1, t;
    int i, j, n, first, in = 0;

    for (i = 0, first = 0; i < L->nl; first += L->len[i], i++)
        for (n = L->len[i], j = 0; j < n; j++) {
            EDGE(L, first, n, j, p0, p1);
            if (seg_dist(q, p0, p1, &t) < tol)
                return 1;
        }
    two(q, ax, &qx, &qy);
    for (i = 0, first = 0; i < L->nl; first += L->len[i], i++)
        for (n = L->len[i], j = 0; j < n; j++) {
            EDGE(L, first, n, j, p0, p1);
            two(p0, ax, &x0, &y0);
            two(p1, ax, &x1, &y1);
            if ((y0 > qy) != (y1 > qy) &&
                x0 + (qy - y0) * (x1 - x0) / (y1 - y0) > qx)
                in ^= 1;
        }
    return in;
}

/* The parts of segment a b on face L (normal n), its edges counted as
   on it: parameter pairs in 0..1 into *iv (free it), merged.  a b lies
   in the face's plane.  Returns the number of parts. */
static int clip(const ed_gloops *L, ed_v3 n, ed_v3 a, ed_v3 b, double tol,
                double **iv)
{
    int ax = ed_g_dom(n), i, j, k, m, first, nt = 0, ni = 0;
    double len = ed_v3_dist(a, b), *ts, *v, x0, y0, rx, ry, px, py;
    double sx, sy, den, t, u;
    ed_v3 p, q;

    *iv = NULL;
    if (len < tol)
        return 0;
    ts = (double *)ed_malloc((size_t)(2 * L->np + 2) * sizeof(double));
    ts[nt++] = 0.0;
    ts[nt++] = 1.0;
    two(a, ax, &x0, &y0);
    two(b, ax, &rx, &ry);
    rx -= x0;
    ry -= y0;
    for (i = 0, first = 0; i < L->nl; first += L->len[i], i++)
        for (m = L->len[i], j = 0; j < m; j++) {
            EDGE(L, first, m, j, p, q);
            if (seg_dist(p, a, b, &t) < tol)
                ts[nt++] = t;
            two(p, ax, &px, &py);
            two(q, ax, &sx, &sy);
            sx -= px;
            sy -= py;
            den = rx * sy - ry * sx;
            if (fabs(den) <= 1e-12 * (fabs(rx) + fabs(ry)) *
                (fabs(sx) + fabs(sy)))
                continue;
            t = ((px - x0) * sy - (py - y0) * sx) / den;
            u = ((px - x0) * ry - (py - y0) * rx) / den;
            if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0)
                ts[nt++] = t;
        }
    qsort(ts, (size_t)nt, sizeof(double), dcmp);
    v = (double *)ed_malloc((size_t)nt * 2 * sizeof(double));
    for (k = 0; k + 1 < nt; k++) {
        if ((ts[k + 1] - ts[k]) * len < tol / 4.0 ||
            !inside(L, ax, ed_v3_lerp(a, b, (ts[k] + ts[k + 1]) / 2.0),
                    tol))
            continue;
        if (ni > 0 && (ts[k] - v[2 * ni - 1]) * len < tol)
            v[2 * ni - 1] = ts[k + 1];
        else {
            v[2 * ni] = ts[k];
            v[2 * ni + 1] = ts[k + 1];
            ni++;
        }
    }
    ed_free(ts);
    *iv = v;
    return ni;
}

/* ---- faces ----------------------------------------------------------- */

static fdat *load(ed_eset *s, const ed_h *f, int n)
{
    fdat *F = (fdat *)ed_calloc((size_t)n + 1, sizeof(fdat));
    int i, j;

    for (i = 0; i < n; i++) {
        ed_g_floops(s, f[i], &F[i].L);
        F[i].pl = FP(s, f[i])->pl;
        F[i].lo = F[i].hi = F[i].L.p[0];
        for (j = 1; j < F[i].L.np; j++) {
            F[i].lo = ed_v3_make(
                F[i].L.p[j].x < F[i].lo.x ? F[i].L.p[j].x : F[i].lo.x,
                F[i].L.p[j].y < F[i].lo.y ? F[i].L.p[j].y : F[i].lo.y,
                F[i].L.p[j].z < F[i].lo.z ? F[i].L.p[j].z : F[i].lo.z);
            F[i].hi = ed_v3_make(
                F[i].L.p[j].x > F[i].hi.x ? F[i].L.p[j].x : F[i].hi.x,
                F[i].L.p[j].y > F[i].hi.y ? F[i].L.p[j].y : F[i].hi.y,
                F[i].L.p[j].z > F[i].hi.z ? F[i].L.p[j].z : F[i].hi.z);
        }
    }
    return F;
}

static void unload(fdat *F, int n)
{
    int i;

    for (i = 0; i < n; i++)
        ed_g_lfree(&F[i].L);
    ed_free(F);
}

static int box_meet(const fdat *a, const fdat *b, double tol)
{
    return a->lo.x <= b->hi.x + tol && b->lo.x <= a->hi.x + tol &&
           a->lo.y <= b->hi.y + tol && b->lo.y <= a->hi.y + tol &&
           a->lo.z <= b->hi.z + tol && b->lo.z <= a->hi.z + tol;
}

/* faces f and g of s share an edge */
static int share_edge(ed_eset *s, ed_h f, ed_h g)
{
    ed_h l, c0, c, r;

    for (l = FP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
        c0 = c = ED_GLP(s, l)->c;
        do {
            r = c;
            do {
                if (ed_g_cface(s, r) == g)
                    return 1;
                r = ED_GCP(s, r)->rn;
            } while (r != c && r != 0);
            c = ED_GCP(s, c)->n;
        } while (c != c0);
    }
    return 0;
}

/* do all of F's points lie beyond plane pl, on one side? */
static int beyond(const fdat *F, const ed_plane *pl, double tol)
{
    double d, lo = 1e300, hi = -1e300;
    int j;

    for (j = 0; j < F->L.np; j++) {
        d = ed_plane_dist(pl, F->L.p[j]);
        lo = d < lo ? d : lo;
        hi = d > hi ? d : hi;
    }
    return lo > tol || hi < -tol;
}

/* the range of F's points along the line o + t u */
static void span(const fdat *F, ed_v3 o, ed_v3 u, double *lo, double *hi)
{
    double t;
    int j;

    *lo = 1e300;
    *hi = -1e300;
    for (j = 0; j < F->L.np; j++) {
        t = ed_v3_dot(ed_v3_sub(F->L.p[j], o), u);
        *lo = t < *lo ? t : *lo;
        *hi = t > *hi ? t : *hi;
    }
}

/* two faces whose planes cross: the parts of the line on both */
static void cross_cut(const fdat *F, const fdat *G, double tol,
                      ed_gsegs *out)
{
    ed_v3 n1 = F->pl.n, n2 = G->pl.n, u, o, a, b, zero;
    double k = ed_v3_dot(n1, n2), c1, c2, den, l1, h1, l2, h2, s0, s1;
    double *i1, *i2;
    int m1, m2, x, y;

    if (beyond(F, &G->pl, tol) || beyond(G, &F->pl, tol))
        return;
    zero = ed_v3_make(0.0, 0.0, 0.0);
    c1 = -ed_plane_dist(&F->pl, zero);
    c2 = -ed_plane_dist(&G->pl, zero);
    den = 1.0 - k * k;
    o = ed_v3_scale(ed_v3_add(ed_v3_scale(n1, c1 - c2 * k),
                              ed_v3_scale(n2, c2 - c1 * k)), 1.0 / den);
    u = ed_v3_norm(ed_v3_cross(n1, n2));
    span(F, o, u, &l1, &h1);
    span(G, o, u, &l2, &h2);
    l1 = l1 > l2 ? l1 : l2;
    h1 = h1 < h2 ? h1 : h2;
    if (h1 - l1 < tol)
        return;
    a = ed_v3_add(o, ed_v3_scale(u, l1));
    b = ed_v3_add(o, ed_v3_scale(u, h1));
    m1 = clip(&F->L, n1, a, b, tol, &i1);
    m2 = clip(&G->L, n2, a, b, tol, &i2);
    for (x = y = 0; x < m1 && y < m2;) {
        s0 = i1[2 * x] > i2[2 * y] ? i1[2 * x] : i2[2 * y];
        s1 = i1[2 * x + 1] < i2[2 * y + 1] ? i1[2 * x + 1] : i2[2 * y + 1];
        if ((s1 - s0) * (h1 - l1) >= tol)
            seg_add(out, ed_v3_lerp(a, b, s0), ed_v3_lerp(a, b, s1), 3);
        if (i1[2 * x + 1] < i2[2 * y + 1])
            x++;
        else
            y++;
    }
    ed_free(i1);
    ed_free(i2);
}

/* F's edges over face G, in G's plane: cuts for the set G is in */
static void edges_over(const fdat *F, const fdat *G, double tol, int to,
                       ed_gsegs *out)
{
    ed_v3 p, q;
    double *iv;
    int i, j, n, first, k, m;

    for (i = 0, first = 0; i < F->L.nl; first += F->L.len[i], i++)
        for (n = F->L.len[i], j = 0; j < n; j++) {
            EDGE(&F->L, first, n, j, p, q);
            m = clip(&G->L, G->pl.n, p, q, tol, &iv);
            for (k = 0; k < m; k++)
                seg_add(out, ed_v3_lerp(p, q, iv[2 * k]),
                        ed_v3_lerp(p, q, iv[2 * k + 1]), to);
            ed_free(iv);
        }
}

void ed_g_cuts(ed_eset *s, const ed_h *fs, int ns, ed_eset *t,
               const ed_h *ft, int nt, ed_gsegs *out)
{
    double tol = s->tol, k;
    int i, j, same = s == t, one = same && fs == ft && ns == nt;
    fdat *A, *B;

    A = load(s, fs, ns);
    B = one ? A : load(t, ft, nt);
    for (i = 0; i < ns; i++)
        for (j = one ? i + 1 : 0; j < nt; j++) {
            if (same && (fs[i] == ft[j] || share_edge(s, fs[i], ft[j])))
                continue;
            if (!box_meet(&A[i], &B[j], tol))
                continue;
            k = ed_v3_dot(A[i].pl.n, B[j].pl.n);
            if (fabs(k) <= 1.0 - PARA) {
                cross_cut(&A[i], &B[j], tol, out);
            } else if (!same &&
                       fabs(ed_plane_dist(&B[j].pl, A[i].L.p[0])) < tol) {
                edges_over(&B[j], &A[i], tol, 1, out);
                edges_over(&A[i], &B[j], tol, 2, out);
            }
        }
    unload(A, ns);
    if (!one)
        unload(B, nt);
}

int ed_g_imprint(ed_eset *s, const ed_gsegs *g, int which)
{
    ed_gres r;
    int i;

    for (i = 0; i < g->n; i++)
        if ((g->s[i].to & which) &&
            ed_g_line(s, g->s[i].a, g->s[i].b, NULL, &r) == ED_G_FAIL)
            return ED_G_FAIL;
    return ED_G_OK;
}

/* ---- Boolean operations ---------------------------------------------- */

enum { C_OUT, C_IN, C_SAME, C_OPP, C_NONE };

static void all_faces(ed_eset *s, ed_hvec *v)
{
    int i;

    v->n = 0;
    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i))
            ed_hv_push(v, (ed_h)i);
}

/* every face of s as triangles, 3 points each, facing as the face */
static ed_v3 *tris_of(ed_eset *s, int *n)
{
    ed_v3 *T = NULL;
    ed_gloops L;
    int i, j, k, nt, cap = 0, *t;

    *n = 0;
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        ed_g_floops(s, (ed_h)i, &L);
        t = (int *)ed_malloc((size_t)(3 * (L.np + 2 * L.nl)) * sizeof(int));
        nt = ed_g_tri(L.p, L.len, L.nl, FP(s, i)->pl.n, t);
        if (*n + nt > cap) {
            cap = 2 * (*n + nt) + 64;
            T = (ed_v3 *)ed_realloc(T, (size_t)cap * 3 * sizeof(ed_v3));
        }
        for (j = 0; j < nt; j++, (*n)++)
            for (k = 0; k < 3; k++)
                T[3 * *n + k] = L.p[t[3 * j + k]];
        ed_free(t);
        ed_g_lfree(&L);
    }
    return T;
}

/* the winding number of the triangles about p: about 1 inside a solid
   that faces out (van Oosterom and Strackee) */
static double wind(const ed_v3 *T, int n, ed_v3 p)
{
    ed_v3 a, b, c;
    double la, lb, lc, num, den, sum = 0.0;
    int i;

    for (i = 0; i < n; i++) {
        a = ed_v3_sub(T[3 * i], p);
        b = ed_v3_sub(T[3 * i + 1], p);
        c = ed_v3_sub(T[3 * i + 2], p);
        la = ed_v3_len(a);
        lb = ed_v3_len(b);
        lc = ed_v3_len(c);
        num = ed_v3_dot(a, ed_v3_cross(b, c));
        den = la * lb * lc + ed_v3_dot(a, b) * lc + ed_v3_dot(a, c) * lb +
              ed_v3_dot(b, c) * la;
        sum += 2.0 * atan2(num, den);
    }
    return sum / (4.0 * 3.14159265358979323846);
}

/* where face f of s lies against solid o (its triangles T) */
static int classify(ed_eset *s, ed_h f, ed_eset *o, const ed_v3 *T, int nt)
{
    ed_v3 p, n = FP(s, f)->pl.n;
    double k;
    int g;

    if (!ed_g_fsample(s, f, &p))
        return C_NONE;
    for (g = 1; g < ED_GN(o, ED_GF); g++) {
        if (!ed_g_alive(o, ED_GF, (ed_h)g))
            continue;
        k = ed_v3_dot(n, FP(o, g)->pl.n);
        if (fabs(k) < 1.0 - SAMEPL ||
            fabs(ed_plane_dist(&FP(o, g)->pl, p)) >= o->tol ||
            !ed_g_fhas(o, (ed_h)g, p))
            continue;
        return k > 0.0 ? C_SAME : C_OPP;
    }
    return wind(T, nt, p) > 0.5 ? C_IN : C_OUT;
}

static int keep(int op, int in_a, int c)
{
    switch (op) {
    case ED_BOOL_UNION:
        return c == C_OUT || (in_a && c == C_SAME);
    case ED_BOOL_INTERSECT:
        return c == C_IN || (in_a && c == C_SAME);
    default:                            /* b less a */
        return in_a ? c == C_IN : c == C_OUT || c == C_OPP;
    }
}

/* After the cuts: faces that are not pieces of an original face (O, n
   of them), as where cuts close a loop inside a solid, go. */
static void strip_new(ed_eset *s, const fdat *O, int n)
{
    ed_hvec v, gone;
    ed_v3 p, nn;
    int i, j, ok;

    memset(&v, 0, sizeof v);
    memset(&gone, 0, sizeof gone);
    all_faces(s, &v);
    for (i = 0; i < v.n; i++) {
        nn = FP(s, v.a[i])->pl.n;
        ok = 0;
        if (ed_g_fsample(s, v.a[i], &p))
            for (j = 0; j < n && !ok; j++)
                ok = ed_v3_dot(nn, O[j].pl.n) > 1.0 - SAMEPL &&
                     fabs(ed_plane_dist(&O[j].pl, p)) < s->tol &&
                     inside(&O[j].L, ed_g_dom(O[j].pl.n), p, s->tol);
        if (!ok)
            ed_hv_push(&gone, v.a[i]);
    }
    if (gone.n > 0)
        ed_g_kfaces(s, gone.a, gone.n);
    ed_hv_free(&v);
    ed_hv_free(&gone);
}

/* faces in one plane, turned the same way, across an edge become one */
static int flatten(ed_eset *s)
{
    ed_hvec ev;
    ed_h c, d, f, g;
    int i, rc = ED_G_OK;

    memset(&ev, 0, sizeof ev);
    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i) || ed_g_nfaces(s, (ed_h)i) != 2)
            continue;
        c = ED_GEP(s, i)->c;
        d = ED_GCP(s, c)->rn;
        f = ed_g_cface(s, c);
        g = ed_g_cface(s, d);
        if (f != g &&
            ed_v3_dot(FP(s, f)->pl.n, FP(s, g)->pl.n) > 1.0 - PARA &&
            fabs(FP(s, f)->pl.d - FP(s, g)->pl.d) < s->tol)
            ed_hv_push(&ev, (ed_h)i);
    }
    if (ev.n > 0)
        rc = ed_g_erase(s, ev.a, ev.n, NULL);
    ed_hv_free(&ev);
    return rc == ED_G_FAIL ? ED_G_FAIL : ED_G_OK;
}

int ed_g_bool(ed_eset *out, ed_eset *a, ed_eset *b, int op)
{
    ed_hvec fa, fb, ka, kb, fc;
    ed_gsegs g;
    ed_v3 *Ta = NULL, *Tb = NULL;
    ed_eset C;
    ed_m4 I;
    fdat *Oa = NULL, *Ob = NULL;
    int i, nta, ntb, rc, noa = 0, nob = 0;

    memset(&fa, 0, sizeof fa);
    memset(&fb, 0, sizeof fb);
    memset(&ka, 0, sizeof ka);
    memset(&kb, 0, sizeof kb);
    memset(&fc, 0, sizeof fc);
    memset(&g, 0, sizeof g);
    all_faces(a, &fa);
    all_faces(b, &fb);
    Oa = load(a, fa.a, fa.n);
    Ob = load(b, fb.a, fb.n);
    noa = fa.n;
    nob = fb.n;
    ed_g_cuts(a, fa.a, fa.n, b, fb.a, fb.n, &g);
    rc = ed_g_imprint(a, &g, 1);
    if (rc == ED_G_OK)
        rc = ed_g_imprint(b, &g, 2);
    ed_gs_free(&g);
    if (rc != ED_G_OK)
        goto out;
    strip_new(a, Oa, noa);
    strip_new(b, Ob, nob);
    all_faces(a, &fa);
    all_faces(b, &fb);
    Ta = tris_of(a, &nta);
    Tb = tris_of(b, &ntb);
    for (i = 0; i < fa.n; i++)
        if (keep(op, 1, classify(a, fa.a[i], b, Tb, ntb)))
            ed_hv_push(&ka, fa.a[i]);
    for (i = 0; i < fb.n; i++)
        if (keep(op, 0, classify(b, fb.a[i], a, Ta, nta)))
            ed_hv_push(&kb, fb.a[i]);
    if (ka.n + kb.n == 0) {
        rc = ED_G_SHORT;
        goto out;
    }
    /* the kept faces, without welding, then pasted: welded and joined */
    ed_g_init(&C, a->tol);
    ed_m4_ident(&I);
    if (ka.n > 0)
        ed_g_clone(&C, a, ka.a, 0, ka.a, ka.n, NULL, 0, &I);
    if (op == ED_BOOL_SUBTRACT) {
        all_faces(&C, &fc);
        for (i = 0; i < fc.n; i++)
            ed_g_flip(&C, fc.a[i]);
    }
    if (kb.n > 0)
        ed_g_clone(&C, b, kb.a, 0, kb.a, kb.n, NULL, 0, &I);
    all_faces(&C, &fc);
    rc = ed_g_paste(out, &C, NULL, 0, fc.a, fc.n, &I, NULL);
    ed_g_free(&C);
    if (rc == ED_G_OK)
        rc = flatten(out);
out:
    if (Oa != NULL)
        unload(Oa, noa);
    if (Ob != NULL)
        unload(Ob, nob);
    ed_free(Ta);
    ed_free(Tb);
    ed_hv_free(&fa);
    ed_hv_free(&fb);
    ed_hv_free(&ka);
    ed_hv_free(&kb);
    ed_hv_free(&fc);
    return rc;
}
