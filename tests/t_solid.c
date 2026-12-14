/* t_solid.c - solids, their volume and the Solid Inspector's issues and
   fixes (geom/solid.c, ed_md_fix). */
#include <math.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "geom/solid.h"
#include "tool/tool.h"

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static int valid(ed_eset *s)
{
    char msg[200];

    if (ed_g_validate(s, msg, sizeof msg)) {
        printf("  invalid: %s\n", msg);
        return 0;
    }
    return 1;
}

/* a box from lo to hi made of six faces: fronts out (out 1) or in;
   without the bottom (out 2) */
static void cube(ed_eset *s, ed_v3 lo, ed_v3 hi, int out)
{
    double x0 = lo.x, y0 = lo.y, z0 = lo.z, x1 = hi.x, y1 = hi.y, z1 = hi.z;
    double k = out ? 1.0 : -1.0;
    ed_v3 q[4];

    q[0] = P(x0, y0, z0); q[1] = P(x1, y0, z0);
    q[2] = P(x1, y1, z0); q[3] = P(x0, y1, z0);
    if (out != 2)
        ed_g_addface(s, q, 4, P(0, 0, -k));
    q[0].z = q[1].z = q[2].z = q[3].z = z1;
    ed_g_addface(s, q, 4, P(0, 0, k));
    q[0] = P(x0, y0, z0); q[1] = P(x1, y0, z0);
    q[2] = P(x1, y0, z1); q[3] = P(x0, y0, z1);
    ed_g_addface(s, q, 4, P(0, -k, 0));
    q[0].y = q[1].y = q[2].y = q[3].y = y1;
    ed_g_addface(s, q, 4, P(0, k, 0));
    q[0] = P(x0, y0, z0); q[1] = P(x0, y1, z0);
    q[2] = P(x0, y1, z1); q[3] = P(x0, y0, z1);
    ed_g_addface(s, q, 4, P(-k, 0, 0));
    q[0].x = q[1].x = q[2].x = q[3].x = x1;
    ed_g_addface(s, q, 4, P(k, 0, 0));
}

/* a face through n points xyz (x, y, z each) */
static void poly(ed_eset *s, const double *xyz, int n, ed_v3 nrm)
{
    ed_v3 q[8];
    int i;

    for (i = 0; i < n; i++)
        q[i] = P(xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2]);
    ed_g_addface(s, q, n, nrm);
}

/* a 20 x 10 x 10 box parted by a floor at z 5 and a wall at x 10 (a
   Ctrl push down on the right half of the top): the floor and the wall
   each have one edge on only 2 faces, the two of them */
static void parted(ed_eset *s)
{
    static const double bot[] = { 0,0,0, 20,0,0, 20,10,0, 0,10,0 };
    static const double tl[] = { 0,0,10, 10,0,10, 10,10,10, 0,10,10 };
    static const double tr[] = { 10,0,10, 20,0,10, 20,10,10, 10,10,10 };
    static const double lf[] = { 0,0,0, 0,10,0, 0,10,10, 0,0,10 };
    static const double rl[] = { 20,0,0, 20,10,0, 20,10,5, 20,0,5 };
    static const double ru[] = { 20,0,5, 20,10,5, 20,10,10, 20,0,10 };
    static const double fl[] = { 0,0,0, 20,0,0, 20,0,5, 10,0,5, 10,0,10,
                                 0,0,10 };
    static const double fc[] = { 10,0,5, 20,0,5, 20,0,10, 10,0,10 };
    static const double bl[] = { 0,10,0, 20,10,0, 20,10,5, 10,10,5,
                                 10,10,10, 0,10,10 };
    static const double bc[] = { 10,10,5, 20,10,5, 20,10,10, 10,10,10 };
    static const double fl5[] = { 10,0,5, 20,0,5, 20,10,5, 10,10,5 };
    static const double wl[] = { 10,0,5, 10,10,5, 10,10,10, 10,0,10 };

    poly(s, bot, 4, P(0, 0, -1));
    poly(s, tl, 4, P(0, 0, 1));
    poly(s, tr, 4, P(0, 0, 1));
    poly(s, lf, 4, P(-1, 0, 0));
    poly(s, rl, 4, P(1, 0, 0));
    poly(s, ru, 4, P(1, 0, 0));
    poly(s, fl, 6, P(0, -1, 0));
    poly(s, fc, 4, P(0, -1, 0));
    poly(s, bl, 6, P(0, 1, 0));
    poly(s, bc, 4, P(0, 1, 0));
    poly(s, fl5, 4, P(0, 0, 1));
    poly(s, wl, 4, P(1, 0, 0));
}

