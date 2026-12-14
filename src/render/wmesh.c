/* wmesh.c - read-only wireframe mesh for the built-in test scenes. */
#include <math.h>
#include "port/ed_port.h"
#include "render/wmesh.h"

void ed_wm_init(ed_wmesh *m)
{
    m->v = NULL;
    m->nv = m->cap_v = 0;
    m->e = NULL;
    m->ne = m->cap_e = 0;
    m->part = NULL;
    m->np = m->cap_p = 0;
    ed_box_clear(&m->box);
}

void ed_wm_free(ed_wmesh *m)
{
    if (m->v != NULL)
        ed_free(m->v);
    if (m->e != NULL)
        ed_free(m->e);
    if (m->part != NULL)
        ed_free(m->part);
    ed_wm_init(m);
}

int ed_wm_vert(ed_wmesh *m, ed_v3 p)
{
    if (m->nv == m->cap_v) {
        m->cap_v = m->cap_v ? m->cap_v * 2 : 256;
        m->v = (ed_v3 *)ed_realloc(m->v, m->cap_v * sizeof *m->v);
    }
    m->v[m->nv] = p;
    ed_box_add(&m->box, p);
    return m->nv++;
}

void ed_wm_part(ed_wmesh *m)
{
    ed_wpart *p;

    if (m->np == m->cap_p) {
        m->cap_p = m->cap_p ? m->cap_p * 2 : 64;
        m->part = (ed_wpart *)ed_realloc(m->part,
                                         m->cap_p * sizeof *m->part);
    }
    p = &m->part[m->np++];
    p->first = m->ne;
    p->ne = 0;
    ed_box_clear(&p->box);
}

void ed_wm_edge(ed_wmesh *m, int a, int b)
{
    ed_wpart *p;

    if (m->np == 0)
        ed_wm_part(m);
    if (m->ne == m->cap_e) {
        m->cap_e = m->cap_e ? m->cap_e * 2 : 256;
        m->e = (int *)ed_realloc(m->e, m->cap_e * 2 * sizeof *m->e);
    }
    m->e[2 * m->ne] = a;
    m->e[2 * m->ne + 1] = b;
    m->ne++;
    p = &m->part[m->np - 1];
    p->ne++;
    ed_box_add(&p->box, m->v[a]);
    ed_box_add(&p->box, m->v[b]);
}

void ed_wm_box(ed_wmesh *m, ed_v3 lo, ed_v3 hi)
{
    ed_box b;
    int i, bit, base;

    b.lo = lo;
    b.hi = hi;
    b.empty = 0;
    ed_wm_part(m);
    base = m->nv;
    for (i = 0; i < 8; i++)
        ed_wm_vert(m, ed_box_corner(&b, i));
    /* edges join corners that differ in exactly one coordinate bit */
    for (i = 0; i < 8; i++)
        for (bit = 1; bit <= 4; bit <<= 1)
            if (!(i & bit))
                ed_wm_edge(m, base + i, base + (i | bit));
}

void ed_wm_cyl(ed_wmesh *m, ed_v3 base, double r, double h, int sides)
{
    int i, b0, j;
    double a;

    if (sides < 3)
        sides = 3;
    ed_wm_part(m);
    b0 = m->nv;
    for (i = 0; i < sides; i++) {
        a = 2.0 * ED_PI * i / sides;
        ed_wm_vert(m, ed_v3_make(base.x + r * cos(a), base.y + r * sin(a),
                                 base.z));
        ed_wm_vert(m, ed_v3_make(base.x + r * cos(a), base.y + r * sin(a),
                                 base.z + h));
    }
    for (i = 0; i < sides; i++) {
        j = (i + 1) % sides;
        ed_wm_edge(m, b0 + 2 * i, b0 + 2 * j);          /* bottom ring */
        ed_wm_edge(m, b0 + 2 * i + 1, b0 + 2 * j + 1);  /* top ring */
        ed_wm_edge(m, b0 + 2 * i, b0 + 2 * i + 1);      /* side */
    }
}

void ed_wm_prism(ed_wmesh *m, const double *yz, int n, double x0,
                 double x1)
{
    int i, j, b0;

    if (n < 2)
        return;
    ed_wm_part(m);
    b0 = m->nv;
    for (i = 0; i < n; i++) {
        ed_wm_vert(m, ed_v3_make(x0, yz[2 * i], yz[2 * i + 1]));
        ed_wm_vert(m, ed_v3_make(x1, yz[2 * i], yz[2 * i + 1]));
    }
    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        ed_wm_edge(m, b0 + 2 * i, b0 + 2 * j);
        ed_wm_edge(m, b0 + 2 * i + 1, b0 + 2 * j + 1);
        ed_wm_edge(m, b0 + 2 * i, b0 + 2 * i + 1);
    }
}
