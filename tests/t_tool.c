/* t_tool.c - the tools driven by synthetic events: the Phase 2 exit
   walkthroughs without a display. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "render/demoscn.h"
#include "render/testscn.h"
#include "tool/tool.h"

static ed_model M;
static ed_tctx C;
static ed_icache IC;
static ed_camera CAM;

static void setup(void)
{
    ed_md_init(&M);
    M.checks = 2;
    ed_inf_init(&IC);
    ed_cam_init(&CAM);
    CAM.dist = 200.0;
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

static void ev(const ed_tool *t, int type, int x, int y, int clicks)
{
    ed_tev e;

    e.type = type;
    e.x = x;
    e.y = y;
    e.mods = 0;
    e.clicks = clicks;
    t->event(&C, &e);
}

static void clickat(const ed_tool *t, int x, int y)
{
    ev(t, ED_TE_MOTION, x, y, 0);
    ev(t, ED_TE_PRESS, x, y, 1);
    ev(t, ED_TE_RELEASE, x, y, 1);
}

static int type(const ed_tool *t, const char *s)
{
    ed_vcb v;

    return ed_vcb_parse(s, M.units, &v) && t->vcb(&C, &v);
}

static void screen(ed_v3 p, int *x, int *y)
{
    double sx, sy;

    ed_cam_project(&CAM, p, &sx, &sy);
    *x = (int)(sx + 0.5);
    *y = (int)(sy + 0.5);
}

/* UX_SPEC 14, walkthrough 4: relative coordinates */
static void t_walk4(void)
{
    const ed_tool *t = &ed_tool_line;
    int x, y;

    setup();
    t->activate(&C);
    screen(ed_v3_make(0, 0, 0), &x, &y);
    clickat(t, x, y);                   /* the origin */
    ED_CHECK(type(t, "<30,0,0>"));
    ED_CHECK(type(t, "<0,15,0>"));
    ED_CHECK(type(t, "<-30,0,0>"));
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 0);
    clickat(t, x, y);                   /* back on the start point */
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 1);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 4);
    ED_CHECK(ed_g_near_vert(&M.s, ed_v3_make(30, 15, 0), 1e-9) != 0);
    ED_CHECK(C.hint == ED_HINT_LINE0);  /* the chain ended */
    ED_CHECK(!ed_g_validate(&M.s, NULL, 0));
    done();
}

static double edge_len(void)
{
    ed_h e;

    for (e = 1; !ed_g_alive(&M.s, ED_GE, e); e++)
        ;
    return ed_v3_dist(ed_g_pos(&M.s, ED_GEP(&M.s, e)->v[0]),
                      ed_g_pos(&M.s, ED_GEP(&M.s, e)->v[1]));
}

/* PLAN Phase 2: "25" or 1'6" after the first click: exactly that long */
static void t_typed(void)
{
    const ed_tool *t = &ed_tool_line;

    setup();
    t->activate(&C);
    clickat(t, 300, 400);
    ev(t, ED_TE_MOTION, 500, 380, 0);
    ED_CHECK(C.vcb[0] != '\0');         /* the length shows */
    ED_CHECK(type(t, "25"));
    ED_CHECK_NEAR(edge_len(), 25.0, 1e-9);
    t->cancel(&C);
    ed_md_new(&M);
    clickat(t, 300, 400);
    ev(t, ED_TE_MOTION, 380, 300, 0);
    ED_CHECK(type(t, "1'6" ED_Q));
    ED_CHECK_NEAR(edge_len(), 457.2, 1e-9);
    /* arrows lock an axis: the next point lies on blue */
    t->key(&C, ED_TK_UP);
    ev(t, ED_TE_MOTION, 600, 100, 0);
    ED_CHECK(type(t, "10"));
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 2);
    done();
}

