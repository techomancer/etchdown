/*
 * material.h - materials (UX_SPEC 9.8): the model's own list, in its
 * root set, and the paint on faces and groups.
 *
 * A face has a material on each side (ED_FM_* in geom/brep.h), a group
 * one for the faces inside it that have none; 0 is the default (white
 * in front, blue-grey behind).  Names are unique in a model: copies
 * between models match them by name.
 */
#ifndef ED_MATERIAL_H
#define ED_MATERIAL_H

#include "doc/model.h"

#define ED_MAT_FRONT 0xFFFFFFUL         /* the default material's colors */
#define ED_MAT_BACK  0xA4B2BBUL

/* how far the Paint Bucket's paint goes (UX_SPEC 6: Paint Bucket) */
enum { ED_PAINT_ONE, ED_PAINT_CONNECTED, ED_PAINT_ALL };

ed_h ed_md_mat_find(const ed_model *m, const char *name);
const char *ed_md_mat_name(const ed_model *m, ed_u32 h);   /* "": none */
/* h's color; for 0 (or a dead h) the default's front or back */
unsigned long ed_md_mat_rgb(const ed_model *m, ed_u32 h, int back);
int  ed_md_mat_count(const ed_model *m);
/* faces' sides and groups that use h, in every set */
int  ed_md_mat_uses(const ed_model *m, ed_u32 h);

/* New (name NULL or taken: "Material1", "Material2" ...), Edit (a name
   taken by another: FAIL and m->err), Delete (what used it gets the
   default).  Each one undo step; SHORT when nothing changes. */
ed_h ed_md_mat_new(ed_model *m, const char *name, unsigned long rgb);
int  ed_md_mat_edit(ed_model *m, ed_u32 h, const char *name,
                    unsigned long rgb);
int  ed_md_mat_delete(ed_model *m, ed_u32 h);

/* Inside an open operation: the material named name, made with rgb if
   the model has none of that name; 0 for name NULL (the default). */
ed_u32 ed_md_mat_use(ed_model *m, const char *name, unsigned long rgb);

/* The Paint Bucket, one undo step "Paint": the material named name
   (made with rgb if new; NULL: the default) on face f of the active set,
   on its front or (back) its back.  ONE: f's surface (it and the faces
   joined to it by soft edges), or every selected face if f is
   selected; CONNECTED: the faces joined to f by edges that have f's
   material on that side; ALL: every face of the active set that has it.
   SHORT when nothing changes. */
int  ed_md_paint(ed_model *m, ed_h f, int back, const char *name,
                 unsigned long rgb, int how);
/* The same on instance i of the active set (and every selected one if
   i is selected): the faces inside without a material show it. */
int  ed_md_paint_inst(ed_model *m, ed_h i, const char *name,
                      unsigned long rgb);
/* The material on f's side in the active set, as the eye sees it: the
   face's own; 0 if none. */
ed_u32 ed_md_mat_at(const ed_model *m, ed_h f, int back);

/* Copies between models (the clipboard): material h of src as one of
   dst (by name; made if dst has none), both sides of a face's word, and
   every face and instance of set d (in dst) mapped from src's. */
ed_u32 ed_md_mat_in(ed_model *dst, const ed_model *src, ed_u32 h);
ed_u32 ed_md_fmat_in(ed_model *dst, const ed_model *src, ed_u32 fm);
void ed_md_mats_in(ed_model *dst, const ed_model *src, ed_eset *d);

#endif
