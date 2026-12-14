/*
 * mat.h - 4x4 matrices for affine transforms and the view transform.
 *
 * Row-major m[row][col], acting on column vectors: p' = M p.  The
 * "3x4" affine case of PLAN Phase 1 is a 4x4 whose last row is 0 0 0 1;
 * ed_m4_point() uses only the top three rows.
 */
#ifndef ED_MAT_H
#define ED_MAT_H

#include "math/vec.h"

typedef struct {
    double m[4][4];
} ed_m4;

void  ed_m4_ident(ed_m4 *r);
void  ed_m4_mul(ed_m4 *r, const ed_m4 *a, const ed_m4 *b);  /* r = a b */
ed_v3 ed_m4_point(const ed_m4 *m, ed_v3 p);     /* w = 1, affine rows */
ed_v3 ed_m4_dir(const ed_m4 *m, ed_v3 d);       /* w = 0 */
void  ed_m4_translate(ed_m4 *r, ed_v3 t);
void  ed_m4_scale(ed_m4 *r, ed_v3 s);
void  ed_m4_rotate(ed_m4 *r, ed_v3 axis, double angle);    /* right hand */

/* Rows x, y, z of the rotation, then the translation: maps world points
   into the frame (origin o, unit axes x y z). */
void  ed_m4_frame(ed_m4 *r, ed_v3 o, ed_v3 x, ed_v3 y, ed_v3 z);

/* The linear 3x3 part, copied out: a[row][col] = m->m[row][col].  (Old
   cc on IRIX 5 can't point a const double (*)[4] at a const m->m.) */
void  ed_m4_lin3(const ed_m4 *m, double a[3][3]);

/* Inverse of an affine matrix.  Returns 0 (and r = identity) if it is
   singular. */
int   ed_m4_inv_affine(ed_m4 *r, const ed_m4 *a);

#endif
