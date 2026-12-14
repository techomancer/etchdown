/* t_group.c - groups: make, edit inside, explode, undo; UX_SPEC 14
   walkthroughs 3 (array of pegs) and 7 (rotate and resize) without a
   display. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "doc/outline.h"
#include "io/etd.h"
#include "tool/tool.h"
#include "view/pick.h"

static ed_model M;
static ed_tctx C;
static ed_icache IC;
static ed_camera CAM;

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static void setup(void)
{
    ed_md_init(&M);
    M.checks = 2;
    ed_inf_init(&IC);
    ed_cam_init(&CAM);
    CAM.dist = 300.0;
    ed_cam_update(&CAM, 800, 600);
    memset(&C, 0, sizeof C);
    C.m = &M;
    C.cam = &CAM;
    C.ic = &IC;
    C.ap = 5.0;
}

static void done(void)
{
    ed_inf_free(&IC);
    ed_md_free(&M);
}

static void sync_ic(void)
{
    IC.sets = M.sets;                   /* the array moves as it grows */
    IC.nsets = M.nsets;
}

static void ev(const ed_tool *t, int type, int x, int y, int mods)
{
    ed_tev e;

    sync_ic();
    e.type = type;
    e.x = x;
    e.y = y;
    e.mods = mods;
    e.clicks = type == ED_TE_MOTION ? 0 : 1;
    t->event(&C, &e);
}

static void clickat(const ed_tool *t, int x, int y, int mods)
{
    ev(t, ED_TE_MOTION, x, y, mods);
    ev(t, ED_TE_PRESS, x, y, mods);
    ev(t, ED_TE_RELEASE, x, y, mods);
}

static int type(const ed_tool *t, const char *s)
{
    ed_vcb v;

    sync_ic();
    return ed_vcb_parse(s, M.units, &v) && t->vcb(&C, &v);
}

static void screen(ed_v3 p, int *x, int *y)
{
    double sx, sy;

    ed_cam_project(&CAM, p, &sx, &sy);
    *x = (int)(sx + 0.5);
    *y = (int)(sy + 0.5);
}

/* a w x d x h box at the origin, as two operations */
static void box(double w, double d, double h)
{
    ed_v3 q[4];
    ed_h f;

    q[0] = P(0, 0, 0);
    q[1] = P(w, 0, 0);
    q[2] = P(w, d, 0);
    q[3] = P(0, d, 0);
    ed_md_poly(&M, "Rectangle", q, 4, 1, NULL, NULL);
    for (f = 1; !ed_g_alive(M.as, ED_GF, f); f++)
        ;
    ed_md_pushpull(&M, f, ED_GFP(M.as, f)->pl.n.z > 0 ? h : -h, 0, NULL,
                   NULL);
}

static int ninst(void)
{
    return ed_g_count(M.as, ED_GI);
}

/* instance i's translation */
static ed_v3 at(ed_h i)
{
    ed_m4 A;

    ed_g_instm(M.as, i, &A);
    return P(A.m[0][3], A.m[1][3], A.m[2][3]);
}

static int valid_all(void)
{
    char msg[200];
    int k;

    for (k = 0; k < M.nsets; k++)
        if (ed_g_validate(M.sets[k], msg, sizeof msg)) {
            printf("  set %d invalid: %s\n", k, msg);
            return 0;
        }
    return 1;
}

