/*
 * rect.c - the Rectangle tool (UX_SPEC 8): two corners, in the plane of
 * the face under the first click, else the axis plane facing the camera
 * (the arrow keys choose it: right red, left green, up blue).  Square
 * and Golden Section snap the second corner.  The Measurements box
 * takes "w,h" ("40," changes the width only, ",20" the depth only); a
 * negative value goes the other way.  Typed right after a rectangle,
 * it redoes that rectangle (UX_SPEC 7.1).
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5
#define PHI  1.6180339887498949

static int st;                  /* 0: first corner; 1: second */
static ed_v3 p0, u, v;
static ed_plane pl;
static ed_inf cur;
static ed_ilock lock;
static double ca, cb;           /* sizes along u and v, signed */
static int snap;                /* 0, or ED_ST_* + 1 */
static int lx, ly, have, down, px, py;
static int axis = -1;           /* arrow-key plane, -1 automatic */
static int done, done_pos;      /* the last rectangle, for re-entry */
static ed_v3 d_p0, d_u, d_v;
static ed_plane d_pl;
static double d_a, d_b;

/* the side a typed size goes to: the cursor's, or + if the cursor is
   (within the tolerance) still on the first corner */
static double sgn(double x)
{
    return x < -ED_G_TOL ? -1.0 : 1.0;
}

static void corners(ed_v3 o, ed_v3 a, ed_v3 b, double sa, double sb,
                    ed_v3 *q)
{
    q[0] = o;
    q[1] = ed_v3_add(o, ed_v3_scale(a, sa));
    q[2] = ed_v3_add(q[1], ed_v3_scale(b, sb));
    q[3] = ed_v3_add(o, ed_v3_scale(b, sb));
}

static void infer(ed_tctx *c)
{
    lock.on = st ? 3 : 0;
    lock.pl = pl;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &p0 : NULL, &lock, c->hidden, &cur);
}

/* the sizes from the cursor, with the shape snaps */
static void track(ed_tctx *c)
{
    static const double ratio[3] = { 1.0, PHI, 1.0 / PHI };
    ed_v3 d, q;
    double x, y, nb;
    int k;

    infer(c);
    d = ed_v3_sub(cur.p, p0);
    ca = ed_v3_dot(d, u);
    cb = ed_v3_dot(d, v);
    snap = 0;
    if ((cur.type != ED_INF_FREE && cur.axis < 0) || fabs(ca) <= 0.0 ||
        fabs(cb) <= 0.0)
        return;
    for (k = 0; k < 3; k++) {
        nb = sgn(cb) * fabs(ca) * ratio[k];
        q = ed_v3_add(ed_v3_add(p0, ed_v3_scale(u, ca)),
                      ed_v3_scale(v, nb));
        if (ed_cam_project(c->cam, q, &x, &y) &&
            hypot(x - lx, y - ly) <= c->ap) {
            cb = nb;
            snap = k == 0 ? ED_ST_SQUARE + 1 : ED_ST_GOLDEN + 1;
            return;
        }
    }
}

static void show(ed_tctx *c)
{
    ed_v3 q[4];
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    if (st == 0 || (cur.type != ED_INF_FREE && cur.axis < 0))
        c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly,
                                c->ov, ED_TOOL_OV);
    if (st == 0)
        return;
    corners(p0, u, v, ca, cb, q);
    for (i = 0; i < 4; i++)
        ed_tl_line3(c, q[i], q[(i + 1) % 4], ED_COL_EDGE, 1);
    if (snap) {
        i = c->nov;
        ed_tl_line3(c, q[0], q[2], ED_COL_EDGE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_LONG;
        if (c->stips != NULL)
            ed_tl_text(c, lx + 14, ly + 14, c->stips[snap - 1]);
    }
    ed_tl_dims(c, fabs(ca), fabs(cb));
}

static void reset(ed_tctx *c)
{
    st = 0;
    down = 0;
    c->hint = ED_HINT_RECT0;
    c->vcb[0] = '\0';
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    done = 0;
    axis = -1;
    c->label = ED_VL_DIMS;
    c->hface = 0;
    ed_tl_clear(c);
}

static void make(ed_tctx *c, double a, double b)
{
    ed_v3 q[4];
    int rc;

    if (fabs(a) < c->m->as->tol || fabs(b) < c->m->as->tol)
        return;
    corners(p0, u, v, a, b, q);
    rc = ed_md_poly(c->m, "Rectangle", q, 4, 1, NULL, &c->gopt);
    c->refused = rc == ED_G_FAIL;
    reset(c);
    if (rc != ED_G_OK)
        return;
    done = 1;
    done_pos = c->m->un.pos;
    d_p0 = p0;
    d_u = u;
    d_v = v;
    d_pl = pl;
    d_a = a;
    d_b = b;
    ed_tl_dims(c, fabs(a), fabs(b));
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
        if (st)
            track(c);
        else
            infer(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 0) {
            infer(c);
            p0 = cur.p;
            pl = ed_tl_plane(c, (double)lx, (double)ly, p0, axis);
            ed_tl_axes(pl.n, &u, &v);
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_RECT1;
            track(c);
        } else {
            track(c);
            make(c, ca, cb);
            infer(c);
        }
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            track(c);
            make(c, ca, cb);            /* press, drag, release */
            infer(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *val)
{
    double a, b;
    int i;

    if (val->kind != ED_VCB_LIST || val->n < 1 || val->n > 2)
        return 0;
    for (i = 0; i < val->n; i++)
        if (val->v[i].kind != ED_VV_LEN && val->v[i].kind != ED_VV_NONE)
            return 0;
    if (st == 1) {
        a = ca;
        b = cb;
    } else if (done && c->m->un.pos == done_pos &&
               c->m->un.n == done_pos) {
        ed_md_reenter(c->m);               /* re-entry: redo it resized */
        p0 = d_p0;
        u = d_u;
        v = d_v;
        pl = d_pl;
        a = d_a;
        b = d_b;
    } else {
        return 0;
    }
    if (val->v[0].kind == ED_VV_LEN)
        a = val->v[0].v * sgn(a);
    if (val->n > 1 && val->v[1].kind == ED_VV_LEN)
        b = val->v[1].v * sgn(b);
    make(c, a, b);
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
    if (!have)
        return;
    if (st)
        track(c);
    else
        infer(c);
    show(c);
}

const ed_tool ed_tool_rect = {
    "rectangle", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
