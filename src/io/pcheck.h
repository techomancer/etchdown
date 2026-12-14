/*
 * pcheck.h - is an export mesh good to 3D print?  The checks a slicer
 * makes, on the mesh as the slicer reads it (UX_SPEC 11, Print check).
 *
 * A face here is a run of triangles in one plane, joined at edges: what
 * the user drew as one face.  A shape is a run of faces joined at edges.
 * A closed shape that faces in, inside a shape that faces out, is a
 * hollow: that is good, not a problem.
 */
#ifndef ED_PCHECK_H
#define ED_PCHECK_H

#include "io/export.h"

enum {
    ED_PC_OPEN,     /* edges on one face: not watertight (holes) */
    ED_PC_NONMAN,   /* non-manifold edges: on 3 or more faces */
    ED_PC_FLIP,     /* flipped faces: they face against their shape */
    ED_PC_INOUT,    /* closed shapes inside out: every face points in */
    ED_PC_NESTED,   /* internal shells: a closed shape inside another */
    ED_PC_INTERIOR, /* interior faces: walls inside the model */
    ED_PC_CROSS,    /* intersecting shells: shapes that overlap, or
                       faces that pass through each other */
    ED_PC_DUPV,     /* duplicate vertices: one place twice in a shape */
    ED_PC_DUPF,     /* duplicate faces: one face twice */
    ED_PC_KINDS
};

typedef struct {
    int n[ED_PC_KINDS];     /* edges, faces or shapes, as the kind says */
    int shapes;             /* shapes, interior faces aside */
    int closed;             /* of them watertight */
    int bad;                /* the sum of n: 0 is good to print */
} ed_pcheck;

/* Check x.  merge 1: as one STL, where points in one place are one
   point, whatever object they are in; 0: each object its own mesh, as
   3MF keeps them.  tol: mm, how near a point is to be on a face. */
void ed_pc_check(const ed_xmesh *x, int merge, double tol, ed_pcheck *r);

/* "none", or the kinds found with their counts in the order of ED_PC_*,
   as "open 4 flipped 2": for tests and the driver */
void ed_pc_text(const ed_pcheck *r, char *buf, int size);

#endif
