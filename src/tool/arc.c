/*
 * arc.c - the 2-point Arc tool (UX_SPEC 8): click the start, click the
 * end, then the bulge.  The arc lies in the face under the start, else
 * in the axis plane facing the camera (arrow keys choose it before the
 * first click).  Half Circle snaps the bulge, and so does Tangent to
 * Edge: the arc goes on from an edge at either end without a kink
 * (drawn cyan).  The Measurements box
 * takes the chord length (second point), then the bulge, "12r" for the
 * radius or "16s" for the segments; typed right after an arc, it redoes
 * that arc.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5
#define ED_MAXSEG 999

static int st;                  /* 0: start; 1: end; 2: bulge */
static ed_v3 p0, p1;
static ed_plane pl;
static double h;                /* bulge, signed along w */
static int half;                /* the bulge snapped to a half circle */
static int tangent;             /* ... tangent to an edge at an end */
static int nseg = 12;
static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have, down, px, py;
static int axis = -1;
static int done, done_pos;
static ed_v3 d_p0, d_p1;
static ed_plane d_pl;
static double d_h;

static double sgn(double x)
{
    return x < 0.0 ? -1.0 : 1.0;
}

/* w: in the plane, across the chord a-b */
static ed_v3 across(ed_v3 a, ed_v3 b, ed_v3 n)
{
    return ed_v3_norm(ed_v3_cross(n, ed_v3_sub(b, a)));
}

/* The arc a-b with bulge hh: nseg + 1 points and its curve.  Returns 0
   if it is too flat. */
static int arcpts(ed_v3 a, ed_v3 b, ed_v3 n, double hh, double tol,
                  ed_v3 *pts, ed_gcurve *u)
{
    ed_v3 m = ed_v3_lerp(a, b, 0.5), w = across(a, b, n), c, x, y, bp;
    double l = 0.5 * ed_v3_dist(a, b), r, th, t;
    int i;

    if (fabs(hh) < tol || l < tol)
        return 0;
    r = (l * l + hh * hh) / (2.0 * fabs(hh));
    c = ed_v3_add(m, ed_v3_scale(w, sgn(hh) * (fabs(hh) - r)));
    x = ed_v3_scale(ed_v3_sub(a, c), 1.0 / r);
    th = atan2(l, r - fabs(hh));        /* half the sweep */
    bp = ed_v3_add(m, ed_v3_scale(w, hh));
    y = ed_v3_cross(n, x);
    if (ed_v3_dist(ed_v3_add(c, ed_v3_scale(ed_v3_add(
            ed_v3_scale(x, cos(th)), ed_v3_scale(y, sin(th))), r)), bp) >
        ed_v3_dist(ed_v3_add(c, ed_v3_scale(ed_v3_add(
            ed_v3_scale(x, cos(th)), ed_v3_scale(y, -sin(th))), r)), bp)) {
        y = ed_v3_scale(y, -1.0);
        n = ed_v3_scale(n, -1.0);
    }
    for (i = 0; i <= nseg; i++) {
        t = 2.0 * th * i / nseg;
        pts[i] = ed_v3_add(c, ed_v3_scale(ed_v3_add(ed_v3_scale(x, cos(t)),
                                                    ed_v3_scale(y, sin(t))),
                                          r));
    }
    pts[0] = a;
    pts[nseg] = b;
    u->c = c;
    u->n = n;
    u->x = x;
    u->r = r;
    u->a = 2.0 * th;
    u->kind = ED_CU_ARC;
    u->nseg = nseg;
    u->fl = 0;
    return 1;
}

/* The bulge of the arc that leaves end P (O the other end) along t
   (unit, in the plane); w as across(p0, p1).  0 if none. */
static double tan_bulge(ed_v3 P, ed_v3 O, ed_v3 t, ed_v3 w, double l)
{
    double ca = ed_v3_dot(t, ed_v3_norm(ed_v3_sub(O, P))), a;

    ca = ca > 1.0 ? 1.0 : ca < -1.0 ? -1.0 : ca;
    a = acos(ca);
    if (a < 1e-6 || a > ED_PI - 0.02)
        return 0.0;             /* along the chord, or almost all round */
    return l * tan(0.5 * a) * sgn(ed_v3_dot(t, w));
}

