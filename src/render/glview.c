/* glview.c - the GL backends' shared view math (see glview.h). */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/glview.h"
#include "render/r_soft.h"

static double dot3(const double *a, ed_v3 b)
{
    return a[0] * b.x + a[1] * b.y + a[2] * b.z;
}

static double depth_of(const ed_camera *c, ed_v3 v)
{
    return c->fwd.x * (v.x - c->eye.x) + c->fwd.y * (v.y - c->eye.y) +
           c->fwd.z * (v.z - c->eye.z);
}

/* the depths of the points in front of the eye: 0 if there are none */
static int zrange(const ed_camera *c, const ed_v3 *v, int n, double *z0,
                  double *z1, int have, int *behind)
{
    double z;
    int i;

    for (i = 0; i < n; i++) {
        z = depth_of(c, v[i]);
        if (!c->ortho && z < c->near_d) {
            *behind = 1;
            continue;
        }
        if (!have || z < *z0)
            *z0 = z;
        if (!have || z > *z1)
            *z1 = z;
        have = 1;
    }
    return have;
}

/* Perspective: a depth in front of all that shows of the faces that go
   past the eye, at most z.  Where such a face comes nearest in the view
   is at none of its corners.  But its plane passes the eye at some
   distance, and no point of the view at depth 1 is farther from the eye
   than one in a corner of the window. */
static double passing(const ed_camera *c, const ed_pbatch *pb, double z)
{
    double x = 0.5 * c->w / c->focal, y = 0.5 * c->h / c->focal;
    double r = sqrt(1.0 + x * x + y * y), h, wp[4], pl[4];
    int p, i, n, k = 0, off = 0, past;

    for (p = 0; p < pb->np; p++) {
        past = 0;
        n = pb->llen[k];                /* (the holes are inside it) */
        for (i = 0; i < n && !past; i++)
            past = depth_of(c, pb->v[pb->idx[off + i]]) < c->near_d;
        if (past && ed_gv_plane(c, pb, p, k, off, wp, pl)) {
            h = fabs(pl[3]) / r;
            if (h < z)
                z = h;
        }
        for (i = 0; i < pb->nloop[p]; i++)
            off += pb->llen[k++];
    }
    return z;
}

static void projection(const ed_camera *c, double nz, double fz,
                       double p[4][4])
{
    memset(p, 0, 16 * sizeof p[0][0]);
    if (!c->ortho) {
        /* x, y as camera.c (y down); depth 1 - 2 nz / z: -1 at nz */
        p[0][0] = 2.0 * c->focal / c->w;
        p[1][1] = -2.0 * c->focal / c->h;
        p[2][2] = 1.0;
        p[2][3] = -2.0 * nz;
        p[3][2] = 1.0;
    } else {
        p[0][0] = 2.0 * c->scale / c->w;
        p[1][1] = -2.0 * c->scale / c->h;
        p[2][2] = 2.0 / (fz - nz);
        p[2][3] = -2.0 * nz / (fz - nz) - 1.0;
        p[3][3] = 1.0;
    }
}

void ed_gv_matrix(const ed_camera *c, double nz, double fz, double m[16])
{
    double p[4][4];
    int i, j, k;

    projection(c, nz, fz, p);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            m[4 * j + i] = 0.0;
            for (k = 0; k < 4; k++)
                m[4 * j + i] += p[i][k] * c->view.m[k][j];
        }
}

void ed_gv_split(const ed_camera *c, double nz, double fz, double p[16],
                 double v[16])
{
    double q[4][4];
    int i, j;

    projection(c, nz, fz, q);
    /* z turned over in both: p v stays the same */
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            p[4 * j + i] = j == 2 ? -q[i][j] : q[i][j];
            v[4 * j + i] = i == 2 ? -c->view.m[i][j] : c->view.m[i][j];
        }
}

int ed_gv_range(const ed_camera *c, const ed_pbatch *pb, double *nz,
                double *fz)
{
    double z0 = 0.0, z1 = 0.0, r;
    int have = 0, among = 0, x;

    if (pb != NULL) {
        have = zrange(c, pb->v, pb->nv, &z0, &z1, 0, &among);
        have = zrange(c, pb->xv, pb->nxv, &z0, &z1, have, &x);
        among = among && pb->np > 0;
    }
    if (c->ortho) {
        if (!have) {
            z0 = c->dist * 0.5;
            z1 = c->dist * 1.5;
        }
        /* lines (the axes) may reach far beyond the faces */
        r = z1 - z0 + 1000.0;
        *nz = z0 - 10.0 * r;
        *fz = z1 + 10.0 * r;
    } else {
        if (!have)
            z0 = among ? c->dist : 0.0;
        if (among)
            z0 = passing(c, pb, z0);
        *nz = 0.5 * z0;
        if (*nz < c->near_d)
            *nz = c->near_d;
        *fz = 0.0;
    }
    return among;
}

