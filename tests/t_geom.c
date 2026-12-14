/* t_geom.c - tests for the exact predicates and the B-rep kernel. */
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "math/pred.h"
#include "geom/gops.h"

static ed_u32 seed = 12345u;

static double rnd(void)                 /* [0, 1) */
{
    seed = seed * 1103515245u + 12345u;
    return (double)(seed >> 8) / 16777216.0;
}

static int sgn(double x)
{
    return x > 0.0 ? 1 : (x < 0.0 ? -1 : 0);
}

/* ---- predicates ----------------------------------------------------- */

static void t_pred(void)
{
    double a[2], b[2], c[2], p[4][3];
    int i, bad = 0, k;

    a[0] = 0.0; a[1] = 0.0;
    b[0] = 1.0; b[1] = 0.0;
    c[0] = 0.0; c[1] = 1.0;
    ED_CHECK(ed_orient2d(a, b, c) > 0.0);
    ED_CHECK(ed_orient2d(a, c, b) < 0.0);
    c[0] = 7.0; c[1] = 0.0;
    ED_CHECK(ed_orient2d(a, b, c) == 0.0);

    /* points next to the line y = x, a few ulps off: a plain double
       determinant gets these wrong; the exact one must stay consistent
       under rotation and reflection of the arguments */
    for (i = 0; i < 2000; i++) {
        double t = 0.5 + rnd(), u = 12.0 + rnd() * 10.0;

        a[0] = t;
        a[1] = t + (rnd() - 0.5) * 1e-15;
        b[0] = u;
        b[1] = u;
        c[0] = 24.0 + rnd();
        c[1] = c[0];
        k = sgn(ed_orient2d(a, b, c));
        if (k != sgn(ed_orient2d(b, c, a)) || k != sgn(ed_orient2d(c, a, b))
            || k != -sgn(ed_orient2d(b, a, c)))
            bad++;
    }
    ED_CHECK(bad == 0);

    /* well-conditioned random points agree with plain arithmetic */
    for (bad = 0, i = 0; i < 2000; i++) {
        double d;

        a[0] = rnd(); a[1] = rnd();
        b[0] = rnd(); b[1] = rnd();
        c[0] = rnd(); c[1] = rnd();
        d = (a[0] - c[0]) * (b[1] - c[1]) - (a[1] - c[1]) * (b[0] - c[0]);
        if (d > 1e-6 && ed_orient2d(a, b, c) <= 0.0)
            bad++;
        if (d < -1e-6 && ed_orient2d(a, b, c) >= 0.0)
            bad++;
    }
    ED_CHECK(bad == 0);

    /* orient3d: d below the counterclockwise triangle abc is positive */
    for (i = 0; i < 4; i++)
        p[i][0] = p[i][1] = p[i][2] = 0.0;
    p[1][0] = 1.0;
    p[2][1] = 1.0;
    p[3][2] = -1.0;
    ED_CHECK(ed_orient3d(p[0], p[1], p[2], p[3]) > 0.0);
    p[3][2] = 1.0;
    ED_CHECK(ed_orient3d(p[0], p[1], p[2], p[3]) < 0.0);
    /* coplanar points on x + y + z = 10 are exactly 0 */
    p[0][0] = 10; p[0][1] = 0; p[0][2] = 0;
    p[1][0] = 0; p[1][1] = 10; p[1][2] = 0;
    p[2][0] = 3; p[2][1] = 3; p[2][2] = 4;
    p[3][0] = 7; p[3][1] = -2; p[3][2] = 5;
    ED_CHECK(ed_orient3d(p[0], p[1], p[2], p[3]) == 0.0);
    for (bad = 0, i = 0; i < 500; i++) {
        double t = rnd(), u = rnd();

        /* a point on the plane through three others, nudged by an ulp */
        for (k = 0; k < 3; k++) {
            p[k][0] = rnd() * 10.0;
            p[k][1] = rnd() * 10.0;
            p[k][2] = 1.0 + 0.3 * p[k][0] + 0.7 * p[k][1];
        }
        p[3][0] = t * 10.0;
        p[3][1] = u * 10.0;
        p[3][2] = 1.0 + 0.3 * p[3][0] + 0.7 * p[3][1];
        k = sgn(ed_orient3d(p[0], p[1], p[2], p[3]));
        if (k != sgn(ed_orient3d(p[1], p[2], p[0], p[3])) ||
            k != -sgn(ed_orient3d(p[1], p[0], p[2], p[3])))
            bad++;
    }
    ED_CHECK(bad == 0);
}