/* Tangent to Edge: of the edges at p0 or p1 in the arc's plane, the one
   whose tangent bulge point is nearest the pointer, within the
   aperture.  An arc's or circle's edge gives its true tangent. */
static int tangent_h(ed_tctx *c, double l, double *hh)
{
    ed_eset *s = c->m->as;
    const ed_gedge *e;
    const ed_gcurve *u;
    ed_v3 m = ed_v3_lerp(p0, p1, 0.5), w = across(p0, p1, pl.n), P, O, Q, t;
    double bd = c->ap, d, x, y, ht;
    int i, k, found = 0;

    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE))
            continue;
        for (k = 0; k < 2; k++) {
            P = ED_GVP(s, e->v[k])->p;
            Q = ED_GVP(s, e->v[1 - k])->p;
            if (ed_v3_dist(P, p0) <= s->tol)
                O = p1;
            else if (ed_v3_dist(P, p1) <= s->tol)
                O = p0;
            else
                continue;
            t = ed_v3_sub(P, Q);
            if (e->cu != 0 && ed_g_alive(s, ED_GU, e->cu)) {
                u = ED_GUP(s, e->cu);
                d = ed_v3_dot(t, ed_v3_cross(u->n, ed_v3_sub(P, u->c)));
                t = ed_v3_scale(ed_v3_cross(u->n, ed_v3_sub(P, u->c)),
                                d < 0.0 ? -1.0 : 1.0);
            }
            if (ed_v3_len(t) <= 0.0)
                continue;
            t = ed_v3_norm(t);
            if (fabs(ed_v3_dot(t, pl.n)) > 1e-6)
                continue;       /* not in the arc's plane */
            ht = tan_bulge(P, O, t, w, l);
            if (ht == 0.0 ||
                !ed_cam_project(c->cam, ed_v3_add(m, ed_v3_scale(w, ht)),
                                &x, &y) ||
                (d = hypot(x - lx, y - ly)) > bd)
                continue;
            bd = d;
            *hh = ht;
            found = 1;
        }
    }
    return found;
}

static void infer(ed_tctx *c)
{
    ed_v3 m;
    double x, y, l;

    lock.on = st ? 3 : 0;
    lock.pl = pl;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st == 1 ? &p0 : NULL, &lock, c->hidden, &cur);
    if (st == 1)
        p1 = cur.p;
    if (st != 2)
        return;
    m = ed_v3_lerp(p0, p1, 0.5);
    h = ed_v3_dot(ed_v3_sub(cur.p, m), across(p0, p1, pl.n));
    l = 0.5 * ed_v3_dist(p0, p1);
    half = tangent = 0;
    if ((cur.type == ED_INF_FREE || cur.axis >= 0) && tangent_h(c, l, &h)) {
        tangent = 1;
    } else if (cur.type == ED_INF_FREE || cur.axis >= 0) {
        m = ed_v3_add(m, ed_v3_scale(across(p0, p1, pl.n), sgn(h) * l));
        if (ed_cam_project(c->cam, m, &x, &y) &&
            hypot(x - lx, y - ly) <= c->ap) {
            h = sgn(h) * l;
            half = 1;
        }
    }
}

static void show(ed_tctx *c)
{
    ed_v3 *pts;
    ed_gcurve u;
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, st == 1 ? &p0 : NULL, 0,
                            c->tips, lx, ly, c->ov, ED_TOOL_OV);
    if (st == 1) {
        ed_tl_length(c, ed_v3_dist(p0, p1));
    } else if (st == 2) {
        pts = (ed_v3 *)ed_malloc((size_t)(nseg + 1) * sizeof(ed_v3));
        if (arcpts(p0, p1, pl.n, h, c->m->as->tol, pts, &u))
            for (i = 0; i < nseg; i++)
                ed_tl_line3(c, pts[i], pts[i + 1], tangent ? ED_COL_CYAN :
                            ED_COL_EDGE, 1);
        else
            ed_tl_line3(c, p0, p1, ED_COL_EDGE, 1);
        ed_free(pts);
        if ((half || tangent) && c->stips != NULL)
            ed_tl_text(c, lx + 14, ly + 14,
                       c->stips[tangent ? ED_ST_TANGENT : ED_ST_HALF]);
        ed_tl_length(c, fabs(h));
    }
}

