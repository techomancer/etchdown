/*
 * solidop.h - Intersect Faces and the Solid Tools as model operations
 * (UX_SPEC 9.3).  Each is one undo step "Intersect Faces",
 * "Union" ...
 */
#ifndef ED_SOLIDOP_H
#define ED_SOLIDOP_H

#include "doc/model.h"

/* Intersect Faces: the selection's faces (and its groups') with ... */
enum {
    ED_IX_MODEL,        /* the open context's faces and its groups */
    ED_IX_SEL,          /* each other */
    ED_IX_CTX           /* the open context's own faces */
};

/* The cuts are drawn in the open context, where they split its faces;
   cuts over a group's faces only become loose edges there.  ED_G_OK,
   ED_G_SHORT (no faces cross) or ED_G_FAIL (m->err). */
int  ed_md_intersect(ed_model *m, int with);

enum {
    ED_SO_UNION,        /* one solid of both */
    ED_SO_INTERSECT,    /* what they share */
    ED_SO_SUBTRACT,     /* b less a; a goes */
    ED_SO_TRIM,         /* b less a; a stays */
    ED_SO_SPLIT,        /* a less b, b less a, and what they share */
    ED_SO_SHELL,        /* Outer Shell: their outside only */
    ED_SO_COUNT
};

/* Group (instance) i of the open context is a solid. */
int  ed_md_is_solid(ed_model *m, ed_h i);

/* Solid tool op on groups a and b of the open context (a: the first
   clicked).  The results are new groups, selected.  ED_G_OK, ED_G_SHORT
   (the result is empty) or ED_G_FAIL (m->err). */
int  ed_md_solid(ed_model *m, int op, ed_h a, ed_h b);

/* Union, Intersect or Outer Shell of every selected solid group (2 or
   more), as above. */
int  ed_md_solid_sel(ed_model *m, int op);

#endif