/* the live face whose plane has normal n and holds p */
static ed_h face_at(ed_eset *s, ed_v3 n, ed_v3 p)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i) &&
            ed_v3_dot(ED_GFP(s, i)->pl.n, n) > 0.999 &&
            fabs(ed_plane_dist(&ED_GFP(s, i)->pl, p)) < 1e-6 &&
            ed_g_fhas(s, (ed_h)i, p))
            return (ed_h)i;
    return 0;
}

static int kinds(ed_sreport *r, int k)     /* issues of kind k */
{
    int i, n = 0;

    for (i = 0; i < r->n; i++)
        n += r->is[i].kind == k;
    return n;
}

static int first_of(ed_sreport *r, int k)
{
    int i;

    for (i = 0; i < r->n; i++)
        if (r->is[i].kind == k)
            return i;
    return -1;
}

static void t_kernel(void)
{
    ed_eset s;
    ed_sreport r;
    ed_gres g;
    ed_h f;
    int i;

    /* a closed box: a solid, 8000 mm3 */
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(40, 20, 10), 1);
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.n == 0 && r.faces == 6 && r.shells == 1);
    ED_CHECK_NEAR(r.vol, 8000.0, 1e-6);
    ed_sd_free(&r);

    /* the top gone: a hole of 4 edges */
    f = face_at(&s, P(0, 0, 1), P(5, 5, 10));
    ED_CHECK(f != 0);
    ed_g_kfaces(&s, &f, 1);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_HOLE &&
             r.is[0].n == 4);
    ed_sd_free(&r);
    ed_g_free(&s);

    /* stray edges: a run of two and one alone */
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(40, 20, 10), 1);
    ed_g_line(&s, P(100, 0, 0), P(110, 0, 0), NULL, &g);
    ed_g_line(&s, P(110, 0, 0), P(110, 10, 0), NULL, &g);
    ed_g_line(&s, P(0, 0, 10), P(-10, -10, 20), NULL, &g);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 2 && kinds(&r, ED_SI_STRAY) == 2);
    ED_CHECK(r.is[0].n + r.is[1].n == 3);
    ed_sd_free(&r);
    ed_g_free(&s);

    /* one face turned over; then every face (inside out) */
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(40, 20, 10), 1);
    f = face_at(&s, P(1, 0, 0), P(40, 5, 5));
    ed_g_flip(&s, f);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_REVERSED &&
             r.is[0].n == 1 && r.hs.a[r.is[0].first] == f);
    ed_sd_free(&r);
    for (i = 1; i < ED_GN(&s, ED_GF); i++)
        if (ed_g_alive(&s, ED_GF, (ed_h)i) && (ed_h)i != f)
            ed_g_flip(&s, (ed_h)i);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_REVERSED &&
             r.is[0].n == 6);
    ED_CHECK_NEAR(r.vol, -8000.0, 1e-6);
    ed_sd_free(&r);
    ed_g_free(&s);

    /* a hollow: the inner shell faces in; two apart; a box inside out
       inside another is wrong */
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&s, P(3, 3, 3), P(7, 7, 7), 0);
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.shells == 2);
    ED_CHECK_NEAR(r.vol, 1000.0 - 64.0, 1e-6);
    ed_sd_free(&r);
    cube(&s, P(20, 0, 0), P(30, 10, 10), 1);
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.shells == 3);
    ED_CHECK_NEAR(r.vol, 2000.0 - 64.0, 1e-6);
    ed_sd_free(&r);
    ed_g_free(&s);
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&s, P(3, 3, 3), P(7, 7, 7), 1);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_REVERSED &&
             r.is[0].n == 6);
    f = r.hs.a[r.is[0].first];
    ED_CHECK(ED_GFP(&s, f)->pl.d > -7.5 && ED_GFP(&s, f)->pl.d < 7.5 &&
             fabs(ED_GFP(&s, f)->pl.d) > 2.5);  /* the inner box's */
    ed_sd_free(&r);
    ed_g_free(&s);

    /* two boxes on one edge: 4 faces there */
    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&s, P(10, 10, 0), P(20, 20, 10), 1);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_SHARED &&
             r.is[0].n == 1);
    ed_sd_free(&r);
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* nothing: not a solid, no issue */
    ed_g_init(&s, 0.0);
    ed_sd_check(&s, &r);
    ED_CHECK(!r.solid && r.n == 0 && r.faces == 0);
    ed_sd_free(&r);
    ed_g_free(&s);
}

