/*
 * t_mat.c - materials (doc/material.c): New, Edit, Delete; the Paint
 * Bucket's one face, joined faces and all faces; paint on groups,
 * through Explode; Reverse Faces; the clipboard; save and load.
 */
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "doc/model.h"
#include "doc/material.h"
#include "io/etd.h"
#include "io/export.h"

static ed_model M;

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

/* a 10 x 10 x 10 box at x0 */
static void box(double x0)
{
    ed_v3 q[4];
    ed_h f;

    q[0] = P(x0, 0, 0);
    q[1] = P(x0 + 10, 0, 0);
    q[2] = P(x0 + 10, 10, 0);
    q[3] = P(x0, 10, 0);
    ed_md_poly(&M, "Rectangle", q, 4, 1, NULL, NULL);
    for (f = (ed_h)ED_GN(M.as, ED_GF) - 1; !ed_g_alive(M.as, ED_GF, f); f--)
        ;
    ed_md_pushpull(&M, f, ED_GFP(M.as, f)->pl.n.z > 0 ? 10 : -10, 0, NULL,
                   NULL);
}

/* the face of the active set whose normal is n */
static ed_h face(double nx, double ny, double nz)
{
    ed_h f;
    ed_v3 n;

    for (f = 1; f < (ed_h)ED_GN(M.as, ED_GF); f++) {
        if (!ed_g_alive(M.as, ED_GF, f))
            continue;
        n = ED_GFP(M.as, f)->pl.n;
        if (ed_v3_dist(n, P(nx, ny, nz)) < 1e-6)
            return f;
    }
    return 0;
}

/* faces of set s with mat on that side */
static int with(ed_eset *s, ed_u32 mat, int back)
{
    ed_h f;
    int n = 0;
    ed_u32 w;

    for (f = 1; f < (ed_h)ED_GN(s, ED_GF); f++) {
        if (!ed_g_alive(s, ED_GF, f))
            continue;
        w = ED_GFP(s, f)->mat;
        if ((back ? ED_FM_BACK(w) : ED_FM_FRONT(w)) == mat)
            n++;
    }
    return n;
}

static ed_h one_inst(ed_eset *s)
{
    ed_h i, h = 0;

    for (i = 1; i < (ed_h)ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, i))
            h = i;
    return h;
}

static void m_list(void)
{
    ed_h r, g, x;

    ed_md_init(&M);
    M.checks = 2;
    r = ed_md_mat_new(&M, "  Red ", 0xCC0000UL);
    ED_CHECK(r != 0 && ed_md_mat_count(&M) == 1);
    ED_CHECK_STR(ed_md_mat_name(&M, r), "Red");
    ED_CHECK(ed_md_mat_rgb(&M, r, 0) == 0xCC0000UL &&
             ed_md_mat_rgb(&M, r, 1) == 0xCC0000UL);
    ED_CHECK(ed_md_mat_rgb(&M, 0, 0) == ED_MAT_FRONT &&
             ed_md_mat_rgb(&M, 0, 1) == ED_MAT_BACK);
    ED_CHECK(ed_md_mat_find(&M, "Red") == r);
    ED_CHECK_STR(ed_un_name(&M.un, 0), "New Material");
    /* a taken or empty name: MaterialN */
    g = ed_md_mat_new(&M, "Red", 0x00CC00UL);
    ED_CHECK(g != 0 && g != r);
    ED_CHECK_STR(ed_md_mat_name(&M, g), "Material1");
    x = ed_md_mat_new(&M, NULL, 0x0000CCUL);
    ED_CHECK_STR(ed_md_mat_name(&M, x), "Material2");
    /* Edit: a name another has is refused, with the reason */
    ED_CHECK(ed_md_mat_edit(&M, g, "Red", 0x00CC00UL) == ED_G_FAIL);
    ED_CHECK(M.err[0] != '\0');
    M.err[0] = '\0';
    ED_CHECK(ed_md_mat_edit(&M, g, "Green", 0x00AA00UL) == ED_G_OK);
    ED_CHECK_STR(ed_md_mat_name(&M, g), "Green");
    ED_CHECK(ed_md_mat_rgb(&M, g, 0) == 0x00AA00UL);
    ED_CHECK(ed_md_mat_edit(&M, g, "Green", 0x00AA00UL) == ED_G_SHORT);
    ED_CHECK(ed_md_undo(&M));
    ED_CHECK_STR(ed_md_mat_name(&M, g), "Material1");
    ED_CHECK(ed_md_redo(&M));
    /* Delete, undone */
    ED_CHECK(ed_md_mat_delete(&M, x) == ED_G_OK);
    ED_CHECK(ed_md_mat_count(&M) == 2 && !ed_g_matok(&M.s, x));
    ED_CHECK(ed_md_undo(&M) && ed_md_mat_count(&M) == 3);
    ED_CHECK(ed_md_undo(&M) && ed_md_undo(&M) && ed_md_undo(&M) &&
             ed_md_undo(&M) && ed_md_mat_count(&M) == 0);
    ed_md_free(&M);
}

