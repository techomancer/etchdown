/*
 * pushpull.c - Push/Pull (ARCHITECTURE 4.6, UX_SPEC 8 and 9.1).
 *
 * Two ways, as in SketchUp:
 *
 * Stretch.  When every face next to the pushed face holds the push
 * direction in its plane (the top of a box), the face's vertices just
 * move: its neighbors grow or shrink with it.
 *
 * Extrude.  Otherwise the face's outline is drawn again at the new
 * place, joined by lines at its corners; face finding makes the side
 * faces and the moved face.  The starting face goes, unless it stood
 * alone (a rectangle on the ground becomes a closed box) or Ctrl asked
 * to keep it.  Afterwards, in the new face's plane:
 *   - a face that filled one of the face's holes there is removed,
 *     unless the hole landed on old geometry;
 *   - landing on an old face that looks the other way (the bottom of
 *     a block) removes both: push through makes a hole.  Each face
 *     there is checked against the old faces, so landing on part of
 *     one opens just that part;
 *   - a face that face finding closed over an old hole (in the new
 *     plane or a side's plane, off the face and the sides) goes;
 *   - a side face coplanar with an old neighbor across the old outline
 *     merges with it (the neighbor stretches).
 * Every step is made of sticky operations, so the result welds to what
 * is already there.
 *
 * Limit.  The face stops where, moving, it first meets other geometry
 * of its set: a vertex enters it, one of its corners meets a face, or
 * one of its edges crosses an edge (the first contact of a moving
 * polygon is always one of these).  Past that the push would go
 * through the part and come out inside out; at it, it lands (push
 * through).  ed_g_limited says so.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/bbox.h"
#include "math/seg.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)
#define GU(h) ED_GUP(s, h)

#define PERP     1e-9           /* |cos| below this: the plane holds n */
#define PARALLEL 1e-9           /* 1 - |cos| below this: parallel */

static int in_loops(const ed_gloops *L, ed_h e)
{
    int i;

    for (i = 0; i < L->np; i++)
        if (L->e[i] == e)
            return 1;
    return 0;
}

/* Can every neighbor stretch?  Each outline edge has another face and
   every face at an outline vertex (other than f) holds n. */
static int stretchable(ed_eset *s, ed_h f, const ed_gloops *L, ed_v3 n)
{
    ed_h e, e0, c0, c, g, v;
    int i, other;

    for (i = 0; i < L->np; i++) {
        e = L->e[i];
        other = 0;
        c0 = c = GE(e)->c;
        do {
            g = ed_g_cface(s, c);
            if (g != f) {
                other = 1;
                if (fabs(ed_v3_dot(GF(g)->pl.n, n)) > PERP)
                    return 0;
            }
            c = GC(c)->rn;
        } while (c != c0);
        if (!other)
            return 0;
    }
    for (i = 0; i < L->np; i++) {
        v = L->v[i];
        e0 = e = GV(v)->e;
        do {
            if (!in_loops(L, e) && (c0 = GE(e)->c) != 0) {
                c = c0;
                do {
                    g = ed_g_cface(s, c);
                    if (fabs(ed_v3_dot(GF(g)->pl.n, n)) > PERP)
                        return 0;
                    c = GC(c)->rn;
                } while (c != c0);
            }
            e = ed_g_dnext(s, e, v);
        } while (e != e0);
    }
    return 1;
}

/* Translate the curves of the outline edges (each once). */
static void move_curves(ed_eset *s, const ed_gloops *L, ed_v3 dv)
{
    ed_hvec done;
    ed_gcurve u;
    ed_h cu;
    int i;

    memset(&done, 0, sizeof done);
    for (i = 0; i < L->np; i++) {
        cu = GE(L->e[i])->cu;
        if (cu == 0 || ed_hv_has(&done, cu))
            continue;
        ed_hv_push(&done, cu);
        u = *GU(cu);
        u.c = ed_v3_add(u.c, dv);
        ed_g_setcurve(s, cu, &u);
    }
    ed_hv_free(&done);
}

static int stretch(ed_eset *s, ed_h f, const ed_gloops *L, double dist,
                   ed_v3 dv)
{
    ed_plane pl = GF(f)->pl;
    ed_hvec done;
    int i;

    memset(&done, 0, sizeof done);
    for (i = 0; i < L->np; i++) {
        if (ed_hv_has(&done, L->v[i]))
            continue;
        ed_hv_push(&done, L->v[i]);
        ed_g_vmove(s, L->v[i], ed_v3_add(L->p[i], dv));
    }
    ed_hv_free(&done);
    pl.d -= dist;
    ed_g_fplane(s, f, &pl);
    move_curves(s, L, dv);
    return ED_G_OK;
}

/* Outline edge k: from point k to the next in its loop. */
static void side_ab(const ed_gloops *L, int k, ed_v3 *a, ed_v3 *b)
{
    int i, first = 0;

    for (i = 0; k >= first + L->len[i]; first += L->len[i], i++)
        ;
    *a = L->p[k];
    *b = L->p[first + (k - first + 1) % L->len[i]];
}

/* The plane of the side face over outline edge k (its normal away from
   the outline), and a point in the middle of that side face. */
static void side_at(const ed_gloops *L, int k, ed_v3 n, ed_v3 dv,
                    ed_plane *pl, ed_v3 *q)
{
    ed_v3 a, b;

    side_ab(L, k, &a, &b);
    *pl = ed_plane_make(a, ed_v3_norm(ed_v3_cross(ed_v3_sub(b, a), n)));
    *q = ed_v3_add(ed_v3_lerp(a, b, 0.5), ed_v3_scale(dv, 0.5));
}