static ed_model M;

static void undo_same(const char *before)
{
    ed_sbuf b;

    ed_sb_init(&b);
    ED_CHECK(ed_md_undo(&M));
    ed_md_dump(&M, &b);
    ED_CHECK(strcmp(b.s, before) == 0);
    ed_sb_free(&b);
    ED_CHECK(ed_md_redo(&M));
}

static void t_fix(void)
{
    ed_sreport r;
    ed_sbuf b, t;
    ed_gres g;
    ed_gopt o;
    ed_h f;
    ed_v3 q[4];
    int i;

    memset(&o, 0, sizeof o);
    ed_md_init(&M);
    ed_sb_init(&b);
    ed_sb_init(&t);

    /* a hole: a face fills it, turned out */
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 1);
    f = face_at(&M.s, P(0, 0, 1), P(5, 5, 10));
    ed_g_kfaces(&M.s, &f, 1);
    ed_md_dump(&M, &b);
    ED_CHECK(ed_md_fix(&M, 0, 0) == 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid && r.faces == 6);
    ED_CHECK_NEAR(r.vol, 8000.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK_STR(ed_un_name(&M.un, 0), "Fix Solid");
    undo_same(b.s);
    ED_CHECK(valid(&M.s));

    /* the same from inside out: one step turns all */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 0);
    ED_CHECK(ed_md_fix(&M, 0, -1) == 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid);
    ED_CHECK_NEAR(r.vol, 8000.0, 1e-6);
    ed_sd_free(&r);

    /* an inner wall: it goes, and the sides it split join again */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 1);
    cube(&M.s, P(0, 0, 10), P(40, 20, 20), 2);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.n == 1 && r.is[0].kind == ED_SI_INNER && r.is[0].n == 1);
    ed_sd_free(&r);
    ED_CHECK(ed_md_fix(&M, 0, 0) == 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid && r.faces == 6);
    ED_CHECK_NEAR(r.vol, 16000.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 12 && ed_g_count(&M.s, ED_GV) == 8);
    ED_CHECK(valid(&M.s));

    /* a floor and a wall that part a box: one issue of 2 faces; they
       go, and the faces they split join again */
    ed_md_new(&M);
    parted(&M.s);
    ED_CHECK(valid(&M.s));
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.n == 1 && r.is[0].kind == ED_SI_INNER && r.is[0].n == 2);
    ED_CHECK_NEAR(r.vol, 2000.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK(ed_md_fix(&M, 0, -1) == 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid && r.faces == 6);
    ED_CHECK_NEAR(r.vol, 2000.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 12 && ed_g_count(&M.s, ED_GV) == 8);
    ED_CHECK(valid(&M.s));
    /* without its wall the floor is a flap-like shelf: not inner */
    ed_md_new(&M);
    parted(&M.s);
    f = face_at(&M.s, P(1, 0, 0), P(10, 5, 7));
    ed_g_kfaces(&M.s, &f, 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(kinds(&r, ED_SI_INNER) == 0 && !r.solid);
    ed_sd_free(&r);

    /* a flap on an edge, flat with the top: it goes, its edges too */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 1);
    q[0] = P(40, 0, 10); q[1] = P(40, 20, 10); q[2] = P(50, 10, 10);
    ed_g_addface(&M.s, q, 3, P(0, 0, 1));
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.n == 1 && r.is[0].kind == ED_SI_FLAP && r.is[0].n == 1);
    ed_sd_free(&r);
    ED_CHECK(ed_md_fix(&M, 0, -1) == 1);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid && r.faces == 6);
    ed_sd_free(&r);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 12 && ed_g_count(&M.s, ED_GV) == 8);

    /* everything at once: a hole, strays, a face turned over */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 1);
    f = face_at(&M.s, P(0, 0, 1), P(5, 5, 10));
    ed_g_kfaces(&M.s, &f, 1);
    ed_g_flip(&M.s, face_at(&M.s, P(1, 0, 0), P(40, 5, 5)));
    ed_g_line(&M.s, P(100, 0, 0), P(110, 0, 0), &o, &g);
    ed_g_line(&M.s, P(40, 20, 10), P(50, 30, 20), &o, &g);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.n == 4 && kinds(&r, ED_SI_STRAY) == 2 &&
             kinds(&r, ED_SI_HOLE) == 1 && kinds(&r, ED_SI_REVERSED) == 1);
    ed_sd_free(&r);
    ed_sb_clear(&b);
    ed_md_dump(&M, &b);
    ED_CHECK(ed_md_fix(&M, 0, -1) == 4);
    ed_sd_check(&M.s, &r);
    ED_CHECK(r.solid);
    ED_CHECK_NEAR(r.vol, 8000.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 12);
    undo_same(b.s);

    /* a hole that isn't flat: no fix */
    ed_md_new(&M);
    q[0] = P(0, 0, 0); q[1] = P(10, 0, 0); q[2] = P(10, 10, 0);
    ed_g_addface(&M.s, q, 3, P(0, 0, -1));
    q[0] = P(0, 0, 0); q[1] = P(10, 0, 0); q[2] = P(5, 5, 8);
    ed_g_addface(&M.s, q, 3, P(0, -1, 0));
    ed_sd_check(&M.s, &r);
    i = first_of(&r, ED_SI_HOLE);
    ED_CHECK(i >= 0 && r.is[i].n == 4);
    ed_sd_free(&r);
    ED_CHECK(ed_md_fix(&M, 0, i) == 0);
    ED_CHECK(ed_un_name(&M.un, 0) == NULL);

    /* shared edges and groups inside: no fix */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&M.s, P(10, 10, 0), P(20, 20, 10), 1);
    ED_CHECK(ed_md_fix(&M, 0, 0) == 0 && ed_md_fix(&M, 0, -1) == 0);

    /* a group: Entity Info says solid, with its volume, scaled too */
    ed_md_new(&M);
    cube(&M.s, P(0, 0, 0), P(40, 20, 10), 1);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    for (i = 1; i < ED_GN(&M.s, ED_GI); i++)
        if (ed_g_alive(&M.s, ED_GI, (ed_h)i))
            ed_md_sel_set(&M, ED_SK_INST, (ed_h)i, ED_SEL_SET);
    ed_info_text(&M, NULL, &t);
    ED_CHECK(strstr(t.s, "Solid Group\n") == t.s);
    ED_CHECK(strstr(t.s, "Volume: 8000") != NULL);
    ED_CHECK(strstr(t.s, "Area: 2800.0 mm\262\n") != NULL);
    ED_CHECK(strstr(t.s, "Mass: 9.9 g (PLA)\n") != NULL);
    /* another density: aluminium, 2.7 g/cm3 */
    ed_info_density(2.7, "Aluminium");
    ed_info_text(&M, NULL, &t);
    ED_CHECK(strstr(t.s, "Mass: 21.6 g (Aluminium)\n") != NULL);
    ed_info_density(1.24, "PLA");
    ed_sd_check(&M.s, &r);
    ED_CHECK(!r.solid && r.n == 1 && r.is[0].kind == ED_SI_GROUP);
    ed_sd_free(&r);
    /* one face of the group turned: just "Group"; fixed in its set */
    f = face_at(M.sets[1], P(0, 0, 1), P(5, 5, 10));
    ed_g_flip(M.sets[1], f);
    ed_info_text(&M, NULL, &t);
    ED_CHECK(strstr(t.s, "Group\n") == t.s && strstr(t.s, "Volume") == NULL);
    ED_CHECK(ed_md_fix(&M, 1, -1) == 1);
    ed_info_text(&M, NULL, &t);
    ED_CHECK(strstr(t.s, "Solid Group\n") == t.s);

    ed_sb_free(&b);
    ed_sb_free(&t);
    ed_md_free(&M);
}