static void t_basics(void)
{
    ed_sbuf d0, d1;
    ed_gres r;
    ed_h g;
    int i;

    setup();
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    box(10, 10, 10);
    ed_md_dump(&M, &d0);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    ED_CHECK(ninst() == 1 && ed_g_count(&M.s, ED_GF) == 0 &&
             ed_g_count(&M.s, ED_GE) == 0 && ed_g_count(&M.s, ED_GV) == 0);
    ED_CHECK(M.nsets == 2 && ed_g_count(M.sets[1], ED_GF) == 6);
    for (g = 1; !ed_g_alive(M.as, ED_GI, g); g++)
        ;
    ED_CHECK(ed_md_sel(&M, ED_SK_INST, g));
    /* loose geometry outside no longer sticks to it */
    ED_CHECK(ed_md_line(&M, P(0, 0, 0), P(10, 0, 0), NULL, &r) == ED_G_OK);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 1);
    /* edit inside: a line across the top face splits it there */
    ED_CHECK(ed_md_enter(&M, g) && M.as == M.sets[1] && M.npath == 1);
    ED_CHECK(ed_md_line(&M, P(0, 0, 10), P(10, 10, 10), NULL, &r) ==
             ED_G_OK && r.faces == 2);
    ED_CHECK(ed_g_count(M.sets[1], ED_GF) == 7);
    ED_CHECK(ed_md_leave(&M) && M.as == &M.s);
    ED_CHECK(valid_all());
    /* undo it all: the loose box again; redo: the same again */
    ed_md_dump(&M, &d1);
    for (i = 0; i < 3; i++)
        ED_CHECK(ed_md_undo(&M));
    ed_sb_clear(&d0);
    ed_md_dump(&M, &d0);
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 6 && ninst() == 0);
    for (i = 0; i < 3; i++)
        ED_CHECK(ed_md_redo(&M));
    ed_sb_clear(&d0);
    ed_md_dump(&M, &d0);
    ED_CHECK(strcmp(d0.s, d1.s) == 0);
    /* explode: the faces come back loose, sticking to the line */
    for (g = 1; !ed_g_alive(M.as, ED_GI, g); g++)
        ;
    ED_CHECK(ed_md_explode(&M, g, NULL) == ED_G_OK);
    ED_CHECK(ninst() == 0 && ed_g_count(&M.s, ED_GF) == 7);
    ED_CHECK(valid_all());
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    done();
}

/* walkthrough 3: a 4x4x8 peg, grouped; Ctrl+Move 10 along red; 5x */
static void t_walk3(void)
{
    const ed_tool *mv = &ed_tool_move;
    int x, y, i, n;
    ed_v3 p;

    setup();
    box(4, 4, 8);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    mv->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(mv, x, y, ED_TM_CTRL);      /* the group's corner */
    screen(P(30, 0, 0), &x, &y);
    ev(mv, ED_TE_MOTION, x, y, ED_TM_CTRL);
    ED_CHECK(type(mv, "10"));
    ED_CHECK(ninst() == 2);
    ED_CHECK(type(mv, "5x"));
    ED_CHECK(ninst() == 6);
    for (n = 0, i = 1; i < ED_GN(M.as, ED_GI); i++) {
        if (!ed_g_alive(M.as, ED_GI, (ed_h)i))
            continue;
        p = at((ed_h)i);
        if (p.y == 0.0 && p.z == 0.0 && p.x == 10.0 * floor(p.x / 10.0) &&
            p.x >= 0.0 && p.x <= 50.0)
            n |= 1 << (int)(p.x / 10.0);
    }
    ED_CHECK(n == 63);                  /* 0, 10, 20, 30, 40, 50 exactly */
    ED_CHECK(valid_all());
    done();
}

/* walkthrough 7: rotate a 30x10x5 group 30 degrees, copy it 50 along
   red, scale the copy 2x about its center, then its length to 45mm */
