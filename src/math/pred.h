/*
 * pred.h - exact orientation predicates (ARCHITECTURE 4.4).
 *
 * The sign of the result is always exact for the double inputs given;
 * the magnitude is only an approximation of the determinant.  Use these
 * for every topological decision (side of a line, point in polygon,
 * angular order), so the kernel never decides the same question two
 * different ways.
 */
#ifndef ED_PRED_H
#define ED_PRED_H

/* > 0 if a, b, c turn counterclockwise, < 0 if clockwise, 0 if they
   are collinear.  Points are double[2]. */
double ed_orient2d(const double *a, const double *b, const double *c);

/* > 0 if d lies below the plane through a, b, c, where "below" means
   a, b, c appear counterclockwise seen from above; 0 if coplanar.
   This is det[a-d; b-d; c-d].  Points are double[3]. */
double ed_orient3d(const double *a, const double *b, const double *c,
                   const double *d);

#endif