/* a face from a square in the plane x = x0 (normal +x or -x) */
static ed_h xsquare(ed_eset *s, double x0, double y0, double z0,
                    double w, double nx)
{
    ed_v3 q[4];

    q[0] = P(x0, y0, z0);
    q[1] = P(x0, y0 + w, z0);
    q[2] = P(x0, y0 + w, z0 + w);
    q[3] = P(x0, y0, z0 + w);
    return ed_g_addface(s, q, 4, P(nx, 0, 0));
}

static int soft_edges(ed_eset *s)
{
    int i, n = 0;

    for (i = 1; i < ED_GN(s, ED_GE); i++)
        if (ed_g_alive(s, ED_GE, (ed_h)i) &&
            (ED_GEP(s, i)->fl & ED_E_SOFT))
            n++;
    return n;
}

/* Follow Me (geom/follow.c) */
static void t_follow(void)
{
    ed_eset s;
    ed_sreport r;
    ed_v3 path[64];
    ed_u8 sm[64];
    ed_h f, hole;
    int i, k;

    /* a 10 x 10 square along an L (50 then 50): a solid of 10 faces,
       100 x 100 mm3; the face either way round */
    for (k = 0; k < 2; k++) {
        ed_g_init(&s, 0.0);
        f = xsquare(&s, 0, -5, -5, 10, k ? 1.0 : -1.0);
        path[0] = P(0, 0, 0);
        path[1] = P(50, 0, 0);
        path[2] = P(50, 50, 0);
        ED_CHECK(ed_g_follow(&s, f, path, 3, 0, NULL) == ED_G_OK);
        ED_CHECK(valid(&s));
        ed_sd_check(&s, &r);
        ED_CHECK(r.solid && r.faces == 10 && r.shells == 1);
        ED_CHECK_NEAR(r.vol, 10000.0, 1e-6);
        ed_sd_free(&r);
        ed_g_free(&s);
    }

    /* the same path with a point twice and one straight through: the
       same 10 faces */
    ed_g_init(&s, 0.0);
    f = xsquare(&s, 0, -5, -5, 10, 1.0);
    path[0] = P(0, 0, 0);
    path[1] = P(20, 0, 0);
    path[2] = P(20, 0, 0);
    path[3] = P(50, 0, 0);
    path[4] = P(50, 50, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 5, 0, NULL) == ED_G_OK);
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.faces == 10);
    ed_sd_free(&r);
    ed_g_free(&s);

    /* a closed square path round the face's middle: a frame; the face
       goes, its edges too (it is not on the corner's miter) */
    ed_g_init(&s, 0.0);
    f = xsquare(&s, 0, -5, -5, 10, 1.0);
    path[0] = P(0, 0, 0);
    path[1] = P(50, 0, 0);
    path[2] = P(50, 50, 0);
    path[3] = P(0, 50, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 4, 1, NULL) == ED_G_OK);
    ED_CHECK(valid(&s));
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.faces == 16 && r.n == 0);
    ED_CHECK_NEAR(r.vol, 100.0 * 200.0, 1e-6);
    ed_sd_free(&r);
    ED_CHECK(ed_g_count(&s, ED_GE) == 32);
    ed_g_free(&s);

    /* a lathe: a 10 x 10 face standing on a 24-sided circle of radius
       10 at its corner; the ring edges are soft */
    ed_g_init(&s, 0.0);
    {
        ed_v3 q[4];

        q[0] = P(10, 0, 0);
        q[1] = P(20, 0, 0);
        q[2] = P(20, 0, 10);
        q[3] = P(10, 0, 10);
        f = ed_g_addface(&s, q, 4, P(0, -1, 0));
    }
    for (i = 0; i < 24; i++) {
        path[i] = P(10.0 * cos(i * 2.0 * ED_PI / 24.0),
                    10.0 * sin(i * 2.0 * ED_PI / 24.0), 0);
        sm[i] = 1;
    }
    ED_CHECK(ed_g_follow(&s, f, path, 24, 1, sm) == ED_G_OK);
    ED_CHECK(valid(&s));
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.faces == 96);
    /* the face's middle at radius 15 goes round a 24-gon; the face
       stands on the miter planes, at 7.5 degrees to each piece */
    ED_CHECK_NEAR(r.vol, 100.0 * cos(ED_PI / 24.0) * 48.0 * 15.0 *
                  sin(ED_PI / 24.0), 1e-6);
    ed_sd_free(&r);
    ED_CHECK(soft_edges(&s) == 96);
    ed_g_free(&s);

    /* a face with a hole, straight: a tube of 10 faces */
    ed_g_init(&s, 0.0);
    {
        ed_v3 o[4], in[4];

        o[0] = P(0, -10, -10);
        o[1] = P(0, 10, -10);
        o[2] = P(0, 10, 10);
        o[3] = P(0, -10, 10);
        in[0] = P(0, -5, -5);
        in[1] = P(0, 5, -5);
        in[2] = P(0, 5, 5);
        in[3] = P(0, -5, 5);
        ED_CHECK(ed_g_poly(&s, o, 4, 1, NULL, NULL, NULL) == ED_G_OK);
        ED_CHECK(ed_g_poly(&s, in, 4, 1, NULL, NULL, NULL) == ED_G_OK);
        hole = face_at(&s, P(1, 0, 0), P(0, 0, 0));
        if (hole == 0)
            hole = face_at(&s, P(-1, 0, 0), P(0, 0, 0));
        ED_CHECK(hole != 0);
        ed_g_kfaces(&s, &hole, 1);
        f = face_at(&s, P(1, 0, 0), P(0, 8, 8));
        if (f == 0)
            f = face_at(&s, P(-1, 0, 0), P(0, 8, 8));
    }
    path[0] = P(0, 0, 0);
    path[1] = P(30, 0, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 2, 0, NULL) == ED_G_OK);
    ED_CHECK(valid(&s));
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.faces == 10);
    ED_CHECK_NEAR(r.vol, 300.0 * 30.0, 1e-6);
    ed_sd_free(&r);
    ed_g_free(&s);

    /* refused: a path in the face's plane; one that turns back; a
       corner too tight for the face */
    ed_g_init(&s, 0.0);
    f = xsquare(&s, 0, -5, -5, 10, 1.0);
    path[0] = P(0, 0, 0);
    path[1] = P(0, 30, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 2, 0, NULL) == ED_G_FAIL);
    ED_CHECK(ed_g_why != NULL && strstr(ed_g_why, "along") != NULL);
    path[1] = P(30, 0, 0);
    path[2] = P(0, 0, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 3, 0, NULL) == ED_G_FAIL);
    path[1] = P(30, 0, 0);
    path[2] = P(30, 2, 0);
    path[3] = P(0, 2, 0);
    ED_CHECK(ed_g_follow(&s, f, path, 4, 0, NULL) == ED_G_FAIL);
    ED_CHECK(ed_g_count(&s, ED_GF) == 1);
    ed_g_free(&s);
}