static void t_walk7(void)
{
    const ed_tool *rt = &ed_tool_rotate, *mv = &ed_tool_move;
    const ed_tool *sc = &ed_tool_scale;
    ed_sbuf d0, d1, info;
    ed_h orig, copy = 0;
    ed_m4 A;
    ed_v3 cn[8], g;
    int x, y, i;

    setup();
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    ed_sb_init(&info);
    box(30, 10, 5);
    ed_md_dump(&M, &d0);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    for (orig = 1; !ed_g_alive(M.as, ED_GI, orig); orig++)
        ;
    /* Q, up arrow (blue), center on a bottom corner, along red, 30 */
    rt->activate(&C);
    rt->key(&C, ED_TK_UP);
    screen(P(0, 0, 0), &x, &y);
    clickat(rt, x, y, 0);
    screen(P(20, 0, 0), &x, &y);
    clickat(rt, x, y, 0);
    screen(P(15, 8, 0), &x, &y);
    ev(rt, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(rt, "30"));
    ed_g_instm(M.as, orig, &A);
    ED_CHECK(fabs(A.m[0][0] - cos(ED_DEG(30.0))) < 1e-15 &&
             fabs(A.m[1][0] - sin(ED_DEG(30.0))) < 1e-15);
    /* M, Ctrl, along red, 50 */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, orig, ED_SEL_SET);
    mv->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(mv, x, y, ED_TM_CTRL);
    screen(P(40, 0, 0), &x, &y);
    ev(mv, ED_TE_MOTION, x, y, ED_TM_CTRL);
    ED_CHECK(type(mv, "50"));
    ED_CHECK(ninst() == 2);
    for (i = 1; i < ED_GN(M.as, ED_GI); i++)
        if (ed_g_alive(M.as, ED_GI, (ed_h)i) && (ed_h)i != orig)
            copy = (ed_h)i;
    ED_CHECK(copy != 0 && fabs(at(copy).x - 50.0) < 1e-12);
    /* S on the copy, Ctrl (center), a corner grip, 2 */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, copy, ED_SEL_SET);
    sc->activate(&C);
    ed_g_instm(M.as, copy, &A);
    ed_set_box(M.sets[ED_GIP(M.as, copy)->def], M.sets, M.nsets, &A, cn);
    screen(cn[7], &x, &y);
    clickat(sc, x, y, ED_TM_CTRL);
    g = ed_v3_lerp(cn[0], cn[7], 1.2);
    screen(g, &x, &y);
    ev(sc, ED_TE_MOTION, x, y, ED_TM_CTRL);
    ED_CHECK(type(sc, "2"));
    ed_info_text(&M, NULL, &info);
    ED_CHECK_STR(info.s, "Solid Group\nSize: 60.0mm x 20.0mm x 10.0mm\n"
                 "Volume: 12000.0 mm\263\nArea: 4000.0 mm\262\n"
                 "Mass: 14.9 g (PLA)\n");
    /* S again: the end face grip along the long axis, 45mm */
    ed_g_instm(M.as, copy, &A);
    ed_set_box(M.sets[ED_GIP(M.as, copy)->def], M.sets, M.nsets, &A, cn);
    g = ed_v3_scale(ed_v3_add(ed_v3_add(cn[1], cn[3]),
                              ed_v3_add(cn[5], cn[7])), 0.25);
    screen(g, &x, &y);
    clickat(sc, x, y, 0);
    screen(ed_v3_add(g, ed_v3_scale(ed_v3_sub(cn[1], cn[0]), 0.1)), &x, &y);
    ev(sc, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(sc, "45mm"));
    ed_info_text(&M, NULL, &info);
    ED_CHECK_STR(info.s, "Solid Group\nSize: 45.0mm x 20.0mm x 10.0mm\n"
                 "Volume: 9000.0 mm\263\nArea: 3100.0 mm\262\n"
                 "Mass: 11.2 g (PLA)\n");
    /* the original: still 30 x 10 x 5 */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, orig, ED_SEL_SET);
    ed_info_text(&M, NULL, &info);
    ED_CHECK_STR(info.s, "Solid Group\nSize: 30.0mm x 10.0mm x 5.0mm\n"
                 "Volume: 1500.0 mm\263\nArea: 1000.0 mm\262\n"
                 "Mass: 1.9 g (PLA)\n");
    ED_CHECK(valid_all());
    /* undo five times: the single unrotated box */
    for (i = 0; i < 5; i++)
        ED_CHECK(ed_md_undo(&M));
    ed_md_dump(&M, &d1);
    ED_CHECK(strcmp(d0.s, d1.s) == 0);
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_sb_free(&info);
    done();
}

/* the world box of the whole model */
static void wbox(ed_v3 *lo, ed_v3 *hi)
{
    ed_m4 I;
    int any = 0;

    ed_m4_ident(&I);
    *lo = *hi = P(0, 0, 0);
    ed_set_mbox(&M.s, M.sets, M.nsets, &I, lo, hi, &any);
}

/* Drop to Bed and Center on Bed: a group turned 45 degrees about red,
   on its edge, in the air */