static void m_paint(void)
{
    ed_h top, front, bot;
    ed_u32 red, blue, green;

    ed_md_init(&M);
    M.checks = 2;
    box(0);
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 6);
    top = face(0, 0, 1);
    front = face(0, -1, 0);
    bot = face(0, 0, -1);
    ED_CHECK(top && front && bot);
    /* one face, its front: the material is made in the same step */
    ED_CHECK(ed_md_paint(&M, top, 0, "Red", 0xCC0000UL, ED_PAINT_ONE) ==
             ED_G_OK);
    red = ed_md_mat_find(&M, "Red");
    ED_CHECK(red != 0 && ed_md_mat_at(&M, top, 0) == red &&
             ed_md_mat_at(&M, top, 1) == 0);
    ED_CHECK(ed_md_mat_uses(&M, red) == 1);
    ED_CHECK_STR(ed_un_name(&M.un, 0), "Paint");
    ED_CHECK(ed_md_paint(&M, top, 0, "Red", 0xCC0000UL, ED_PAINT_ONE) ==
             ED_G_SHORT);
    ED_CHECK(ed_md_undo(&M) && ed_md_mat_count(&M) == 0 &&
             ed_md_mat_at(&M, top, 0) == 0);
    ED_CHECK(ed_md_redo(&M) && ed_md_mat_at(&M, top, 0) == red);
    /* the back */
    ED_CHECK(ed_md_paint(&M, top, 1, "Red", 0, ED_PAINT_ONE) == ED_G_OK);
    ED_CHECK(ed_md_mat_at(&M, top, 1) == red);
    ED_CHECK(ed_md_mat_rgb(&M, red, 0) == 0xCC0000UL);  /* rgb unused */
    /* joined faces with the same material: the other 5 */
    ED_CHECK(ed_md_paint(&M, front, 0, "Blue", 0x0000CCUL,
                         ED_PAINT_CONNECTED) == ED_G_OK);
    blue = ed_md_mat_find(&M, "Blue");
    ED_CHECK(with(&M.s, blue, 0) == 5 && with(&M.s, red, 0) == 1);
    /* all faces with that material */
    ED_CHECK(ed_md_paint(&M, bot, 0, "Green", 0x00CC00UL, ED_PAINT_ALL) ==
             ED_G_OK);
    green = ed_md_mat_find(&M, "Green");
    ED_CHECK(with(&M.s, green, 0) == 5 && with(&M.s, blue, 0) == 0);
    ED_CHECK(ed_md_mat_uses(&M, blue) == 0);
    /* the selection: one click paints every selected face */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_FACE, top, ED_SEL_SET);
    ed_md_sel_set(&M, ED_SK_FACE, front, ED_SEL_ADD);
    ED_CHECK(ed_md_paint(&M, front, 0, NULL, 0, ED_PAINT_ONE) == ED_G_OK);
    ED_CHECK(ed_md_mat_at(&M, top, 0) == 0 &&
             ed_md_mat_at(&M, front, 0) == 0 &&
             ed_md_mat_at(&M, top, 1) == red);
    ED_CHECK(with(&M.s, 0, 0) == 2);
    /* Delete: what used it gets the default */
    ED_CHECK(ed_md_mat_delete(&M, green) == ED_G_OK);
    ED_CHECK(with(&M.s, 0, 0) == 6);
    ED_CHECK(ed_md_undo(&M) && with(&M.s, green, 0) == 4);
    /* Reverse Faces: the paint stays on its side of the surface */
    ed_md_sel_clear(&M);
    ed_md_sel_set(&M, ED_SK_FACE, top, ED_SEL_SET);
    ED_CHECK(ed_md_reverse_sel(&M) == ED_G_OK);
    ED_CHECK(ed_md_mat_at(&M, top, 0) == red &&
             ed_md_mat_at(&M, top, 1) == 0);
    ed_md_free(&M);
}