/* ---- kernel helpers ------------------------------------------------- */

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static int valid(ed_eset *s)
{
    char msg[200];

    if (ed_g_validate(s, msg, sizeof msg)) {
        printf("  validate: %s\n", msg);
        return 0;
    }
    return 1;
}

/* draw a segment; returns faces made, or -1 */
static int ln(ed_eset *s, double x0, double y0, double z0,
              double x1, double y1, double z1)
{
    ed_gres r;

    if (ed_g_line(s, P(x0, y0, z0), P(x1, y1, z1), NULL, &r) != ED_G_OK)
        return -1;
    return r.faces;
}

static int nv(ed_eset *s) { return ed_g_count(s, ED_GV); }
static int ne(ed_eset *s) { return ed_g_count(s, ED_GE); }
static int nf(ed_eset *s) { return ed_g_count(s, ED_GF); }
static int nl(ed_eset *s) { return ed_g_count(s, ED_GL); }

static ed_h face_at(ed_eset *s, int i)  /* the i-th live face */
{
    int h;

    for (h = 1; h < ED_GN(s, ED_GF); h++)
        if (ed_g_alive(s, ED_GF, (ed_h)h) && i-- == 0)
            return (ed_h)h;
    return 0;
}

static ed_h edge_between(ed_eset *s, ed_v3 a, ed_v3 b)
{
    ed_h va = ed_g_near_vert(s, a, s->tol), vb = ed_g_near_vert(s, b, s->tol);

    return va && vb ? ed_g_edge_of(s, va, vb) : 0;
}

static void square(ed_eset *s, double x0, double y0, double x1, double y1)
{
    ln(s, x0, y0, 0, x1, y0, 0);
    ln(s, x1, y0, 0, x1, y1, 0);
    ln(s, x1, y1, 0, x0, y1, 0);
    ln(s, x0, y1, 0, x0, y0, 0);
}

/* ---- kernel tests --------------------------------------------------- */

