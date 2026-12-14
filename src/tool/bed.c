/*
 * bed.c - Drop to Bed and Center on Bed (ARCHITECTURE 10): move the
 * selection, else everything in the open context, so that its lowest
 * point is on the bed (z = 0), or so that its middle is over the bed's
 * middle.  The bed's corner is the origin.  One undo step.  No X.
 */
#include <string.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

/* the world box of what t moves: its vertices and its groups (guides
   have no size) */
static int box(ed_model *m, const ed_tsel *t, ed_v3 *lo, ed_v3 *hi)
{
    ed_eset *s = m->as;
    ed_m4 A, B;
    ed_v3 p;
    ed_h i;
    int k, any = 0;

    for (k = 0; k < t->v.n; k++) {
        p = ed_m4_point(&m->axf, ed_g_pos(s, t->v.a[k]));
        if (!any) {
            *lo = *hi = p;
            any = 1;
        }
        *lo = ed_v3_make(ED_MIN(lo->x, p.x), ED_MIN(lo->y, p.y),
                         ED_MIN(lo->z, p.z));
        *hi = ed_v3_make(ED_MAX(hi->x, p.x), ED_MAX(hi->y, p.y),
                         ED_MAX(hi->z, p.z));
    }
    for (k = 0; k < t->i.n; k++) {
        i = t->i.a[k];
        if ((int)ED_GIP(s, i)->def >= m->nsets)
            continue;
        ed_g_instm(s, i, &A);
        ed_m4_mul(&B, &m->axf, &A);
        ed_set_mbox(m->sets[ED_GIP(s, i)->def], m->sets, m->nsets, &B, lo,
                    hi, &any);
    }
    return any;
}

int ed_tl_bed(ed_tctx *c, int center, double bx, double by)
{
    ed_model *m = c->m;
    ed_eset *s = m->as;
    ed_tsel t;
    ed_v3 lo, hi, d;
    ed_m4 M;
    int i, rc;

    memset(&t, 0, sizeof t);
    if (m->nsel > 0) {
        ed_ts_pick(&t, c, 0, 0, NULL);
    } else {
        for (i = 1; i < ED_GN(s, ED_GV); i++)
            if (ed_g_alive(s, ED_GV, (ed_h)i))
                ed_hv_push(&t.v, (ed_h)i);
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i))
                ed_hv_push(&t.i, (ed_h)i);
    }
    lo = hi = ed_v3_make(0.0, 0.0, 0.0);
    if (!box(m, &t, &lo, &hi)) {
        ed_ts_free(&t);
        return ED_G_SHORT;
    }
    if (center)
        d = ed_v3_make(0.5 * (bx - lo.x - hi.x), 0.5 * (by - lo.y - hi.y),
                       0.0);
    else
        d = ed_v3_make(0.0, 0.0, -lo.z);
    if (ed_v3_len(d) < 1e-9) {
        ed_ts_free(&t);
        return ED_G_SHORT;              /* there already */
    }
    /* the world move, in the context's own axes */
    ed_m4_translate(&M, ed_m4_dir(&m->iaxf, d));
    rc = ed_ts_apply(c, &t, &M, 0, 1, center ? "Center on Bed" :
                     "Drop to Bed");
    if (rc == ED_G_OK && !ed_md_commit(m))
        rc = ED_G_FAIL;
    ed_ts_free(&t);
    return rc;
}
