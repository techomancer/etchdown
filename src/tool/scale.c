/*
 * scale.c - the Scale tool (UX_SPEC 8): grips on the box around the
 * selection (for one group, its own box and axes): 8 corners, 12 edge
 * middles, 6 face middles.  Drag a grip: the opposite grip stays put
 * (Ctrl: the center).  A corner scales all three axes alike, an edge
 * grip the two across it, a face grip one axis.  The Measurements box
 * takes a factor ("2", "0.5", "-1" mirrors), three factors ("2,1,1"),
 * or a length with units ("45mm") for an exact size along the grip;
 * typed right after a scale, it redoes it.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

#define DRAG 5

static int st;                  /* 0: pick a grip; 1: scaling */
static ed_tsel sel;
static int have_box;
static ed_v3 o, ax[3];          /* corner 0 and the box's edges */
static int gi[3], hot = -1;     /* the grip (indices 0..2 per axis) */
static ed_v3 fix;               /* the point that stays */
static double fac[3];           /* along ax[0..2] */
static int ctrl, lx, ly, have, down, px, py;
static int done, done_pos;

static ed_v3 grip(int i, int j, int k)
{
    return ed_v3_add(o, ed_v3_add(ed_v3_scale(ax[0], 0.5 * i),
                                  ed_v3_add(ed_v3_scale(ax[1], 0.5 * j),
                                            ed_v3_scale(ax[2], 0.5 * k))));
}

/* the box around the selection */
static void box(ed_tctx *c)
{
    ed_model *m = c->m;
    ed_eset *s = m->as;
    ed_v3 cn[8], lo, hi, p;
    ed_m4 M;
    int i, k, any = 0;

    have_box = 0;
    if (ed_ts_pick(&sel, c, -1000, -1000, NULL) == 0)
        return;
    if (sel.i.n == 1 && sel.v.n == 0) {
        ed_g_instm(s, sel.i.a[0], &M);
        if (!ed_set_box(m->sets[ED_GIP(s, sel.i.a[0])->def], m->sets,
                        m->nsets, &M, cn))
            return;
        o = cn[0];
        ax[0] = ed_v3_sub(cn[1], cn[0]);
        ax[1] = ed_v3_sub(cn[2], cn[0]);
        ax[2] = ed_v3_sub(cn[4], cn[0]);
        have_box = 1;
        return;
    }
    lo = hi = ed_v3_make(0, 0, 0);
    for (i = 0; i < sel.v.n; i++) {
        p = ed_g_pos(s, sel.v.a[i]);
        if (!any) {
            lo = hi = p;
            any = 1;
        }
        lo = ed_v3_make(ED_MIN(lo.x, p.x), ED_MIN(lo.y, p.y),
                        ED_MIN(lo.z, p.z));
        hi = ed_v3_make(ED_MAX(hi.x, p.x), ED_MAX(hi.y, p.y),
                        ED_MAX(hi.z, p.z));
    }
    for (i = 0; i < sel.i.n; i++) {
        ed_g_instm(s, sel.i.a[i], &M);
        if (!ed_set_box(m->sets[ED_GIP(s, sel.i.a[i])->def], m->sets,
                        m->nsets, &M, cn))
            continue;
        for (k = 0; k < 8; k++) {
            p = cn[k];
            if (!any) {
                lo = hi = p;
                any = 1;
            }
            lo = ed_v3_make(ED_MIN(lo.x, p.x), ED_MIN(lo.y, p.y),
                            ED_MIN(lo.z, p.z));
            hi = ed_v3_make(ED_MAX(hi.x, p.x), ED_MAX(hi.y, p.y),
                            ED_MAX(hi.z, p.z));
        }
    }
    if (!any)
        return;
    o = lo;
    ax[0] = ed_v3_make(hi.x - lo.x, 0, 0);
    ax[1] = ed_v3_make(0, hi.y - lo.y, 0);
    ax[2] = ed_v3_make(0, 0, hi.z - lo.z);
    have_box = 1;
}

