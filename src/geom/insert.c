/*
 * insert.c - drawing edges into a set (ARCHITECTURE 4.6 insert_edges).
 *
 * A segment's ends weld to a vertex within the tolerance, or split an
 * edge they land on.  The segment then splits wherever it passes a
 * vertex or crosses an edge, so the result is a chain of edges that
 * meet the old geometry only at shared vertices.  Face finding then runs
 * in every plane that contains a new edge and one of its neighbors.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/seg.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GF(h) ED_GFP(s, h)

#define MAXSTEPS 20000          /* splits along one segment */

const char *ed_g_why = "";

typedef struct {
    ed_h u, w;
} pair;

/* The vertex for a picked point: an existing one, a split of the edge
   it lies on, or a new one. */
static ed_h resolve(ed_eset *s, ed_v3 p)
{
    ed_h v, e;
    ed_v3 x;
    double t;

    v = ed_g_near_vert(s, p, s->tol);
    if (v != 0)
        return v;
    e = ed_g_near_edge(s, p, s->tol, &t);
    if (e != 0) {
        x = ed_v3_lerp(GV(GE(e)->v[0])->p, GV(GE(e)->v[1])->p, t);
        v = ed_g_near_vert(s, x, s->tol);
        return v != 0 ? v : ed_g_split(s, e, x);
    }
    return ed_g_mkvert(s, p);
}

static int boxes_meet(ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d, double r)
{
    return ED_MAX(a.x, b.x) + r >= ED_MIN(c.x, d.x) &&
           ED_MAX(c.x, d.x) + r >= ED_MIN(a.x, b.x) &&
           ED_MAX(a.y, b.y) + r >= ED_MIN(c.y, d.y) &&
           ED_MAX(c.y, d.y) + r >= ED_MIN(a.y, b.y) &&
           ED_MAX(a.z, b.z) + r >= ED_MIN(c.z, d.z) &&
           ED_MAX(c.z, d.z) + r >= ED_MIN(a.z, b.z);
}

/* A vertex (not u or w) within the tolerance of the segment's inside:
   the one nearest to u. */
static ed_h on_seg(ed_eset *s, ed_h u, ed_h w)
{
    ed_v3 a = GV(u)->p, b = GV(w)->p, p;
    double t, bt = 2.0, r = s->tol;
    ed_h best = 0;
    int i, n = ED_GN(s, ED_GV);

    for (i = 1; i < n; i++) {
        if ((ed_h)i == u || (ed_h)i == w || !(GV(i)->fl & ED_ALIVE))
            continue;
        p = GV(i)->p;
        if (!boxes_meet(a, b, p, p, r))
            continue;
        if (ed_seg_pt(a, b, p, &t) < r && t > 0.0 && t < 1.0 && t < bt &&
            ed_v3_dist(p, a) >= r && ed_v3_dist(p, b) >= r) {
            bt = t;
            best = (ed_h)i;
        }
    }
    return best;
}

/* An edge (not at u or w) that the segment crosses within the
   tolerance; *x is the crossing on that edge.  Returns -1 if the
   crossing is too close to u or w to resolve. */
static int crossing(ed_eset *s, ed_h u, ed_h w, ed_h *eout, ed_v3 *x)
{
    ed_v3 a = GV(u)->p, b = GV(w)->p, c, d, y;
    double sp, tp, r = s->tol;
    int i, n = ED_GN(s, ED_GE);
    const ed_gedge *e;

    for (i = 1; i < n; i++) {
        e = GE(i);
        if (!(e->fl & ED_ALIVE) || e->v[0] == u || e->v[1] == u ||
            e->v[0] == w || e->v[1] == w)
            continue;
        c = GV(e->v[0])->p;
        d = GV(e->v[1])->p;
        if (!boxes_meet(a, b, c, d, r))
            continue;
        if (ed_seg_seg(a, b, c, d, &sp, &tp) >= r)
            continue;
        y = ed_v3_lerp(c, d, tp);
        if (ed_v3_dist(y, a) < r || ed_v3_dist(y, b) < r)
            return -1;
        *eout = (ed_h)i;
        *x = y;
        return 1;
    }
    return 0;
}