/* paint on a group shows on its faces with none; Explode keeps it */
static void m_group(void)
{
    ed_h g, top;
    ed_u32 red, blue;

    ed_md_init(&M);
    M.checks = 2;
    box(0);
    top = face(0, 0, 1);
    ed_md_paint(&M, top, 0, "Red", 0xCC0000UL, ED_PAINT_ONE);
    red = ed_md_mat_find(&M, "Red");
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    g = one_inst(&M.s);
    ED_CHECK(ed_md_paint_inst(&M, g, "Blue", 0x0000CCUL) == ED_G_OK);
    blue = ed_md_mat_find(&M, "Blue");
    ED_CHECK(ED_GIP(&M.s, g)->mat == blue);
    ED_CHECK(ed_md_mat_uses(&M, blue) == 1 && ed_md_mat_uses(&M, red) == 1);
    /* copied: the copy has it too */
    ed_md_begin(&M, "Copy");
    ED_CHECK(ed_md_inst_copy(&M, g, &M.iaxf) == ED_G_OK);
    ED_CHECK(ed_md_commit(&M));
    ED_CHECK(ed_md_mat_uses(&M, blue) == 2);
    ED_CHECK(ed_md_undo(&M));
    /* Explode: faces without paint take the group's on both sides */
    ED_CHECK(ed_md_explode(&M, g, NULL) == ED_G_OK);
    ED_CHECK(ed_g_count(&M.s, ED_GF) == 6);
    ED_CHECK(with(&M.s, blue, 0) == 5 && with(&M.s, blue, 1) == 6 &&
             with(&M.s, red, 0) == 1);
    ED_CHECK(ed_md_undo(&M) && ed_g_count(&M.s, ED_GF) == 0);
    ed_md_free(&M);
}

/* copies between models match materials by name */
static void m_clip(void)
{
    ed_model t, d;
    ed_h top;
    ed_u32 r;

    ed_md_init(&M);
    ed_md_init(&t);
    ed_md_init(&d);
    box(0);
    top = face(0, 0, 1);
    ed_md_paint(&M, top, 0, "Red", 0xCC0000UL, ED_PAINT_ONE);
    ed_md_paint(&M, top, 1, "Wood", 0xB4823CUL, ED_PAINT_ONE);
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_clip(&M, &t) > 0);
    ED_CHECK(ed_md_mat_count(&t) == 2);
    /* d has its own Red, another color: it keeps it; Wood is made */
    r = ed_md_mat_new(&d, "Red", 0x880000UL);
    ed_md_begin(&d, "Paste");
    ED_CHECK(ed_md_paste(&d, &t, &d.iaxf, NULL) == ED_G_OK);
    ED_CHECK(ed_md_commit(&d));
    ED_CHECK(ed_md_mat_count(&d) == 2);
    ED_CHECK(ed_md_mat_rgb(&d, r, 0) == 0x880000UL);
    ED_CHECK(with(&d.s, r, 0) == 1 &&
             with(&d.s, ed_md_mat_find(&d, "Wood"), 1) == 1);
    /* the clipboard's own faces are as they were */
    ED_CHECK(ed_md_mat_count(&t) == 2 &&
             with(&t.s, ed_md_mat_find(&t, "Red"), 0) == 1);
    ED_CHECK(ed_md_undo(&d) && ed_md_mat_count(&d) == 1);
    ed_md_free(&d);
    ed_md_free(&t);
    ed_md_free(&M);
}

