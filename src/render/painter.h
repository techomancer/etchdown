/*
 * painter.h - the order to paint faces in, far ones first, so that each
 * covers what it hides: no depth buffer.  For displays that fill a
 * polygon much faster than the CPU can fill and copy its pixels
 * (r_xwire.c's quick frames, while the view moves).
 *
 * The order is exact, but for faces that stick through each other or
 * hide each other in a circle: ed_pt_order() tells.  No X here.
 */
#ifndef ED_PAINTER_H
#define ED_PAINTER_H

#include "render/backend.h"

#define ED_PT_MAXF 2000         /* polygons of a batch, at most */
#define ED_PT_FAR  2000.0       /* points lie up to this outside the view */

/* A face to paint. */
typedef struct {
    int    f;                   /* its polygon in the batch */
    int    back;                /* the eye sees its back */
    int    l0, nl;              /* its loops: ed_pt_loop(p, l0 ..) */
    int    q0, nq;              /* its points */
    double box[4];              /* on the screen: x0 y0 x1 y1 */
    double g[3];                /* how near it is at (x, y) there: g[0] x
                                   + g[1] y + g[2], more is nearer */
    double wp[4], pl[4];        /* its plane: world, view space */
} ed_pface;

typedef struct ed_painter ed_painter;

ed_painter *ed_pt_create(void);
void ed_pt_free(ed_painter *p);

/* Put the faces of pb that the eye can see in order for camera c.
   Returns 1, or 2 if faces cross and some of the picture will be wrong;
   0: they are too many.  pb must have planes.  What is worked out about
   its faces is kept while its key stays the same. */
int ed_pt_order(ed_painter *p, const ed_camera *c, const ed_pbatch *pb);

/* The faces in that order: how many, and the k-th. */
int ed_pt_count(const ed_painter *p);
const ed_pface *ed_pt_face(const ed_painter *p, int k);
/* Loop l's points, x y each, *n of them (0: none in view). */
const double *ed_pt_loop(const ed_painter *p, int l, int *n);

/* Polygon f's first loop in the batch: *n vertex indices. */
const int *ed_pt_corners(const ed_painter *p, int f, int *n);

/* The edge between two of the batch's vertices on the screen, x0 y0 x1
   y1 into o.  0: not in view. */
int ed_pt_seg(const ed_painter *p, int a, int b, double *o);

/* Edges with ef go with the face that is painted last of their two.
   First sort them, then for the k-th face (k = ed_pt_count(): those that
   lie not between two faces) walk e = first, next .. until -1. */
void ed_pt_edges(ed_painter *p, const ed_lbatch *lb);
int  ed_pt_edge1(const ed_painter *p, int k);
int  ed_pt_next(const ed_painter *p, int e);

/* Where a line from a to b shows once all faces are painted: up to max
   pieces, x0 y0 x1 y1 each, into out; returns how many.  Not on a
   face's border, if under, unless it passes in front: the edge there is
   drawn over it. */
int ed_pt_line(const ed_painter *p, ed_v3 a, ed_v3 b, int under,
               double *out, int max);

#endif
