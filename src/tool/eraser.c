/*
 * eraser.c - the Eraser (UX_SPEC 8): click an edge, or drag over edges,
 * to erase them on release.  Shift hides instead; Ctrl softens and
 * smooths; Ctrl+Shift unsoftens.  Faces go with their edges, except that
 * an edge between coplanar faces merges them.
 */
#include <string.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

static int down, mods, lx, ly, have;
static ed_h hover, *list;
static int n, cap;

static void add(ed_h e)
{
    int i;

    for (i = 0; i < n; i++)
        if (list[i] == e)
            return;
    if (n == cap) {
        cap = cap ? 2 * cap : 32;
        list = (ed_h *)ed_realloc(list, (size_t)cap * sizeof(ed_h));
    }
    list[n++] = e;
}

static void edge3(ed_tctx *c, ed_h e)
{
    ed_eset *s = c->m->as;

    if (ed_g_alive(s, ED_GE, e))
        ed_tl_line3(c, ED_GVP(s, ED_GEP(s, e)->v[0])->p,
                    ED_GVP(s, ED_GEP(s, e)->v[1])->p, ED_COL_SELECT, 3);
}

static void show(ed_tctx *c)
{
    int i;

    ed_tl_clear(c);
    for (i = 0; i < n; i++)
        edge3(c, list[i]);
    if (have && hover != 0)
        edge3(c, hover);
}

static void look(ed_tctx *c)
{
    ed_hit h;

    hover = 0;
    if (have && ed_pick_edge(c->cam, c->m->as, (double)lx, (double)ly,
                             c->ap, c->hidden ? ED_PICK_HIDDEN : 0, &h))
        hover = h.h;
}

static void activate(ed_tctx *c)
{
    down = 0;
    n = 0;
    hover = 0;
    c->hint = ED_HINT_ERASER;
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
    ed_tl_clear(c);
}

static void event(ed_tctx *c, const ed_tev *e)
{
    lx = e->x;
    ly = e->y;
    have = e->type != ED_TE_LEAVE;
    look(c);
    switch (e->type) {
    case ED_TE_PRESS:
        down = 1;
        mods = e->mods;
        n = 0;
        if (hover)
            add(hover);
        break;
    case ED_TE_MOTION:
        if (down && hover)
            add(hover);
        break;
    case ED_TE_RELEASE:
        if (!down)
            break;
        down = 0;
        if (n > 0) {
            int rc;

            if ((mods & ED_TM_CTRL) && (mods & ED_TM_SHIFT))
                rc = ed_md_eflags(c->m, "Unsoften Edges", list, n, 0,
                                  ED_E_SOFT | ED_E_SMOOTH);
            else if (mods & ED_TM_CTRL)
                rc = ed_md_eflags(c->m, "Soften Edges", list, n,
                                  ED_E_SOFT | ED_E_SMOOTH, 0);
            else if (mods & ED_TM_SHIFT)
                rc = ed_md_eflags(c->m, "Hide", list, n, ED_E_HIDDEN, 0);
            else
                rc = ed_md_erase(c->m, list, n);
            c->refused = rc == ED_G_FAIL;
        }
        n = 0;
        look(c);
        break;
    }
    show(c);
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
    down = 0;
    n = 0;
    show(c);
}

static void refresh(ed_tctx *c)
{
    look(c);
    show(c);
}

const ed_tool ed_tool_eraser = {
    "eraser", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
