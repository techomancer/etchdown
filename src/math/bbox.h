/* bbox.h - axis-aligned bounding boxes. */
#ifndef ED_BBOX_H
#define ED_BBOX_H

#include "math/vec.h"

typedef struct {
    ed_v3 lo, hi;
    int   empty;        /* 1 until the first point is added */
} ed_box;

void   ed_box_clear(ed_box *b);
void   ed_box_add(ed_box *b, ed_v3 p);
void   ed_box_union(ed_box *b, const ed_box *o);
ed_v3  ed_box_center(const ed_box *b);         /* origin if empty */
double ed_box_radius(const ed_box *b);         /* half diagonal, 0 if empty */
ed_v3  ed_box_corner(const ed_box *b, int i);  /* bit 0 x, 1 y, 2 z: hi */

#endif