/* Is q (in the side's plane) inside the side over a-b, swept by dv? */
static int in_side(ed_v3 a, ed_v3 b, ed_v3 dv, ed_v3 q)
{
    ed_v3 u = ed_v3_sub(b, a), w = ed_v3_sub(q, a);
    double uu = ed_v3_dot(u, u), vv = ed_v3_dot(dv, dv);
    double uv = ed_v3_dot(u, dv), det = uu * vv - uv * uv, x, y;

    if (det <= 0.0)
        return 0;
    x = (ed_v3_dot(w, u) * vv - ed_v3_dot(w, dv) * uv) / det;
    y = (ed_v3_dot(w, dv) * uu - ed_v3_dot(w, u) * uv) / det;
    return x > 0.0 && x < 1.0 && y > 0.0 && y < 1.0;
}

/* An old face in plane pl that holds q, or 0. */
static ed_h face_at(ed_eset *s, const ed_plane *pl, ed_v3 q)
{
    int i, n = ED_GN(s, ED_GF);
    const ed_gface *g;

    for (i = 1; i < n; i++) {
        g = GF(i);
        if (!(g->fl & ED_ALIVE) ||
            1.0 - fabs(ed_v3_dot(g->pl.n, pl->n)) > PARALLEL ||
            fabs(ed_plane_dist(&g->pl, q)) >= s->tol)
            continue;
        if (ed_g_fhas(s, (ed_h)i, q))
            return (ed_h)i;
    }
    return 0;
}

static int coplanar(ed_eset *s, ed_h f1, ed_h f2)
{
    ed_h c0, c;

    if (1.0 - fabs(ed_v3_dot(GF(f1)->pl.n, GF(f2)->pl.n)) > PARALLEL)
        return 0;
    c0 = c = GL(GF(f2)->l)->c;
    do {
        if (fabs(ed_plane_dist(&GF(f1)->pl, GV(ed_g_cfrom(s, c))->p)) >=
            s->tol)
            return 0;
        c = GC(c)->n;
    } while (c != c0);
    return 1;
}

/* the curve a new copy of curve cu maps to (made on first use) */
static ed_h map_curve(ed_eset *s, ed_hvec *from, ed_hvec *to, ed_h cu,
                      ed_v3 dv)
{
    ed_gcurve u;
    int i;

    if (cu == 0)
        return 0;
    for (i = 0; i < from->n; i++)
        if (from->a[i] == cu)
            return to->a[i];
    u = *GU(cu);
    u.c = ed_v3_add(u.c, dv);
    ed_hv_push(from, cu);
    ed_hv_push(to, ed_g_mkcurve(s, &u));
    return to->a[to->n - 1];
}

/* Old faces in some planes, as they were before the push. */
typedef struct {
    ed_h      h;
    ed_plane  pl;
    ed_gloops L;
} ed_oldf;

typedef struct {
    ed_oldf *a;
    int      n, cap;
} ed_olds;

static void snap(ed_eset *s, const ed_plane *pl, ed_olds *o)
{
    int i, j, nf = ED_GN(s, ED_GF);
    ed_v3 p;

    for (i = 1; i < nf; i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i) ||
            1.0 - fabs(ed_v3_dot(GF(i)->pl.n, pl->n)) > PARALLEL)
            continue;
        p = GV(ed_g_cfrom(s, GL(GF(i)->l)->c))->p;
        if (fabs(ed_plane_dist(pl, p)) >= s->tol)
            continue;
        for (j = 0; j < o->n && o->a[j].h != (ed_h)i; j++)
            ;
        if (j < o->n)
            continue;
        if (o->n == o->cap) {
            o->cap = o->cap ? 2 * o->cap : 8;
            o->a = (ed_oldf *)ed_realloc(o->a, (size_t)o->cap *
                                         sizeof(ed_oldf));
        }
        o->a[o->n].h = (ed_h)i;
        o->a[o->n].pl = GF(i)->pl;
        ed_g_floops(s, (ed_h)i, &o->a[o->n].L);
        o->n++;
    }
}

static void olds_free(ed_olds *o)
{
    int i;

    for (i = 0; i < o->n; i++)
        ed_g_lfree(&o->a[i].L);
    ed_free(o->a);
    o->a = NULL;
    o->n = o->cap = 0;
}

static int inside(const ed_gloops *L, ed_v3 n, ed_v3 q);

/* The old face that held q (in a plane with normal n): its index, or
   -1 if there was none. */
static int old_at(ed_eset *s, const ed_olds *o, ed_v3 n, ed_v3 q)
{
    int i;

    for (i = 0; i < o->n; i++)
        if (1.0 - fabs(ed_v3_dot(o->a[i].pl.n, n)) <= PARALLEL &&
            fabs(ed_plane_dist(&o->a[i].pl, q)) < s->tol &&
            inside(&o->a[i].L, o->a[i].pl.n, q))
            return i;
    return -1;
}

/* kill face g; its edges go on kl (to erase those left on no face) */
static void kill_face(ed_eset *s, ed_h g, ed_hvec *kl)
{
    ed_h l, c0, c;

    for (l = GF(g)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            if (!ed_hv_has(kl, GC(c)->e))
                ed_hv_push(kl, GC(c)->e);
            c = GC(c)->n;
        } while (c != c0);
    }
    ed_g_kface(s, g);
}

