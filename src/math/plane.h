/* plane.h - planes n.p + d = 0 with a unit normal n. */
#ifndef ED_PLANE_H
#define ED_PLANE_H

#include "math/vec.h"

typedef struct {
    ed_v3  n;           /* unit normal */
    double d;
} ed_plane;

/* A zero normal gives the ground plane (normal +Z through point). */
ed_plane ed_plane_make(ed_v3 point, ed_v3 normal);
double   ed_plane_dist(const ed_plane *pl, ed_v3 p);       /* signed */
ed_v3    ed_plane_project(const ed_plane *pl, ed_v3 p);

/* Ray org + t dir.  Returns 0 if the ray is parallel to the plane;
   otherwise 1 and *t (which may be negative: behind the origin). */
int      ed_plane_ray(const ed_plane *pl, ed_v3 org, ed_v3 dir, double *t);

#endif
