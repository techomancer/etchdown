/*
 * protract.c - the Protractor tool (UX_SPEC 8): click the center, click
 * a point on the base line, then turn: the Measurements box shows the
 * angle from the base line.  A click (or a typed angle) leaves a guide
 * line through the center at that angle; Ctrl held: only measure.  The
 * protractor lies in the face under the center, else in the ground; the
 * arrow keys pick its axis first.  The angle snaps to 15 degree steps
 * where no point is inferred.  Typed right after, an angle redoes the
 * guide.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5
#define SNAP ED_DEG(15.0)
#define SNAP_AP ED_DEG(1.5)

static int st;                  /* 0: center; 1: base line; 2: turning */
static ed_v3 c0, ref;
static ed_plane pl;
static double ang;
static int axis = -1;
static ed_inf cur;
static ed_ilock lock;
static int ctrl, lx, ly, have, down, px, py;
static int done, done_pos;
static double d_ang;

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

/* the direction at angle a from ref in pl */
static ed_v3 dir_at(double a)
{
    return ed_v3_add(ed_v3_scale(ref, cos(a)),
                     ed_v3_scale(ed_v3_cross(pl.n, ref), sin(a)));
}

static void put_angle(ed_tctx *c, double a)
{
    char buf[32];

    ed_snprintf(buf, sizeof buf, "%.1f", fabs(a) * 180.0 / ED_PI);
    ed_strlcpy(c->vcb, buf, sizeof c->vcb);
}

static void show(ed_tctx *c)
{
    ed_plane p;
    double r = 4.0 * c->cam->dist;
    int i;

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
        i = c->nov;
        ed_tl_line3(c, ed_v3_sub(c0, ed_v3_scale(dir_at(ang), r)),
                    ed_v3_add(c0, ed_v3_scale(dir_at(ang), r)),
                    ED_COL_GUIDE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_LONG;
        put_angle(c, ang);
    }
}

static void reset(ed_tctx *c)
{
    st = 0;
    down = 0;
    c->hint = ED_HINT_PROT0;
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

/* the guide at angle a (or only the reading, with Ctrl) */
static void finish(ed_tctx *c, double a)
{
    reset(c);
    put_angle(c, a);
    if (ctrl)
        return;
    if (ed_md_guide(c->m, c0, dir_at(a), 0) != ED_G_OK) {
        c->refused = 1;
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    d_ang = a;
}

/* st 1 -> 2: the base line through the cursor */
static void base(ed_tctx *c)
{
    ed_v3 d = ed_v3_sub(cur.p, c0);

    d = ed_v3_sub(d, ed_v3_scale(pl.n, ed_v3_dot(d, pl.n)));
    if (ed_v3_len(d) <= c->m->as->tol)
        return;
    ref = ed_v3_norm(d);
    ang = 0.0;
    st = 2;
    c->hint = ED_HINT_PROT2;
}

static void event(ed_tctx *c, const ed_tev *e)
{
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
        infer(c);
        if (st == 2)
            angle();
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        infer(c);
        if (st == 0) {
            c0 = cur.p;
            pl = ed_tl_plane(c, (double)lx, (double)ly, c0, axis);
            pl = ed_plane_make(c0, pl.n);
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_PROT1;
        } else if (st == 1) {
            base(c);
        } else {
            angle();
            finish(c, ang);
            infer(c);
        }
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            infer(c);
            base(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    double a;
    int redo;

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
    default:
        return 0;
    }
    if (st == 2) {
        finish(c, ang < 0.0 ? -a : a);
        return 1;
    }
    if (!redo)
        return 0;
    ed_md_reenter(c->m);
    ctrl = 0;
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
        infer(c);
        if (st == 2)
            angle();
        show(c);
    }
}

const ed_tool ed_tool_protractor = {
    "protractor", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