static void t_bed(void)
{
    ed_v3 lo, hi;
    ed_m4 R, T, A;
    ed_h g;
    int i;

    setup();
    box(20, 10, 10);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    for (g = 1; !ed_g_alive(M.as, ED_GI, g); g++)
        ;
    ed_m4_rotate(&R, P(1, 0, 0), ED_PI / 4.0);
    ed_m4_translate(&T, P(5, 0, 40));
    ed_m4_mul(&A, &T, &R);
    ed_md_begin(&M, "Turn");
    ED_CHECK(ed_md_inst_xform(&M, g, &A) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    wbox(&lo, &hi);
    ED_CHECK(fabs(lo.z - 40.0) < 1e-9 && fabs(hi.z - (40 + 10 * sqrt(2.0)))
             < 1e-9);
    /* nothing selected: it all drops */
    ed_md_sel_clear(&M);
    ED_CHECK(ed_tl_bed(&C, 0, 220, 220) == ED_G_OK);
    wbox(&lo, &hi);
    ED_CHECK(fabs(lo.z) < 1e-9 && fabs(lo.x - 5.0) < 1e-9);
    ED_CHECK(ed_tl_bed(&C, 0, 220, 220) == ED_G_SHORT);
    /* the group selected: centered on a 200 x 100 bed */
    ed_md_sel_set(&M, ED_SK_INST, g, ED_SEL_SET);
    ED_CHECK(ed_tl_bed(&C, 1, 200, 100) == ED_G_OK);
    wbox(&lo, &hi);
    ED_CHECK(fabs(lo.x + hi.x - 200.0) < 1e-9 &&
             fabs(lo.y + hi.y - 100.0) < 1e-9 && fabs(lo.z) < 1e-9);
    /* one step each */
    ed_md_undo(&M);
    ed_md_undo(&M);
    wbox(&lo, &hi);
    ED_CHECK(fabs(lo.z - 40.0) < 1e-9);
    /* only a guide: nothing to move */
    ed_md_sel_clear(&M);
    ed_md_begin(&M, "Guide");
    ed_g_mkguide(M.as, P(0, 0, 50), P(1, 0, 0), 0);
    ED_CHECK(ed_md_commit(&M));
    for (i = 1; !ed_g_alive(M.as, ED_GG, (ed_h)i); i++)
        ;
    ed_md_sel_set(&M, ED_SK_GUIDE, (ed_h)i, ED_SEL_SET);
    ED_CHECK(ed_tl_bed(&C, 0, 220, 220) == ED_G_SHORT);
    ED_CHECK(valid_all());
    done();
}

static ed_h inst_n(int n)
{
    ed_h i;

    for (i = 1; i < (ed_h)ED_GN(M.as, ED_GI); i++)
        if (ed_g_alive(M.as, ED_GI, i) && n-- == 0)
            return i;
    return 0;
}

static ed_u32 def_of(ed_h i)
{
    return ED_GIP(M.as, i)->def;
}

static void dump(ed_sbuf *b)
{
    ed_sb_clear(b);
    ed_md_dump(&M, b);
}

/* Components: shared definitions, nested groups copied, Make Unique,
   Rename, the clipboard, explode */
static void t_comp(void)
{
    ed_model clip, other;
    ed_sbuf d0, d1;
    ed_m4 T;
    ed_h a, b, c, g;
    ed_u32 inner;
    int k;

    setup();
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    /* a box grouped, then that group grouped again: a group in a group;
       a copy of the outer one gets its own inner group too */
    box(10, 10, 10);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    a = inst_n(0);
    ED_CHECK(!ed_md_is_comp(&M, (int)def_of(a)));
    ed_m4_translate(&T, P(20, 0, 0));
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, a, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    b = inst_n(1);
    ED_CHECK(def_of(a) != def_of(b));
    for (g = 1; !ed_g_alive(M.sets[def_of(a)], ED_GI, g); g++)
        ;
    inner = ED_GIP(M.sets[def_of(a)], g)->def;
    for (g = 1; !ed_g_alive(M.sets[def_of(b)], ED_GI, g); g++)
        ;
    ED_CHECK(ED_GIP(M.sets[def_of(b)], g)->def != inner);
    ED_CHECK(ed_md_uses(&M, (int)inner) == 1);
    done();

    /* a component: copies share it; the group inside it stays shared
       with it, and an explode copies that group */
    setup();
    box(10, 10, 10);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_component(&M, NULL) == ED_G_OK);
    a = inst_n(0);
    ED_CHECK(ed_md_is_comp(&M, (int)def_of(a)));
    ED_CHECK(strcmp(ed_md_def_name(&M, (int)def_of(a)), "Component#1") == 0);
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, a, &T) == ED_G_OK);
    ED_CHECK(ed_md_inst_copy(&M, a, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    b = inst_n(1);
    c = inst_n(2);
    ED_CHECK(def_of(a) == def_of(b) && def_of(b) == def_of(c));
    ED_CHECK(ed_md_uses(&M, (int)def_of(a)) == 3);
    for (g = 1; !ed_g_alive(M.sets[def_of(a)], ED_GI, g); g++)
        ;
    inner = ED_GIP(M.sets[def_of(a)], g)->def;
    dump(&d0);
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, c, ED_SEL_SET);
    ED_CHECK(ed_md_explode(&M, c, NULL) == ED_G_OK);
    ED_CHECK(ed_g_count(M.as, ED_GI) == 3);
    for (k = 0; k < 3; k++)
        ED_CHECK(def_of(inst_n(k)) != inner || k < 2);
    ED_CHECK(ed_md_uses(&M, (int)inner) == 1);  /* inside the component */
    ed_md_undo(&M);
    dump(&d1);
    ED_CHECK_STR(d1.s, d0.s);
    ED_CHECK(valid_all());

    /* Make Unique on two of the three: one new definition for both */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, b, ED_SEL_SET);
    ed_md_sel_set(&M, ED_SK_INST, c, ED_SEL_ADD);
    ED_CHECK(ed_md_unique(&M) == ED_G_OK);
    ED_CHECK(def_of(b) == def_of(c) && def_of(b) != def_of(a));
    ED_CHECK(strcmp(ed_md_def_name(&M, (int)def_of(b)), "Component#2") == 0);
    ED_CHECK(ed_md_uses(&M, (int)def_of(a)) == 1);
    /* not a component: nothing to do */
    ed_md_sel_clear(&M);
    ED_CHECK(ed_md_unique(&M) == ED_G_SHORT);
    /* rename, undo, redo */
    dump(&d0);
    ED_CHECK(ed_md_rename(&M, (int)def_of(b), "  Peg\tleg  ") == ED_G_OK);
    ED_CHECK(strcmp(ed_md_def_name(&M, (int)def_of(b)), "Peg leg") == 0);
    ED_CHECK(ed_md_rename(&M, (int)def_of(b), "Peg leg") == ED_G_SHORT);
    ED_CHECK(ed_md_rename(&M, (int)def_of(b), "   ") == ED_G_SHORT);
    dump(&d1);
    ed_md_undo(&M);
    ED_CHECK(strcmp(ed_md_def_name(&M, (int)def_of(b)), "Component#2") == 0);
    ed_md_redo(&M);
    ED_CHECK(strcmp(ed_md_def_name(&M, (int)def_of(b)), "Peg leg") == 0);
    ED_CHECK(valid_all());

    /* the clipboard: pasted back here, the same definition; into
       another model, a new one with the name */
    ed_md_init(&clip);
    ed_md_init(&other);
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, a, ED_SEL_SET);
    ED_CHECK(ed_md_clip(&M, &clip) == 1);
    ed_md_begin(&M, "Paste");
    ED_CHECK(ed_md_paste(&M, &clip, &T, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ED_CHECK(ed_md_uses(&M, (int)def_of(a)) == 2);
    ed_md_begin(&other, "Paste");
    ED_CHECK(ed_md_paste(&other, &clip, &T, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&other));
    for (g = 1; !ed_g_alive(&other.s, ED_GI, g); g++)
        ;
    k = (int)ED_GIP(&other.s, g)->def;
    ED_CHECK(ed_md_is_comp(&other, k) &&
             strcmp(ed_md_def_name(&other, k), "Component#1") == 0);
    /* after File > New the clipboard's sets are copies again */
    ed_md_new(&M);
    ed_md_begin(&M, "Paste");
    ED_CHECK(ed_md_paste(&M, &clip, &T, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ED_CHECK(ed_g_count(&M.s, ED_GI) == 1 && M.nsets == 3);
    ED_CHECK(valid_all());
    ed_md_free(&clip);
    ed_md_free(&other);
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    done();
}

/* the Outliner's tree: a group with a group and a component in it,
   and the component's copy beside it */
static void t_outline(void)
{
    ed_orow *rows;
    ed_sbuf b;
    ed_m4 T;
    ed_h g, c;
    int n, k;

    setup();
    ed_sb_init(&b);
    box(10, 10, 10);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_component(&M, "Leg") == ED_G_OK);
    c = inst_n(0);
    ed_m4_translate(&T, P(20, 0, 0));
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, c, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);       /* Group { Leg, Leg } */
    g = inst_n(0);
    ed_m4_translate(&T, P(0, 40, 0));
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, g, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ed_md_sel_clear(&M);
    n = ed_ol_build(&M, &rows);
    ED_CHECK(n == 7);
    g = rows[1].path[0];        /* the first group (a copy may come
                                   first: freed handles come back) */
    ed_ol_text(&M, &rows[0], "Model", "Group", &b);
    ED_CHECK_STR(b.s, "Model");
    ed_ol_text(&M, &rows[1], "Model", "Group", &b);
    ED_CHECK_STR(b.s, "  Group");
    ed_ol_text(&M, &rows[2], "Model", "Group", &b);
    ED_CHECK_STR(b.s, "    <Leg>");
    ED_CHECK(rows[2].depth == 2 && rows[2].path[0] == g);
    ed_ol_text(&M, &rows[4], "Model", "Group", &b);
    ED_CHECK_STR(b.s, "  Group");
    ED_CHECK(ed_ol_current(&M, rows, n) == 0);
    /* a click on the second Leg: its group opens, it is selected */
    ed_ol_pick(&M, &rows[3], 0);
    ED_CHECK(M.npath == 1 && M.path[0] == g && M.nsel == 1);
    ED_CHECK(ed_md_sel(&M, ED_SK_INST, rows[3].path[1]));
    ED_CHECK(ed_ol_current(&M, rows, n) == 3);
    /* a double-click: it opens */
    ed_ol_pick(&M, &rows[3], 1);
    ED_CHECK(M.npath == 2 && M.nsel == 0);
    ED_CHECK(ed_ol_current(&M, rows, n) == 3);
    /* the model row: back to the top */
    ed_ol_pick(&M, &rows[0], 0);
    ED_CHECK(M.npath == 0 && M.nsel == 0);
    /* hidden */
    ED_GIP(&M.s, g)->fl |= ED_I_HIDDEN;
    ed_ol_text(&M, &rows[1], "Model", "Group", &b);
    ED_CHECK_STR(b.s, "  Group (hidden)");
    ED_GIP(&M.s, g)->fl &= ~ED_I_HIDDEN;
    for (k = 1; k < n; k++)
        ED_CHECK(rows[k].def > 0 && rows[k].def < M.nsets);
    ed_free(rows);
    ed_sb_free(&b);
    done();
}

/* Tags: new, assign, hide, rename, delete, each undone; the clipboard
   carries them by name; .etd keeps them */
static void t_tags(void)
{
    ed_model clip, other;
    ed_sbuf d0, d1, f;
    ed_etdinfo inf;
    ed_m4 T;
    ed_h a, b, lid, base;
    int k;

    setup();
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    ed_sb_init(&f);
    box(10, 10, 10);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    a = inst_n(0);
    ed_m4_translate(&T, P(20, 0, 0));
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, a, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    b = inst_n(0) == a ? inst_n(1) : inst_n(0);
    dump(&d0);
    lid = ed_md_tag_new(&M, "  Lid ");
    ED_CHECK(lid != 0 && strcmp(ed_md_tag_name(&M, lid), "Lid") == 0);
    ED_CHECK(ed_md_tag_new(&M, "Lid") == 0 && M.err[0] != '\0');
    base = ed_md_tag_new(&M, NULL);
    ED_CHECK(strcmp(ed_md_tag_name(&M, base), "Tag1") == 0);
    ED_CHECK(ed_md_tag_rename(&M, base, "Lid") == ED_G_FAIL);
    ED_CHECK(ed_md_tag_rename(&M, base, "Base") == ED_G_OK);
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, b, ED_SEL_SET);
    ED_CHECK(ed_md_tag_assign(&M, lid) == ED_G_OK);
    ED_CHECK(ed_md_tag_assign(&M, lid) == ED_G_SHORT);
    ED_CHECK(ED_GIP(M.as, b)->tag == lid && ed_md_tag_uses(&M, lid) == 1);
    /* a copy keeps it */
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, b, &T) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ED_CHECK(ed_md_tag_uses(&M, lid) == 2);
    /* hidden: not drawn, not picked, not selected, not exported */
    ED_CHECK(ed_md_tag_show(&M, lid, 0) == ED_G_OK);
    ED_CHECK(ed_md_tag_show(&M, lid, 0) == ED_G_SHORT);
    ED_CHECK(M.nsel == 0);
    ED_CHECK(ed_g_ihidden(&M.s, ED_GIP(M.as, b)));
    ED_CHECK(!ed_g_ihidden(&M.s, ED_GIP(M.as, a)));
    ED_CHECK(valid_all());
    /* saved and read again: the same */
    dump(&d1);
    ed_etd_write(&M, NULL, &f);
    ED_CHECK(strstr(f.s, "tag 1 hidden Lid\n") != NULL);
    ED_CHECK(strstr(f.s, "tag 2 shown Base\n") != NULL);
    ed_md_init(&other);
    ED_CHECK(ed_etd_read(&other, f.s, f.n, &inf));
    ED_CHECK(ed_md_tag_uses(&other, ed_md_tag_find(&other, "Lid")) == 2);
    ED_CHECK(ed_md_tag_hidden(&other, ed_md_tag_find(&other, "Lid")));
    ED_CHECK(ed_md_tag_find(&other, "Base") != 0);
    ed_md_free(&other);
    /* the clipboard: into another model, the tag by name */
    ED_CHECK(ed_md_tag_show(&M, lid, 1) == ED_G_OK);
    ed_md_init(&clip);
    ed_md_init(&other);
    ED_CHECK(ed_md_tag_new(&other, "Other") != 0);
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, b, ED_SEL_SET);
    ED_CHECK(ed_md_clip(&M, &clip) == 1);
    ed_md_begin(&other, "Paste");
    ED_CHECK(ed_md_paste(&other, &clip, &T, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&other));
    ED_CHECK(ed_md_tag_find(&other, "Lid") != 0 &&
             ed_md_tag_uses(&other, ed_md_tag_find(&other, "Lid")) == 1);
    ed_md_undo(&other);
    ED_CHECK(ed_md_tag_find(&other, "Lid") == 0);
    ed_md_free(&clip);
    ed_md_free(&other);
    /* Hide and Unhide All */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_INST, a, ED_SEL_SET);
    ED_CHECK(ed_md_hide(&M, 1) == ED_G_OK && M.nsel == 0);
    ED_CHECK(ed_g_ihidden(&M.s, ED_GIP(M.as, a)));
    ED_CHECK(ed_md_hide(&M, 1) == ED_G_SHORT);
    ED_CHECK(ed_md_hide(&M, 0) == ED_G_OK);
    ED_CHECK(!ed_g_ihidden(&M.s, ED_GIP(M.as, a)));
    ED_CHECK(ed_md_hide(&M, 0) == ED_G_SHORT);
    /* delete: its groups are untagged; undo brings it all back */
    ED_CHECK(ed_md_tag_delete(&M, lid) == ED_G_OK);
    ED_CHECK(ED_GIP(M.as, b)->tag == 0 && ed_md_tag_find(&M, "Lid") == 0);
    ed_md_undo(&M);
    ED_CHECK(ED_GIP(M.as, b)->tag == lid);
    /* undo it all (New Tag x2, Rename Tag, Tag, Copy, Hide Tag, Show
       Tag, Hide, Unhide All): as before */
    for (k = 0; k < 9; k++)
        ed_md_undo(&M);
    ED_CHECK(ed_md_tag_find(&M, "Lid") == 0 &&
             ed_md_tag_find(&M, "Base") == 0);
    dump(&d1);
    ED_CHECK_STR(d1.s, d0.s);
    ED_CHECK(valid_all());
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_sb_free(&f);
    done();
}

void t_group(void)
{
    t_basics();
    t_walk3();
    t_walk7();
    t_bed();
    t_comp();
    t_outline();
    t_tags();
}
