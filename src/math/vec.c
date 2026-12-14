/* vec.c - 3D vector helpers. */
#include <math.h>
#include "math/vec.h"

ed_v3 ed_v3_make(double x, double y, double z)
{
    ed_v3 r;

    r.x = x;
    r.y = y;
    r.z = z;
    return r;
}

ed_v3 ed_v3_add(ed_v3 a, ed_v3 b)
{
    return ed_v3_make(a.x + b.x, a.y + b.y, a.z + b.z);
}

ed_v3 ed_v3_sub(ed_v3 a, ed_v3 b)
{
    return ed_v3_make(a.x - b.x, a.y - b.y, a.z - b.z);
}

ed_v3 ed_v3_scale(ed_v3 a, double s)
{
    return ed_v3_make(a.x * s, a.y * s, a.z * s);
}

ed_v3 ed_v3_cross(ed_v3 a, ed_v3 b)
{
    return ed_v3_make(a.y * b.z - a.z * b.y,
                      a.z * b.x - a.x * b.z,
                      a.x * b.y - a.y * b.x);
}

double ed_v3_dot(ed_v3 a, ed_v3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

double ed_v3_len(ed_v3 a)
{
    return sqrt(ed_v3_dot(a, a));
}

ed_v3 ed_v3_norm(ed_v3 a)
{
    double l = ed_v3_len(a);

    if (l <= 0.0)
        return ed_v3_make(0.0, 0.0, 0.0);
    return ed_v3_scale(a, 1.0 / l);
}

ed_v3 ed_v3_lerp(ed_v3 a, ed_v3 b, double t)
{
    return ed_v3_make(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                      a.z + (b.z - a.z) * t);
}

double ed_v3_dist(ed_v3 a, ed_v3 b)
{
    return ed_v3_len(ed_v3_sub(a, b));
}