/* save, load: the same materials, the same paint */
static void m_file(void)
{
    ed_model l;
    ed_etdinfo inf;
    ed_sbuf a, b;
    ed_h top, g;
    ed_u32 red;

    ed_md_init(&M);
    ed_md_init(&l);
    box(0);
    top = face(0, 0, 1);
    ed_md_mat_new(&M, "Unused", 0x123456UL);
    ed_md_paint(&M, top, 0, "Red", 0xCC0000UL, ED_PAINT_ONE);
    ed_md_paint(&M, face(0, -1, 0), 1, "Name with spaces", 0x00FF00UL,
                ED_PAINT_ONE);
    ed_md_sel_all(&M);
    ed_md_group(&M);
    g = one_inst(&M.s);
    ed_md_paint_inst(&M, g, "Blue", 0x0000CCUL);
    box(20);
    ed_md_paint(&M, face(0, 0, 1), 0, "Red", 0, ED_PAINT_ONE);
    ed_sb_init(&a);
    ed_sb_init(&b);
    ed_etd_write(&M, NULL, &a);
    ED_CHECK(strstr(a.s, "material ") != NULL);
    ED_CHECK(ed_etd_read(&l, a.s, strlen(a.s), &inf));
    ED_CHECK(inf.skipped == 0);
    ED_CHECK(ed_md_mat_count(&l) == 4);
    red = ed_md_mat_find(&l, "Red");
    ED_CHECK(red != 0 && ed_md_mat_rgb(&l, red, 0) == 0xCC0000UL);
    ED_CHECK(ed_md_mat_find(&l, "Name with spaces") != 0);
    ED_CHECK(ed_md_mat_uses(&l, red) == 2);
    ED_CHECK(ED_GIP(&l.s, one_inst(&l.s))->mat ==
             ed_md_mat_find(&l, "Blue"));
    ed_etd_write(&l, NULL, &b);
    ED_CHECK_STR(b.s, a.s);
    ed_sb_free(&a);
    ed_sb_free(&b);
    ed_md_free(&l);
    ed_md_free(&M);
}

/* text t is in b */
static int has(const ed_sbuf *b, const char *t)
{
    size_t i, n = strlen(t);

    for (i = 0; i + n <= b->n; i++)
        if (memcmp(b->s + i, t, n) == 0)
            return 1;
    return 0;
}

/* 3MF: painted faces' triangles carry their material (or their
   group's), the rest the default */
static void m_3mf(void)
{
    ed_xmesh x;
    ed_sbuf b;
    ed_h g;
    int i, nred = 0, nwood = 0, none = 0;

    ed_md_init(&M);
    box(0);
    ed_md_paint(&M, face(0, 0, 1), 0, "Red & <Hot>", 0xCC0000UL,
                ED_PAINT_ONE);
    box(20);
    ed_xm_build(&x, &M);
    ED_CHECK(x.nmc == 1 && x.mc[0] == 0xCC0000UL);
    for (i = 0; i < x.nt; i++)
        if (x.tc[i] == 0)
            nred++;
        else if (x.tc[i] < 0)
            none++;
    ED_CHECK(nred == 2 && none == 22);
    ed_xm_free(&x);
    /* both boxes as a group, painted Wood */
    ed_md_sel_all(&M);
    ED_CHECK(ed_md_group(&M) == ED_G_OK);
    g = one_inst(&M.s);
    ed_md_paint_inst(&M, g, "Wood", 0xB4823CUL);
    ed_xm_build(&x, &M);
    ED_CHECK(x.nmc == 2);
    for (i = 0; i < x.nt; i++)
        if (x.tc[i] >= 0 && x.mc[x.tc[i]] == 0xB4823CUL)
            nwood++;
    ED_CHECK(nwood == 22);              /* all but the red top */
    ed_sb_init(&b);
    ed_xm_3mf(&x, &b);
    ED_CHECK(has(&b, "<basematerials id=" ED_Q "2" ED_Q ">"));
    ED_CHECK(has(&b, "name=" ED_Q "Red &amp; &lt;Hot&gt;" ED_Q " "
                 "displaycolor=" ED_Q "#CC0000FF" ED_Q));
    ED_CHECK(has(&b, "pid=" ED_Q "2" ED_Q " pindex=" ED_Q "0" ED_Q));
    ED_CHECK(has(&b, "pid=" ED_Q "2" ED_Q " p1=" ED_Q "2" ED_Q));
    ed_sb_free(&b);
    ed_xm_free(&x);
    ed_md_free(&M);
}

void t_materials(void)
{
    m_list();
    m_paint();
    m_group();
    m_clip();
    m_file();
    m_3mf();
}
