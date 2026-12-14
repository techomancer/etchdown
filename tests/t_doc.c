/* t_doc.c - tests for the document: operations, undo, selection. */
#include <math.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "doc/model.h"

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static int line(ed_model *m, double x0, double y0, double x1, double y1)
{
    ed_gres r;

    return ed_md_line(m, P(x0, y0, 0), P(x1, y1, 0), NULL, &r);
}

static ed_h edge_at(ed_model *m, double x0, double y0, double x1, double y1)
{
    ed_h a = ed_g_near_vert(&m->s, P(x0, y0, 0), m->s.tol);
    ed_h b = ed_g_near_vert(&m->s, P(x1, y1, 0), m->s.tol);

    return a && b ? ed_g_edge_of(&m->s, a, b) : 0;
}

/* PLAN Phase 2: 100 operations undo and redo to an identical dump */
static void t_undo100(void)
{
    ed_model m;
    ed_sbuf d0, d1, d;
    int i, k, n, bad = 0;
    double x;
    ed_h e;

    ed_md_init(&m);
    m.checks = 2;                       /* validate everything */
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    ed_sb_init(&d);
    ed_g_dump(&m.s, &d0);
    for (i = 0; m.un.pos < 100 && i < 400; i++) {
        k = i % 10;
        x = 20.0 * k;
        if (i < 40) {                   /* ten squares */
            switch (i / 10) {
            case 0: line(&m, x, 0, x + 10, 0); break;
            case 1: line(&m, x + 10, 0, x + 10, 10); break;
            case 2: line(&m, x + 10, 10, x, 10); break;
            default: line(&m, x, 10, x, 0); break;
            }
        } else if (i < 50) {
            line(&m, x, 0, x + 10, 10);         /* diagonals */
        } else if (i < 60) {
            e = edge_at(&m, x, 0, x + 10, 10);  /* erase half of them */
            if (k % 2 == 0 && e != 0)
                ed_md_erase(&m, &e, 1);
            else
                line(&m, x + 2, 2, x + 2, 8);   /* loose edges */
        } else if (i < 70) {
            line(&m, x - 5, 5, x + 15, 5);      /* across, splitting */
        } else {
            line(&m, x + 3, 3 + (i % 3), x + 7, 3 + (i % 3));
        }
        if (ed_g_validate(&m.s, NULL, 0))
            bad++;
    }
    ED_CHECK(bad == 0);
    ED_CHECK(m.un.pos == 100);
    ED_CHECK(ed_g_count(&m.s, ED_GF) > 10);
    ed_g_dump(&m.s, &d1);
    for (n = 0; ed_md_undo(&m); n++)
        ;
    ED_CHECK(n == 100);
    ed_g_dump(&m.s, &d);
    ED_CHECK_STR(d.s, d0.s);
    for (n = 0; ed_md_redo(&m); n++)
        ;
    ED_CHECK(n == 100);
    ed_sb_clear(&d);
    ed_g_dump(&m.s, &d);
    ED_CHECK_STR(d.s, d1.s);
    ED_CHECK(!ed_g_validate(&m.s, NULL, 0));
    /* a new operation ends redo */
    ed_md_undo(&m);
    line(&m, 500, 0, 510, 0);
    ED_CHECK(!ed_md_redo(&m));
    ED_CHECK_STR(ed_un_name(&m.un, 0), "Line");
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_sb_free(&d);
    ed_md_free(&m);
}

static void t_select(void)
{
    ed_model m;
    ed_h e;

    ed_md_init(&m);
    line(&m, 0, 0, 10, 0);
    line(&m, 10, 0, 10, 10);
    line(&m, 10, 10, 0, 10);
    line(&m, 0, 10, 0, 0);
    ED_CHECK(ed_g_count(&m.s, ED_GF) == 1);
    e = edge_at(&m, 0, 0, 10, 0);
    ed_md_sel_set(&m, 0, e, ED_SEL_ADD);
    ED_CHECK(m.nsel == 1 && ed_md_sel(&m, 0, e));
    ed_md_sel_set(&m, 0, e, ED_SEL_TOGGLE);
    ED_CHECK(m.nsel == 0);
    ed_md_sel_all(&m);
    ED_CHECK(m.nsel == 5);              /* 4 edges and the face */
    ed_md_sel_clear(&m);
    /* Delete on a selected face keeps its edges */
    for (e = 1; !ed_g_alive(&m.s, ED_GF, e); e++)
        ;
    ed_md_sel_set(&m, 1, e, ED_SEL_ADD);
    ED_CHECK(m.nsel == 1);
    ed_md_erase_sel(&m);
    ED_CHECK(ed_g_count(&m.s, ED_GF) == 0 && ed_g_count(&m.s, ED_GE) == 4);
    ED_CHECK(m.nsel == 0);
    ED_CHECK(ed_md_undo(&m) && ed_g_count(&m.s, ED_GF) == 1);
    ED_CHECK_STR(ed_un_name(&m.un, 1), "Erase");
    ed_md_free(&m);
}

