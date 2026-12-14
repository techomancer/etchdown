/* seg.c - point-segment and segment-segment distances. */
#include "math/seg.h"

#define TINY 1e-24              /* squared length (mm^2) of a point */

static double clamp01(double x)
{
    return x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
}

double ed_seg_pt(ed_v3 a, ed_v3 b, ed_v3 p, double *t)
{
    ed_v3 d = ed_v3_sub(b, a);
    double l2 = ed_v3_dot(d, d), u = 0.0;

    if (l2 > TINY)
        u = clamp01(ed_v3_dot(ed_v3_sub(p, a), d) / l2);
    if (t)
        *t = u;
    return ed_v3_dist(p, ed_v3_add(a, ed_v3_scale(d, u)));
}

double ed_seg_seg(ed_v3 p1, ed_v3 q1, ed_v3 p2, ed_v3 q2,
                  double *s, double *t)
{
    ed_v3 d1 = ed_v3_sub(q1, p1), d2 = ed_v3_sub(q2, p2);
    ed_v3 r = ed_v3_sub(p1, p2);
    double a = ed_v3_dot(d1, d1), e = ed_v3_dot(d2, d2);
    double f = ed_v3_dot(d2, r), b, c, den, ss, tt;

    if (a <= TINY && e <= TINY) {
        ss = tt = 0.0;
    } else if (a <= TINY) {
        ss = 0.0;
        tt = clamp01(f / e);
    } else {
        c = ed_v3_dot(d1, r);
        if (e <= TINY) {
            tt = 0.0;
            ss = clamp01(-c / a);
        } else {
            b = ed_v3_dot(d1, d2);
            den = a * e - b * b;
            ss = den > TINY * (a * e) ? clamp01((b * f - c * e) / den) : 0.0;
            tt = (b * ss + f) / e;
            if (tt < 0.0) {
                tt = 0.0;
                ss = clamp01(-c / a);
            } else if (tt > 1.0) {
                tt = 1.0;
                ss = clamp01((b - c) / a);
            }
        }
    }
    if (s)
        *s = ss;
    if (t)
        *t = tt;
    return ed_v3_dist(ed_v3_add(p1, ed_v3_scale(d1, ss)),
                      ed_v3_add(p2, ed_v3_scale(d2, tt)));
}
