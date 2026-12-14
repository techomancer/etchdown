/*
 * csg.h - Intersect Faces and the Solid Tools (UX_SPEC 9.3).
 *
 * A cut is a segment where two faces meet: where they cross, or where
 * one face's edge lies over another face in its plane.  Drawn into a
 * set (sticky), the cuts split its faces there.
 *
 * A Boolean operation cuts two solids against each other, then keeps
 * each piece by where it lies against the other solid: inside, outside,
 * or on its surface facing the same or the other way.
 */
#ifndef ED_CSG_H
#define ED_CSG_H

#include "geom/gops.h"

typedef struct {
    ed_v3 a, b;
    int   to;               /* 1: for the first set, 2: the second */
} ed_gseg;

typedef struct {
    ed_gseg *s;
    int      n, cap;
} ed_gsegs;

/* The cuts between faces fs of s and faces ft of t, which are in the
   same space, added to out.  With s == t: each pair of different faces
   that share no edge, crossings only. */
void ed_g_cuts(ed_eset *s, const ed_h *fs, int ns, ed_eset *t,
               const ed_h *ft, int nt, ed_gsegs *out);
/* Draw the cuts whose to has a bit of which into s.  ED_G_OK or
   ED_G_FAIL (ed_g_why). */
int  ed_g_imprint(ed_eset *s, const ed_gsegs *g, int which);
void ed_gs_free(ed_gsegs *g);

enum {
    ED_BOOL_UNION,          /* what is in a or in b */
    ED_BOOL_INTERSECT,      /* what is in both */
    ED_BOOL_SUBTRACT        /* b less a */
};

/* a and b: solids (closed, facing out) in one space, scratch sets that
   this cuts.  The result's faces are pasted into out, faces in one
   plane joined.  ED_G_OK, ED_G_SHORT (the result is empty) or
   ED_G_FAIL (ed_g_why). */
int  ed_g_bool(ed_eset *out, ed_eset *a, ed_eset *b, int op);

#endif
