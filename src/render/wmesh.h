/*
 * wmesh.h - a read-only wireframe mesh: the Phase 1 stand-in for the
 * model (PLAN Phase 1, "built-in test scenes").  Phase 2 replaces it
 * with real kernel geometry.  No X here.
 *
 * Edges are pairs of vertex indices.  A part is a run of edges (one box,
 * one cylinder) with its own bounding box, for navigation LOD.
 */
#ifndef ED_WMESH_H
#define ED_WMESH_H

#include "math/bbox.h"

typedef struct {
    int    first;       /* first edge */
    int    ne;          /* number of edges */
    ed_box box;
} ed_wpart;

typedef struct {
    ed_v3    *v;
    int       nv, cap_v;
    int      *e;        /* 2 * ne vertex indices */
    int       ne, cap_e;
    ed_wpart *part;
    int       np, cap_p;
    ed_box    box;      /* of every vertex */
} ed_wmesh;

void ed_wm_init(ed_wmesh *m);
void ed_wm_free(ed_wmesh *m);           /* also empties it */
int  ed_wm_vert(ed_wmesh *m, ed_v3 p);  /* returns the index */
void ed_wm_edge(ed_wmesh *m, int a, int b);
void ed_wm_part(ed_wmesh *m);           /* start a part: edges go to it */

/* Shapes; each one is a new part. */
void ed_wm_box(ed_wmesh *m, ed_v3 lo, ed_v3 hi);
void ed_wm_cyl(ed_wmesh *m, ed_v3 base, double r, double h, int sides);

/* Polygon yz[0..2n-1] (y, z pairs) in the plane x = x0, extruded to
   x = x1. */
void ed_wm_prism(ed_wmesh *m, const double *yz, int n, double x0,
                 double x1);

#endif
