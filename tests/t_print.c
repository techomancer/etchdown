/* t_print.c - tests for the print check (io/pcheck.c): meshes made by
   hand, one problem each. */
#include <stdio.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "io/pcheck.h"

#define SKIP(f)  (1 << (f))     /* leave face f of a box out */
#define TURN     (1 << 6)       /* every face of the box turned in */
#define SAME     (1 << 7)       /* the box in the object before it */
#define TURN1    (1 << 8)       /* face 0 turned */

/* a box's faces, each 2 triangles, front sides out: corner i is at
   x + (i & 1), y + (i >> 1 & 1), z + (i >> 2 & 1) */
static const int box_t[6][6] = {
    { 0, 2, 3, 0, 3, 1 },       /* bottom */
    { 4, 5, 7, 4, 7, 6 },       /* top */
    { 0, 1, 5, 0, 5, 4 },       /* front */
    { 2, 6, 7, 2, 7, 3 },       /* back */
    { 0, 4, 6, 0, 6, 2 },       /* left */
    { 1, 3, 7, 1, 7, 5 }        /* right: x + 1 */
};

static void add_obj(ed_xmesh *x)
{
    x->op = (int *)ed_realloc(x->op, (size_t)(x->nob + 1) * sizeof(int));
    x->op[x->nob++] = x->np;
}

static int add_pt(ed_xmesh *x, double a, double b, double c)
{
    x->p = (double *)ed_realloc(x->p, (size_t)(x->np + 1) * 3 *
                                sizeof(double));
    x->p[3 * x->np] = a;
    x->p[3 * x->np + 1] = b;
    x->p[3 * x->np + 2] = c;
    return x->np++;
}

static void add_tri(ed_xmesh *x, int a, int b, int c)
{
    x->t = (int *)ed_realloc(x->t, (size_t)(x->nt + 1) * 3 * sizeof(int));
    x->t[3 * x->nt] = a;
    x->t[3 * x->nt + 1] = b;
    x->t[3 * x->nt + 2] = c;
    x->nt++;
}

/* a box from (x0, y0, z0), s by s by h */
static void box(ed_xmesh *x, double x0, double y0, double z0, double s,
                double h, int how)
{
    int i, f, k, v0;

    if (!(how & SAME) || x->nob == 0)
        add_obj(x);
    v0 = x->np;
    for (i = 0; i < 8; i++)
        add_pt(x, x0 + s * (i & 1), y0 + s * (i >> 1 & 1),
               z0 + h * (i >> 2 & 1));
    for (f = 0; f < 6; f++) {
        if (how & SKIP(f))
            continue;
        for (k = 0; k < 6; k += 3) {
            if ((how & TURN) || (f == 0 && (how & TURN1)))
                add_tri(x, v0 + box_t[f][k], v0 + box_t[f][k + 2],
                        v0 + box_t[f][k + 1]);
            else
                add_tri(x, v0 + box_t[f][k], v0 + box_t[f][k + 1],
                        v0 + box_t[f][k + 2]);
        }
    }
}

static void clear(ed_xmesh *x)
{
    ed_free(x->p);
    ed_free(x->t);
    ed_free(x->op);
    memset(x, 0, sizeof *x);
}

/* the check as text, and the mesh emptied */
static const char *check(ed_xmesh *x, int merge, ed_pcheck *r)
{
    static char buf[200];

    ed_pc_check(x, merge, 0.001, r);
    ed_pc_text(r, buf, sizeof buf);
    clear(x);
    return buf;
}