/* M = T(fix) B S B^-1 T(-fix), B the box's axes */
static void matrix(const double *f, ed_m4 *M)
{
    ed_m4 B, Bi, S, T, A, C;
    ed_v3 a[3];
    int i;
    double l;

    ed_m4_ident(&B);
    for (i = 0; i < 3; i++)
        a[i] = ax[i];
    for (i = 0; i < 3; i++) {
        l = ed_v3_len(a[i]);
        /* a flat box: any unit vector across keeps B invertible */
        if (l <= 0.0) {
            a[i] = ed_v3_cross(a[(i + 1) % 3], a[(i + 2) % 3]);
            l = ed_v3_len(a[i]);
            a[i] = l > 0.0 ? ed_v3_scale(a[i], 1.0 / l) :
                   ed_v3_make(i == 0, i == 1, i == 2);
        }
        B.m[0][i] = a[i].x;
        B.m[1][i] = a[i].y;
        B.m[2][i] = a[i].z;
    }
    ed_m4_inv_affine(&Bi, &B);
    ed_m4_scale(&S, ed_v3_make(f[0], f[1], f[2]));
    ed_m4_translate(&T, fix);
    ed_m4_mul(&A, &T, &B);
    ed_m4_mul(&C, &A, &S);
    ed_m4_mul(&A, &C, &Bi);
    ed_m4_translate(&T, ed_v3_scale(fix, -1.0));
    ed_m4_mul(M, &A, &T);
}

static int apply(ed_tctx *c, const double *f)
{
    ed_m4 M;

    matrix(f, &M);
    return ed_ts_apply(c, &sel, &M, 0, 1, "Scale");
}

static void unpreview(ed_tctx *c)
{
    if (c->m->un.open)
        ed_md_abort(c->m);
}

/* the grip nearest the cursor, or -1 */
static int near_grip(ed_tctx *c)
{
    double x, y, d, best = 2.0 * c->ap + 4.0;
    int n, b = -1;

    for (n = 0; n < 27; n++) {
        if (n == 13)
            continue;                   /* the middle: no grip */
        if (!ed_cam_project(c->cam, grip(n % 3, n / 3 % 3, n / 9), &x, &y))
            continue;
        d = hypot(x - lx, y - ly);
        if (d < best) {
            best = d;
            b = n;
        }
    }
    return b;
}