static int extrude(ed_eset *s, ed_h f, const ed_gloops *L, double dist,
                   ed_v3 dv, int newface, const ed_gopt *o, ed_h *top)
{
    ed_v3 n = GF(f)->pl.n, q, *mp = NULL, ex, ea, eb;
    ed_plane dpl = GF(f)->pl;
    ed_h land = 0, g, cu, ucu, ce, cn, *er = NULL;
    ed_hvec done, ev, cfrom, cto, cl, kl, ol;
    ed_gres r;
    ed_plane spl;
    ed_u8 *hmat = NULL, *oside = NULL;
    ed_olds old;
    int lone = 1, keep, flipped = 0, i, j, k, first, rc = ED_G_OK, ax, nf;
    int hi, ner = 0, soft, oi, want, in;
    double sg = dist > 0.0 ? 1.0 : -1.0;

    memset(&done, 0, sizeof done);
    memset(&ev, 0, sizeof ev);
    memset(&cfrom, 0, sizeof cfrom);
    memset(&cto, 0, sizeof cto);
    memset(&cl, 0, sizeof cl);
    memset(&kl, 0, sizeof kl);
    memset(&ol, 0, sizeof ol);
    memset(&old, 0, sizeof old);
    for (i = 0; i < L->np; i++)
        if (ed_g_nfaces(s, L->e[i]) > 1)
            lone = 0;
    keep = newface || lone;
    /* the new face points the way the solid's outside does */
    ex = keep ? ed_v3_scale(n, sg) : n;

    /* what lies at the new place already, before anything changes */
    dpl.d -= dist;
    mp = (ed_v3 *)ed_malloc((size_t)L->np * sizeof(ed_v3));
    for (i = 0; i < L->np; i++)
        mp[i] = ed_v3_add(L->p[i], dv);
    ax = ed_g_dom(n);
    snap(s, &dpl, &old);
    hmat = (ed_u8 *)ed_calloc((size_t)L->nl + 1, 1);
    for (i = 1, first = L->len[0]; i < L->nl; first += L->len[i], i++)
        if (ed_g_psample(mp + first, L->len + i, 1, &dpl, &q))
            hmat[i] = face_at(s, &dpl, q) != 0;
    oside = (ed_u8 *)ed_calloc((size_t)L->np + 1, 1);
    for (k = 0; k < L->np; k++) {
        side_at(L, k, n, dv, &spl, &q);
        oside[k] = face_at(s, &spl, q) != 0;
        snap(s, &spl, &old);
    }

    if (!keep) {
        ed_g_kface(s, f);
    } else if (dist > 0.0) {
        ed_g_flip(s, f);                /* the bottom looks outward */
        flipped = 1;
    }

    /* the lines along the push at each corner; soft and smooth where
       both outline edges at the corner belong to one round curve */
    for (i = 0, first = 0; i < L->nl && rc == ED_G_OK; first += L->len[i],
         i++)
        for (j = 0; j < L->len[i]; j++) {
            k = first + j;
            if (ed_hv_has(&done, L->v[k]))
                continue;
            ed_hv_push(&done, L->v[k]);
            ev.n = 0;
            rc = ed_g_line2(s, L->p[k], mp[k], o, &r, &ev);
            if (rc == ED_G_FAIL)
                break;
            rc = ED_G_OK;
            ce = L->e[k];
            cn = L->e[first + (j + L->len[i] - 1) % L->len[i]];
            cu = GE(ce)->cu;
            soft = cu != 0 && cu == GE(cn)->cu &&
                   GU(cu)->kind != ED_CU_POLYGON;
            for (nf = 0; soft && nf < ev.n; nf++)
                ed_g_eflags(s, ev.a[nf], ED_E_SOFT | ED_E_SMOOTH, 0);
            for (nf = 0; nf < ev.n; nf++)
                ed_hv_push(&cl, ev.a[nf]);
        }
    /* the outline at the new place */
    for (i = 0, first = 0; i < L->nl && rc == ED_G_OK; first += L->len[i],
         i++)
        for (j = 0; j < L->len[i]; j++) {
            k = first + j;
            ev.n = 0;
            rc = ed_g_line2(s, mp[k], mp[first + (j + 1) % L->len[i]], o,
                            &r, &ev);
            if (rc == ED_G_FAIL)
                break;
            rc = ED_G_OK;
            ucu = map_curve(s, &cfrom, &cto, GE(L->e[k])->cu, dv);
            for (nf = 0; ucu != 0 && nf < ev.n; nf++)
                ed_g_ecurve(s, ev.a[nf], ucu);
            for (nf = 0; nf < ev.n; nf++)
                ed_hv_push(&ol, ev.a[nf]);
        }
    if (rc != ED_G_OK)
        goto out;

    /* sort out the faces in the new plane over the outline */
    nf = ED_GN(s, ED_GF);
    for (i = 1; i < nf; i++) {
        g = (ed_h)i;
        if (!ed_g_alive(s, ED_GF, g) ||
            1.0 - fabs(ed_v3_dot(GF(g)->pl.n, n)) > PARALLEL ||
            !ed_g_fsample(s, g, &q) ||
            fabs(ed_plane_dist(&dpl, q)) >= s->tol ||
            !ed_g_pin(mp, L->len[0], ax, q))
            continue;
        hi = -1;
        for (j = 1, first = L->len[0]; j < L->nl; first += L->len[j], j++)
            if (ed_g_pin(mp + first, L->len[j], ax, q))
                hi = j;
        if (hi > 0) {
            if (!hmat[hi])
                kill_face(s, g, &kl);   /* it filled a hole */
        } else if ((oi = old_at(s, &old, n, q)) >= 0 &&
                   ed_v3_dot(old.a[oi].pl.n, ex) < 0.0) {
            kill_face(s, g, &kl);       /* push through: a hole there */
        } else {
            if (ed_v3_dot(GF(g)->pl.n, ex) < 0.0)
                ed_g_flip(s, g);
            if (top != NULL && *top == 0)
                *top = g;
        }
    }
    if (newface && flipped && !lone)
        ed_g_flip(s, f);

    /* the part of an old face where a side face lies: the face moved
       through it, if that leaves the same on both sides of it: a pocket
       behind it (the doorway notch: air both sides), or solid added in
       front of it (two blocks join).  Else it is the side face (an inner
       wall that a step now shows).  Not with Ctrl: the start face stays,
       and so does the solid behind it. */
    for (k = 0; k < L->np && !newface; k++) {
        if (!oside[k])
            continue;
        side_at(L, k, n, dv, &spl, &q);
        while ((g = face_at(s, &spl, q)) != 0 &&
               (ed_v3_dot(GF(g)->pl.n, spl.n) > 0.0) == (dist < 0.0))
            kill_face(s, g, &kl);
    }

    /* faces that face finding made where there was none, in the new
       plane or a side's plane but off the face and the sides: an old
       hole that a new line closed (the push opened a pocket) */
    nf = ED_GN(s, ED_GF);
    for (i = 1; i < nf; i++) {
        g = (ed_h)i;
        if (!ed_g_alive(s, ED_GF, g) || !ed_g_fsample(s, g, &q))
            continue;
        want = 0;
        in = 0;
        if (1.0 - fabs(ed_v3_dot(GF(g)->pl.n, n)) <= PARALLEL &&
            fabs(ed_plane_dist(&dpl, q)) < s->tol) {
            want = 1;
            in = ed_g_pin(mp, L->len[0], ax, q);
        }
        for (k = 0; k < L->np && !in; k++) {
            side_at(L, k, n, dv, &spl, &ea);
            if (1.0 - fabs(ed_v3_dot(GF(g)->pl.n, spl.n)) > PARALLEL ||
                fabs(ed_plane_dist(&spl, q)) >= s->tol)
                continue;
            want = 1;
            side_ab(L, k, &ea, &eb);
            in = in_side(ea, eb, dv, q);
        }
        if (want && !in && old_at(s, &old, GF(g)->pl.n, q) < 0)
            kill_face(s, g, &kl);
    }

    /* the side faces look out of the solid: away from the outline where
       material is added (or the face stood alone, or Ctrl made a new
       face: it looks along the push, so the walls look out of the swept
       block), into it for a pocket or a hole.  Face finding alone may
       follow the wrong neighbor: the wall closed last in a push through
       matches the cap that is then removed.  Every face in a side's
       strip counts: an old face the step above kept already looks this
       way, and a side may lie partly on an old face, partly not. */
    nf = ED_GN(s, ED_GF);
    for (k = 0; k < L->np; k++) {
        side_at(L, k, n, dv, &spl, &q);
        side_ab(L, k, &ea, &eb);
        for (i = 1; i < nf; i++) {
            g = (ed_h)i;
            if (!ed_g_alive(s, ED_GF, g) ||
                1.0 - fabs(ed_v3_dot(GF(g)->pl.n, spl.n)) > PARALLEL ||
                !ed_g_fsample(s, g, &q) ||
                fabs(ed_plane_dist(&spl, q)) >= s->tol ||
                !in_side(ea, eb, dv, q))
                continue;
            if (ed_v3_dot(GF(g)->pl.n, spl.n) *
                (keep || dist > 0.0 ? 1.0 : -1.0) < 0.0)
                ed_g_flip(s, g);
        }
    }

    /* side faces coplanar with an old neighbor: one face; old outline
       edges with no face left: gone */
    er = (ed_h *)ed_malloc((size_t)(L->np + cl.n + kl.n + ol.n + 1) *
                           sizeof(ed_h));
    ev.n = 0;
    for (i = 0; i < L->np; i++) {
        ce = L->e[i];
        if (!ed_g_alive(s, ED_GE, ce) || ed_hv_has(&ev, ce))
            continue;
        if (GE(ce)->c == 0) {
            er[ner++] = ce;
            ed_hv_push(&ev, ce);
            continue;
        }
        if (newface || ed_g_nfaces(s, ce) != 2)
            continue;
        g = ed_g_cface(s, GE(ce)->c);
        land = ed_g_cface(s, GC(GE(ce)->c)->rn);
        if (g != land && coplanar(s, g, land)) {
            er[ner++] = ce;
            ed_hv_push(&ev, ce);
        }
    }
    /* the outline at the new place, where it landed on an old edge
       between faces in one plane (a step pulled level with the next) */
    for (i = 0; i < ol.n && !newface; i++) {
        ce = ol.a[i];
        if (!ed_g_alive(s, ED_GE, ce) || ed_hv_has(&ev, ce) ||
            GE(ce)->c == 0 || ed_g_nfaces(s, ce) != 2)
            continue;
        g = ed_g_cface(s, GE(ce)->c);
        land = ed_g_cface(s, GC(GE(ce)->c)->rn);
        if (g != land && coplanar(s, g, land) &&
            ed_v3_dot(GF(g)->pl.n, GF(land)->pl.n) > 0.0) {
            er[ner++] = ce;
            ed_hv_push(&ev, ce);
        }
    }
    /* corner lines no face uses: the sides on both sides went (an old
       corner edge above a notch) */
    for (i = 0; i < cl.n; i++) {
        ce = cl.a[i];
        if (ed_g_alive(s, ED_GE, ce) && GE(ce)->c == 0 &&
            !ed_hv_has(&ev, ce)) {
            er[ner++] = ce;
            ed_hv_push(&ev, ce);
        }
    }
    /* edges of faces removed here, left on no face */
    for (i = 0; i < kl.n; i++) {
        ce = kl.a[i];
        if (ed_g_alive(s, ED_GE, ce) && GE(ce)->c == 0 &&
            !ed_hv_has(&ev, ce)) {
            er[ner++] = ce;
            ed_hv_push(&ev, ce);
        }
    }
    if (ner > 0)
        ed_g_erase(s, er, ner, o);
    ed_g_curve_gc(s);
out:
    ed_free(mp);
    ed_free(hmat);
    ed_free(oside);
    ed_free(er);
    ed_hv_free(&done);
    ed_hv_free(&ev);
    ed_hv_free(&cfrom);
    ed_hv_free(&cto);
    ed_hv_free(&cl);
    ed_hv_free(&kl);
    ed_hv_free(&ol);
    olds_free(&old);
    return rc;
}

