/*
 * followme.c - Follow Me (UX_SPEC 9.5): select the path (edges, or a
 * face for its outline), pick the tool, click the face to sweep.  The
 * face under the cursor lights up.  After the sweep, Select.
 */
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

static ed_hvec path;
static int lx, ly, have;

/* edge e is on face f */
static int on_face(ed_eset *s, ed_h f, ed_h e)
{
    ed_h l, c0, c;

    for (l = ED_GFP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
        c0 = c = ED_GLP(s, l)->c;
        do {
            if (ED_GCP(s, c)->e == e)
                return 1;
            c = ED_GCP(s, c)->n;
        } while (c != c0);
    }
    return 0;
}

/* the path: the selected edges; or one selected face's outline */
static void take_path(ed_tctx *c)
{
    ed_model *m = c->m;
    ed_eset *s = m->as;
    ed_h f = 0, l, c0, ce;
    int i, nf = 0, all = 1;

    path.n = 0;
    ed_md_sel_prune(m);
    for (i = 1; i < ED_GN(s, ED_GE) && i < m->selcap[ED_SK_EDGE]; i++)
        if (ed_md_sel(m, ED_SK_EDGE, (ed_h)i))
            ed_hv_push(&path, (ed_h)i);
    for (i = 1; i < ED_GN(s, ED_GF) && i < m->selcap[ED_SK_FACE]; i++)
        if (ed_md_sel(m, ED_SK_FACE, (ed_h)i)) {
            f = (ed_h)i;
            nf++;
        }
    /* a face and its own edges (a double-click selection): its
       outline */
    for (i = 0; nf == 1 && i < path.n; i++)
        all &= on_face(s, f, path.a[i]);
    if (nf == 1 && all) {
        path.n = 0;
        l = ED_GFP(s, f)->l;
        c0 = ce = ED_GLP(s, l)->c;
        do {
            ed_hv_push(&path, ED_GCP(s, ce)->e);
            ce = ED_GCP(s, ce)->n;
        } while (ce != c0);
    }
}

static void look(ed_tctx *c)
{
    ed_hit h;

    c->hface = have && path.n > 0 &&
               ed_pick_face(c->cam, c->m->as, (double)lx, (double)ly, &h) ?
               h.h : 0;
}

static void activate(ed_tctx *c)
{
    take_path(c);
    have = 0;
    c->hface = 0;
    c->hint = path.n > 0 ? ED_HINT_FOLLOW1 : ED_HINT_FOLLOW0;
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
    ed_tl_clear(c);
}

static void event(ed_tctx *c, const ed_tev *e)
{
    int rc;

    lx = e->x;
    ly = e->y;
    have = e->type != ED_TE_LEAVE;
    look(c);
    if (e->type != ED_TE_PRESS || c->hface == 0)
        return;
    rc = ed_md_follow(c->m, c->hface, path.a, path.n);
    c->refused = rc == ED_G_FAIL;
    c->hface = 0;
    if (rc == ED_G_OK) {
        path.n = 0;
        c->next = &ed_tool_select;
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
    c->hface = 0;
}

static void refresh(ed_tctx *c)
{
    look(c);
}

const ed_tool ed_tool_follow = {
    "followme", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