static void t_lowlevel(void)
{
    ed_eset s;
    ed_h a, b, c, e1, e2, x;

    ed_g_init(&s, 0.0);
    a = ed_g_mkvert(&s, P(0, 0, 0));
    b = ed_g_mkvert(&s, P(10, 0, 0));
    c = ed_g_mkvert(&s, P(0, 10, 0));
    e1 = ed_g_mkedge(&s, a, b);
    e2 = ed_g_mkedge(&s, a, c);
    ED_CHECK(ed_g_valence(&s, a) == 2 && ed_g_valence(&s, b) == 1);
    ED_CHECK(ed_g_edge_of(&s, a, b) == e1 && ed_g_edge_of(&s, c, a) == e2);
    ED_CHECK(ed_g_edge_of(&s, b, c) == 0);
    x = ed_g_split(&s, e1, P(4, 0, 0));
    ED_CHECK(nv(&s) == 4 && ne(&s) == 3 && ed_g_valence(&s, x) == 2);
    ED_CHECK(valid(&s));
    ED_CHECK(ed_g_join(&s, x) == 1);
    ED_CHECK(nv(&s) == 3 && ne(&s) == 2 && ed_g_edge_of(&s, a, b) != 0);
    ED_CHECK(ed_g_join(&s, a) == 0);    /* not collinear */
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static void t_square(void)
{
    ed_eset s;
    ed_h f;

    ed_g_init(&s, 0.0);
    ED_CHECK(ln(&s, 0, 0, 0, 10, 0, 0) == 0);
    ED_CHECK(ln(&s, 10, 0, 0, 10, 10, 0) == 0);
    ED_CHECK(ln(&s, 10, 10, 0, 0, 10, 0) == 0);
    ED_CHECK(ln(&s, 0, 10, 0, 0, 0, 0) == 1);   /* closes: a face */
    ED_CHECK(nv(&s) == 4 && ne(&s) == 4 && nf(&s) == 1);
    f = face_at(&s, 0);
    /* on the ground the back faces up, as in SketchUp */
    ED_CHECK_NEAR(ED_GFP(&s, f)->pl.n.z, -1.0, 1e-12);
    ED_CHECK(valid(&s));

    /* a diagonal splits it; erasing it merges the two back */
    ED_CHECK(ln(&s, 0, 0, 0, 10, 10, 0) == 2);
    ED_CHECK(nf(&s) == 2 && ne(&s) == 5);
    ED_CHECK(valid(&s));
    {
        ed_h e = edge_between(&s, P(0, 0, 0), P(10, 10, 0));

        ED_CHECK(e != 0);
        ed_g_erase(&s, &e, 1, NULL);
    }
    ED_CHECK(nf(&s) == 1 && ne(&s) == 4 && nv(&s) == 4);
    ED_CHECK_NEAR(ED_GFP(&s, face_at(&s, 0))->pl.n.z, -1.0, 1e-12);
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static void t_hole(void)
{
    ed_eset s;
    ed_h e;

    ed_g_init(&s, 0.0);
    square(&s, 0, 0, 10, 10);
    square(&s, 3, 3, 6, 7);             /* inside: hole + inner face */
    ED_CHECK(nf(&s) == 2 && nl(&s) == 3 && ne(&s) == 8);
    ED_CHECK(valid(&s));
    /* erasing an inner edge merges the inner face back into the outer;
       the other three inner edges stay, loose on the face */
    e = edge_between(&s, P(3, 3, 0), P(6, 3, 0));
    ed_g_erase(&s, &e, 1, NULL);
    ED_CHECK(nf(&s) == 1 && nl(&s) == 1 && ne(&s) == 7);
    ED_CHECK(valid(&s));
    /* redrawing the edge brings the hole and inner face back */
    ED_CHECK(ln(&s, 3, 3, 0, 6, 3, 0) == 2);
    ED_CHECK(nf(&s) == 2 && nl(&s) == 3);
    ED_CHECK(valid(&s));
    /* a big square around everything: the old outer face is an island */
    square(&s, -5, -5, 15, 15);
    ED_CHECK(nf(&s) == 3 && nl(&s) == 5);
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static void t_cross(void)
{
    ed_eset s;

    ed_g_init(&s, 0.0);
    ln(&s, 0, 5, 0, 10, 5, 0);
    ln(&s, 5, 0, 0, 5, 10, 0);          /* crosses at (5,5) */
    ED_CHECK(nv(&s) == 5 && ne(&s) == 4);
    ln(&s, 2, 5, 0, 2, 9, 0);           /* T on the first line */
    ED_CHECK(nv(&s) == 7 && ne(&s) == 6);
    ln(&s, 0, 5, 0, 7, 5, 0);           /* overlaps existing edges */
    ED_CHECK(nv(&s) == 8 && ne(&s) == 7);
    ln(&s, 5, 0, 0, 5, 0.0004, 0);      /* shorter than the tolerance */
    ED_CHECK(nv(&s) == 8);
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static ed_v3 centroid(ed_eset *s, ed_h f)
{
    ed_h c0 = ED_GLP(s, ED_GFP(s, f)->l)->c, c = c0;
    ed_v3 m = P(0, 0, 0);
    int n = 0;

    do {
        m = ed_v3_add(m, ed_g_pos(s, ed_g_cfrom(s, c)));
        n++;
        c = ED_GCP(s, c)->n;
    } while (c != c0);
    return ed_v3_scale(m, 1.0 / n);
}

static void t_box(void)
{
    ed_eset s;
    int i, out = 0;
    ed_h f;
    ed_v3 mid = P(5, 5, 5);

    ed_g_init(&s, 0.0);
    square(&s, 0, 0, 10, 10);
    ln(&s, 0, 0, 0, 0, 0, 10);
    ln(&s, 10, 0, 0, 10, 0, 10);
    ln(&s, 10, 10, 0, 10, 10, 10);
    ln(&s, 0, 10, 0, 0, 10, 10);
    ED_CHECK(nf(&s) == 1);
    ln(&s, 0, 0, 10, 10, 0, 10);
    ED_CHECK(nf(&s) == 2);              /* the front side */
    ln(&s, 10, 0, 10, 10, 10, 10);
    ln(&s, 10, 10, 10, 0, 10, 10);
    ln(&s, 0, 10, 10, 0, 0, 10);        /* the last side and the top */
    ED_CHECK(nv(&s) == 8 && ne(&s) == 12 && nf(&s) == 6);
    for (i = 0; i < 6; i++) {
        f = face_at(&s, i);
        out += ed_v3_dot(ED_GFP(&s, f)->pl.n,
                         ed_v3_sub(centroid(&s, f), mid)) > 0.0;
    }
    ED_CHECK(out == 6);                 /* every face looks outward */
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static void t_heal(void)
{
    ed_eset s;
    ed_h f;

    ed_g_init(&s, 0.0);
    square(&s, 0, 0, 10, 10);
    f = face_at(&s, 0);
    ed_g_kfaces(&s, &f, 1);
    ED_CHECK(nf(&s) == 0 && ne(&s) == 4);
    ED_CHECK(ln(&s, 0, 0, 0, 10, 0, 0) == 1);  /* redraw an edge */
    ED_CHECK(nf(&s) == 1);
    /* a crossing line splits the square's sides; erasing it heals them */
    ED_CHECK(ln(&s, 5, -5, 0, 5, 15, 0) == 2);
    ED_CHECK(nf(&s) == 2 && ne(&s) == 9);
    {
        ed_h list[3];

        list[0] = edge_between(&s, P(5, -5, 0), P(5, 0, 0));
        list[1] = edge_between(&s, P(5, 0, 0), P(5, 10, 0));
        list[2] = edge_between(&s, P(5, 10, 0), P(5, 15, 0));
        ed_g_erase(&s, list, 3, NULL);
    }
    ED_CHECK(nf(&s) == 1 && ne(&s) == 4 && nv(&s) == 4);
    ED_CHECK(valid(&s));
    ed_g_free(&s);
}

static void t_journal(void)
{
    ed_eset s;
    ed_jrnl j;
    ed_sbuf a, b;

    ed_g_init(&s, 0.0);
    memset(&j, 0, sizeof j);
    ed_sb_init(&a);
    ed_sb_init(&b);
    square(&s, 0, 0, 10, 10);
    ed_g_dump(&s, &a);
    ed_g_jopen(&s, &j);
    ln(&s, 0, 0, 0, 10, 10, 0);
    ln(&s, 0, 10, 0, 10, 0, 0);         /* crosses the first diagonal */
    ed_g_jclose(&s);
    ED_CHECK(nf(&s) == 4);
    ed_g_dump(&s, &b);
    ed_g_jundo(&s, &j);
    ED_CHECK(nf(&s) == 1 && ne(&s) == 4);
    ED_CHECK(valid(&s));
    ed_sb_clear(&b);
    ed_g_dump(&s, &b);
    ED_CHECK_STR(b.s, a.s);
    ed_g_jredo(&s, &j);
    ED_CHECK(nf(&s) == 4 && valid(&s));
    ed_g_jfree(&j);
    ed_sb_free(&a);
    ed_sb_free(&b);
    ed_g_free(&s);
}

static void t_canon(void)
{
    ed_eset s1, s2;
    ed_sbuf a, b;

    ed_g_init(&s1, 0.0);
    ed_g_init(&s2, 0.0);
    ed_sb_init(&a);
    ed_sb_init(&b);
    square(&s1, 0, 0, 10, 10);
    ln(&s1, 0, 0, 0, 10, 10, 0);
    /* the same picture, drawn the other way round and in pieces */
    ln(&s2, 10, 10, 0, 0, 0, 0);
    ln(&s2, 0, 10, 0, 0, 0, 0);
    ln(&s2, 10, 10, 0, 0, 10, 0);
    ln(&s2, 10, 0, 0, 10, 10, 0);
    ln(&s2, 0, 0, 0, 10, 0, 0);
    ed_g_dump(&s1, &a);
    ed_g_dump(&s2, &b);
    ED_CHECK_STR(b.s, a.s);
    ed_sb_free(&a);
    ed_sb_free(&b);
    ed_g_free(&s1);
    ed_g_free(&s2);
}

/* The validator's grid (over 256 entities): what it finds without one,
   it finds with one: a vertex on an edge, crossing edges, two vertices
   too close, a vertex on a long edge across the whole set. */
static void t_vgrid(void)
{
    ed_eset s;
    char msg[200];
    ed_h a, b, v;
    int i;

    for (i = 0; i < 5; i++) {
        ed_g_init(&s, 0.0);
        /* 400 short edges on a 20 x 20 lattice, 10 apart */
        for (a = 0; a < 400; a++) {
            b = ed_g_mkvert(&s, ed_v3_make((double)(a % 20) * 10.0,
                                           (double)(a / 20) * 10.0, 0.0));
            v = ed_g_mkvert(&s, ed_v3_make((double)(a % 20) * 10.0 + 4.0,
                                           (double)(a / 20) * 10.0, 0.0));
            ed_g_mkedge(&s, b, v);
        }
        switch (i) {
        case 0:                 /* nothing wrong */
            ED_CHECK(ed_g_validate(&s, msg, sizeof msg) == 0);
            break;
        case 1:                 /* a vertex on edge 200's middle */
            ed_g_mkvert(&s, ed_v3_make(2.0, 100.0, 0.0));
            ED_CHECK(ed_g_validate(&s, msg, sizeof msg) != 0 &&
                     strstr(msg, "lies on edge") != NULL);
            break;
        case 2:                 /* an edge across edge 210 */
            a = ed_g_mkvert(&s, ed_v3_make(102.0, 95.0, 0.0));
            b = ed_g_mkvert(&s, ed_v3_make(102.0, 105.0, 0.0));
            ed_g_mkedge(&s, a, b);
            ED_CHECK(ed_g_validate(&s, msg, sizeof msg) != 0 &&
                     strstr(msg, "cross") != NULL);
            break;
        case 3:                 /* two vertices too close */
            ed_g_mkvert(&s, ed_v3_make(157.0, 155.0, 0.0));
            ed_g_mkvert(&s, ed_v3_make(157.0, 155.0, 1e-9));
            ED_CHECK(ed_g_validate(&s, msg, sizeof msg) != 0 &&
                     strstr(msg, "apart") != NULL);
            break;
        default:                /* a long edge (in many cells) through a
                                   vertex at (195, 7) */
            a = ed_g_mkvert(&s, ed_v3_make(-5.0, 7.0, 0.0));
            b = ed_g_mkvert(&s, ed_v3_make(300.0, 7.0, 0.0));
            ed_g_mkedge(&s, a, b);
            ed_g_mkvert(&s, ed_v3_make(195.0, 7.0, 0.0));
            ED_CHECK(ed_g_validate(&s, msg, sizeof msg) != 0 &&
                     strstr(msg, "lies on edge") != NULL);
            break;
        }
        ed_g_free(&s);
    }
}

void t_geom(void)
{
    t_vgrid();
    t_pred();
    t_lowlevel();
    t_square();
    t_hole();
    t_cross();
    t_box();
    t_heal();
    t_journal();
    t_canon();
}
