/* mat.c - 4x4 matrix helpers (see mat.h for the conventions). */
#include <math.h>
#include "math/mat.h"

void ed_m4_lin3(const ed_m4 *m, double a[3][3])
{
    int i, j;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            a[i][j] = m->m[i][j];
}

void ed_m4_ident(ed_m4 *r)
{
    int i, j;

    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            r->m[i][j] = (i == j) ? 1.0 : 0.0;
}

void ed_m4_mul(ed_m4 *r, const ed_m4 *a, const ed_m4 *b)
{
    ed_m4 t;
    int i, j, k;
    double s;

    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            s = 0.0;
            for (k = 0; k < 4; k++)
                s += a->m[i][k] * b->m[k][j];
            t.m[i][j] = s;
        }
    *r = t;                     /* r may be a or b */
}

ed_v3 ed_m4_point(const ed_m4 *m, ed_v3 p)
{
    return ed_v3_make(
        m->m[0][0] * p.x + m->m[0][1] * p.y + m->m[0][2] * p.z + m->m[0][3],
        m->m[1][0] * p.x + m->m[1][1] * p.y + m->m[1][2] * p.z + m->m[1][3],
        m->m[2][0] * p.x + m->m[2][1] * p.y + m->m[2][2] * p.z + m->m[2][3]);
}

ed_v3 ed_m4_dir(const ed_m4 *m, ed_v3 d)
{
    return ed_v3_make(
        m->m[0][0] * d.x + m->m[0][1] * d.y + m->m[0][2] * d.z,
        m->m[1][0] * d.x + m->m[1][1] * d.y + m->m[1][2] * d.z,
        m->m[2][0] * d.x + m->m[2][1] * d.y + m->m[2][2] * d.z);
}

void ed_m4_translate(ed_m4 *r, ed_v3 t)
{
    ed_m4_ident(r);
    r->m[0][3] = t.x;
    r->m[1][3] = t.y;
    r->m[2][3] = t.z;
}

void ed_m4_scale(ed_m4 *r, ed_v3 s)
{
    ed_m4_ident(r);
    r->m[0][0] = s.x;
    r->m[1][1] = s.y;
    r->m[2][2] = s.z;
}

void ed_m4_rotate(ed_m4 *r, ed_v3 axis, double angle)
{
    ed_v3 u = ed_v3_norm(axis);
    double c = cos(angle), s = sin(angle), t = 1.0 - c;

    ed_m4_ident(r);
    r->m[0][0] = t * u.x * u.x + c;
    r->m[0][1] = t * u.x * u.y - s * u.z;
    r->m[0][2] = t * u.x * u.z + s * u.y;
    r->m[1][0] = t * u.x * u.y + s * u.z;
    r->m[1][1] = t * u.y * u.y + c;
    r->m[1][2] = t * u.y * u.z - s * u.x;
    r->m[2][0] = t * u.x * u.z - s * u.y;
    r->m[2][1] = t * u.y * u.z + s * u.x;
    r->m[2][2] = t * u.z * u.z + c;
}

void ed_m4_frame(ed_m4 *r, ed_v3 o, ed_v3 x, ed_v3 y, ed_v3 z)
{
    ed_m4_ident(r);
    r->m[0][0] = x.x;
    r->m[0][1] = x.y;
    r->m[0][2] = x.z;
    r->m[1][0] = y.x;
    r->m[1][1] = y.y;
    r->m[1][2] = y.z;
    r->m[2][0] = z.x;
    r->m[2][1] = z.y;
    r->m[2][2] = z.z;
    r->m[0][3] = -ed_v3_dot(x, o);
    r->m[1][3] = -ed_v3_dot(y, o);
    r->m[2][3] = -ed_v3_dot(z, o);
}

int ed_m4_inv_affine(ed_m4 *r, const ed_m4 *a)
{
    double c[3][3], det, id;
    ed_m4 t;
    int i, j;

    /* cofactors of the 3x3 part */
    c[0][0] = a->m[1][1] * a->m[2][2] - a->m[1][2] * a->m[2][1];
    c[0][1] = a->m[1][2] * a->m[2][0] - a->m[1][0] * a->m[2][2];
    c[0][2] = a->m[1][0] * a->m[2][1] - a->m[1][1] * a->m[2][0];
    c[1][0] = a->m[0][2] * a->m[2][1] - a->m[0][1] * a->m[2][2];
    c[1][1] = a->m[0][0] * a->m[2][2] - a->m[0][2] * a->m[2][0];
    c[1][2] = a->m[0][1] * a->m[2][0] - a->m[0][0] * a->m[2][1];
    c[2][0] = a->m[0][1] * a->m[1][2] - a->m[0][2] * a->m[1][1];
    c[2][1] = a->m[0][2] * a->m[1][0] - a->m[0][0] * a->m[1][2];
    c[2][2] = a->m[0][0] * a->m[1][1] - a->m[0][1] * a->m[1][0];
    det = a->m[0][0] * c[0][0] + a->m[0][1] * c[0][1] + a->m[0][2] * c[0][2];
    if (fabs(det) < 1e-300) {
        ed_m4_ident(r);
        return 0;
    }
    id = 1.0 / det;
    ed_m4_ident(&t);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            t.m[i][j] = c[j][i] * id;       /* adjugate / det */
    for (i = 0; i < 3; i++)
        t.m[i][3] = -(t.m[i][0] * a->m[0][3] + t.m[i][1] * a->m[1][3] +
                      t.m[i][2] * a->m[2][3]);
    *r = t;
    return 1;
}
