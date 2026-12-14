/* vec.h - 3D vectors in double precision (model space is mm). */
#ifndef ED_VEC_H
#define ED_VEC_H

#define ED_PI 3.14159265358979323846
#define ED_DEG(d) ((d) * (ED_PI / 180.0))

typedef struct {
    double x, y, z;
} ed_v3;

ed_v3  ed_v3_make(double x, double y, double z);
ed_v3  ed_v3_add(ed_v3 a, ed_v3 b);
ed_v3  ed_v3_sub(ed_v3 a, ed_v3 b);
ed_v3  ed_v3_scale(ed_v3 a, double s);
ed_v3  ed_v3_cross(ed_v3 a, ed_v3 b);
double ed_v3_dot(ed_v3 a, ed_v3 b);
double ed_v3_len(ed_v3 a);
ed_v3  ed_v3_norm(ed_v3 a);     /* zero vector stays zero */
ed_v3  ed_v3_lerp(ed_v3 a, ed_v3 b, double t);
double ed_v3_dist(ed_v3 a, ed_v3 b);

#endif
