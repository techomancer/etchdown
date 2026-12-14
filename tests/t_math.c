/* t_math.c - tests for matrices, planes and bounding boxes. */
#include "ed_test.h"
#include "port/ed_port.h"
#include "math/mat.h"
#include "math/plane.h"
#include "math/bbox.h"

#define EPS 1e-9

static void check_v3(ed_v3 got, double x, double y, double z)
{
    ED_CHECK_NEAR(got.x, x, 1e-6);
    ED_CHECK_NEAR(got.y, y, 1e-6);
    ED_CHECK_NEAR(got.z, z, 1e-6);
}

static void t_mat(void)
{
    ed_m4 a, b, c, inv;
    ed_v3 p = ed_v3_make(3.0, -4.0, 5.0), q;

    ed_m4_ident(&a);
    check_v3(ed_m4_point(&a, p), 3.0, -4.0, 5.0);

    /* right-handed: +90 deg about blue takes red to green */
    ed_m4_rotate(&a, ed_v3_make(0.0, 0.0, 2.0), ED_DEG(90.0));
    check_v3(ed_m4_point(&a, ed_v3_make(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);

    /* translate after rotate; a direction ignores the translation */
    ed_m4_translate(&b, ed_v3_make(10.0, 20.0, 30.0));
    ed_m4_mul(&c, &b, &a);
    check_v3(ed_m4_point(&c, ed_v3_make(1.0, 0.0, 0.0)), 10.0, 21.0, 30.0);
    check_v3(ed_m4_dir(&c, ed_v3_make(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);

    /* the inverse undoes scale, rotate and translate together */
    ed_m4_scale(&a, ed_v3_make(2.0, 3.0, 4.0));
    ed_m4_mul(&c, &c, &a);
    ED_CHECK(ed_m4_inv_affine(&inv, &c));
    q = ed_m4_point(&inv, ed_m4_point(&c, p));
    check_v3(q, p.x, p.y, p.z);

    /* singular */
    ed_m4_scale(&a, ed_v3_make(1.0, 0.0, 1.0));
    ED_CHECK(!ed_m4_inv_affine(&inv, &a));

    /* a frame takes its origin to 0 and its axes to the unit axes */
    ed_m4_frame(&a, ed_v3_make(5.0, 5.0, 5.0), ed_v3_make(0.0, 1.0, 0.0),
                ed_v3_make(0.0, 0.0, 1.0), ed_v3_make(1.0, 0.0, 0.0));
    check_v3(ed_m4_point(&a, ed_v3_make(5.0, 5.0, 5.0)), 0.0, 0.0, 0.0);
    check_v3(ed_m4_point(&a, ed_v3_make(5.0, 6.0, 5.0)), 1.0, 0.0, 0.0);
    check_v3(ed_m4_point(&a, ed_v3_make(7.0, 5.0, 5.0)), 0.0, 0.0, 2.0);
}

static void t_plane(void)
{
    ed_plane pl;
    double t = 0.0;

    pl = ed_plane_make(ed_v3_make(0.0, 0.0, 100.0),
                       ed_v3_make(0.0, 0.0, 0.0));     /* zero: ground */
    ED_CHECK_NEAR(pl.n.z, 1.0, EPS);
    ED_CHECK_NEAR(ed_plane_dist(&pl, ed_v3_make(7.0, 8.0, 130.0)), 30.0,
                  EPS);
    check_v3(ed_plane_project(&pl, ed_v3_make(7.0, 8.0, 130.0)),
             7.0, 8.0, 100.0);

    ED_CHECK(ed_plane_ray(&pl, ed_v3_make(1.0, 2.0, 300.0),
                          ed_v3_make(0.0, 0.0, -2.0), &t));
    ED_CHECK_NEAR(t, 100.0, EPS);
    ED_CHECK(!ed_plane_ray(&pl, ed_v3_make(1.0, 2.0, 300.0),
                           ed_v3_make(1.0, 0.0, 0.0), &t));

    /* a tilted plane: x + y = 2 */
    pl = ed_plane_make(ed_v3_make(1.0, 1.0, 0.0), ed_v3_make(1.0, 1.0, 0.0));
    ED_CHECK_NEAR(ed_plane_dist(&pl, ed_v3_make(0.0, 0.0, 9.0)),
                  -sqrt(2.0), EPS);
}

static void t_box(void)
{
    ed_box b, e;

    ed_box_clear(&b);
    ED_CHECK(b.empty);
    ED_CHECK_NEAR(ed_box_radius(&b), 0.0, EPS);
    ed_box_add(&b, ed_v3_make(1.0, 2.0, 3.0));
    ed_box_add(&b, ed_v3_make(-1.0, 6.0, 0.0));
    ED_CHECK(!b.empty);
    check_v3(b.lo, -1.0, 2.0, 0.0);
    check_v3(b.hi, 1.0, 6.0, 3.0);
    check_v3(ed_box_center(&b), 0.0, 4.0, 1.5);
    ED_CHECK_NEAR(ed_box_radius(&b), 0.5 * sqrt(4.0 + 16.0 + 9.0), EPS);
    check_v3(ed_box_corner(&b, 0), -1.0, 2.0, 0.0);
    check_v3(ed_box_corner(&b, 5), 1.0, 2.0, 3.0);
    check_v3(ed_box_corner(&b, 7), 1.0, 6.0, 3.0);

    ed_box_clear(&e);
    ed_box_union(&b, &e);       /* an empty box changes nothing */
    check_v3(b.hi, 1.0, 6.0, 3.0);
    ed_box_union(&e, &b);
    check_v3(e.lo, -1.0, 2.0, 0.0);
}

void t_math(void)
{
    t_mat();
    t_plane();
    t_box();
}
