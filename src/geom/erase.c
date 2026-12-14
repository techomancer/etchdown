/* erase.c - erasing edges and faces (ARCHITECTURE 4.6, UX_SPEC 9.1). */
#include <math.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

static int coplanar(ed_eset *s, ed_h f1, ed_h f2)
{
    ed_h c0, c;

    if (1.0 - fabs(ed_v3_dot(GF(f1)->pl.n, GF(f2)->pl.n)) > 1e-9)
        return 0;
    c0 = c = GL(GF(f2)->l)->c;
    do {
        if (fabs(ed_plane_dist(&GF(f1)->pl, GV(ed_g_cfrom(s, c))->p)) >=
            s->tol)
            return 0;
        c = GC(c)->n;
    } while (c != c0);
    return 1;
}

int ed_g_erase(ed_eset *s, const ed_h *edges, int n, const ed_gopt *o)
{
    ed_h e, c, c0, f[3], *vs, pl_f;
    ed_plane pl;
    int i, k, nf, nv = 0;

    vs = (ed_h *)ed_malloc((size_t)(2 * n + 1) * sizeof(ed_h));
    for (i = 0; i < n; i++) {
        e = edges[i];
        if (!ed_g_alive(s, ED_GE, e))
            continue;
        nf = 0;
        c0 = c = GE(e)->c;
        if (c0 != 0) {
            do {
                if (nf < 3)
                    f[nf] = ed_g_cface(s, c);
                nf++;
                c = GC(c)->rn;
            } while (c != c0);
        }
        /* the edge between two coplanar faces: merge them */
        if (nf == 2 && f[0] != f[1] && coplanar(s, f[0], f[1])) {
            pl_f = f[0];
            pl = GF(pl_f)->pl;
            ed_g_reface(s, &pl, NULL, 0, f, 2, e, o);
        }
        while ((c = GE(e)->c) != 0)
            ed_g_kface(s, ed_g_cface(s, c));
        for (k = 0; k < 2; k++)
            vs[nv++] = GE(e)->v[k];
        ed_g_kedge(s, e);
    }
    /* loose ends go; collinear pairs left at a vertex heal into one */
    for (i = 0; i < nv; i++) {
        if (!ed_g_alive(s, ED_GV, vs[i]))
            continue;
        if (GV(vs[i])->e == 0)
            ed_g_kvert(s, vs[i]);
        else
            ed_g_join(s, vs[i]);
    }
    ed_free(vs);
    return ED_G_OK;
}

void ed_g_kfaces(ed_eset *s, const ed_h *faces, int n)
{
    int i;

    for (i = 0; i < n; i++)
        if (ed_g_alive(s, ED_GF, faces[i]))
            ed_g_kface(s, faces[i]);
}
