/*
 * testscn.h - built-in test scenes, generated procedurally:
 * -scene NAME, or Debug > Scenes.  Since Phase 2 they are real kernel
 * geometry (faces and edges) that the tools can edit.  cube, stairs and
 * stress are plain geometry; the demo scenes (demoscn.h) use groups,
 * components and materials, so they need a model.
 */
#ifndef ED_TESTSCN_H
#define ED_TESTSCN_H

#include "geom/brep.h"
#include "doc/model.h"

/* NULL-terminated list of the scene names. */
extern const char *const ed_ts_names[];

/* Empty s and build the named scene into it (not journaled: it becomes
   the starting state).  Returns 0 if the name is unknown or a demo
   scene. */
int ed_ts_build(ed_eset *s, const char *name);

/* Empty m (ed_md_new) and build any named scene into it.  Returns 0 if
   the name is unknown. */
int ed_ts_model(ed_model *m, const char *name);

/* "cube, stairs, ... or gears", for messages */
void ed_ts_list(char *buf, size_t n);

#endif