/* the one live instance in set s */
static ed_h one_inst(ed_eset *s)
{
    ed_h i, h = 0;

    for (i = 1; i < (ed_h)ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, i))
            h = i;
    return h;
}

/* The clipboard: a group inside a turned, moved group is copied in world
   coordinates; groups paste as sets of their own; Cut is one step. */
static void t_clip(void)
{
    ed_model m, t;
    ed_m4 R, T, M;
    ed_h g, p, in;
    int n;

    ed_md_init(&m);
    ed_md_init(&t);
    m.checks = 2;
    line(&m, 0, 0, 10, 0);
    line(&m, 10, 0, 10, 10);
    line(&m, 10, 10, 0, 10);
    line(&m, 0, 10, 0, 0);
    ed_md_sel_all(&m);
    ED_CHECK(ed_md_group(&m) == ED_G_OK);       /* the inner group */
    ED_CHECK(ed_md_group(&m) == ED_G_OK);       /* and one around it */
    ED_CHECK(m.nsets == 3);
    g = one_inst(&m.s);
    ed_m4_rotate(&R, P(0, 0, 1), 2.0 * atan(1.0));      /* 90 degrees */
    ed_m4_translate(&T, P(100, 0, 0));
    ed_m4_mul(&M, &T, &R);
    ed_md_begin(&m, "Move");
    ED_CHECK(ed_md_inst_xform(&m, g, &M) == ED_G_OK);
    ED_CHECK(ed_md_commit(&m));
    /* the group, pasted in place: new sets, the inner one too */
    ed_md_sel_set(&m, ED_SK_INST, g, ED_SEL_SET);
    ED_CHECK(ed_md_clip(&m, &t) == 1 && t.nsets == 3);
    ed_md_begin(&m, "Paste in Place");
    ED_CHECK(ed_md_paste(&m, &t, &m.iaxf, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&m));
    ED_CHECK(m.nsets == 5 && ed_g_count(&m.s, ED_GI) == 2);
    p = one_inst(&m.s);
    ED_CHECK(p != g && ED_GIP(&m.s, p)->def != ED_GIP(&m.s, g)->def);
    in = one_inst(m.sets[ED_GIP(&m.s, p)->def]);
    ED_CHECK(in != 0 && ED_GIP(m.sets[ED_GIP(&m.s, p)->def], in)->def !=
             ED_GIP(m.sets[ED_GIP(&m.s, g)->def],
                    one_inst(m.sets[ED_GIP(&m.s, g)->def]))->def);
    /* the square inside both groups, copied, pasted at the top: where
       the turned, moved groups show it */
    ED_CHECK(ed_md_enter(&m, g));
    ED_CHECK(ed_md_enter(&m, one_inst(m.as)));
    ed_md_sel_all(&m);
    ed_md_new(&t);
    n = ed_md_clip(&m, &t);
    ED_CHECK(n == 5);                           /* 4 edges, the face */
    ed_md_ctx_root(&m);
    ed_md_begin(&m, "Paste in Place");
    ED_CHECK(ed_md_paste(&m, &t, &m.iaxf, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&m));
    ED_CHECK(ed_g_count(&m.s, ED_GF) == 1 && ed_g_count(&m.s, ED_GE) == 4);
    ED_CHECK(ed_g_near_vert(&m.s, P(90, 10, 0), 1e-9) != 0);
    ED_CHECK(ed_g_near_vert(&m.s, P(100, 0, 0), 1e-9) != 0);
    /* placed by a translation: 50 mm up */
    ed_m4_translate(&T, P(0, 0, 50));
    ed_md_begin(&m, "Paste");
    ED_CHECK(ed_md_paste(&m, &t, &T, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&m));
    ED_CHECK(ed_g_count(&m.s, ED_GF) == 2);
    ED_CHECK(ed_g_near_vert(&m.s, P(90, 10, 50), 1e-9) != 0);
    /* Cut: one step, undone whole */
    ed_md_sel_all(&m);
    n = m.nsel;
    ed_md_new(&t);
    ED_CHECK(ed_md_clip(&m, &t) == n && n == 12);   /* 8 + 2 + 2 groups */
    ED_CHECK(ed_md_cut(&m) == ED_G_OK && ed_g_count(&m.s, ED_GE) == 0);
    ED_CHECK_STR(ed_un_name(&m.un, 0), "Cut");
    ED_CHECK(ed_md_undo(&m) && ed_g_count(&m.s, ED_GI) == 2 &&
             ed_g_count(&m.s, ED_GF) == 2);
    ed_md_free(&t);
    ed_md_free(&m);
}

void t_doc(void)
{
    t_undo100();
    t_select();
    t_clip();
}
