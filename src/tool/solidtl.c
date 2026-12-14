/*
 * solidtl.c - the Solid Tools (UX_SPEC 9.3): click a solid group, then
 * another; the operation runs and the tool waits for the next pair.
 * Union, Intersect and Outer Shell with two or more solid groups
 * selected run at once, then Select.  For Subtract and Trim the first
 * group is the one taken away; for Split the order does not matter.
 */
#include "port/ed_port.h"
#include "view/pick.h"
#include "doc/solidop.h"
#include "tool/tool.h"

static int op;              /* ED_SO_* */
static ed_h first;          /* the first group clicked, 0 none yet */

static int start_hint(void)
{
    return op == ED_SO_SUBTRACT || op == ED_SO_TRIM ? ED_HINT_CUT0 :
           ED_HINT_SOLID0;
}

static void reset(ed_tctx *c)
{
    first = 0;
    c->hint = start_hint();
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

/* two or more solid groups selected */
static int ready(ed_model *m)
{
    int i, n = 0;

    ed_md_sel_prune(m);
    if (m->nsel < 2)
        return 0;
    for (i = 1; i < ED_GN(m->as, ED_GI); i++)
        if (ed_md_sel(m, ED_SK_INST, (ed_h)i)) {
            if (!ed_md_is_solid(m, (ed_h)i))
                return 0;
            n++;
        }
    return n >= 2 && n == m->nsel;
}

static void after(ed_tctx *c, int rc)
{
    if (rc == ED_G_SHORT)
        c->hint = ED_HINT_SOLIDEMPTY;
    else if (rc == ED_G_FAIL)
        c->hint = ED_HINT_SOLIDFAIL;
}

static void activate(ed_tctx *c)
{
    reset(c);
    if ((op == ED_SO_UNION || op == ED_SO_INTERSECT || op == ED_SO_SHELL) &&
        ready(c->m)) {
        if (ed_md_solid_sel(c->m, op) == ED_G_OK)
            c->next = &ed_tool_select;
        else
            c->hint = ED_HINT_SOLIDFAIL;
        return;
    }
    ed_md_sel_clear(c->m);
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_model *m = c->m;
    ed_hit h;
    ed_h g;
    int rc;

    if (e->type != ED_TE_PRESS)
        return;
    if (!ed_pick_inst(c->cam, m->as, m->sets, m->nsets, (double)e->x,
                      (double)e->y, c->ap, &h))
        return;
    g = h.h;
    if (!ed_md_is_solid(m, g)) {
        c->hint = ED_HINT_NOTSOLID;
        return;
    }
    if (first == 0 || !ed_g_alive(m->as, ED_GI, first)) {
        first = g;
        ed_md_sel_set(m, ED_SK_INST, g, ED_SEL_SET);
        c->hint = start_hint() + 1;
        return;
    }
    if (g == first)
        return;
    rc = ed_md_solid(m, op, first, g);
    first = 0;
    c->hint = start_hint();
    after(c, rc);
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
    reset(c);
}

static void refresh(ed_tctx *c)
{
    ED_UNUSED(c);
}

#define SOLID_TOOL(var, nm, which) \
    static void var##_on(ed_tctx *c) { op = which; activate(c); } \
    const ed_tool var = { nm, ED_TN_NONE, var##_on, event, vcb, key, \
                          cancel, refresh }

SOLID_TOOL(ed_tool_union, "union", ED_SO_UNION);
SOLID_TOOL(ed_tool_intersect, "intersect", ED_SO_INTERSECT);
SOLID_TOOL(ed_tool_subtract, "subtract", ED_SO_SUBTRACT);
SOLID_TOOL(ed_tool_trim, "trim", ED_SO_TRIM);
SOLID_TOOL(ed_tool_split, "split", ED_SO_SPLIT);
SOLID_TOOL(ed_tool_shell, "outerShell", ED_SO_SHELL);
