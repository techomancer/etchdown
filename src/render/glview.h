/*
 * glview.h - what the two GL backends share: r_ogl.c (OpenGL) and
 * r_igl.c (IRIS GL).  The view matrix, the depth range of a frame, the
 * faces' planes and corner colors.  No GL and no X here.
 */
#ifndef ED_GLVIEW_H
#define ED_GLVIEW_H

#include "render/backend.h"

/* The world -> clip matrix for depths nz .. fz (perspective: nz ..
   infinity), with y turned over so that the first row read back is the
   top row of the view.  By columns, as OpenGL loads it; IRIS GL's
   Matrix (row vectors) is the same 16 numbers in the same order.
   Depth grows away from the eye: 1 - 2 nz / z in perspective, linear
   in parallel. */
void ed_gv_matrix(const ed_camera *c, double nz, double fz, double m[16]);

/* The same as two matrices, m = p v: the projection p, and the view v
   (the world to the eye as OpenGL has it: x right, y up, z toward the
   eye, right-handed), for lighting, which is done after v. */
void ed_gv_split(const ed_camera *c, double nz, double fz, double p[16],
                 double v[16]);

/* The depths for a frame whose first faces are pb (NULL: none), for
   ed_gv_matrix().  Returns 1 if the eye is among the faces: then no
   face is culled. */
int ed_gv_range(const ed_camera *c, const ed_pbatch *pb, double *nz,
                double *fz);

/* Polygon p (its first loop k0, its first index off0): its plane in the
   world (wp: the unit normal, then d) and in view space (pl, as r_soft.c
   has it).  0: no area. */
int ed_gv_plane(const ed_camera *c, const ed_pbatch *pb, int p, int k0,
                int off0, double wp[4], double pl[4]);

/* 1: the single loop idx[0..n-1] of v[], normal wp, is convex. */
int ed_gv_convex(const ed_v3 *v, const int *idx, int n, const double *wp);

/* 1: a polygon of class cls with its back (back = 1) or front to the
   eye is not drawn: the far side of a closed solid.  among: from
   ed_gv_range(). */
int ed_gv_culled(int cls, int back, int among);

/* 1: pl (ed_gv_plane) has its back to the eye. */
int ed_gv_back(const ed_camera *c, const double pl[4]);

/* 1: through ed_gv_matrix(), a face whose corners go counter-clockwise
   about its normal goes counter-clockwise in the window (y up) when its
   front is to the eye; 0: clockwise. */
int ed_gv_ccw(const ed_camera *c);

/* The color (0xRRGGBB) at a corner with world normal vn (3 numbers) of
   a smooth face, as r_soft.c shades it. */
unsigned long ed_gv_corner(const ed_camera *c, const double *vn, int back,
                           int cls, int style, const unsigned long *mr);

#endif
