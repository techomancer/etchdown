/* plane.c - plane helpers. */
#include <math.h>
#include "math/plane.h"

ed_plane ed_plane_make(ed_v3 point, ed_v3 normal)
{
    ed_plane pl;

    pl.n = ed_v3_norm(normal);
    if (ed_v3_len(pl.n) == 0.0)
        pl.n = ed_v3_make(0.0, 0.0, 1.0);
    pl.d = -ed_v3_dot(pl.n, point);
    return pl;
}

double ed_plane_dist(const ed_plane *pl, ed_v3 p)
{
    return ed_v3_dot(pl->n, p) + pl->d;
}

ed_v3 ed_plane_project(const ed_plane *pl, ed_v3 p)
{
    return ed_v3_sub(p, ed_v3_scale(pl->n, ed_plane_dist(pl, p)));
}

int ed_plane_ray(const ed_plane *pl, ed_v3 org, ed_v3 dir, double *t)
{
    double den = ed_v3_dot(pl->n, dir);

    if (fabs(den) < 1e-12 * (ed_v3_len(dir) + 1e-300))
        return 0;
    *t = -ed_plane_dist(pl, org) / den;
    return 1;
}
