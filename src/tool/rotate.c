/*
 * rotate.c - the Rotate tool (UX_SPEC 8): click the center, click a
 * point that gives the start direction, then turn and click.  The
 * protractor lies in the face under the center, else in the ground;
 * the arrow keys pick its axis first (right red, left green, up blue).
 * The angle snaps to 15 degree steps.  It acts on the selection, else
 * on what is under the center click.  Ctrl held: a copy.  The
 * Measurements box takes an angle in degrees ("30", "30deg") or a slope
 * ("1:2"); right after a rotation, an angle redoes it; right after a
 * copy, "6x" makes 6 copies around and "/6" divides the angle by 6.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5
#define SNAP ED_DEG(15.0)
#define SNAP_AP ED_DEG(1.5)

static int st;                  /* 0: center; 1: start; 2: turning */
static ed_tsel sel;
static ed_v3 c0, ref;
static ed_plane pl;
static double ang;
static int axis = -1;
static ed_inf cur;
static ed_ilock lock;
static int ctrl, lx, ly, have, down, px, py;
static int done, done_pos, d_copy;
static double d_ang;

static const char *opname(int copy)
{
    return copy ? "Copy" : "Rotate";
}

static void unpreview(ed_tctx *c)
{
    if (c->m->un.open)
        ed_md_abort(c->m);
}

static int apply(ed_tctx *c, double a, int copy, int n)
{
    ed_m4 R, T, U, M;

    ed_m4_translate(&T, c0);
    ed_m4_rotate(&R, pl.n, a);
    ed_m4_mul(&U, &T, &R);
    ed_m4_translate(&T, ed_v3_scale(c0, -1.0));
    ed_m4_mul(&M, &U, &T);
    return ed_ts_apply(c, &sel, &M, copy, n, opname(copy));
}

static void infer(ed_tctx *c)
{
    lock.on = st ? 3 : 0;
    lock.pl = pl;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &c0 : NULL, &lock, c->hidden, &cur);
}

/* the angle from ref to the cursor about pl.n, snapped */
static void angle(void)
{
    ed_v3 v = ed_v3_sub(cur.p, c0);
    double k;

    v = ed_v3_sub(v, ed_v3_scale(pl.n, ed_v3_dot(v, pl.n)));
    if (ed_v3_len(v) <= 0.0)
        return;
    v = ed_v3_norm(v);
    ang = atan2(ed_v3_dot(ed_v3_cross(ref, v), pl.n), ed_v3_dot(ref, v));
    k = floor(ang / SNAP + 0.5) * SNAP;
    if (fabs(ang - k) <= SNAP_AP && cur.type == ED_INF_FREE)
        ang = k;
}

static void show(ed_tctx *c)
{
    char buf[32];
    ed_plane p;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, st == 1 ? &c0 : NULL, 0, c->tips,
                            lx, ly, c->ov, ED_TOOL_OV);
    if (st == 0) {
        p = ed_tl_plane(c, (double)lx, (double)ly, cur.p, axis);
        ed_tl_protractor(c, cur.p, p.n);
        return;
    }
    ed_tl_protractor(c, c0, pl.n);
    if (st == 2) {
        ed_tl_line3(c, c0, ed_v3_add(c0, ed_v3_scale(ref,
                    ed_v3_dist(c0, cur.p))), ED_COL_EDGE, 1);
        ed_tl_line3(c, c0, cur.p, ED_COL_EDGE, 1);
        ed_snprintf(buf, sizeof buf, "%.1f", ang * 180.0 / ED_PI);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
}

static void track(ed_tctx *c)
{
    unpreview(c);
    infer(c);
    if (st == 2) {
        angle();
        if (ang != 0.0)
            apply(c, ang, ctrl, 1);
    }
}

static void reset(ed_tctx *c)
{
    unpreview(c);
    st = 0;
    down = 0;
    c->hint = ED_HINT_ROT0;
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    done = 0;
    axis = -1;
    c->label = ED_VL_ANGLE;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

static void finish(ed_tctx *c, double a)
{
    int rc;

    ang = a;
    rc = a != 0.0 ? apply(c, a, ctrl, 1) : ED_G_SHORT;
    st = 0;
    down = 0;
    c->hint = ED_HINT_ROT0;
    if (rc != ED_G_OK || !ed_ts_commit(c, ctrl)) {
        c->refused = rc != ED_G_SHORT;
        unpreview(c);
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    d_copy = ctrl;
    d_ang = a;
    {
        char buf[32];

        ed_snprintf(buf, sizeof buf, "%.1f", a * 180.0 / ED_PI);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_v3 d;

    lx = e->x;
    ly = e->y;
    ctrl = (e->mods & ED_TM_CTRL) != 0;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        track(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 0) {
            infer(c);
            if (ed_ts_pick(&sel, c, lx, ly, &cur) == 0)
                return;
            c0 = cur.p;
            pl = ed_tl_plane(c, (double)lx, (double)ly, c0, axis);
            pl = ed_plane_make(c0, pl.n);
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_ROT1;
        } else if (st == 1) {
            infer(c);
            d = ed_v3_sub(cur.p, c0);
            d = ed_v3_sub(d, ed_v3_scale(pl.n, ed_v3_dot(d, pl.n)));
            if (ed_v3_len(d) > c->m->as->tol) {
                ref = ed_v3_norm(d);
                ang = 0.0;
                st = 2;
                c->hint = ED_HINT_ROT2;
            }
        } else {
            track(c);
            finish(c, ang);
            infer(c);
        }
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            infer(c);
            d = ed_v3_sub(cur.p, c0);
            d = ed_v3_sub(d, ed_v3_scale(pl.n, ed_v3_dot(d, pl.n)));
            if (ed_v3_len(d) > c->m->as->tol) {
                ref = ed_v3_norm(d);
                ang = 0.0;
                st = 2;
                c->hint = ED_HINT_ROT2;
            }
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    double a;
    int n, redo;

    redo = st == 0 && done && c->m->un.pos == done_pos &&
           c->m->un.n == done_pos;
    if (v->kind != ED_VCB_LIST || v->n != 1)
        return 0;
    switch (v->v[0].kind) {
    case ED_VV_LEN:
    case ED_VV_ANGLE:
        a = ED_DEG(v->v[0].raw);
        break;
    case ED_VV_RATIO:
        a = atan(v->v[0].v);
        break;
    case ED_VV_MULT:
    case ED_VV_DIV:
        n = (int)floor(v->v[0].v + 0.5);
        if (!redo || !d_copy || n < 1 || n > 1000)
            return 0;
        ed_md_reenter(c->m);
        a = v->v[0].kind == ED_VV_MULT ? d_ang : d_ang / n;
        if (apply(c, a, 1, n) != ED_G_OK || !ed_ts_commit(c, 1)) {
            c->refused = 1;
            unpreview(c);
            return 1;
        }
        done_pos = c->m->un.pos;
        d_ang = a;
        return 1;
    default:
        return 0;
    }
    if (st == 2) {
        unpreview(c);
        finish(c, ang < 0.0 ? -a : a);
        return 1;
    }
    if (!redo)
        return 0;
    ed_md_reenter(c->m);
    ctrl = d_copy;
    finish(c, d_ang < 0.0 ? -a : a);
    return 1;
}

static void key(ed_tctx *c, int k)
{
    int a = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
            k == ED_TK_UP ? 2 : -1;

    if (st != 0 || a < 0)
        return;
    axis = axis == a ? -1 : a;
    if (have)
        show(c);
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
        track(c);
        show(c);
    }
}

const ed_tool ed_tool_rotate = {
    "rotate", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