double ed_gv_far(double nz)
{
    double fz = 1.0e6 * nz;

    return fz < 1.0e9 ? fz : 1.0e9;
}

int ed_gv_plane(const ed_camera *c, const ed_pbatch *pb, int p, int k0,
                int off0, double wp[4], double pl[4])
{
    const int *idx = pb->idx + off0;
    int i, n = pb->llen[k0];
    const ed_v3 *a, *b;
    double len;

    if (pb->pl != NULL) {
        memcpy(wp, pb->pl + 4 * p, 4 * sizeof *wp);
    } else {
        wp[0] = wp[1] = wp[2] = 0.0;
        for (i = 0; i < n; i++) {
            a = &pb->v[idx[i]];
            b = &pb->v[idx[(i + 1) % n]];
            wp[0] += (a->y - b->y) * (a->z + b->z);
            wp[1] += (a->z - b->z) * (a->x + b->x);
            wp[2] += (a->x - b->x) * (a->y + b->y);
        }
        len = sqrt(wp[0] * wp[0] + wp[1] * wp[1] + wp[2] * wp[2]);
        if (len <= 0.0)
            return 0;
        for (i = 0; i < 3; i++)
            wp[i] /= len;
        wp[3] = dot3(wp, pb->v[idx[0]]);
    }
    pl[0] = dot3(wp, c->right);
    pl[1] = dot3(wp, c->up);
    pl[2] = dot3(wp, c->fwd);
    pl[3] = wp[3] - dot3(wp, c->eye);
    return 1;
}

static double comp(const ed_v3 *v, int k)
{
    return k == 0 ? v->x : k == 1 ? v->y : v->z;
}

int ed_gv_level(int color)
{
    switch (color) {
    case ED_COL_BED:
    case ED_COL_BEDGRID:
        return 1;
    case ED_COL_RED:
    case ED_COL_GREEN:
    case ED_COL_BLUE:
        return 2;
    }
    return ED_GV_LEVELS;
}

/* ---- faces that go past the eye ------------------------------------ */

struct ed_gvcut {
    ed_pbatch b;                /* one polygon */
    ed_v3    *v;
    double   *vn;
    int      *idx;              /* 0, 1, 2 ... */
    int       cap;              /* of the three */
    int      *llen;
    int       capl;
    int       nloop;
};

ed_gvcut *ed_gv_cut_create(void)
{
    return (ed_gvcut *)ed_calloc(1, sizeof(ed_gvcut));
}

void ed_gv_cut_free(ed_gvcut *g)
{
    if (g == NULL)
        return;
    ed_free(g->v);
    ed_free(g->vn);
    ed_free(g->idx);
    ed_free(g->llen);
    ed_free(g);
}

/* room for a polygon of n corners and nl loops, cut */
static void cut_room(ed_gvcut *g, int n, int nl)
{
    int i;

    if (2 * n > g->cap) {
        g->cap = 3 * n + 32;
        ed_free(g->v);
        ed_free(g->vn);
        ed_free(g->idx);
        g->v = (ed_v3 *)ed_malloc((size_t)g->cap * sizeof *g->v);
        g->vn = (double *)ed_malloc((size_t)g->cap * 3 * sizeof *g->vn);
        g->idx = (int *)ed_malloc((size_t)g->cap * sizeof *g->idx);
        for (i = 0; i < g->cap; i++)
            g->idx[i] = i;
    }
    if (nl > g->capl) {
        g->capl = nl + 8;
        ed_free(g->llen);
        g->llen = (int *)ed_malloc((size_t)g->capl * sizeof *g->llen);
    }
}

/* what loop idx[0..n-1] has at depth z or more, from corner m on:
   returns the number of corners */
