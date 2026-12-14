/*
 * bucket.c - the Paint Bucket (UX_SPEC 8, 9.8): click a face to put
 * the current material on the side you see (on its whole surface: the
 * faces joined by soft edges), or a group to paint it.  Ctrl: the faces
 * joined to it that have its material; Shift: every face of the
 * context that has it; Alt: take the material instead (the eyedropper).
 */
#include <string.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "doc/material.h"
#include "tool/tool.h"

static char cur[ED_DEF_NAME];   /* the current material; "" the default */
static unsigned long cur_rgb = ED_MAT_FRONT;
void (*ed_bucket_changed)(void);

void ed_bucket_set(const char *name, unsigned long rgb)
{
    ed_strlcpy(cur, name != NULL ? name : "", sizeof cur);
    cur_rgb = name != NULL ? rgb & 0xFFFFFFUL : ED_MAT_FRONT;
    if (ed_bucket_changed != NULL)
        ed_bucket_changed();
}

const char *ed_bucket_get(unsigned long *rgb)
{
    if (rgb != NULL)
        *rgb = cur_rgb;
    return cur[0] != '\0' ? cur : NULL;
}

/* what is under (x, y): a face of the active set (*back: its back is
   to the eye) or a group, whichever is nearer.  0 none, 1 face, 2
   group. */
static int under(ed_tctx *c, int x, int y, ed_h *h, int *back)
{
    ed_model *m = c->m;
    ed_hit f, g;
    int hf, hg;

    hf = ed_pick_face(c->cam, m->as, (double)x, (double)y, &f);
    hg = ed_pick_inst(c->cam, m->as, m->sets, m->nsets, (double)x,
                      (double)y, 0.0, &g);
    if (hg && (!hf || (g.t > 0.0 && g.t < f.t))) {
        *h = g.h;
        return 2;
    }
    if (!hf)
        return 0;
    *h = f.h;
    *back = ed_v3_dot(ED_GFP(m->as, f.h)->pl.n,
                      c->cam->ortho ? ed_v3_scale(c->cam->fwd, -1.0) :
                      ed_v3_sub(c->cam->eye, f.p)) < 0.0;
    return 1;
}

static void activate(ed_tctx *c)
{
    c->hface = 0;
    c->hint = ED_HINT_PAINT;
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
    ed_tl_clear(c);
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_model *m = c->m;
    ed_u32 mat;
    ed_h h = 0;
    int k, back = 0, rc;

    if (e->type == ED_TE_LEAVE) {
        c->hface = 0;
        return;
    }
    k = under(c, e->x, e->y, &h, &back);
    if (e->type == ED_TE_MOTION)
        return;
    if (e->type != ED_TE_PRESS || k == 0)
        return;
    if (e->mods & ED_TM_ALT) {          /* sample */
        mat = k == 1 ? ed_md_mat_at(m, h, back) : ED_GIP(m->as, h)->mat;
        ed_bucket_set(ed_g_matok(&m->s, mat) ? ed_md_mat_name(m, mat) :
                      NULL, ed_md_mat_rgb(m, mat, 0));
        return;
    }
    if (k == 1)
        rc = ed_md_paint(m, h, back, ed_bucket_get(NULL), cur_rgb,
                         (e->mods & ED_TM_CTRL) ? ED_PAINT_CONNECTED :
                         (e->mods & ED_TM_SHIFT) ? ED_PAINT_ALL :
                         ED_PAINT_ONE);
    else
        rc = ed_md_paint_inst(m, h, ed_bucket_get(NULL), cur_rgb);
    c->refused = rc == ED_G_FAIL;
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
    c->hface = 0;
}

static void refresh(ed_tctx *c)
{
    ED_UNUSED(c);
}

const ed_tool ed_tool_bucket = {
    "paintBucket", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
