/*
 * t_csg.c - the Solid Tools' geometry (geom/csg.c): boxes and prisms
 * joined, cut and taken away; each result checked as a solid with the
 * volume it must have.
 */
#include <math.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "geom/csg.h"
#include "geom/solid.h"

static void box(ed_eset *s, double x, double y, double z, double sx,
                double sy, double sz)
{
    static const int F[6][4] = {
        {0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
        {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}
    };
    ed_v3 c[8], q[4], m, n;
    int i, f;

    m = ed_v3_make(x + sx / 2, y + sy / 2, z + sz / 2);
    for (i = 0; i < 8; i++)
        c[i] = ed_v3_make(x + sx * (i & 1), y + sy * (i >> 1 & 1),
                          z + sz * (i >> 2 & 1));
    for (f = 0; f < 6; f++) {
        for (i = 0; i < 4; i++)
            q[i] = c[F[f][i]];
        n = ed_v3_sub(ed_v3_scale(ed_v3_add(q[0], q[2]), 0.5), m);
        ed_g_addface(s, q, 4, n);
    }
}

/* a prism of k sides, radius r, along z or (ax 0) along x, 30 long,
   centred on c */
static void prism(ed_eset *s, int k, double r, int along_x, ed_v3 c,
                  double ph)
{
    ed_v3 p[32], t[4], n;
    double a, u, w;
    int i;

    for (i = 0; i < k; i++) {
        a = 2.0 * ED_PI * i / k + ph;
        u = r * cos(a);
        w = r * sin(a);
        p[i] = along_x ? ed_v3_make(c.x - 15, c.y + u, c.z + w) :
               ed_v3_make(c.x + u, c.y + w, c.z - 15);
    }
    for (i = 0; i < k; i++) {
        t[0] = p[i];
        t[1] = p[(i + 1) % k];
        t[2] = along_x ? ed_v3_make(t[1].x + 30, t[1].y, t[1].z) :
               ed_v3_make(t[1].x, t[1].y, t[1].z + 30);
        t[3] = along_x ? ed_v3_make(t[0].x + 30, t[0].y, t[0].z) :
               ed_v3_make(t[0].x, t[0].y, t[0].z + 30);
        n = ed_v3_sub(ed_v3_scale(ed_v3_add(t[0], t[2]), 0.5), c);
        if (along_x)
            n.x = 0;
        else
            n.z = 0;
        ed_g_addface(s, t, 4, n);
    }
    ed_g_addface(s, p, k, along_x ? ed_v3_make(-1, 0, 0) :
                 ed_v3_make(0, 0, -1));
    for (i = 0; i < k; i++)
        p[i] = along_x ? ed_v3_make(p[i].x + 30, p[i].y, p[i].z) :
               ed_v3_make(p[i].x, p[i].y, p[i].z + 30);
    ed_g_addface(s, p, k, along_x ? ed_v3_make(1, 0, 0) :
                 ed_v3_make(0, 0, 1));
}

/* the solid a OP b; its volume (-1: empty, -2: not a solid) and its
   shells, faces */
static double run(ed_eset *a, ed_eset *b, int op, int *shells, int *faces)
{
    ed_eset r;
    ed_sreport sr;
    char msg[200];
    double v;
    int rc;

    ed_g_init(&r, 0.0);
    rc = ed_g_bool(&r, a, b, op);
    ED_CHECK(rc != ED_G_FAIL);
    memset(&sr, 0, sizeof sr);
    ed_sd_check(&r, &sr);
    v = rc == ED_G_SHORT ? -1.0 : sr.solid ? sr.vol : -2.0;
    *shells = sr.shells;
    *faces = ed_g_count(&r, ED_GF);
    ED_CHECK(!ed_g_validate(&r, msg, sizeof msg));
    ed_sd_free(&sr);
    ed_g_free(&r);
    return v;
}

/* boxes: a is 40 x 20 x 10 at the origin, b w x d x h at x, y, z */
static void bb(double x, double y, double z, double w, double d,
               double h, int op, double want, int shells, int faces)
{
    ed_eset a, b;
    double v;
    int sh, nf;

    ed_g_init(&a, 0.0);
    ed_g_init(&b, 0.0);
    box(&a, 0, 0, 0, 40, 20, 10);
    box(&b, x, y, z, w, d, h);
    v = run(&a, &b, op, &sh, &nf);
    ED_CHECK_NEAR(v, want, 0.05);
    if (want > 0) {
        ED_CHECK(sh == shells);
        ED_CHECK(nf == faces);
    }
    ed_g_free(&a);
    ed_g_free(&b);
}

static void prisms(double r, double z, int op, double want, int shells)
{
    ed_eset a, b;
    int sh, nf;

    ed_g_init(&a, 0.0);
    ed_g_init(&b, 0.0);
    prism(&a, 24, 5, 0, ed_v3_make(0, 0, 0), 0.0);
    prism(&b, 24, r, 1, ed_v3_make(0, 0, z), 0.1);
    ED_CHECK_NEAR(run(&a, &b, op, &sh, &nf), want, 0.05);
    ED_CHECK(sh == shells);
    ed_g_free(&a);
    ed_g_free(&b);
}

void t_csg(void)
{
    /* half over: joined, the overlap, b less a (SUBTRACT takes a away) */
    bb(20, 0, 0, 40, 20, 10, ED_BOOL_UNION, 12000, 1, 6);
    bb(20, 0, 0, 40, 20, 10, ED_BOOL_INTERSECT, 4000, 1, 6);
    bb(20, 0, 0, 40, 20, 10, ED_BOOL_SUBTRACT, 4000, 1, 6);
    /* over a corner: an L, a small box */
    bb(20, 10, 5, 40, 20, 10, ED_BOOL_UNION, 15000, 1, 12);
    bb(20, 10, 5, 40, 20, 10, ED_BOOL_INTERSECT, 1000, 1, 6);
    bb(20, 10, 5, 40, 20, 10, ED_BOOL_SUBTRACT, 7000, 1, 9);
    /* on top, face to face: one box; nothing in common */
    bb(0, 0, 10, 40, 20, 10, ED_BOOL_UNION, 16000, 1, 6);
    bb(0, 0, 10, 40, 20, 10, ED_BOOL_INTERSECT, -1, 0, 0);
    bb(40, 0, 0, 40, 20, 10, ED_BOOL_UNION, 16000, 1, 6);
    /* apart: two shells */
    bb(100, 0, 0, 40, 20, 10, ED_BOOL_UNION, 16000, 2, 12);
    bb(100, 0, 0, 40, 20, 10, ED_BOOL_INTERSECT, -1, 0, 0);
    /* the same box */
    bb(0, 0, 0, 40, 20, 10, ED_BOOL_UNION, 8000, 1, 6);
    bb(0, 0, 0, 40, 20, 10, ED_BOOL_INTERSECT, 8000, 1, 6);
    bb(0, 0, 0, 40, 20, 10, ED_BOOL_SUBTRACT, -1, 0, 0);
    /* b inside a: a; b; nothing of b left */
    bb(10, 5, 2, 10, 5, 4, ED_BOOL_UNION, 8000, 1, 6);
    bb(10, 5, 2, 10, 5, 4, ED_BOOL_INTERSECT, 200, 1, 6);
    bb(10, 5, 2, 10, 5, 4, ED_BOOL_SUBTRACT, -1, 0, 0);
    /* b through a, top to bottom, and out past both */
    bb(15, 5, -5, 10, 10, 20, ED_BOOL_UNION, 9000, 1, 16);
    bb(15, 5, -5, 10, 10, 20, ED_BOOL_SUBTRACT, 1000, 2, 12);
    /* b in a's top and bottom faces: a less b is a's square hole, b
       less a nothing */
    bb(15, 5, 0, 10, 10, 10, ED_BOOL_SUBTRACT, -1, 0, 0);
    /* along an edge only: not a solid */
    bb(40, 20, 0, 40, 20, 10, ED_BOOL_UNION, -2, 0, 0);
    /* 24-sided prisms across: the joint, the overlap, the two ends */
    prisms(5, 0, ED_BOOL_UNION, 4003.5, 1);
    prisms(5, 0, ED_BOOL_INTERSECT, 655.3, 1);
    prisms(5, 0, ED_BOOL_SUBTRACT, 1674.1, 2);
    prisms(3, 2, ED_BOOL_UNION, 2903.1, 1);
    prisms(3, 2, ED_BOOL_SUBTRACT, 573.8, 2);
}

/* a less b, as the tools ask: a's square hole, a's hollow */
void t_csg2(void)
{
    ed_eset a, b;
    int sh, nf;

    ed_g_init(&a, 0.0);
    ed_g_init(&b, 0.0);
    box(&a, 0, 0, 0, 40, 20, 10);
    box(&b, 15, 5, 0, 10, 10, 10);
    ED_CHECK_NEAR(run(&b, &a, ED_BOOL_SUBTRACT, &sh, &nf), 7000, 0.05);
    ED_CHECK(sh == 1 && nf == 10);
    ed_g_free(&a);
    ed_g_free(&b);
    ed_g_init(&a, 0.0);
    ed_g_init(&b, 0.0);
    box(&a, 0, 0, 0, 40, 20, 10);
    box(&b, 10, 5, 2, 10, 5, 4);
    ED_CHECK_NEAR(run(&b, &a, ED_BOOL_SUBTRACT, &sh, &nf), 7800, 0.05);
    ED_CHECK(sh == 2 && nf == 12);
    ed_g_free(&a);
    ed_g_free(&b);
}
