/*
 * offset.c - the Offset tool (UX_SPEC 8): click a face, move: a copy of
 * its outer loop, every edge moved the same distance across, follows the
 * cursor (inside the face: smaller; outside: larger); click, or type the
 * distance.  A face that is one whole circle gives a circle.  While the
 * mouse moves, the offset is done for real and undone again (one open
 * step), so the model shows it.  Typed right after, a distance redoes
 * it; a negative one goes the other way.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

#define DRAG 5

static int st;                  /* 0: pick a face; 1: offsetting */
static ed_h f0;
static ed_plane pl;
static ed_v3 *lp, nrm;          /* the outer loop, its own normal */
static int ln;
static ed_gcurve cu;            /* the face is a circle: its curve */
static int circle;
static double dist;
static ed_inf cur;
static int lx, ly, have, down, px, py;
static int done, done_pos;
static double d_dist;
static ed_h d_f;

static void unpreview(ed_tctx *c)
{
    if (c->m->un.open)
        ed_md_abort(c->m);
}

static void drop(void)
{
    ed_free(lp);
    lp = NULL;
    ln = 0;
}

/* the outer loop of f, and whether it is one closed curve */
static int load(ed_tctx *c, ed_h f)
{
    ed_eset *s = c->m->as;
    ed_gloops L;
    ed_h u = 0;
    int i;

    drop();
    if (ed_g_floops(s, f, &L) < 1 || L.len[0] < 3) {
        ed_g_lfree(&L);
        return 0;
    }
    ln = L.len[0];
    lp = (ed_v3 *)ed_malloc((size_t)ln * sizeof(ed_v3));
    circle = 1;
    for (i = 0; i < ln; i++) {
        lp[i] = L.p[i];
        if (i == 0)
            u = ED_GEP(s, L.e[i])->cu;
        if (ED_GEP(s, L.e[i])->cu != u || u == 0)
            circle = 0;
    }
    if (circle) {
        cu = *ED_GUP(s, u);
        circle = cu.kind == ED_CU_CIRCLE;
    }
    ed_g_lfree(&L);
    /* the loop's own turning sense (Newell): inward is n x edge */
    nrm = ed_v3_make(0, 0, 0);
    for (i = 0; i < ln; i++) {
        ed_v3 a = lp[i], b = lp[(i + 1) % ln];

        nrm.x += (a.y - b.y) * (a.z + b.z);
        nrm.y += (a.z - b.z) * (a.x + b.x);
        nrm.z += (a.x - b.x) * (a.y + b.y);
    }
    nrm = ed_v3_norm(nrm);
    pl = ED_GFP(s, f)->pl;
    return ed_v3_len(nrm) > 0.0;
}

/* the loop moved d inward (negative: outward); 0 if a corner turns back */
static int loop_at(double d, ed_v3 *out)
{
    ed_v3 t1, t2, n1, n2, a, b, p;
    double k;
    int i;

    for (i = 0; i < ln; i++) {
        p = lp[i];
        a = lp[(i + ln - 1) % ln];
        b = lp[(i + 1) % ln];
        t1 = ed_v3_norm(ed_v3_sub(p, a));
        t2 = ed_v3_norm(ed_v3_sub(b, p));
        n1 = ed_v3_cross(nrm, t1);
        n2 = ed_v3_cross(nrm, t2);
        k = 1.0 + ed_v3_dot(n1, n2);
        if (k < 1e-6)
            return 0;
        out[i] = ed_v3_add(p, ed_v3_scale(ed_v3_add(n1, n2), d / k));
    }
    return 1;
}

static int preview(ed_tctx *c)
{
    ed_v3 *q;
    ed_gcurve u;
    int rc;

    unpreview(c);
    if (ln == 0 || fabs(dist) < c->m->as->tol)
        return ED_G_SHORT;
    q = (ed_v3 *)ed_malloc((size_t)ln * sizeof(ed_v3));
    if (!loop_at(dist, q) || (circle && dist >= cu.r)) {
        ed_free(q);
        return ED_G_FAIL;
    }
    u = cu;
    u.r = cu.r - dist;
    ed_md_begin(c->m, "Offset");
    rc = ed_g_poly(c->m->as, q, ln, 1, circle ? &u : NULL, &c->gopt, NULL);
    ed_free(q);
    if (rc != ED_G_OK) {
        ed_md_abort(c->m);
        return rc;
    }
    ed_md_changed(c->m, ED_MD_GEOM);
    return rc;
}