void t_print(void)
{
    ed_xmesh x;
    ed_pcheck r;
    int a;

    memset(&x, 0, sizeof x);
    ED_CHECK_STR(check(&x, 1, &r), "none");
    ED_CHECK(r.shapes == 0);

    /* one box: good */
    box(&x, 0, 0, 0, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "none");
    ED_CHECK(r.shapes == 1 && r.closed == 1 && r.bad == 0);

    /* a triangle short: 3 open edges */
    box(&x, 0, 0, 0, 10, 10, 0);
    x.nt--;
    ED_CHECK_STR(check(&x, 1, &r), "open 3");
    ED_CHECK(r.closed == 0);

    /* a face left out: its 4 edges */
    box(&x, 0, 0, 0, 10, 10, SKIP(1));
    ED_CHECK_STR(check(&x, 1, &r), "open 4");

    /* the bottom turned: 1 flipped face; still closed */
    box(&x, 0, 0, 0, 10, 10, TURN1);
    ED_CHECK_STR(check(&x, 1, &r), "flipped 1");
    ED_CHECK(r.closed == 1);

    /* all turned: inside out */
    box(&x, 0, 0, 0, 10, 10, TURN);
    ED_CHECK_STR(check(&x, 1, &r), "insideout 1");

    /* a hollow, faced in: good */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 2, 2, 2, 6, 6, TURN);
    ED_CHECK_STR(check(&x, 1, &r), "none");
    ED_CHECK(r.shapes == 2 && r.closed == 2);

    /* a box inside a box, faced out: an internal shell */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 2, 2, 2, 6, 6, 0);
    ED_CHECK_STR(check(&x, 1, &r), "nested 1");

    /* a ball in a hollow (a box loose in a box): good */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 1, 1, 1, 8, 8, TURN);
    box(&x, 3, 3, 3, 4, 4, 0);
    ED_CHECK_STR(check(&x, 1, &r), "none");

    /* a box in a box, with a hollow: the middle box is an internal
       shell; the hollow is good */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 1, 1, 1, 8, 8, 0);
    box(&x, 3, 3, 3, 4, 4, TURN);
    ED_CHECK_STR(check(&x, 1, &r), "nested 1");

    /* overlapping boxes: corner in corner, and side by side in line
       (where no face passes through another) */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 5, 5, 5, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "crossing 2");
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 5, 0, 0, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "crossing 2");

    /* apart: good, two shapes */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 20, 0, 0, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "none");
    ED_CHECK(r.shapes == 2);

    /* one on another, two objects: as one STL, the faces where they
       touch (here the same triangles) are inside what prints, which is
       one shape */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 0, 0, 10, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "interior 2");
    ED_CHECK(r.shapes == 1 && r.closed == 1);
    /* ... as 3MF, two meshes that touch: good */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 0, 0, 10, 10, 10, 0);
    ED_CHECK_STR(check(&x, 0, &r), "none");
    ED_CHECK(r.shapes == 2);

    /* a small box on a big one: good */
    box(&x, 0, 0, 0, 20, 10, 0);
    box(&x, 5, 5, 10, 5, 5, 0);
    ED_CHECK_STR(check(&x, 1, &r), "none");

    /* boxes that meet at an edge: non-manifold */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 10, 0, 10, 10, 10, 0);
    ED_CHECK_STR(check(&x, 1, &r), "nonmanifold 1");

    /* two boxes with one wall between: an interior face */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 10, 0, 0, 10, 10, SKIP(4));
    ED_CHECK_STR(check(&x, 1, &r), "interior 1");
    ED_CHECK(r.shapes == 1 && r.closed == 1);

    /* a fin on an edge: non-manifold, and the fin's 2 edges open */
    box(&x, 0, 0, 0, 10, 10, 0);
    a = add_pt(&x, 20, 5, 15);
    add_tri(&x, 5, 7, a);
    ED_CHECK_STR(check(&x, 1, &r), "open 2 nonmanifold 1");

    /* a corner twice in one object: a duplicate vertex */
    box(&x, 0, 0, 0, 10, 10, 0);
    a = add_pt(&x, 0, 0, 0);
    x.t[0] = a;
    ED_CHECK_STR(check(&x, 1, &r), "dupvert 1");

    /* a triangle twice: a duplicate face */
    box(&x, 0, 0, 0, 10, 10, 0);
    add_tri(&x, x.t[0], x.t[1], x.t[2]);
    ED_CHECK_STR(check(&x, 1, &r), "dupface 1");
    ED_CHECK(r.closed == 1);

    /* two triangles through each other */
    add_obj(&x);
    add_pt(&x, 0, 0, 0);
    add_pt(&x, 20, 0, 0);
    add_pt(&x, 0, 20, 0);
    add_tri(&x, 0, 1, 2);
    add_pt(&x, 5, 5, -5);
    add_pt(&x, 5, 5, 5);
    add_pt(&x, 8, 2, 0);
    add_tri(&x, 3, 5, 4);
    ED_CHECK_STR(check(&x, 1, &r), "open 6 crossing 2");

    /* a box through a box, faces pass through faces */
    box(&x, 0, 0, 0, 10, 10, 0);
    box(&x, 3, 3, -5, 4, 20, 0);
    ED_CHECK_STR(check(&x, 1, &r), "crossing 2");
}
