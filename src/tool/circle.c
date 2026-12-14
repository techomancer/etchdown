/*
 * circle.c - the Circle and Polygon tools (UX_SPEC 8): click the
 * center, then the radius.  The shape lies in the face under the
 * center, else in the axis plane facing the camera; the arrow keys
 * choose the axis (right red, left green, up blue; again: automatic).
 * The Measurements box takes the radius, or "24s" for the segments
 * (sides); typed right after a shape, it redoes that shape.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5
#define ED_MAXSEG 999

typedef struct {
    const char *name;
    int  kind;                  /* ED_CU_CIRCLE or ED_CU_POLYGON */
    int  hint0, hint1;
    int  nseg;
    int  st;                    /* 0: center; 1: radius */
    ed_v3 c0, dir;
    ed_plane pl;
    double r;
    int  axis;                  /* arrow-key normal, -1 automatic */
    int  done, done_pos;        /* the last shape, for re-entry */
    ed_v3 d_c0, d_dir;
    ed_plane d_pl;
    double d_r;
} shape;

static shape circ = { "Circle", ED_CU_CIRCLE, ED_HINT_CIRCLE0,
                      ED_HINT_CIRCLE1, 24, 0, { 0, 0, 0 }, { 1, 0, 0 },
                      { { 0, 0, 1 }, 0 }, 0.0, -1, 0, 0, { 0, 0, 0 },
                      { 1, 0, 0 }, { { 0, 0, 1 }, 0 }, 0.0 };
static shape poly = { "Polygon", ED_CU_POLYGON, ED_HINT_POLY0,
                      ED_HINT_POLY1, 6, 0, { 0, 0, 0 }, { 1, 0, 0 },
                      { { 0, 0, 1 }, 0 }, 0.0, -1, 0, 0, { 0, 0, 0 },
                      { 1, 0, 0 }, { { 0, 0, 1 }, 0 }, 0.0 };

static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have, down, px, py;

/* the shape's points: n of them, the first along dir */
static void points(const shape *S, ed_v3 c, ed_v3 n, ed_v3 dir, double r,
                   ed_v3 *pts)
{
    ed_v3 y = ed_v3_cross(n, dir);
    double a;
    int i;

    for (i = 0; i < S->nseg; i++) {
        a = 2.0 * ED_PI * i / S->nseg;
        pts[i] = ed_v3_add(c, ed_v3_add(ed_v3_scale(dir, r * cos(a)),
                                        ed_v3_scale(y, r * sin(a))));
    }
}

static void infer(shape *S, ed_tctx *c)
{
    lock.on = S->st ? 3 : 0;
    lock.pl = S->pl;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             S->st ? &S->c0 : NULL, &lock, c->hidden, &cur);
    if (S->st) {
        ed_v3 d = ed_v3_sub(cur.p, S->c0);

        S->r = ed_v3_len(d);
        if (S->r > 0.0)
            S->dir = ed_v3_scale(d, 1.0 / S->r);
    }
}

static void show(shape *S, ed_tctx *c)
{
    ed_v3 *pts;
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, S->st ? &S->c0 : NULL, 0,
                            c->tips, lx, ly, c->ov, ED_TOOL_OV);
    if (S->st == 0 || S->r <= 0.0)
        return;
    pts = (ed_v3 *)ed_malloc((size_t)S->nseg * sizeof(ed_v3));
    points(S, S->c0, S->pl.n, S->dir, S->r, pts);
    for (i = 0; i < S->nseg; i++)
        ed_tl_line3(c, pts[i], pts[(i + 1) % S->nseg], ED_COL_EDGE, 1);
    ed_free(pts);
    ed_tl_length(c, S->r);
}

static void reset(shape *S, ed_tctx *c)
{
    S->st = 0;
    down = 0;
    c->hint = S->hint0;
    c->vcb[0] = '\0';
}

static void activate(shape *S, ed_tctx *c)
{
    reset(S, c);
    have = 0;
    S->done = 0;
    S->axis = -1;
    c->label = ED_VL_RADIUS;
    c->hface = 0;
    ed_tl_clear(c);
}

static void make(shape *S, ed_tctx *c, double r)
{
    ed_v3 *pts;
    ed_gcurve u;
    int rc;

    if (fabs(r) < c->m->as->tol)
        return;
    r = fabs(r);
    pts = (ed_v3 *)ed_malloc((size_t)S->nseg * sizeof(ed_v3));
    points(S, S->c0, S->pl.n, S->dir, r, pts);
    u.c = S->c0;
    u.n = S->pl.n;
    u.x = S->dir;
    u.r = r;
    u.a = 2.0 * ED_PI;
    u.kind = S->kind;
    u.nseg = S->nseg;
    u.fl = 0;
    rc = ed_md_poly(c->m, S->name, pts, S->nseg, 1, &u, &c->gopt);
    ed_free(pts);
    c->refused = rc == ED_G_FAIL;
    reset(S, c);
    if (rc != ED_G_OK)
        return;
    S->done = 1;
    S->done_pos = c->m->un.pos;
    S->d_c0 = S->c0;
    S->d_dir = S->dir;
    S->d_pl = S->pl;
    S->d_r = r;
    ed_tl_length(c, r);
}

