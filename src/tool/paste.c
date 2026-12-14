/*
 * paste.c - Paste (UX_SPEC 9.4).  The clipboard hangs on the cursor by
 * the low front left corner of its box, and the model shows it live
 * where the cursor points (with inference, as Move).  A click puts it
 * there: loose geometry merges with what it touches, groups come as
 * new copies, and the pasted entities become the selection; then the
 * Select tool.  Esc gives up.  Paste in Place puts the clipboard back
 * where it was copied, in world coordinates.
 */
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

static ed_v3 grab;              /* the corner held, world coordinates */
static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have, ok;

static int grab_point(ed_model *t, ed_v3 *p)
{
    ed_v3 cn[8];
    ed_m4 I;
    int i;

    ed_m4_ident(&I);
    if (ed_set_box(&t->s, t->sets, t->nsets, &I, cn)) {
        *p = cn[0];
        return 1;
    }
    for (i = 1; i < ED_GN(&t->s, ED_GG); i++)          /* guides only */
        if (ed_g_alive(&t->s, ED_GG, (ed_h)i)) {
            *p = ED_GGP(&t->s, i)->p;
            return 1;
        }
    return 0;
}

/* Undo the open preview, then in a new open step paste by M */
static int apply(ed_tctx *c, const ed_m4 *M, const char *name)
{
    ed_model *m = c->m;
    int rc;

    if (m->un.open)
        ed_md_abort(m);
    ed_md_begin(m, name);
    rc = ed_md_paste(m, c->clip, M, &c->gopt);
    if (rc != ED_G_OK) {
        ed_strlcpy(m->err, ed_g_why, sizeof m->err);
        ed_md_abort(m);
        return rc;
    }
    ed_md_changed(m, ED_MD_GEOM);
    return ED_G_OK;
}

static void unpreview(ed_tctx *c)
{
    if (c->m->un.open)
        ed_md_abort(c->m);
    ok = 0;
}

/* the clean model: where the cursor points, then the paste there */
static void track(ed_tctx *c)
{
    ed_m4 T, M;

    unpreview(c);
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap, NULL,
             &lock, c->hidden, &cur);
    /* world -> the active set, the held corner at the point */
    ed_m4_translate(&T, ed_v3_sub(cur.p, ed_m4_point(&c->m->iaxf, grab)));
    ed_m4_mul(&M, &T, &c->m->iaxf);
    ok = apply(c, &M, "Paste") == ED_G_OK;
}

static void show(ed_tctx *c)
{
    ed_tl_clear(c);
    if (have)
        c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly,
                                c->ov, ED_TOOL_OV);
}

static void activate(ed_tctx *c)
{
    have = 0;
    ok = 0;
    lock.on = 0;
    c->hint = ED_HINT_PASTE;
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
    if (c->clip == NULL || !grab_point(c->clip, &grab))
        c->next = &ed_tool_select;              /* nothing to paste */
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
        track(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        track(c);
        if (!ok || !ed_ts_commit(c, 1)) {
            c->refused = 1;
            unpreview(c);
            show(c);
            return;
        }
        ok = 0;
        ed_tl_clear(c);
        c->next = &ed_tool_select;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    ED_UNUSED(c);
    ED_UNUSED(v);
    return 0;
}

static void key(ed_tctx *c, int k)
{
    ED_UNUSED(c);
    ED_UNUSED(k);
}

static void cancel(ed_tctx *c)
{
    unpreview(c);
    ed_tl_clear(c);
}

static void refresh(ed_tctx *c)
{
    if (have) {
        track(c);
        show(c);
    }
}

int ed_tl_paste_in_place(ed_tctx *c)
{
    if (c->clip == NULL || !grab_point(c->clip, &grab))
        return ED_G_SHORT;
    if (apply(c, &c->m->iaxf, "Paste in Place") != ED_G_OK)
        return ED_G_FAIL;
    return ed_ts_commit(c, 1) ? ED_G_OK : ED_G_FAIL;
}

const ed_tool ed_tool_paste = {
    "paste", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