static void show(ed_tctx *c)
{
    char buf[64];
    int n;

    ed_tl_clear(c);
    if (!have || !have_box)
        return;
    for (n = 0; n < 27; n++)
        if (n != 13)
            ed_tl_glyph(c, grip(n % 3, n / 3 % 3, n / 9), ED_GL_SQUARE,
                        n == hot ? ED_COL_RED : ED_COL_GREEN);
    if (st == 1) {
        ed_snprintf(buf, sizeof buf, "%.3g,%.3g,%.3g", fac[0], fac[1],
                    fac[2]);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
}

/* the factors from the cursor: along the line from the fixed point
   through the grip */
static void track(ed_tctx *c)
{
    ed_v3 g, d, r0, r, w;
    double dd, b, den, t;
    int k;

    g = grip(gi[0], gi[1], gi[2]);
    d = ed_v3_sub(g, fix);
    dd = ed_v3_dot(d, d);
    unpreview(c);
    if (dd <= 0.0)
        return;
    ed_cam_ray(c->cam, (double)lx, (double)ly, &r0, &r);
    /* closest point of the line fix + t d to the ray */
    w = ed_v3_sub(r0, fix);
    b = ed_v3_dot(r, d);
    den = dd - b * b;
    if (fabs(den) < 1e-12 * dd)
        return;
    t = (ed_v3_dot(d, w) - b * ed_v3_dot(r, w)) / den;
    for (k = 0; k < 3; k++)
        fac[k] = gi[k] == 1 ? 1.0 : t;
    if (fabs(t) > 1e-9)
        apply(c, fac);
}

static void reset(ed_tctx *c)
{
    unpreview(c);
    st = 0;
    down = 0;
    c->hint = ED_HINT_SCALE0;
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    have_box = 0;
    done = 0;
    hot = -1;
    c->label = ED_VL_SCALE;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

static void finish(ed_tctx *c, const double *f)
{
    int rc, k;

    for (k = 0; k < 3; k++)
        fac[k] = f[k];
    rc = apply(c, f);
    st = 0;
    down = 0;
    c->hint = ED_HINT_SCALE0;
    if (rc != ED_G_OK || !ed_md_commit(c->m)) {
        c->refused = 1;
        unpreview(c);
        box(c);
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    {
        char buf[64];

        ed_snprintf(buf, sizeof buf, "%.3g,%.3g,%.3g", f[0], f[1], f[2]);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
    box(c);
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_hit h;
    int n;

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
        if (st == 0) {
            box(c);
            hot = have_box ? near_grip(c) : -1;
        } else {
            track(c);
        }
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 1) {
            track(c);
            finish(c, fac);
        } else if (have_box && c->m->nsel > 0 && (n = near_grip(c)) >= 0) {
            gi[0] = n % 3;
            gi[1] = n / 3 % 3;
            gi[2] = n / 9;
            fix = ctrl ? grip(1, 1, 1) : grip(2 - gi[0], 2 - gi[1],
                                             2 - gi[2]);
            fac[0] = fac[1] = fac[2] = 1.0;
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_SCALE1;
        } else if (ed_pick_any(c->cam, c->m->as, c->m->sets, c->m->nsets,
                               (double)lx, (double)ly, c->ap, 0, &h)) {
            /* nothing selected: what is clicked gets the grips */
            ed_md_sel_clear(c->m);
            ed_md_sel_set(c->m, h.kind == ED_HIT_EDGE ? ED_SK_EDGE :
                          h.kind == ED_HIT_FACE ? ED_SK_FACE :
                          h.kind == ED_HIT_GUIDE ? ED_SK_GUIDE : ED_SK_INST,
                          h.h, ED_SEL_SET);
            box(c);
        }
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            track(c);
            finish(c, fac);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    double f[3], len;
    ed_v3 d;
    int k, redo;

    redo = st == 0 && done && c->m->un.pos == done_pos &&
           c->m->un.n == done_pos;
    if ((st != 1 && !redo) || v->kind != ED_VCB_LIST)
        return 0;
    if (redo) {
        ed_md_reenter(c->m);
        box(c);                         /* the box before that scale */
        fix = ctrl ? grip(1, 1, 1) : grip(2 - gi[0], 2 - gi[1], 2 - gi[2]);
    }
    unpreview(c);
    if (v->n == 3) {
        for (k = 0; k < 3; k++) {
            if (v->v[k].kind != ED_VV_LEN || v->v[k].raw == 0.0)
                return 0;
            f[k] = v->v[k].raw;
        }
    } else if (v->n == 1 && v->v[0].kind == ED_VV_LEN) {
        if (v->v[0].unit) {
            /* a length: the size along the grip line */
            d = ed_v3_sub(grip(gi[0], gi[1], gi[2]),
                          grip(2 - gi[0], 2 - gi[1], 2 - gi[2]));
            len = ed_v3_len(d);
            if (len <= 0.0)
                return 0;
            f[0] = v->v[0].v / len;
        } else {
            f[0] = v->v[0].raw;
        }
        if (f[0] == 0.0)
            return 0;
        for (k = 0; k < 3; k++)
            f[k] = gi[k] == 1 ? 1.0 : f[0];
    } else {
        return 0;
    }
    finish(c, f);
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
    have_box = 0;
    ed_tl_clear(c);
}

static void refresh(ed_tctx *c)
{
    if (!have)
        return;
    if (st == 1)
        track(c);
    else
        box(c);
    show(c);
}

const ed_tool ed_tool_scale = {
    "scale", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