static void event(shape *S, ed_tctx *c, const ed_tev *e)
{
    ed_v3 v;

    lx = e->x;
    ly = e->y;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        infer(S, c);
        show(S, c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (S->st == 0) {
            infer(S, c);
            S->c0 = cur.p;
            S->pl = ed_tl_plane(c, (double)lx, (double)ly, S->c0, S->axis);
            ed_tl_axes(S->pl.n, &S->dir, &v);
            S->r = 0.0;
            S->st = 1;
            S->done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = S->hint1;
            infer(S, c);
        } else {
            infer(S, c);
            make(S, c, S->r);
            infer(S, c);
        }
        show(S, c);
        return;
    case ED_TE_RELEASE:
        if (down && S->st == 1 && (abs(e->x - px) > DRAG ||
                                   abs(e->y - py) > DRAG)) {
            infer(S, c);
            make(S, c, S->r);
            infer(S, c);
            show(S, c);
        }
        down = 0;
        return;
    }
}

static int vcb(shape *S, ed_tctx *c, const ed_vcb *v)
{
    int redo = S->st == 0 && S->done && c->m->un.pos == S->done_pos &&
               c->m->un.n == S->done_pos;
    double r = S->st ? S->r : S->d_r;
    int n;

    if (v->kind != ED_VCB_LIST || v->n != 1)
        return 0;
    if (v->v[0].kind == ED_VV_SEGS) {
        n = (int)floor(v->v[0].v + 0.5);
        if (n < 3 || n > ED_MAXSEG)
            return 0;
        S->nseg = n;
        if (!redo) {
            if (have) {
                infer(S, c);
                show(S, c);
            }
            return 1;
        }
    } else if (v->v[0].kind == ED_VV_LEN) {
        if (S->st == 0 && !redo)
            return 0;
        r = v->v[0].v;
    } else {
        return 0;
    }
    if (S->st == 0) {
        ed_md_reenter(c->m);               /* re-entry */
        S->c0 = S->d_c0;
        S->dir = S->d_dir;
        S->pl = S->d_pl;
    }
    make(S, c, r);
    if (have) {
        infer(S, c);
        show(S, c);
    }
    return 1;
}

static void key(shape *S, int k)
{
    int a = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
            k == ED_TK_UP ? 2 : -1;

    if (S->st != 0 || a < 0)
        return;
    S->axis = S->axis == a ? -1 : a;
}

static void cancel(shape *S, ed_tctx *c)
{
    reset(S, c);
    if (have) {
        infer(S, c);
        show(S, c);
    } else {
        ed_tl_clear(c);
    }
}

static void refresh(shape *S, ed_tctx *c)
{
    if (have) {
        infer(S, c);
        show(S, c);
    }
}

/* ---- the two tools ---------------------------------------------------- */

static void c_act(ed_tctx *c) { activate(&circ, c); }
static void c_ev(ed_tctx *c, const ed_tev *e) { event(&circ, c, e); }
static int  c_vcb(ed_tctx *c, const ed_vcb *v) { return vcb(&circ, c, v); }
static void c_key(ed_tctx *c, int k) { ED_UNUSED(c); key(&circ, k); }
static void c_can(ed_tctx *c) { cancel(&circ, c); }
static void c_ref(ed_tctx *c) { refresh(&circ, c); }

static void p_act(ed_tctx *c) { activate(&poly, c); }
static void p_ev(ed_tctx *c, const ed_tev *e) { event(&poly, c, e); }
static int  p_vcb(ed_tctx *c, const ed_vcb *v) { return vcb(&poly, c, v); }
static void p_key(ed_tctx *c, int k) { ED_UNUSED(c); key(&poly, k); }
static void p_can(ed_tctx *c) { cancel(&poly, c); }
static void p_ref(ed_tctx *c) { refresh(&poly, c); }

const ed_tool ed_tool_circle = {
    "circle", ED_TN_NONE, c_act, c_ev, c_vcb, c_key, c_can, c_ref
};

const ed_tool ed_tool_polygon = {
    "polygon", ED_TN_NONE, p_act, p_ev, p_vcb, p_key, p_can, p_ref
};
