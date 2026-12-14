/*
 * weld.c - the welding grid (ARCHITECTURE 4.4): a hash of vertex
 * positions quantized to cells of 2 x tolerance.  A query checks the 27
 * cells around the point.  The grid is a cache: anything that moves or
 * deletes vertices, and undo, marks it dirty and the next query
 * rebuilds it.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/seg.h"
#include "geom/brep.h"

#define CLAMP 2.0e9

static double cellsz(const ed_eset *s)
{
    return 2.0 * s->tol;
}

static void key(const ed_eset *s, ed_v3 p, long k[3])
{
    double c = cellsz(s), q[3];
    int i;

    q[0] = floor(p.x / c);
    q[1] = floor(p.y / c);
    q[2] = floor(p.z / c);
    for (i = 0; i < 3; i++) {
        if (q[i] > CLAMP)
            q[i] = CLAMP;
        if (q[i] < -CLAMP)
            q[i] = -CLAMP;
        k[i] = (long)q[i];
    }
}

static int bucket(const ed_ggrid *g, const long k[3])
{
    ed_u32 h = (ed_u32)k[0] * 73856093u ^ (ed_u32)k[1] * 19349663u ^
               (ed_u32)k[2] * 83492791u;

    return (int)(h & (ed_u32)(g->nb - 1));
}

static void rebuild(ed_eset *s)
{
    ed_ggrid *g = &s->grid;
    int nb = 64, n = ED_GN(s, ED_GV), h;
    long k[3];
    int b;

    while (nb < 2 * s->p[ED_GV].live)
        nb *= 2;
    ed_free(g->head);
    ed_free(g->next);
    g->nb = nb;
    g->head = (ed_h *)ed_calloc((size_t)nb, sizeof(ed_h));
    g->cap = s->p[ED_GV].cap;
    g->next = (ed_h *)ed_calloc((size_t)g->cap + 1, sizeof(ed_h));
    for (h = 1; h < n; h++) {
        if (!(ED_GVP(s, h)->fl & ED_ALIVE))
            continue;
        key(s, ED_GVP(s, h)->p, k);
        b = bucket(g, k);
        g->next[h] = g->head[b];
        g->head[b] = (ed_h)h;
    }
    g->dirty = 0;
}

void ed_g_grid_add(ed_eset *s, ed_h v)
{
    ed_ggrid *g = &s->grid;
    long k[3];
    int b;

    if (g->dirty)
        return;
    if ((int)v >= g->cap || s->p[ED_GV].live > 4 * g->nb) {
        g->dirty = 1;           /* outgrown: rebuild on the next query */
        return;
    }
    key(s, ED_GVP(s, v)->p, k);
    b = bucket(g, k);
    g->next[v] = g->head[b];
    g->head[b] = v;
}

ed_h ed_g_near_vert(ed_eset *s, ed_v3 p, double r)
{
    ed_ggrid *g = &s->grid;
    ed_h best = 0, h;
    double bd = r, d;
    long k[3], q[3];
    int i, j, m, n;

    if (r > cellsz(s)) {                /* a wide query: scan */
        n = ED_GN(s, ED_GV);
        for (i = 1; i < n; i++) {
            if (!(ED_GVP(s, i)->fl & ED_ALIVE))
                continue;
            d = ed_v3_dist(p, ED_GVP(s, i)->p);
            if (d < bd) {
                bd = d;
                best = (ed_h)i;
            }
        }
        return best;
    }
    if (g->dirty)
        rebuild(s);
    key(s, p, k);
    for (i = -1; i <= 1; i++)
        for (j = -1; j <= 1; j++)
            for (m = -1; m <= 1; m++) {
                q[0] = k[0] + i;
                q[1] = k[1] + j;
                q[2] = k[2] + m;
                for (h = g->head[bucket(g, q)]; h != 0; h = g->next[h]) {
                    if (!(ED_GVP(s, h)->fl & ED_ALIVE))
                        continue;
                    d = ed_v3_dist(p, ED_GVP(s, h)->p);
                    if (d < bd) {
                        bd = d;
                        best = h;
                    }
                }
            }
    return best;
}

ed_h ed_g_near_edge(ed_eset *s, ed_v3 p, double r, double *tout)
{
    ed_h best = 0;
    double bd = r, d, t;
    ed_v3 a, b;
    int i, n = ED_GN(s, ED_GE);
    const ed_gedge *e;

    for (i = 1; i < n; i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE))
            continue;
        a = ED_GVP(s, e->v[0])->p;
        b = ED_GVP(s, e->v[1])->p;
        if (p.x < ED_MIN(a.x, b.x) - r || p.x > ED_MAX(a.x, b.x) + r ||
            p.y < ED_MIN(a.y, b.y) - r || p.y > ED_MAX(a.y, b.y) + r ||
            p.z < ED_MIN(a.z, b.z) - r || p.z > ED_MAX(a.z, b.z) + r)
            continue;
        d = ed_seg_pt(a, b, p, &t);
        if (d < bd && t > 0.0 && t < 1.0) {
            bd = d;
            best = (ed_h)i;
            if (tout)
                *tout = t;
        }
    }
    return best;
}