/* ---- the limit ------------------------------------------------------ */

int    ed_g_cut;
double ed_g_cutdist;

/* q (on the face's plane) within tol of the loops' edges */
static int on_outline(const ed_gloops *L, ed_v3 q, double tol)
{
    int i, j, first;

    for (i = 0, first = 0; i < L->nl; first += L->len[i], i++)
        for (j = 0; j < L->len[i]; j++)
            if (ed_seg_pt(L->p[first + j],
                          L->p[first + (j + 1) % L->len[i]], q, NULL) <= tol)
                return 1;
    return 0;
}

/* q (on the face's plane) strictly inside the loops */
static int inside(const ed_gloops *L, ed_v3 n, ed_v3 q)
{
    int i, first, in = 0, ax = ed_g_dom(n);

    for (i = 0, first = 0; i < L->nl; first += L->len[i], i++)
        in ^= ed_g_pin(L->p + first, L->len[i], ax, q);
    return in;
}

/* q (on the face's plane): inside the loops, or on an edge of them */
static int has_closed(const ed_gloops *L, ed_v3 n, ed_v3 q, double tol)
{
    return inside(L, n, q) || on_outline(L, q, tol);
}

/* Is v a corner of face g? */
static int at_vertex(ed_eset *s, ed_h g, ed_h v)
{
    ed_h l, c0, c;

    for (l = GF(g)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            if (ed_g_cfrom(s, c) == v)
                return 1;
            c = GC(c)->n;
        } while (c != c0);
    }
    return 0;
}

