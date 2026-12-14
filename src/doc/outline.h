/*
 * outline.h - the Outliner's tree (UX_SPEC 11): every group and
 * component in the model, depth first, and what a click on one does.
 * No X: the window (ui/outlin.c) shows the rows.
 */
#ifndef ED_OUTLINE_H
#define ED_OUTLINE_H

#include "doc/model.h"

#define ED_OL_MAX 4000          /* rows at most */

typedef struct {
    int  depth;                 /* 1: in the model itself */
    ed_h path[ED_MD_DEPTH];     /* the instances from the root to it */
    int  def;                   /* its set */
} ed_orow;

/* The rows (row 0 is the model itself, depth 0); returns how many.
   *rows is allocated: ed_free it. */
int  ed_ol_build(const ed_model *m, ed_orow **rows);
/* "Group", "<Name>" for a component, indented two spaces a level;
   hidden and locked ones say so */
void ed_ol_text(const ed_model *m, const ed_orow *r, const char *model,
                const char *group, ed_sbuf *b);
/* Click on row r: open the context it lies in and select it (row 0:
   the model, nothing selected).  Double-click: open it. */
void ed_ol_pick(ed_model *m, const ed_orow *r, int open);
/* the row of what is selected: one group in the open context, or the
   open context itself; -1 if none */
int  ed_ol_current(const ed_model *m, const ed_orow *rows, int n);

#endif