static void ppush(pair **st, int *n, int *cap, ed_h u, ed_h w)
{
    if (*n == *cap) {
        *cap = *cap ? 2 * *cap : 32;
        *st = (pair *)ed_realloc(*st, (size_t)*cap * sizeof(pair));
    }
    (*st)[*n].u = u;
    (*st)[*n].w = w;
    (*n)++;
}

int ed_g_line(ed_eset *s, ed_v3 a, ed_v3 b, const ed_gopt *o, ed_gres *r)
{
    return ed_g_line2(s, a, b, o, r, NULL);
}

int ed_g_line2(ed_eset *s, ed_v3 a, ed_v3 b, const ed_gopt *o, ed_gres *r,
               ed_hvec *out)
{
    ed_h va, vb, u, w, x, e, ex, *chain = NULL;
    pair *st = NULL;
    int nst = 0, capst = 0, nch = 0, capch = 0, steps = 0, rc = ED_G_OK;
    int k;
    ed_v3 y;

    memset(r, 0, sizeof *r);
    if (ed_v3_dist(a, b) < s->tol)
        return ED_G_SHORT;
    va = resolve(s, a);
    vb = resolve(s, b);
    if (va == vb)
        return ED_G_SHORT;
    r->v0 = va;
    r->v1 = vb;
    ppush(&st, &nst, &capst, va, vb);
    while (nst > 0) {
        nst--;
        u = st[nst].u;
        w = st[nst].w;
        if (u == w)
            continue;
        if (++steps > MAXSTEPS) {
            ed_g_why = "too many crossings";
            rc = ED_G_FAIL;
            break;
        }
        e = ed_g_edge_of(s, u, w);
        if (e == 0) {
            x = on_seg(s, u, w);
            if (x == 0) {
                k = crossing(s, u, w, &ex, &y);
                if (k < 0) {
                    ed_g_why = "too close to other geometry";
                    rc = ED_G_FAIL;
                    break;
                }
                if (k > 0) {
                    x = ed_g_near_vert(s, y, s->tol);
                    if (x == 0)
                        x = ed_g_split(s, ex, y);
                }
            }
            if (x != 0) {
                /* w side first on the stack: the u side runs next */
                ppush(&st, &nst, &capst, x, w);
                ppush(&st, &nst, &capst, u, x);
                continue;
            }
            e = ed_g_mkedge(s, u, w);
        }
        if (nch == capch) {
            capch = capch ? 2 * capch : 16;
            chain = (ed_h *)ed_realloc(chain, (size_t)capch * sizeof(ed_h));
        }
        chain[nch++] = e;
    }
    if (rc == ED_G_OK) {
        r->edges = nch;
        r->faces = ed_g_faces(s, chain, nch, o);
        for (k = 0; out != NULL && k < nch; k++)
            if (ed_g_alive(s, ED_GE, chain[k]))
                ed_hv_push(out, chain[k]);
    }
    ed_free(st);
    ed_free(chain);
    return rc;
}

/* ---- face finding driver -------------------------------------------- */

typedef struct {
    ed_plane *p;
    int       n, cap;
} plist;

/* Add a plane unless the list has it.  A duplicate that slips through
   costs time only: face finding in the same plane twice changes
   nothing the second time. */
static void padd(plist *L, const ed_plane *q, double tol)
{
    ed_v3 o = ed_v3_scale(q->n, -q->d);         /* q's point nearest 0 */
    int i;

    for (i = 0; i < L->n; i++)
        if (fabs(ed_v3_dot(L->p[i].n, q->n)) > 1.0 - 1e-12 &&
            fabs(ed_plane_dist(&L->p[i], o)) < 0.01 * tol)
            return;
    if (L->n == L->cap) {
        L->cap = L->cap ? 2 * L->cap : 8;
        L->p = (ed_plane *)ed_realloc(L->p, (size_t)L->cap * sizeof(ed_plane));
    }
    L->p[L->n++] = *q;
}

static int seed_in(const ed_eset *s, const ed_plane *pl, ed_h e)
{
    return fabs(ed_plane_dist(pl, ED_GVP(s, ED_GEP(s, e)->v[0])->p)) <
               s->tol &&
           fabs(ed_plane_dist(pl, ED_GVP(s, ED_GEP(s, e)->v[1])->p)) <
               s->tol;
}

