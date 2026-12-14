/*
 * move.c - the Move tool (UX_SPEC 8): pick a point, move, pick a point.
 * It moves the selection, else what is under the first click (a
 * vertex, an edge or a face: the attached geometry stretches; a face
 * that would bend is refused).  The model shows the move live.  Ctrl
 * held: a copy.  Arrows lock red, green or blue; Shift held keeps the
 * direction.  The Measurements box takes a distance along the
 * direction, [x,y,z] or <dx,dy,dz>; right after a move, a distance
 * redoes it; right after a copy, "5x" makes 5 copies in a row and "/5"
 * divides the distance into 5.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

#define DRAG 5

static int st;                  /* 0: pick the start; 1: moving */
static ed_tsel sel;
static ed_v3 start, delta, lastdir;
static ed_inf cur;
static ed_ilock lock;
static int shift_lock, ctrl;
static int lx, ly, have, down, px, py;
static int done, done_pos, d_copy;
static ed_v3 d_delta;

static const char *opname(int copy)
{
    return copy ? "Copy" : "Move";
}

static void infer(ed_tctx *c)
{
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &start : NULL, &lock, c->hidden, &cur);
}

static void unpreview(ed_tctx *c)
{
    if (c->m->un.open)
        ed_md_abort(c->m);
}

static int apply(ed_tctx *c, ed_v3 d, int copy, int n)
{
    ed_m4 M;

    ed_m4_translate(&M, d);
    return ed_ts_apply(c, &sel, &M, copy, n, opname(copy));
}

static void show(ed_tctx *c)
{
    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, st ? &start : NULL, lock.on != 0,
                            c->tips, lx, ly, c->ov, ED_TOOL_OV);
    if (st)
        ed_tl_length(c, ed_v3_len(delta));
}

/* the clean model: where the cursor points, then the move shown */
static void track(ed_tctx *c)
{
    unpreview(c);
    infer(c);
    if (!st)
        return;
    delta = ed_v3_sub(cur.p, start);
    if (ed_v3_len(delta) > 0.0) {
        lastdir = ed_v3_norm(delta);
        apply(c, delta, ctrl, 1);
    }
}

static void reset(ed_tctx *c)
{
    unpreview(c);
    st = 0;
    down = 0;
    lock.on = 0;
    shift_lock = 0;
    c->hint = ED_HINT_MOVE0;
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    done = 0;
    c->label = ED_VL_DIST;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

static void hover(ed_tctx *c)
{
    ed_hit h;

    c->hface = 0;
    if (c->m->nsel == 0 && cur.type != ED_INF_ENDPOINT &&
        ed_pick(c->cam, c->m->as, (double)lx, (double)ly, c->ap,
                c->hidden ? ED_PICK_HIDDEN : 0, &h) &&
        h.kind == ED_HIT_FACE)
        c->hface = h.h;
}

static void finish(ed_tctx *c, ed_v3 d)
{
    int rc;

    delta = d;
    rc = ed_v3_len(d) > 0.0 ? apply(c, d, ctrl, 1) : ED_G_SHORT;
    st = 0;
    down = 0;
    lock.on = 0;
    shift_lock = 0;
    c->hint = ED_HINT_MOVE0;
    c->hface = 0;
    if (rc != ED_G_OK || !ed_ts_commit(c, ctrl)) {
        c->refused = rc != ED_G_SHORT;
        unpreview(c);
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    d_copy = ctrl;
    d_delta = d;
    ed_tl_length(c, ed_v3_len(d));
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
        if (st && (e->mods & ED_TM_SHIFT) && !lock.on) {
            if (cur.axis >= 0) {
                lock.on = 1;
                lock.axis = cur.axis;
                shift_lock = 1;
            } else if (ed_v3_len(delta) > 0.0) {
                lock.on = 2;
                lock.dir = ed_v3_norm(delta);
                shift_lock = 1;
            }
        } else if (!(e->mods & ED_TM_SHIFT) && shift_lock) {
            lock.on = 0;
            shift_lock = 0;
        }
        track(c);
        if (!st)
            hover(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 0) {
            infer(c);
            if (ed_ts_pick(&sel, c, lx, ly, &cur) == 0)
                return;
            start = cur.p;
            delta = ed_v3_make(0, 0, 0);
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_MOVE1;
            c->hface = 0;
        } else {
            track(c);
            finish(c, delta);
            infer(c);
        }
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            track(c);
            finish(c, delta);
            infer(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    ed_v3 p, d;
    int n, redo;

    redo = st == 0 && done && c->m->un.pos == done_pos &&
           c->m->un.n == done_pos;
    if (v->kind != ED_VCB_LIST && v->n == 3)
        p = ed_v3_make(v->v[0].v, v->v[1].v, v->v[2].v);
    else
        p = ed_v3_make(0, 0, 0);
    if (st == 1) {
        unpreview(c);
        if (v->kind == ED_VCB_ABS) {
            finish(c, ed_v3_sub(p, start));
        } else if (v->kind == ED_VCB_REL) {
            finish(c, p);
        } else if (v->n == 1 && v->v[0].kind == ED_VV_LEN) {
            d = ed_v3_len(delta) > 0.0 ? ed_v3_norm(delta) : lastdir;
            if (ed_v3_len(d) == 0.0)
                return 0;
            finish(c, ed_v3_scale(d, v->v[0].v));
        } else {
            return 0;
        }
        return 1;
    }
    if (!redo || v->kind != ED_VCB_LIST || v->n != 1)
        return 0;
    n = (int)floor(v->v[0].v + 0.5);
    switch (v->v[0].kind) {
    case ED_VV_LEN:                     /* re-entry: another distance */
        if (ed_v3_len(d_delta) == 0.0)
            return 0;
        ed_md_reenter(c->m);
        ctrl = d_copy;
        finish(c, ed_v3_scale(ed_v3_norm(d_delta), v->v[0].v));
        return 1;
    case ED_VV_MULT:                    /* n copies in a row */
    case ED_VV_DIV:                     /* n copies over the distance */
        if (!d_copy || n < 1 || n > 1000)
            return 0;
        ed_md_reenter(c->m);
        d = v->v[0].kind == ED_VV_MULT ? d_delta :
            ed_v3_scale(d_delta, 1.0 / n);
        if (apply(c, d, 1, n) != ED_G_OK || !ed_ts_commit(c, 1)) {
            c->refused = 1;
            unpreview(c);
            return 1;
        }
        done_pos = c->m->un.pos;
        d_delta = d;
        return 1;
    }
    return 0;
}

static void key(ed_tctx *c, int k)
{
    int axis = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
               k == ED_TK_UP ? 2 : -1;

    if (st == 0)
        return;
    if (axis < 0) {
        /* down: hold the parallel or perpendicular shown (UX_SPEC 6.4) */
        if (k != ED_TK_DOWN)
            return;
        if (lock.on == 2 && !shift_lock)
            lock.on = 0;
        else if ((cur.type == ED_INF_PARALLEL || cur.type == ED_INF_PERP) &&
                 ed_v3_dist(cur.p, start) > 0.0) {
            lock.on = 2;
            lock.dir = ed_v3_norm(ed_v3_sub(cur.p, start));
        } else
            return;
    } else if (lock.on == 1 && lock.axis == axis) {
        lock.on = 0;
    } else {
        lock.on = 1;
        lock.axis = axis;
    }
    shift_lock = 0;
    if (have) {
        track(c);
        show(c);
    }
}

static void cancel(ed_tctx *c)
{
    reset(c);
    c->hface = 0;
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

const ed_tool ed_tool_move = {
    "move", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