static void t_select_erase(void)
{
    const ed_tool *l = &ed_tool_line, *s = &ed_tool_select;
    const ed_tool *er = &ed_tool_eraser;
    int x, y, x2, y2;

    setup();
    l->activate(&C);
    screen(ed_v3_make(0, 0, 0), &x, &y);
    clickat(l, x, y);
    type(l, "<40,0,0>");
    type(l, "<0,40,0>");
    type(l, "<-40,0,0>");
    type(l, "<0,-40,0>");
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 1);
    /* a click in the middle picks the face; a double click adds edges */
    s->activate(&C);
    screen(ed_v3_make(20, 20, 0), &x, &y);
    clickat(s, x, y);
    ED_CHECK(M.nsel == 1);
    ev(s, ED_TE_PRESS, x, y, 2);
    ev(s, ED_TE_RELEASE, x, y, 2);
    ED_CHECK(M.nsel == 5);
    clickat(s, 5, 5);                   /* empty space clears */
    ED_CHECK(M.nsel == 0);
    /* a window around everything: the screen box of all four corners */
    {
        int k, lo[2] = { 10000, 10000 }, hi[2] = { -10000, -10000 };

        for (k = 0; k < 4; k++) {
            screen(ed_v3_make(k & 1 ? 50 : -10, k & 2 ? 50 : -10, 0), &x2,
                   &y2);
            lo[0] = ED_MIN(lo[0], x2);
            lo[1] = ED_MIN(lo[1], y2);
            hi[0] = ED_MAX(hi[0], x2);
            hi[1] = ED_MAX(hi[1], y2);
        }
        ev(s, ED_TE_PRESS, lo[0], lo[1], 1);
        ev(s, ED_TE_MOTION, hi[0], hi[1], 0);
        ev(s, ED_TE_RELEASE, hi[0], hi[1], 1);
        ED_CHECK(M.nsel == 5);
        /* right to left is a crossing: a small box on one edge */
        screen(ed_v3_make(20, 0, 0), &x2, &y2);
        ev(s, ED_TE_PRESS, x2 + 3, y2 - 3, 1);
        ev(s, ED_TE_MOTION, x2 - 3, y2 + 3, 0);
        ev(s, ED_TE_RELEASE, x2 - 3, y2 + 3, 1);
        ED_CHECK(M.nsel == 2);          /* the edge and the face */
    }
    /* the eraser on an edge takes its face */
    er->activate(&C);
    screen(ed_v3_make(20, 0, 0), &x, &y);
    clickat(er, x, y);
    ED_CHECK(ed_g_count(&M.s, ED_GE) == 3 && ed_g_count(&M.s, ED_GF) == 0);
    ED_CHECK(ed_md_undo(&M) && ed_g_count(&M.s, ED_GF) == 1);
    done();
}

/* what Push/Pull shows, with the box's text and the hint */
static void push_state(ed_sbuf *b)
{
    ed_eset s;
    ed_v3 *p;
    int i;

    memset(&s, 0, sizeof s);
    ed_g_freeze(&s, M.as);
    for (i = 1; i < ED_GN(&s, ED_GV); i++)
        if (ed_g_alive(&s, ED_GV, (ed_h)i)) {   /* to 1 nm */
            p = &ED_GVP(&s, i)->p;
            p->x = floor(p->x * 1e6 + 0.5) / 1e6;
            p->y = floor(p->y * 1e6 + 0.5) / 1e6;
            p->z = floor(p->z * 1e6 + 0.5) / 1e6;
        }
    ed_g_dump(&s, b);
    ed_g_free(&s);
    ed_sb_printf(b, "%s hint %d\n", C.vcb, C.hint);
}

/* the same numbers on every machine */
static unsigned long seed;

static int rnd(int n)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (int)((seed >> 8) % (unsigned long)n);
}

/* The mouse drags a face along a path: at each point the model is what
   it is when the mouse comes there in one step. */
static void t_drag(const char *scene, int sd, int clicks)
{
    const ed_tool *t = &ed_tool_pushpull;
    ed_sbuf a[12], b;
    int x[13], y[13], i, k, f, bad = 0;

    setup();
    M.checks = 0;
    if (!ed_ts_build(&M.s, scene))
        ed_ds_build(&M, scene);
    seed = (unsigned long)sd;
    ed_cam_update(&CAM, 800, 600);
    for (f = 0; f < clicks; f++) {
        for (i = 0; i < 12; i++)
            ed_sb_init(&a[i]);
        x[0] = 150 + rnd(500);
        y[0] = 150 + rnd(350);
        for (i = 1; i < 13; i++) {
            x[i] = x[i - 1] + rnd(41) - 20;
            y[i] = y[i - 1] + rnd(61) - 30;
        }
        t->activate(&C);
        ev(t, ED_TE_PRESS, x[0], y[0], 1);
        for (i = 0; i < 12; i++) {
            ev(t, ED_TE_MOTION, x[i + 1], y[i + 1], 0);
            push_state(&a[i]);
        }
        t->cancel(&C);
        for (i = 0; i < 12; i++) {
            ev(t, ED_TE_PRESS, x[0], y[0], 1);
            ev(t, ED_TE_MOTION, x[i + 1], y[i + 1], 0);
            ed_sb_init(&b);
            push_state(&b);
            k = strcmp(a[i].s, b.s) != 0;
            bad += k;
            ed_sb_free(&b);
            t->cancel(&C);
        }
        /* and the click leaves it there */
        ev(t, ED_TE_PRESS, x[0], y[0], 1);
        ev(t, ED_TE_RELEASE, x[0], y[0], 1);
        for (i = 0; i < 12; i++)
            ev(t, ED_TE_MOTION, x[i + 1], y[i + 1], 0);
        ev(t, ED_TE_PRESS, x[12], y[12], 1);
        ed_sb_init(&b);
        push_state(&b);
        ED_CHECK(!M.un.open);
        ed_sb_free(&b);
        for (i = 0; i < 12; i++)
            ed_sb_free(&a[i]);
        if (f % 3 != 0)
            ed_md_undo(&M);
    }
    if (bad > 0)
        printf("  push in %s: %d wrong\n", scene, bad);
    ED_CHECK(bad == 0);
    done();
}

void t_tool(void)
{
    t_drag("cube", 1, 12);
    t_drag("stairs", 2, 8);
    t_walk4();
    t_typed();
    t_select_erase();
}