/* the issue of kind k in r, or NULL */
static const ed_sissue *issue(const ed_sreport *r, int k)
{
    int i;

    for (i = 0; i < r->n; i++)
        if (r->is[i].kind == k)
            return &r->is[i];
    return NULL;
}

/* faces that cross: one box through another's side; boxes apart, or one
   inside another, don't; a long bar through a row of 125 boxes (the
   grid, a face in many cells) does */
static void t_crossing(void)
{
    ed_eset s;
    ed_sreport r;
    const ed_sissue *is;
    int x, y, z;

    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&s, P(5, 2, 2), P(15, 8, 8), 1);
    ED_CHECK(ed_g_validate(&s, NULL, 0) == 0);
    ed_sd_check(&s, &r);
    is = issue(&r, ED_SI_CROSS);
    /* the big box's x = 10 side and the small one's 4 long sides */
    ED_CHECK(!r.solid && is != NULL && is->n == 5);
    ed_sd_free(&r);
    ed_g_free(&s);

    ed_g_init(&s, 0.0);
    cube(&s, P(0, 0, 0), P(10, 10, 10), 1);
    cube(&s, P(20, 0, 0), P(30, 10, 10), 1);
    cube(&s, P(2, 2, 2), P(8, 8, 8), 0);        /* a hollow */
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && issue(&r, ED_SI_CROSS) == NULL);
    ed_sd_free(&r);
    ed_g_free(&s);

    ed_g_init(&s, 0.0);
    for (x = 0; x < 5; x++)
        for (y = 0; y < 5; y++)
            for (z = 0; z < 5; z++)
                cube(&s, P(x * 10, y * 10, z * 10),
                     P(x * 10 + 6, y * 10 + 6, z * 10 + 6), 1);
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.shells == 125);
    ed_sd_free(&r);
    cube(&s, P(-5, 21, 21), P(55, 25, 25), 1);  /* through 5 boxes */
    ed_sd_check(&s, &r);
    is = issue(&r, ED_SI_CROSS);
    /* the bar's 4 long sides and each box's 2 sides across it, one
       issue */
    ED_CHECK(!r.solid && is != NULL && is->n == 4 + 5 * 2);
    ed_sd_free(&r);
    ed_g_free(&s);
}

void t_solid(void)
{
    t_crossing();
    t_kernel();
    t_fix();
    t_follow();
}