static int cut_loop(ed_gvcut *g, const ed_camera *c, double z,
                    const ed_pbatch *pb, int off, int n, int normals,
                    int m)
{
    const int *idx = pb->idx + off;
    const double *na, *nb;
    ed_v3 a, b;
    double za, zb, t;
    int i, j, k, m0 = m;

    a = pb->v[idx[0]];
    za = depth_of(c, a) - z;
    for (i = 0; i < n; i++, a = b, za = zb) {
        j = i + 1 < n ? i + 1 : 0;
        b = pb->v[idx[j]];
        zb = depth_of(c, b) - z;
        na = normals ? pb->vn + 3 * (off + i) : NULL;
        nb = normals ? pb->vn + 3 * (off + j) : NULL;
        if (za >= 0.0) {
            g->v[m] = a;
            for (k = 0; k < 3 && normals; k++)
                g->vn[3 * m + k] = na[k];
            m++;
        }
        if ((za >= 0.0 && zb < 0.0) || (za < 0.0 && zb >= 0.0)) {
            t = za / (za - zb);
            g->v[m] = ed_v3_add(a, ed_v3_scale(ed_v3_sub(b, a), t));
            for (k = 0; k < 3 && normals; k++)
                g->vn[3 * m + k] = na[k] + t * (nb[k] - na[k]);
            m++;
        }
    }
    return m - m0;
}

const ed_pbatch *ed_gv_cut(ed_gvcut *g, const ed_camera *c, double nz,
                           const ed_pbatch *pb, int p, int k0, int off0,
                           int normals)
{
    int nl = pb->nloop[p], l, i, n = 0, off = off0, m = 0, cnt, past = 0;

    if (c->ortho)
        return pb;
    for (l = 0; l < nl; l++)
        n += pb->llen[k0 + l];
    for (i = 0; i < n && !past; i++)
        past = depth_of(c, pb->v[pb->idx[off0 + i]]) < 1.01 * nz;
    if (!past)
        return pb;
    normals = normals && pb->vn != NULL;
    cut_room(g, n, nl);
    g->nloop = 0;
    for (l = 0; l < nl; l++) {
        n = pb->llen[k0 + l];
        /* (the holes a little farther off, so that they stay inside) */
        cnt = cut_loop(g, c, (l == 0 ? 1.01 : 1.02) * nz, pb, off, n,
                       normals, m);
        off += n;
        if (cnt >= 3) {
            g->llen[g->nloop++] = cnt;
            m += cnt;
        } else if (l == 0) {
            return NULL;
        }
    }
    memset(&g->b, 0, sizeof g->b);
    g->b.v = g->v;
    g->b.nv = m;
    g->b.idx = g->idx;
    g->b.llen = g->llen;
    g->b.nloop = &g->nloop;
    g->b.np = 1;
    g->b.vn = normals ? g->vn : NULL;
    return &g->b;
}

int ed_gv_convex(const ed_v3 *vv, const int *idx, int n, const double *wp)
{
    const ed_v3 *a, *b, *d;
    double cr;
    int i, u = 0, v = 1, sign = 0;

    if (n <= 3)
        return 1;
    /* in the plane of the two axes the normal is least along */
    if (fabs(wp[0]) >= fabs(wp[1]) && fabs(wp[0]) >= fabs(wp[2])) {
        u = 1;
        v = 2;
    } else if (fabs(wp[1]) >= fabs(wp[2])) {
        u = 2;
        v = 0;
    }
    for (i = 0; i < n; i++) {
        a = &vv[idx[i]];
        b = &vv[idx[(i + 1) % n]];
        d = &vv[idx[(i + 2) % n]];
        cr = (comp(b, u) - comp(a, u)) * (comp(d, v) - comp(b, v)) -
             (comp(b, v) - comp(a, v)) * (comp(d, u) - comp(b, u));
        if (cr > 0.0) {
            if (sign < 0)
                return 0;
            sign = 1;
        } else if (cr < 0.0) {
            if (sign > 0)
                return 0;
            sign = -1;
        }
    }
    return 1;
}

int ed_gv_culled(int cls, int back, int among)
{
    return !among && (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)) != 0;
}

int ed_gv_back(const ed_camera *c, const double pl[4])
{
    return c->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
}

int ed_gv_ccw(const ed_camera *c)
{
    /* seen along fwd with x right and y up, a front goes counter-
       clockwise if (right, up, fwd) is left-handed (as the eye sees it)
       and clockwise if not; ed_gv_matrix() turns y over once more */
    return ed_v3_dot(ed_v3_cross(c->right, c->up), c->fwd) > 0.0;
}

unsigned long ed_gv_corner(const ed_camera *c, const double *vn, int back,
                           int cls, int style, const unsigned long *mr)
{
    double n[3];

    n[0] = vn[0] * c->right.x + vn[1] * c->right.y + vn[2] * c->right.z;
    n[1] = vn[0] * c->up.x + vn[1] * c->up.y + vn[2] * c->up.z;
    n[2] = vn[0] * c->fwd.x + vn[1] * c->fwd.y + vn[2] * c->fwd.z;
    return ed_sw_corner_rgb(n, back, cls, style, mr);
}