static void reset(ed_tctx *c)
{
    st = 0;
    down = 0;
    c->hint = ED_HINT_ARC0;
    c->label = ED_VL_LENGTH;
    c->vcb[0] = '\0';
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    done = 0;
    axis = -1;
    c->hface = 0;
    ed_tl_clear(c);
}

static void make(ed_tctx *c, double hh)
{
    ed_v3 *pts;
    ed_gcurve u;
    int rc;

    pts = (ed_v3 *)ed_malloc((size_t)(nseg + 1) * sizeof(ed_v3));
    if (!arcpts(p0, p1, pl.n, hh, c->m->as->tol, pts, &u)) {
        ed_free(pts);
        return;
    }
    rc = ed_md_poly(c->m, "Arc", pts, nseg + 1, 0, &u, &c->gopt);
    ed_free(pts);
    c->refused = rc == ED_G_FAIL;
    reset(c);
    if (rc != ED_G_OK)
        return;
    done = 1;
    done_pos = c->m->un.pos;
    d_p0 = p0;
    d_p1 = p1;
    d_pl = pl;
    d_h = hh;
    c->label = ED_VL_BULGE;
    ed_tl_length(c, fabs(hh));
}

static void to_bulge(ed_tctx *c)
{
    if (ed_v3_dist(p0, p1) < c->m->as->tol)
        return;
    st = 2;
    c->hint = ED_HINT_ARC2;
    c->label = ED_VL_BULGE;
}

static void event(ed_tctx *c, const ed_tev *e)
{
    lx = e->x;
    ly = e->y;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        infer(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        infer(c);
        if (st == 0) {
            p0 = p1 = cur.p;
            pl = ed_tl_plane(c, (double)lx, (double)ly, p0, axis);
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_ARC1;
        } else if (st == 1) {
            to_bulge(c);
        } else {
            make(c, h);
        }
        infer(c);
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            infer(c);
            to_bulge(c);
            infer(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    int redo = st == 0 && done && c->m->un.pos == done_pos &&
               c->m->un.n == done_pos;
    double hh = st == 2 ? h : d_h, l, r;
    ed_v3 d;
    int n;

    if (v->kind != ED_VCB_LIST || v->n != 1)
        return 0;
    if (st == 1) {
        if (v->v[0].kind != ED_VV_LEN)
            return 0;
        d = ed_v3_sub(p1, p0);
        if (ed_v3_len(d) <= 0.0)
            return 0;
        p1 = ed_v3_add(p0, ed_v3_scale(ed_v3_norm(d), v->v[0].v));
        to_bulge(c);
        if (have) {
            infer(c);
            show(c);
        }
        return 1;
    }
    if (st != 2 && !redo)
        return 0;
    if (redo) {
        p0 = d_p0;
        p1 = d_p1;
        pl = d_pl;
    }
    l = 0.5 * ed_v3_dist(p0, p1);
    switch (v->v[0].kind) {
    case ED_VV_SEGS:
        n = (int)floor(v->v[0].v + 0.5);
        if (n < 2 || n > ED_MAXSEG)
            return 0;
        nseg = n;
        if (!redo) {
            if (have)
                show(c);
            return 1;
        }
        break;
    case ED_VV_LEN:
        hh = v->v[0].v * (hh < -ED_G_TOL ? -1.0 : 1.0);  /* + if none */
        break;
    case ED_VV_RADIUS:
        r = fabs(v->v[0].v);
        if (r < l)
            return 0;
        hh = sgn(hh) * (r - sqrt(r * r - l * l));
        break;
    default:
        return 0;
    }
    if (redo)
        ed_md_reenter(c->m);
    make(c, hh);
    if (have) {
        infer(c);
        show(c);
    }
    return 1;
}

static void key(ed_tctx *c, int k)
{
    int a = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
            k == ED_TK_UP ? 2 : -1;

    ED_UNUSED(c);
    if (st != 0 || a < 0)
        return;
    axis = axis == a ? -1 : a;
}

static void cancel(ed_tctx *c)
{
    reset(c);
    if (have) {
        infer(c);
        show(c);
    } else {
        ed_tl_clear(c);
    }
}

static void refresh(ed_tctx *c)
{
    if (have) {
        infer(c);
        show(c);
    }
}

const ed_tool ed_tool_arc = {
    "arc", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
