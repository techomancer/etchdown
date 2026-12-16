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
        *nz = have ? 0.5 * z0 : c->near_d;
        if (*nz < c->near_d)
            *nz = c->near_d;
        *fz = 0.0;
    }
    return among;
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