/* the signed distance of the cursor from the loop: inside positive */
static void track(ed_tctx *c)
{
    ed_ilock lock;
    double best = 1e30, dd, t, l;
    ed_v3 q, a, b, w;
    int i;

    unpreview(c);
    lock.on = 3;
    lock.pl = pl;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap, NULL,
             &lock, c->hidden, &cur);
    q = ed_plane_project(&pl, cur.p);
    for (i = 0; i < ln; i++) {
        a = lp[i];
        b = lp[(i + 1) % ln];
        w = ed_v3_sub(b, a);
        l = ed_v3_dot(w, w);
        t = l > 0.0 ? ed_v3_dot(ed_v3_sub(q, a), w) / l : 0.0;
        t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
        dd = ed_v3_dist(q, ed_v3_add(a, ed_v3_scale(w, t)));
        if (dd < best)
            best = dd;
    }
    dist = ed_g_pin(lp, ln, ed_g_dom(nrm), q) ? best : -best;
}

static void show(ed_tctx *c)
{
    ed_tl_clear(c);
    if (!have)
        return;
    if (st == 1) {
        c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly,
                                c->ov, ED_TOOL_OV);
        ed_tl_length(c, fabs(dist));
    }
}

static void hover(ed_tctx *c)
{
    ed_hit h;

    c->hface = ed_pick_face(c->cam, c->m->as, (double)lx, (double)ly, &h) ?
               h.h : 0;
}

static void reset(ed_tctx *c)
{
    unpreview(c);
    st = 0;
    down = 0;
    c->hint = ED_HINT_OFFSET0;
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

static void finish(ed_tctx *c)
{
    int rc = preview(c);

    st = 0;
    down = 0;
    c->hint = ED_HINT_OFFSET0;
    c->hface = 0;
    if (rc != ED_G_OK || !ed_md_commit(c->m)) {
        c->refused = rc != ED_G_SHORT;
        unpreview(c);
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    d_dist = dist;
    d_f = f0;
    ed_tl_length(c, fabs(dist));
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_hit h;

    lx = e->x;
    ly = e->y;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        if (st == 0)
            c->hface = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        if (st == 0) {
            hover(c);
        } else {
            track(c);
            preview(c);
        }
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 1) {
            track(c);
            finish(c);
        } else if (ed_pick_face(c->cam, c->m->as, (double)lx, (double)ly,
                                &h) && load(c, h.h)) {
            f0 = h.h;
            dist = 0.0;
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_OFFSET1;
            c->hface = 0;
        }
        if (st == 0)
            hover(c);
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            track(c);
            finish(c);
            hover(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    if (v->kind != ED_VCB_LIST || v->n != 1 || v->v[0].kind != ED_VV_LEN)
        return 0;
    if (st == 1) {
        dist = v->v[0].v * (dist < -ED_G_TOL ? -1.0 : 1.0);
    } else if (done && c->m->un.pos == done_pos && c->m->un.n == done_pos) {
        ed_md_reenter(c->m);            /* re-entry */
        if (!ed_g_alive(c->m->as, ED_GF, d_f) || !load(c, d_f))
            return 0;
        f0 = d_f;
        dist = v->v[0].v * (d_dist < 0.0 ? -1.0 : 1.0);
    } else {
        return 0;
    }
    finish(c);
    if (have)
        show(c);
    return 1;
}

static void key(ed_tctx *c, int k)
{
    ED_UNUSED(c);
    ED_UNUSED(k);
}

static void cancel(ed_tctx *c)
{
    reset(c);
    c->hface = 0;
    ed_tl_clear(c);
}

static void refresh(ed_tctx *c)
{
    if (!have)
        return;
    if (st == 0) {
        hover(c);
    } else {
        track(c);
        preview(c);
    }
    show(c);
}

const ed_tool ed_tool_offset = {
    "offset", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