static double c2(ed_v3 p, int i)
{
    return i == 0 ? p.x : (i == 1 ? p.y : p.z);
}

/* Segments ab and cd, dropped along axis ax: where they cross, more
   than tol from the ends of both, *s on ab.  0 if they don't, or are
   parallel.  (An end on the other: a vertex or a corner, tested so.) */
static int cross2(ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d, int ax, double tol,
                  double *s)
{
    int u = (ax + 1) % 3, w = (ax + 2) % 3;
    double rx = c2(b, u) - c2(a, u), ry = c2(b, w) - c2(a, w);
    double qx = c2(d, u) - c2(c, u), qy = c2(d, w) - c2(c, w);
    double ex = c2(c, u) - c2(a, u), ey = c2(c, w) - c2(a, w);
    double den = rx * qy - ry * qx, t, r, lr, lq;
    double sc = (fabs(rx) + fabs(ry)) * (fabs(qx) + fabs(qy));

    if (fabs(den) <= 1e-12 * sc || sc == 0.0)
        return 0;
    t = (ex * qy - ey * qx) / den;
    r = (ex * ry - ey * rx) / den;
    lr = sqrt(rx * rx + ry * ry);
    lq = sqrt(qx * qx + qy * qy);
    if (t * lr <= tol || (1.0 - t) * lr <= tol || r * lq <= tol ||
        (1.0 - r) * lq <= tol)
        return 0;
    *s = t;
    return 1;
}

/* How far face f can move along dir (unit) before it meets other
   geometry, up to far.  str: the push stretches the neighbors; a
   vertex that comes onto the outline then folds one.  Else the sides
   are new faces, and a vertex in a side's plane only lies on it. */
