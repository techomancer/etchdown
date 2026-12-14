/*
 * undo.h - the undo stack (ARCHITECTURE 5.3).  Every user action is one
 * operation with a name ("Line", "Erase"...).  It holds one journal per
 * entity set of the model (the root and each group's set), with the
 * before- and after-images of every entity it touched there.  Sets are
 * never deleted while the stack lives, so a set's index stays valid.
 */
#ifndef ED_UNDO_H
#define ED_UNDO_H

#include "geom/brep.h"

#define ED_UN_NAME 32

typedef struct {
    ed_jrnl *j;             /* j[i]: the journal of set i */
    int      nj, cap;
} ed_jset;

typedef struct {
    char    name[ED_UN_NAME];
    ed_jset js;
    long    id;             /* the state after it (ed_un_state) */
} ed_uop;

typedef struct {
    ed_uop *op;
    int     n, cap;
    int     pos;            /* op[0..pos-1] done; op[pos..n-1] undone */
    int     open;
    ed_jset cur;
    char    curname[ED_UN_NAME];
    int     maxops;         /* default 100 */
    size_t  maxbytes;       /* default 8 MB */
    long    dropped;        /* oldest ops dropped to stay in the limits */
    long    serial;         /* the last id given */
    long    base;           /* the state with every op undone */
} ed_undo;

/* sets[0 .. n-1]: every set of the model, in index order */
void ed_un_init(ed_undo *u);
void ed_un_free(ed_undo *u);
void ed_un_clear(ed_undo *u);
void ed_un_begin(ed_undo *u, ed_eset **sets, int n, const char *name);
/* sets[n - 1] was just made while an operation is open: journal it */
void ed_un_addset(ed_undo *u, ed_eset **sets, int n);
int  ed_un_commit(ed_undo *u, ed_eset **sets, int n); /* 1: a change */
void ed_un_abort(ed_undo *u, ed_eset **sets, int n);  /* put it back */
int  ed_un_undo(ed_undo *u, ed_eset **sets, int n);
int  ed_un_redo(ed_undo *u, ed_eset **sets, int n);
const char *ed_un_name(const ed_undo *u, int redo);    /* NULL: none */
const ed_jrnl *ed_un_curj(const ed_undo *u, int i);    /* open op, set i */
/* The model's state as a number: the same number means the same model
   (undo back to a saved state, and it is saved again).  Never reused. */
long ed_un_state(const ed_undo *u);

#endif
