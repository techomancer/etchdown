/* bbox.c - axis-aligned bounding boxes. */
#include "math/bbox.h"

void ed_box_clear(ed_box *b)
{
    b->lo = ed_v3_make(0.0, 0.0, 0.0);
    b->hi = b->lo;
    b->empty = 1;
}

void ed_box_add(ed_box *b, ed_v3 p)
{
    if (b->empty) {
        b->lo = p;
        b->hi = p;
        b->empty = 0;
        return;
    }
    if (p.x < b->lo.x)
        b->lo.x = p.x;
    if (p.y < b->lo.y)
        b->lo.y = p.y;
    if (p.z < b->lo.z)
        b->lo.z = p.z;
    if (p.x > b->hi.x)
        b->hi.x = p.x;
    if (p.y > b->hi.y)
        b->hi.y = p.y;
    if (p.z > b->hi.z)
        b->hi.z = p.z;
}

void ed_box_union(ed_box *b, const ed_box *o)
{
    if (o->empty)
        return;
    ed_box_add(b, o->lo);
    ed_box_add(b, o->hi);
}

ed_v3 ed_box_center(const ed_box *b)
{
    return ed_v3_scale(ed_v3_add(b->lo, b->hi), 0.5);
}

double ed_box_radius(const ed_box *b)
{
    if (b->empty)
        return 0.0;
    return 0.5 * ed_v3_dist(b->lo, b->hi);
}

ed_v3 ed_box_corner(const ed_box *b, int i)
{
    return ed_v3_make((i & 1) ? b->hi.x : b->lo.x,
                      (i & 2) ? b->hi.y : b->lo.y,
                      (i & 4) ? b->hi.z : b->lo.z);
}