static double limit(ed_eset *s, ed_h f, const ed_gloops *L, ed_v3 dir,
                    double far, int str)
{
    ed_v3 n = GF(f)->pl.n, p0 = L->p[0], a, b, q, w;
    ed_u8 *on;
    ed_gloops G;
    double best = far, tol = s->tol, t, ta, tb, x;
    int nv = ED_GN(s, ED_GV), ne = ED_GN(s, ED_GE), nf = ED_GN(s, ED_GF);
    int i, j, ax = ed_g_dom(n), ia, ib;
    ed_h c0, c, g;
    ed_v3 uf;

    on = (ed_u8 *)ed_calloc((size_t)nv, 1);
    for (i = 0; i < L->np; i++)
        on[L->v[i]] = 1;
    /* a face across the outline leans over the face: met at once */
    for (j = 0; j < L->np && best > 0.0; j++) {
        ed_h e = L->e[j], cf = 0;

        c0 = c = GE(e)->c;
        do {
            if (ed_g_cface(s, c) == f)
                cf = c;
            c = GC(c)->rn;
        } while (c != c0);
        if (cf == 0)
            continue;
        uf = ed_v3_cross(n, ed_v3_sub(GV(ed_g_cto(s, cf))->p,
                                      GV(ed_g_cfrom(s, cf))->p));
        do {
            g = ed_g_cface(s, c);
            if (g != f) {
                w = ed_v3_norm(ed_v3_cross(GF(g)->pl.n, ed_v3_sub(
                    GV(ed_g_cto(s, c))->p, GV(ed_g_cfrom(s, c))->p)));
                if (ed_v3_dot(w, dir) > PERP &&
                    ed_v3_dot(w, ed_v3_norm(uf)) > PERP)
                    best = 0.0;
            }
            c = GC(c)->rn;
        } while (c != c0);
    }
    /* a vertex enters the face */
    for (i = 1; i < nv; i++) {
        if (on[i] || !ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        a = GV(i)->p;
        t = ed_v3_dot(ed_v3_sub(a, p0), dir);
        if (t <= tol || t >= best)
            continue;
        q = ed_v3_sub(a, ed_v3_scale(dir, t));
        if (str ? has_closed(L, n, q, tol) :
                  inside(L, n, q) && !on_outline(L, q, tol))
            best = t;
    }
    /* an edge crosses an edge of the face; an edge from a corner leans
       over the face */
    for (i = 1; i < ne; i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i))
            continue;
        ia = on[GE(i)->v[0]];
        ib = on[GE(i)->v[1]];
        a = GV(GE(i)->v[0])->p;
        b = GV(GE(i)->v[1])->p;
        ta = ed_v3_dot(ed_v3_sub(a, p0), dir);
        tb = ed_v3_dot(ed_v3_sub(b, p0), dir);
        if (ta <= tol && tb <= tol)
            continue;
        if (ia != ib) {
            if (ib) {
                q = a;
                a = b;
                b = q;
                x = ta;
                ta = tb;
                tb = x;
            }
            /* from corner a: a little way along, dropped on the plane */
            w = ed_v3_sub(b, a);
            w = ed_v3_sub(w, ed_v3_scale(n, ed_v3_dot(w, n)));
            x = ed_v3_len(w);
            if (tb > tol && x > tol) {
                q = ed_v3_add(a, ed_v3_scale(w, 4.0 * tol / x));
                if (inside(L, n, q) && !on_outline(L, q, 2.0 * tol))
                    best = 0.0;
            }
        }
        for (j = 0; j < L->np; j++) {
            ed_h e = L->e[j];
            ed_h v0 = GE(e)->v[0], v1 = GE(e)->v[1];

            if (e == (ed_h)i || v0 == GE(i)->v[0] || v0 == GE(i)->v[1] ||
                v1 == GE(i)->v[0] || v1 == GE(i)->v[1])
                continue;
            if (!cross2(a, b, GV(v0)->p, GV(v1)->p, ax, tol, &x))
                continue;
            t = ta + x * (tb - ta);
            if (t > tol && t < best)
                best = t;
        }
    }
    /* a corner meets a face */
    for (i = 1; i < nf && best > tol; i++) {
        if ((ed_h)i == f || !ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        for (j = 0; j < L->np; j++) {
            if (!ed_plane_ray(&GF(i)->pl, L->p[j], dir, &t) || t <= tol ||
                t >= best)
                continue;
            /* a face at this corner meets it only there */
            if (at_vertex(s, (ed_h)i, L->v[j]))
                continue;
            q = ed_v3_add(L->p[j], ed_v3_scale(dir, t));
            ed_g_floops(s, (ed_h)i, &G);
            if (has_closed(&G, GF(i)->pl.n, q, tol))
                best = t;
            ed_g_lfree(&G);
        }
    }
    ed_free(on);
    return best < 0.0 ? 0.0 : best;
}

int ed_g_twisted(ed_eset *s)
{
    int i, n = 0;
    ed_h c1, c2;

    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i) || (c1 = GE(i)->c) == 0 ||
            (c2 = GC(c1)->rn) == c1 || GC(c2)->rn != c1)
            continue;
        if ((GC(c1)->fl & ED_C_REV) == (GC(c2)->fl & ED_C_REV))
            n++;
    }
    return n;
}

double ed_g_pushlimit(ed_eset *s, ed_h f, double dist, int newface)
{
    ed_gloops L;
    double t;
    int str;

    if (!ed_g_alive(s, ED_GF, f) || dist == 0.0)
        return 0.0;
    ed_g_floops(s, f, &L);
    str = !newface && stretchable(s, f, &L, GF(f)->pl.n);
    t = limit(s, f, &L, ed_v3_scale(GF(f)->pl.n, dist < 0.0 ? -1.0 : 1.0),
              fabs(dist), str);
    ed_g_lfree(&L);
    return dist < 0.0 ? -t : t;
}

int ed_g_pushpull(ed_eset *s, ed_h f, double dist, int newface,
                  const ed_gopt *o, ed_h *top)
{
    ed_gloops L;
    ed_v3 dv;
    double t;
    int rc, str, tw;

    if (top != NULL)
        *top = 0;
    ed_g_cut = 0;
    ed_g_cutdist = 0.0;
    if (!ed_g_alive(s, ED_GF, f))
        return ED_G_FAIL;
    if (fabs(dist) < s->tol)
        return ED_G_SHORT;
    tw = ed_g_twisted(s);
    ed_g_floops(s, f, &L);
    str = !newface && stretchable(s, f, &L, GF(f)->pl.n);
    t = limit(s, f, &L, ed_v3_scale(GF(f)->pl.n, dist < 0.0 ? -1.0 : 1.0),
              fabs(dist), str);
    if (t < fabs(dist)) {
        dist = dist < 0.0 ? -t : t;
        ed_g_cut = 1;
        ed_g_cutdist = t < s->tol ? 0.0 : dist;
        if (t < s->tol) {
            ed_g_lfree(&L);
            return ED_G_SHORT;
        }
        str = 0;        /* it lands: the sides that meet there must go */
    }
    dv = ed_v3_scale(GF(f)->pl.n, dist);
    if (str) {
        rc = stretch(s, f, &L, dist, dv);
        if (top != NULL)
            *top = f;
    } else {
        rc = extrude(s, f, &L, dist, dv, newface, o, top);
    }
    ed_g_lfree(&L);
    /* the last guard: no face turned inside out against a neighbor */
    if (rc == ED_G_OK && ed_g_twisted(s) > tw) {
        ed_g_why = "a face would turn inside out";
        rc = ED_G_FAIL;
    }
    return rc;
}

