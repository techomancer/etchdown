/*
 * line.c - the Line tool (UX_SPEC 8): click the start, click the end;
 * the chain goes on from each end until Esc, or until a segment closes
 * a face.  Click-move-click or press-drag-release both work.
 *
 * While drawing, the Measurements box takes a length along the current
 * direction ("25", "1'6\""), an absolute end point "[x,y,z]" or a
 * relative one "<dx,dy,dz>"; before the first click, "[x,y,z]" sets the
 * start.  The arrow keys lock red, green or blue (again: unlock); Shift
 * held keeps the current direction.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5

static int st;                  /* 0: waiting for the start; 1: drawing */
static ed_v3 start, first;      /* anchor; start of the chain */
static ed_v3 lastdir;
static ed_inf cur;
static int lx, ly, have;        /* last mouse position, valid */
static int down, px, py;
static ed_ilock lock;
static int shift_lock;

static void show(ed_tctx *c)
{
    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, st ? &start : NULL, lock.on != 0,
                            c->tips, lx, ly, c->ov, ED_TOOL_OV);
    if (st)
        ed_tl_length(c, ed_v3_dist(start, cur.p));
}

static void infer(ed_tctx *c)
{
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &start : NULL, &lock, c->hidden, &cur);
}

static void reset(ed_tctx *c)
{
    st = 0;
    down = 0;
    lock.on = 0;
    shift_lock = 0;
    c->hint = ED_HINT_LINE0;
    c->vcb[0] = '\0';
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    c->label = ED_VL_LENGTH;
    ed_tl_clear(c);
}

/* draw start -> b and carry the chain on */
static void segment(ed_tctx *c, ed_v3 b)
{
    ed_gres r;
    int rc;
    ed_v3 d = ed_v3_sub(b, start);

    if (ed_v3_len(d) > 0.0)
        lastdir = ed_v3_norm(d);
    rc = ed_md_line(c->m, start, b, &c->gopt, &r);
    c->refused = rc == ED_G_FAIL;
    if (rc != ED_G_OK)
        return;
    lock.on = 0;
    shift_lock = 0;
    if (r.faces > 0 ||
        ed_v3_dist(ed_g_pos(c->m->as, r.v1), first) < c->m->as->tol) {
        st = 0;                         /* a face, or back at the start */
        c->hint = ED_HINT_LINE0;
        c->vcb[0] = '\0';
        return;
    }
    start = ed_g_pos(c->m->as, r.v1);
    c->hint = ED_HINT_LINE1;
}

static void event(ed_tctx *c, const ed_tev *e)
{
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        lx = e->x;
        ly = e->y;
        have = 1;
        /* Shift held: keep the current direction (UX_SPEC 6.4) */
        if (st && (e->mods & ED_TM_SHIFT) && !lock.on) {
            if (cur.axis >= 0) {
                lock.on = 1;
                lock.axis = cur.axis;
                shift_lock = 1;
            } else if (ed_v3_dist(cur.p, start) > 0.0) {
                lock.on = 2;
                lock.dir = ed_v3_norm(ed_v3_sub(cur.p, start));
                shift_lock = 1;
            }
        } else if (!(e->mods & ED_TM_SHIFT) && shift_lock) {
            lock.on = 0;
            shift_lock = 0;
        }
        infer(c);
        show(c);
        return;
    case ED_TE_PRESS:
        lx = e->x;
        ly = e->y;
        have = 1;
        infer(c);
        if (st == 0) {
            start = first = cur.p;
            st = 1;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_LINE1;
        } else {
            segment(c, cur.p);
        }
        infer(c);
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            lx = e->x;
            ly = e->y;
            infer(c);
            segment(c, cur.p);          /* press, drag, release */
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
    double len;

    if (v->kind != ED_VCB_LIST && v->n == 3)
        p = ed_v3_make(v->v[0].v, v->v[1].v, v->v[2].v);
    else
        p = ed_v3_make(0.0, 0.0, 0.0);
    if (st == 0) {
        if (v->kind != ED_VCB_ABS)
            return 0;
        start = first = p;              /* typed start point */
        st = 1;
        c->hint = ED_HINT_LINE1;
        if (have) {
            infer(c);
            show(c);
        }
        return 1;
    }
    if (v->kind == ED_VCB_ABS) {
        segment(c, p);
    } else if (v->kind == ED_VCB_REL) {
        segment(c, ed_v3_add(start, p));
    } else {
        if (v->n != 1 || v->v[0].kind != ED_VV_LEN)
            return 0;
        len = v->v[0].v;
        d = ed_v3_sub(cur.p, start);
        d = ed_v3_len(d) > 0.0 && have ? ed_v3_norm(d) : lastdir;
        if (ed_v3_len(d) == 0.0)
            return 0;
        segment(c, ed_v3_add(start, ed_v3_scale(d, len)));
    }
    if (have) {
        infer(c);
        show(c);
    }
    return 1;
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
        lock.on = 0;                    /* the same key again: unlock */
    } else {
        lock.on = 1;
        lock.axis = axis;
    }
    shift_lock = 0;
    if (have) {
        infer(c);
        show(c);
    }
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

const ed_tool ed_tool_line = {
    "line", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
