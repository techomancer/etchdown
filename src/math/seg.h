/* seg.h - distances between points and segments in 3D. */
#ifndef ED_SEG_H
#define ED_SEG_H

#include "math/vec.h"

/* Distance from p to segment ab; *t (may be NULL) gets the parameter of
   the closest point, clamped to [0, 1]. */
double ed_seg_pt(ed_v3 a, ed_v3 b, ed_v3 p, double *t);

/* Distance between segments p1q1 and p2q2, and the parameters of the
   closest points (C. Ericson, Real-Time Collision Detection, 5.1.9).
   For parallel segments any closest pair may come back. */
double ed_seg_seg(ed_v3 p1, ed_v3 q1, ed_v3 p2, ed_v3 q2,
                  double *s, double *t);

#endif