/* ---- a push that goes on ------------------------------------------- */

/* While the mouse drags a face, most moves change nothing but how far
   it is: the same vertices, edges and faces, with the new face's
   corners further on.  Finding those once and moving them costs a small
   part of undoing the push and doing it again.

   The shape stays the same as long as the moving outline has met
   nothing.  It meets a vertex that lies under the face or on its
   outline (seen along the push), an edge that passes a corner or
   crosses an edge of the outline, and what limit() finds.  Past that,
   the sides weld to what is there: each push in full. */

#define GRIP 100.0              /* this many tolerances from both ends */

typedef struct {
    double hi, tol;
} meet;

static void met(meet *m, double t)
{
    if (t > m->tol && t < m->hi)    /* else at the start: always there */
        m->hi = t;
}

/* How near q comes to segment ab in the plane across n, squared; *u:
   where on ab.  Both dropped on that plane. */
static double near_seg(ed_v3 a, ed_v3 b, ed_v3 q, ed_v3 n, double *u)
{
    ed_v3 ab = ed_v3_sub(b, a), w = ed_v3_sub(q, a);
    double l;

    ab = ed_v3_sub(ab, ed_v3_scale(n, ed_v3_dot(ab, n)));
    w = ed_v3_sub(w, ed_v3_scale(n, ed_v3_dot(w, n)));
    l = ed_v3_dot(ab, ab);
    *u = l > 0.0 ? ed_v3_dot(w, ab) / l : 0.0;
    *u = *u < 0.0 ? 0.0 : *u > 1.0 ? 1.0 : *u;
    w = ed_v3_sub(w, ed_v3_scale(ab, *u));
    return ed_v3_dot(w, w);
}

/* What the outline L of face f of s (as it was before the push) meets
   along dir, into m. */
static void meets(ed_eset *s, ed_h f, const ed_gloops *L, ed_v3 dir,
                  int str, meet *m)
{
    ed_v3 n = GF(f)->pl.n, p0 = L->p[0], a, b, q, lo, hi;
    double r = 4.0 * m->tol, t, ta, tb, u;
    ed_box box;
    ed_u8 *on;
    int i, j, ax = ed_g_dom(n), ux = (ax + 1) % 3, wx = (ax + 2) % 3;
    ed_h v0, v1;

    /* what is not over the outline's box is not met (the box across the
       push, with the slope of n against its main axis taken in) */
    ed_box_clear(&box);
    for (i = 0; i < L->np; i++)
        ed_box_add(&box, L->p[i]);
    lo = box.lo;
    hi = box.hi;
    on = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GV), 1);
    for (i = 0; i < L->np; i++)
        on[L->v[i]] = 1;
    for (i = 1; i < ED_GN(s, ED_GV); i++) {
        if (on[i] || !ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        a = GV(i)->p;
        t = ed_v3_dot(ed_v3_sub(a, p0), dir);
        if (t <= m->tol)
            continue;
        q = ed_v3_sub(a, ed_v3_scale(dir, t));
        if (c2(q, ux) < c2(lo, ux) - r || c2(q, ux) > c2(hi, ux) + r ||
            c2(q, wx) < c2(lo, wx) - r || c2(q, wx) > c2(hi, wx) + r)
            continue;
        if (inside(L, n, q) || on_outline(L, q, r))
            met(m, t);
    }
    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i))
            continue;
        v0 = GE(i)->v[0];
        v1 = GE(i)->v[1];
        a = GV(v0)->p;
        b = GV(v1)->p;
        ta = ed_v3_dot(ed_v3_sub(a, p0), dir);
        tb = ed_v3_dot(ed_v3_sub(b, p0), dir);
        if (ta <= m->tol && tb <= m->tol)
            continue;
        a = ed_v3_sub(a, ed_v3_scale(dir, ta));
        b = ed_v3_sub(b, ed_v3_scale(dir, tb));
        if ((c2(a, ux) < c2(lo, ux) - r && c2(b, ux) < c2(lo, ux) - r) ||
            (c2(a, ux) > c2(hi, ux) + r && c2(b, ux) > c2(hi, ux) + r) ||
            (c2(a, wx) < c2(lo, wx) - r && c2(b, wx) < c2(lo, wx) - r) ||
            (c2(a, wx) > c2(hi, wx) + r && c2(b, wx) > c2(hi, wx) + r))
            continue;
        for (j = 0; j < L->np; j++) {
            if (L->v[j] != v0 && L->v[j] != v1 &&
                near_seg(a, b, L->p[j], n, &u) <= r * r)
                met(m, ta + u * (tb - ta));
            if (GE(L->e[j])->v[0] == v0 || GE(L->e[j])->v[0] == v1 ||
                GE(L->e[j])->v[1] == v0 || GE(L->e[j])->v[1] == v1)
                continue;
            if (cross2(a, b, GV(GE(L->e[j])->v[0])->p,
                       GV(GE(L->e[j])->v[1])->p, ax, m->tol, &u))
                met(m, ta + u * (tb - ta));
        }
    }
    ed_free(on);
    t = limit(s, f, L, dir, 1.0e30, str);
    if (t < 1.0e30)
        met(m, t > 2.0 * m->tol ? t : 2.0 * m->tol);
}

void ed_g_gripfree(ed_ggrip *g)
{
    ed_hv_free(&g->v);
    ed_hv_free(&g->cu);
    ed_hv_free(&g->f);
    ed_free(g->p);
    ed_free(g->c);
    ed_free(g->fd);
    memset(g, 0, sizeof *g);
}

/* the corners, curves and faces at the new place; 0: something there
   is not the outline's alone */
