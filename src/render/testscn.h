/*
 * testscn.h - built-in test scenes, generated procedurally:
 * -scene cube|stairs|stress, or the Debug menu.  Since Phase 2 they are
 * real kernel geometry (faces and edges) that the tools can edit.
 */
#ifndef ED_TESTSCN_H
#define ED_TESTSCN_H

#include "geom/brep.h"

/* NULL-terminated list of the scene names. */
extern const char *const ed_ts_names[];

/* Empty s and build the named scene into it (not journaled: it becomes
   the starting state).  Returns 0 if the name is unknown. */
int ed_ts_build(ed_eset *s, const char *name);

#endif