int ed_g_faces(ed_eset *s, const ed_h *edges, int n, const ed_gopt *o)
{
    plist L;
    ed_plane q;
    ed_h e, v, e0, e2, c, *sd;
    ed_v3 pa, pb, pc, nn;
    int i, j, k, nf, ns, made = 0;

    memset(&L, 0, sizeof L);
    nf = ED_GN(s, ED_GF);
    for (i = 0; i < n; i++) {
        e = edges[i];
        if (!ed_g_alive(s, ED_GE, e))
            continue;
        pa = GV(GE(e)->v[0])->p;
        pb = GV(GE(e)->v[1])->p;
        /* the planes of faces the edge lies in (exact, so first) */
        for (j = 1; j < nf; j++)
            if (ed_g_alive(s, ED_GF, (ed_h)j) &&
                seed_in(s, &GF(j)->pl, e))
                padd(&L, &GF(j)->pl, s->tol);
        /* the plane through the edge and each neighbor at its ends */
        for (k = 0; k < 2; k++) {
            v = GE(e)->v[k];
            e0 = e2 = GV(v)->e;
            do {
                if (e2 != e) {
                    c = ed_g_other(s, e2, v);
                    pc = GV(c)->p;
                    /* skip neighbors in line with the edge */
                    nn = ed_v3_cross(ed_v3_sub(pb, pa),
                                     ed_v3_sub(pc, GV(v)->p));
                    if (ed_v3_len(nn) >= s->tol * ed_v3_dist(pa, pb)) {
                        q = ed_plane_make(pa, ed_v3_norm(nn));
                        padd(&L, &q, s->tol);
                    }
                }
                e2 = ed_g_dnext(s, e2, v);
            } while (e2 != e0);
        }
    }
    sd = (ed_h *)ed_malloc((size_t)(n + 1) * sizeof(ed_h));
    for (i = 0; i < L.n; i++) {
        for (ns = 0, j = 0; j < n; j++)
            if (ed_g_alive(s, ED_GE, edges[j]) && seed_in(s, &L.p[i], edges[j]))
                sd[ns++] = edges[j];
        if (ns > 0)
            made += ed_g_reface(s, &L.p[i], sd, ns, NULL, 0, 0, o);
    }
    ed_free(sd);
    ed_free(L.p);
    return made;
}

/* ---- direct construction -------------------------------------------- */

ed_h ed_g_addface(ed_eset *s, const ed_v3 *pts, int n, ed_v3 normal)
{
    ed_h *v, *ce, f = 0;
    ed_u8 *rev;
    ed_v3 nn = ed_v3_make(0.0, 0.0, 0.0);
    ed_plane pl;
    int i, j, len;

    if (n < 3)
        return 0;
    v = (ed_h *)ed_malloc((size_t)n * sizeof(ed_h));
    ce = (ed_h *)ed_malloc((size_t)n * sizeof(ed_h));
    rev = (ed_u8 *)ed_malloc((size_t)n);
    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        nn = ed_v3_add(nn, ed_v3_cross(ed_v3_sub(pts[i], pts[0]),
                                       ed_v3_sub(pts[j], pts[0])));
        v[i] = ed_g_near_vert(s, pts[i], s->tol);
        if (v[i] == 0)
            v[i] = ed_g_mkvert(s, pts[i]);
    }
    if (ed_v3_len(nn) <= 0.0)
        goto out;
    for (i = 0; i < n; i++)
        if (v[i] == v[(i + 1) % n])
            goto out;
    /* the given order runs counterclockwise about nn: flip if needed */
    if (ed_v3_dot(nn, normal) < 0.0) {
        for (i = 0; i < n / 2; i++) {
            ed_h t = v[i];

            v[i] = v[n - 1 - i];
            v[n - 1 - i] = t;
        }
        nn = ed_v3_scale(nn, -1.0);
    }
    for (i = 0, len = n; i < n; i++) {
        j = (i + 1) % n;
        ce[i] = ed_g_edge_of(s, v[i], v[j]);
        if (ce[i] == 0)
            ce[i] = ed_g_mkedge(s, v[i], v[j]);
        rev[i] = (ed_u8)(GE(ce[i])->v[0] != v[i]);
    }
    pl = ed_plane_make(pts[0], ed_v3_norm(nn));
    f = ed_g_mkface(s, &pl, 1, &len, ce, rev);
out:
    ed_free(v);
    ed_free(ce);
    ed_free(rev);
    return f;
}