static int grip_parts(ed_eset *s, const ed_gloops *L, const ed_jrnl *j,
                      ed_ggrip *g)
{
    ed_v3 dv = ed_v3_scale(g->n, g->d), p;
    ed_u8 *mv, *fs = NULL;
    ed_h v, e, e0, c, c0, l, f;
    double t, dn;
    int i, k, want = 0, ok = 0, all;

    mv = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GV), 1);
    for (i = 0; i < L->np; i++) {           /* its corners, each once */
        for (k = 0; k < i && L->v[k] != L->v[i]; k++)
            ;
        want += k == i;
    }
    g->p = (ed_v3 *)ed_malloc((size_t)(want + 1) * sizeof(ed_v3));
    for (i = 0; i < j->n; i++) {
        v = j->r[i].h;
        if (j->r[i].kind != ED_GV || !ed_g_alive(s, ED_GV, v))
            continue;
        p = GV(v)->p;
        t = ed_v3_dot(ed_v3_sub(p, L->p[0]), g->n);
        if (fabs(t - g->d) > 8.0 * s->tol)
            continue;
        for (k = 0; k < L->np; k++)
            if (ed_v3_dist(ed_v3_add(L->p[k], dv), p) <= 1e-9 *
                (1.0 + ed_v3_len(p)))
                break;
        if (k == L->np || g->v.n == want)
            goto out;
        mv[v] = 1;
        g->p[g->v.n] = L->p[k];
        ed_hv_push(&g->v, v);
    }
    if (g->v.n != want)
        goto out;
    /* their faces: those in the new plane go on with them, the others
       must hold the push direction */
    fs = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF), 1);
    for (i = 0; i < g->v.n; i++) {
        v = g->v.a[i];
        e0 = e = GV(v)->e;
        do {
            if (mv[GE(e)->v[0]] && mv[GE(e)->v[1]] && GE(e)->cu != 0 &&
                !ed_hv_has(&g->cu, GE(e)->cu))
                ed_hv_push(&g->cu, GE(e)->cu);
            c0 = c = GE(e)->c;
            while (c != 0) {
                f = ed_g_cface(s, c);
                if (!fs[f]) {
                    fs[f] = 1;
                    dn = ed_v3_dot(GF(f)->pl.n, g->n);
                    if (1.0 - fabs(dn) <= PARALLEL) {
                        all = 1;
                        for (l = GF(f)->l; l != 0; l = GL(l)->n) {
                            ed_h q0 = GL(l)->c, q = q0;

                            do {
                                all &= mv[ed_g_cfrom(s, q)];
                                q = GC(q)->n;
                            } while (q != q0);
                        }
                        if (!all)
                            goto out;
                        ed_hv_push(&g->f, f);
                    } else if (fabs(dn) > PERP) {
                        goto out;
                    }
                }
                c = GC(c)->rn;
                if (c == c0)
                    break;
            }
            e = ed_g_dnext(s, e, v);
        } while (e != e0);
    }
    g->c = (ed_v3 *)ed_malloc((size_t)(g->cu.n + 1) * sizeof(ed_v3));
    for (i = 0; i < g->cu.n; i++)
        g->c[i] = ed_v3_sub(GU(g->cu.a[i])->c, dv);
    g->fd = (double *)ed_malloc((size_t)(g->f.n + 1) * sizeof(double));
    for (i = 0; i < g->f.n; i++)
        g->fd[i] = GF(g->f.a[i])->pl.d +
                   ed_v3_dot(GF(g->f.a[i])->pl.n, dv);
    ok = 1;
out:
    ed_free(mv);
    ed_free(fs);
    return ok;
}

int ed_g_grip(ed_eset *was, ed_eset *s, ed_h f, double dist, int newface,
              const ed_jrnl *j, ed_ggrip *g)
{
    ed_gloops L;
    meet m;
    int str;

    ed_g_gripfree(g);
    if (!ed_g_alive(was, ED_GF, f) || j == NULL)
        return 0;
    g->n = ED_GFP(was, f)->pl.n;
    g->d = dist;
    ed_g_floops(was, f, &L);
    m.tol = s->tol;
    m.hi = 1.0e30;
    str = !newface && stretchable(was, f, &L, g->n);
    meets(was, f, &L, ed_v3_scale(g->n, dist < 0.0 ? -1.0 : 1.0), str, &m);
    g->lo = GRIP * s->tol;
    g->hi = m.hi - GRIP * s->tol;
    g->ok = fabs(dist) >= g->lo && fabs(dist) <= g->hi &&
            grip_parts(s, &L, j, g);
    ed_g_lfree(&L);
    return g->ok;
}

int ed_g_slide(ed_eset *s, ed_ggrip *g, double dist)
{
    ed_v3 dv;
    ed_plane pl;
    ed_gcurve u;
    int i;

    if (!g->ok || (dist < 0.0) != (g->d < 0.0) || fabs(dist) < g->lo ||
        fabs(dist) > g->hi)
        return 0;
    dv = ed_v3_scale(g->n, dist);
    for (i = 0; i < g->v.n; i++)
        ed_g_vmove(s, g->v.a[i], ed_v3_add(g->p[i], dv));
    for (i = 0; i < g->f.n; i++) {
        pl = GF(g->f.a[i])->pl;
        pl.d = g->fd[i] - ed_v3_dot(pl.n, dv);
        ed_g_fplane(s, g->f.a[i], &pl);
    }
    for (i = 0; i < g->cu.n; i++) {
        u = *GU(g->cu.a[i]);
        u.c = ed_v3_add(g->c[i], dv);
        ed_g_setcurve(s, g->cu.a[i], &u);
    }
    g->d = dist;
    return 1;
}
