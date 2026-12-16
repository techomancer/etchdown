/*
 * fuzz.c - the kernel fuzzer (PLAN Phase 2, ARCHITECTURE 13).
 *
 *   edfuzz [-s seed] [-n ops] [-e ops-per-episode] [-S [-C] [-F]] [-G]
 *          [-v]
 *
 * Random operations the way a user would make them: lines between
 * points they would snap to (existing vertices, edge midpoints, grid
 * points on a few working planes), rectangles and circles on those
 * planes, push/pull of any face (sometimes with a new start face),
 * erasing edges and faces, the Solid Check's fixes, undo and redo.
 * After every operation the whole model must pass
 * ed_g_validate().  At the end of each episode, undo everything (the
 * dump must be empty again) and redo everything (the dump must come
 * back exactly).
 *
 * An operation the model refuses (ed_md_commit rolls it back because it
 * would break an invariant) is counted, not a failure: refusing is the
 * designed answer to sub-tolerance geometry.  Exit status 0 = no
 * validation failure.  A failure prints the seed and the operation
 * number, so "-s seed -n ops" replays it.  EDFUZZ_TRACE=op prints the
 * model before and after that op and saves it before in edfuzz.etd
 * (and, with -S -F, before Fix All in edfuzz2.etd).
 *
 * -S: solids.  Each episode starts with a closed box; then shapes drawn
 * inside faces, lines across faces, push/pull, undo and redo.  These
 * keep a solid a solid, so besides validation, every edge between two
 * faces must run opposite ways in them: no face turned inside out.
 * The Solid Check's check (geom/solid.c) counts the operations that
 * leave no solid all the same (a hole, an inner face); the episode ends
 * there.  -F: Fix All then, and go on if that made a solid again.  -C:
 * pushes with a new start face too (inner faces on purpose).
 *
 * -G: before each push, the same push on copies of the set, moved on
 * (ed_g_grip, ed_g_slide: what the tool does while the mouse drags) to a
 * few other distances: each must dump the same as a push made that far
 * in one go.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "doc/model.h"
#include "io/etd.h"
#include "geom/solid.h"
#include "geom/gops.h"

static ed_u32 rs;

static ed_u32 rnd(ed_u32 n)
{
    rs = rs * 1103515245u + 12345u;
    return ((rs >> 8) & 0xFFFFFFu) % n;
}

static int verbose;
static long trace;              /* EDFUZZ_TRACE=op: dump around that op */
static int tracing;

static int grips;               /* -G */
static long st_grip, st_slide, st_gbad;

/* the dump of s with its points on a grid of 1 nm: the last bits of a
   sum do not change their order */
static void grid_dump(ed_eset *s, ed_sbuf *b)
{
    ed_v3 *p;
    int i;

    for (i = 1; i < ED_GN(s, ED_GV); i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i)) {
            p = &ED_GVP(s, i)->p;
            p->x = floor(p->x * 1e6 + 0.5) / 1e6;
            p->y = floor(p->y * 1e6 + 0.5) / 1e6;
            p->z = floor(p->z * 1e6 + 0.5) / 1e6;
        }
    ed_g_dump(s, b);
}

/* Does moving a push on give what a new push gives? */
static void grip_check(ed_eset *s, ed_h f, double w, int newface)
{
    static ed_eset was, a, b, g0;
    static ed_ggrip g;
    static int init;
    static const ed_gopt *o = NULL;
    ed_jrnl j;
    ed_sbuf da, db;
    char msg[256];
    double d, hi;
    int k, rc, bad;

    if (!init) {
        ed_g_init(&was, 0.0);
        ed_g_init(&a, 0.0);
        ed_g_init(&b, 0.0);
        ed_g_init(&g0, 0.0);
        init = 1;
    }
    memset(&j, 0, sizeof j);
    ed_g_freeze(&was, s);
    ed_g_freeze(&a, s);
    ed_g_jopen(&a, &j);
    rc = ed_g_pushpull(&a, f, w, newface, o, NULL);
    if (rc == ED_G_OK && !ed_g_cut &&
        ed_g_grip(&was, &a, f, w, newface, &j, &g)) {
        st_grip++;
        hi = g.hi > 30.0 ? 30.0 : g.hi;
        for (k = 0; k < 4 && hi > g.lo; k++) {
            d = k == 0 ? g.lo : k == 1 ? hi :
                g.lo + (hi - g.lo) * rnd(1000) / 1000.0;
            d = w < 0.0 ? -d : d;
            st_slide++;
            ed_sb_init(&da);
            ed_sb_init(&db);
            bad = !ed_g_slide(&a, &g, d);
            if (!bad) {
                ed_g_freeze(&g0, &a);
                grid_dump(&g0, &da);
            }
            ed_g_freeze(&b, &was);
            rc = ed_g_pushpull(&b, f, d, newface, o, NULL);
            grid_dump(&b, &db);
            if (bad || rc != ED_G_OK || ed_g_cut ||
                strcmp(da.s, db.s) != 0 ||
                (ed_g_validate(&a, msg, (int)sizeof msg) &&
                 !ed_g_validate(&b, msg, (int)sizeof msg))) {
                if (st_gbad++ < 10) {
                    printf("grip: F%u%s from %g to %g (%g .. %g): %s\n",
                           (unsigned)f, newface ? " Ctrl" : "", w, d, g.lo,
                           g.hi, bad ? "no slide" : rc != ED_G_OK ?
                           "the push fails" : ed_g_cut ? "the push is cut" :
                           strcmp(da.s, db.s) != 0 ? "other geometry" : msg);
                    if (getenv("EDFUZZ_GRIP") != NULL &&
                        atol(getenv("EDFUZZ_GRIP")) == st_gbad) {
                        FILE *x = fopen("grip.txt", "w");
                        ed_sbuf dw;

                        ed_sb_init(&dw);
                        ed_g_dump(&was, &dw);
                        fprintf(x, "WAS\n%s\nSLID\n%s\nPUSHED\n%s\n", dw.s,
                                da.s, db.s);
                        ed_sb_free(&dw);
                        fclose(x);
                    }
                }
            }
            ed_sb_free(&da);
            ed_sb_free(&db);
        }
    }
    ed_g_gripfree(&g);
    ed_g_jclose(&a);
    ed_g_jfree(&j);
}

static int pick_live(ed_eset *s, int kind, ed_h *out)
{
    int n = ed_g_count(s, kind), k, h;

    if (n == 0)
        return 0;
    k = (int)rnd((ed_u32)n);
    for (h = 1; h < ED_GN(s, kind); h++)
        if (ed_g_alive(s, kind, (ed_h)h) && k-- == 0) {
            *out = (ed_h)h;
            return 1;
        }
    return 0;
}

/* a point a user might click: a vertex, a midpoint, or a grid point on
   the working plane */
static ed_v3 point(ed_eset *s, int plane)
{
    ed_h h;
    ed_v3 a, b;
    double g[3];
    int r = (int)rnd(10);

    if (r < 3 && pick_live(s, ED_GV, &h))
        return ed_g_pos(s, h);
    if (r < 5 && pick_live(s, ED_GE, &h)) {
        a = ed_g_pos(s, ED_GEP(s, h)->v[0]);
        b = ed_g_pos(s, ED_GEP(s, h)->v[1]);
        return ed_v3_lerp(a, b, 0.5);
    }
    g[0] = (double)rnd(9);
    g[1] = (double)rnd(9);
    g[2] = (double)rnd(9);
    switch (plane) {
    case 0: g[2] = 0.0; break;          /* the ground */
    case 1: g[2] = 4.0; break;          /* a raised floor */
    case 2: g[0] = 0.0; break;          /* walls */
    case 3: g[1] = 0.0; break;
    default: break;                     /* anywhere */
    }
    return ed_v3_make(g[0], g[1], g[2]);
}

typedef struct {
    long ops, lines, erases, kfaces, undos, redos, refused, faces;
    long episodes, maxe, capped, shapes, pushes, moves, copies, groups;
    long gridmiss;              /* the validator's grid missed a fault */
    long inside_out, fixes, nonsolid, repaired, why[ED_SI_KINDS + 1];
} stats;

static void solid_summary(const stats *st)
{
    printf("edfuzz: %ld ops left no solid (first issue: %ld stray, "
           "%ld hole, %ld inner, %ld flap, %ld reversed, %ld shared, %ld "
           "twisted, %ld crossing); Fix All made %ld solid again (-F)\n",
           st->nonsolid, st->why[ED_SI_STRAY], st->why[ED_SI_HOLE],
           st->why[ED_SI_INNER], st->why[ED_SI_FLAP],
           st->why[ED_SI_REVERSED], st->why[ED_SI_SHARED],
           st->why[ED_SI_TWIST], st->why[ED_SI_CROSS], st->repaired);
}

/* Edges of s where exactly two faces meet and both run the edge the
   same way: one face is inside out against the other. */
static int misoriented(ed_eset *s)
{
    const ed_gedge *e;
    ed_h c1, c2;
    int i, n = 0;

    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE) || (c1 = e->c) == 0 ||
            (c2 = ED_GCP(s, c1)->rn) == c1 || ED_GCP(s, c2)->rn != c1)
            continue;
        if ((ED_GCP(s, c1)->fl & ED_C_REV) == (ED_GCP(s, c2)->fl & ED_C_REV))
            n++;
    }
    return n;
}

static int solid_ctrl;          /* -S with Ctrl pushes (inner faces) */
static int solid_fix;           /* -S -F: Fix All when one is not solid */

/* -S: an operation that keeps a solid a solid; *k is its kind */
static int solid_op(ed_model *m, int *k)
{
    ed_eset *s = &m->s;
    ed_h f, c0, c;
    ed_v3 q, p[24], a, b, nn;
    ed_hvec vv;
    ed_gcurve u;
    ed_gres r;
    int i, j, n, rc = ED_G_OK;
    double rad, w, h;

    *k = (int)rnd(100);
    if (*k < 25) {                      /* a shape inside a face */
        if (!pick_live(s, ED_GF, &f) || !ed_g_fsample(s, f, &q))
            return ED_G_OK;
        nn = ED_GFP(s, f)->pl.n;
        a = ed_v3_norm(ed_v3_cross(nn, fabs(nn.z) < 0.9 ?
                                   ed_v3_make(0, 0, 1) : ed_v3_make(1, 0, 0)));
        b = ed_v3_cross(nn, a);
        n = rnd(2) ? 4 : 3 + (int)rnd(22);
        rad = 0.25 + 0.25 * rnd(8);
        w = 0.25 + 0.25 * rnd(8);
        h = 0.25 + 0.25 * rnd(8);
        for (i = 0; i < n; i++) {
            if (n == 4)
                p[i] = ed_v3_add(q, ed_v3_add(
                    ed_v3_scale(a, i == 1 || i == 2 ? w : -w),
                    ed_v3_scale(b, i >= 2 ? h : -h)));
            else
                p[i] = ed_v3_add(q, ed_v3_add(
                    ed_v3_scale(a, rad * cos(2.0 * ED_PI * i / n)),
                    ed_v3_scale(b, rad * sin(2.0 * ED_PI * i / n))));
            if (!ed_g_fhas(s, f, p[i]))
                return ED_G_OK;         /* it would stick out */
        }
        memset(&u, 0, sizeof u);
        u.c = q;
        u.n = nn;
        u.x = a;
        u.r = rad;
        u.a = 2.0 * ED_PI;
        u.kind = ED_CU_CIRCLE;
        u.nseg = n;
        rc = ed_md_poly(m, n == 4 ? "Rectangle" : "Circle", p, n, 1,
                        n == 4 ? NULL : &u, NULL);
    } else if (*k < 35) {               /* a line across a face */
        if (!pick_live(s, ED_GF, &f))
            return ED_G_OK;
        memset(&vv, 0, sizeof vv);
        c0 = c = ED_GLP(s, ED_GFP(s, f)->l)->c;
        do {
            ed_hv_push(&vv, ed_g_cfrom(s, c));
            c = ED_GCP(s, c)->n;
        } while (c != c0);
        n = vv.n;
        i = (int)rnd((ed_u32)n);
        j = (i + 2 + (int)rnd((ed_u32)(n > 3 ? n - 3 : 1))) % n;
        a = ed_g_pos(s, vv.a[i]);
        b = ed_g_pos(s, vv.a[j]);
        ed_hv_free(&vv);
        if (n < 4 || !ed_g_fhas(s, f, ed_v3_lerp(a, b, 0.25)) ||
            !ed_g_fhas(s, f, ed_v3_lerp(a, b, 0.5)) ||
            !ed_g_fhas(s, f, ed_v3_lerp(a, b, 0.75)))
            return ED_G_OK;
        rc = ed_md_line(m, a, b, NULL, &r);
    } else if (*k < 75) {               /* push/pull */
        if (pick_live(s, ED_GF, &f)) {
            w = 0.5 * ((int)rnd(17) - 8);
            i = solid_ctrl && rnd(10) == 0;
            if (tracing)
                printf("push F%u by %g%s\n", (unsigned)f, w,
                       i ? " with Ctrl" : "");
            if (grips)
                grip_check(s, f, w, i);
            rc = ed_md_pushpull(m, f, w, i, NULL, NULL);
            if (tracing && ed_g_cut)
                printf("  cut to %g\n", ed_g_cutdist);
        }
    } else if (*k < 93) {
        if (m->un.pos > 2)              /* keep the box */
            ed_md_undo(m);
    } else {
        ed_md_redo(m);
    }
    return rc;
}

static long st_follow;                  /* Follow Me tries */
static ed_model clip;                   /* the clipboard */
static int clip_init;

/* make a group or a component of a random face (and its edges) or
   group, explode one, move or copy one, copy and paste one, make one
   unique or rename it */
static int group_op(ed_model *m)
{
    static const char *const names[3] = { "Peg", "Leg#3", "Box" };
    ed_h h;
    ed_m4 M, T;
    int r = (int)rnd(9), rc = ED_G_OK;

    if (r == 8) {               /* Follow Me: a face along another's
                                   outline, or a part of it */
        ed_h f, g, l, c0, c;
        ed_hvec p;
        int n;

        if (!pick_live(m->as, ED_GF, &f) || !pick_live(m->as, ED_GF, &g) ||
            f == g)
            return ED_G_OK;
        memset(&p, 0, sizeof p);
        l = ED_GFP(m->as, g)->l;
        c0 = c = ED_GLP(m->as, l)->c;
        do {
            ed_hv_push(&p, ED_GCP(m->as, c)->e);
            c = ED_GCP(m->as, c)->n;
        } while (c != c0);
        n = rnd(2) ? p.n : 1 + (int)rnd((unsigned)p.n);
        rc = ed_md_follow(m, f, p.a, n > p.n ? p.n : n);
        ed_hv_free(&p);
        st_follow++;
        return rc;
    }

    if (r == 7) {               /* tags; Hide, Unhide All */
        ed_h t = 0;

        for (h = 1; h < (ed_h)ED_GN(&m->s, ED_GT); h++)
            if (ed_g_alive(&m->s, ED_GT, h) && (t == 0 || rnd(2)))
                t = h;
        ed_md_sel_clear(m);
        if (pick_live(m->as, ED_GI, &h))
            ed_md_sel_set(m, ED_SK_INST, h, ED_SEL_ADD);
        switch (rnd(t != 0 ? 7 : 3)) {
        case 0:
            rc = ed_md_tag_new(m, rnd(2) ? NULL : names[rnd(3)]) != 0 ?
                 ED_G_OK : ED_G_SHORT;
            break;
        case 1:
            rc = ed_md_hide(m, 1);
            break;
        case 2:
            rc = ed_md_hide(m, 0);
            break;
        case 3:
            rc = ed_md_tag_assign(m, rnd(4) ? t : 0);
            break;
        case 4:
            rc = ed_md_tag_show(m, t, (int)rnd(2));
            break;
        case 5:
            rc = ed_md_tag_rename(m, t, names[rnd(3)]);
            break;
        default:
            rc = ed_md_tag_delete(m, t);
            break;
        }
        /* FAIL here is a refusal (a name taken): the checks after each
           step find what is wrong */
        ED_UNUSED(rc);
        m->err[0] = '\0';
        ed_md_sel_clear(m);
        return ED_G_OK;
    }
    if (r >= 5 && pick_live(m->as, ED_GI, &h)) {
        ed_md_sel_clear(m);
        ed_md_sel_set(m, ED_SK_INST, h, ED_SEL_ADD);
        if (r == 5 && rnd(2) == 0)
            rc = ed_md_component(m, rnd(2) ? NULL : names[rnd(3)]);
        else if (r == 5)
            rc = ed_md_unique(m);
        else
            rc = ed_md_rename(m, (int)ED_GIP(m->as, h)->def, names[rnd(3)]);
        ed_md_sel_clear(m);
        return rc == ED_G_SHORT ? ED_G_OK : rc;
    }
    if (r == 5 && pick_live(m->as, ED_GF, &h)) {
        ed_md_sel_clear(m);
        ed_md_sel_set(m, ED_SK_FACE, h, ED_SEL_ADD);
        rc = ed_md_component(m, NULL);
        ed_md_sel_clear(m);
        return rc;
    }

    if (r == 4) {               /* a face or a group copied, pasted near */
        if (!clip_init) {
            ed_md_init(&clip);
            clip_init = 1;
        }
        ed_md_sel_clear(m);
        if (rnd(2) == 0 && pick_live(m->as, ED_GF, &h))
            ed_md_sel_set(m, ED_SK_FACE, h, ED_SEL_ADD);
        else if (pick_live(m->as, ED_GI, &h))
            ed_md_sel_set(m, ED_SK_INST, h, ED_SEL_ADD);
        ed_md_new(&clip);
        if (ed_md_clip(m, &clip) > 0) {
            ed_m4_translate(&T, ed_v3_make((double)rnd(9) - 4.0,
                                           (double)rnd(9) - 4.0, 0.0));
            ed_m4_mul(&M, &T, &m->iaxf);
            ed_md_begin(m, "Paste");
            rc = ed_md_paste(m, &clip, &M, NULL);
            if (rc == ED_G_OK)
                rc = ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
            else
                ed_md_abort(m);
        }
        ed_md_sel_clear(m);
        return rc;
    }

    if (r == 0 && pick_live(m->as, ED_GF, &h)) {
        ed_md_sel_clear(m);
        ed_md_sel_set(m, ED_SK_FACE, h, ED_SEL_ADD);
        rc = ed_md_group(m);
    } else if (r == 1 && pick_live(m->as, ED_GI, &h)) {
        rc = ed_md_explode(m, h, NULL);
    } else if (pick_live(m->as, ED_GI, &h)) {
        ed_m4_translate(&M, ed_v3_make((double)rnd(9) - 4.0,
                                       (double)rnd(9) - 4.0, 0.0));
        ed_md_begin(m, r == 2 ? "Move" : "Copy");
        rc = r == 2 ? ed_md_inst_xform(m, h, &M) : ed_md_inst_copy(m, h, &M);
        if (rc == ED_G_OK)
            rc = ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
        else
            ed_md_abort(m);
    }
    ed_md_sel_clear(m);
    return rc;
}

/* a face's vertices and outline edges */
static void outline(ed_eset *s, ed_h f, ed_hvec *v, ed_hvec *e)
{
    ed_h l, c0, c;

    for (l = ED_GFP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
        c0 = c = ED_GLP(s, l)->c;
        do {
            if (!ed_hv_has(e, ED_GCP(s, c)->e))
                ed_hv_push(e, ED_GCP(s, c)->e);
            if (!ed_hv_has(v, ed_g_cfrom(s, c)))
                ed_hv_push(v, ed_g_cfrom(s, c));
            c = ED_GCP(s, c)->n;
        } while (c != c0);
    }
}

/* raw handles, for tracing */
static void raw(ed_eset *s)
{
    int i;
    ed_h c0, c, l;

    for (i = 1; i < ED_GN(s, ED_GV); i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i))
            printf("V%d %g %g %g\n", i, ED_GVP(s, i)->p.x, ED_GVP(s, i)->p.y,
                   ED_GVP(s, i)->p.z);
    for (i = 1; i < ED_GN(s, ED_GE); i++)
        if (ed_g_alive(s, ED_GE, (ed_h)i))
            printf("E%d %u %u nf%d\n", i, (unsigned)ED_GEP(s, i)->v[0],
                   (unsigned)ED_GEP(s, i)->v[1], ed_g_nfaces(s, (ed_h)i));
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        printf("F%d n %g %g %g:", i, ED_GFP(s, i)->pl.n.x,
               ED_GFP(s, i)->pl.n.y, ED_GFP(s, i)->pl.n.z);
        for (l = ED_GFP(s, i)->l; l != 0; l = ED_GLP(s, l)->n) {
            c0 = c = ED_GLP(s, l)->c;
            printf(" [");
            do {
                printf(" %u", (unsigned)ed_g_cfrom(s, c));
                c = ED_GCP(s, c)->n;
            } while (c != c0);
            printf(" ]");
        }
        printf("\n");
    }
}

/* a random move, quarter turn or scale of a face, an edge or everything */
static int xform(ed_model *m, int copy)
{
    ed_hvec v, e;
    ed_m4 M, A, B;
    ed_h h = 0, f = 0;
    ed_v3 d, c;
    int i, r = (int)rnd(4), rc;

    memset(&v, 0, sizeof v);
    memset(&e, 0, sizeof e);
    if (r == 0 && pick_live(&m->s, ED_GF, &f)) {
        outline(&m->s, f, &v, &e);
    } else if (r == 1 && pick_live(&m->s, ED_GE, &h)) {
        ed_hv_push(&e, h);
        ed_hv_push(&v, ED_GEP(&m->s, h)->v[0]);
        ed_hv_push(&v, ED_GEP(&m->s, h)->v[1]);
    } else if (r == 2 && pick_live(&m->s, ED_GV, &h)) {
        ed_hv_push(&v, h);              /* one corner: auto-fold */
    } else {
        for (i = 1; i < ED_GN(&m->s, ED_GV); i++)
            if (ed_g_alive(&m->s, ED_GV, (ed_h)i))
                ed_hv_push(&v, (ed_h)i);
        for (i = 1; i < ED_GN(&m->s, ED_GE); i++)
            if (ed_g_alive(&m->s, ED_GE, (ed_h)i))
                ed_hv_push(&e, (ed_h)i);
    }
    if (v.n == 0) {
        ed_hv_free(&v);
        ed_hv_free(&e);
        return ED_G_OK;
    }
    r = (int)rnd(4);
    if (r == 3) {                       /* scale about a vertex */
        c = ed_g_pos(&m->s, v.a[0]);
        ed_m4_translate(&A, c);
        ed_m4_scale(&M, ed_v3_make(0.5 * (1 + rnd(4)), 0.5 * (1 + rnd(4)),
                                   rnd(2) ? 1.0 : 2.0));
        ed_m4_mul(&B, &A, &M);
        ed_m4_translate(&A, ed_v3_scale(c, -1.0));
        ed_m4_mul(&M, &B, &A);
    } else if (r == 0) {
        c = ed_g_pos(&m->s, v.a[0]);
        ed_m4_translate(&A, c);
        ed_m4_rotate(&M, ed_v3_make(rnd(2), 0, 1), ED_PI / 2.0);
        ed_m4_mul(&B, &A, &M);
        ed_m4_translate(&A, ed_v3_scale(c, -1.0));
        ed_m4_mul(&M, &B, &A);
    } else {
        d = ed_v3_make((double)rnd(9) - 4.0, (double)rnd(9) - 4.0,
                       (double)rnd(5) - 2.0);
        ed_m4_translate(&M, d);
    }
    if (tracing) {
        printf("xform copy %d: %d vertices:", copy, v.n);
        for (i = 0; i < v.n; i++)
            printf(" %u", (unsigned)v.a[i]);
        printf("\nM:");
        for (i = 0; i < 12; i++)
            printf(" %g", M.m[i / 4][i % 4]);
        printf("\n");
    }
    if (copy)
        rc = ed_md_copy(m, "Copy", e.a, e.n, f ? &f : NULL, f ? 1 : 0, &M,
                        NULL);
    else
        rc = ed_md_xform(m, "Move", v.a, v.n, &M);
    ed_hv_free(&v);
    ed_hv_free(&e);
    return rc;
}

/* a rectangle or a circle on one of the working planes */
static int shape(ed_model *m, int plane)
{
    ed_v3 q[24], c, a, b;
    ed_gcurve u;
    int i, n, ax;
    double r, x, y, w, h;

    ax = plane == 2 ? 0 : (plane == 3 ? 1 : 2);
    c = point(&m->s, plane < 4 ? plane : 0);
    a = ed_v3_make(ax == 1 || ax == 2, ax == 0, 0.0);   /* in the plane */
    b = ed_v3_make(0.0, ax == 2, ax != 2);
    if (rnd(2)) {
        w = 1.0 + rnd(6);
        h = 1.0 + rnd(6);
        q[0] = c;
        q[1] = ed_v3_add(c, ed_v3_scale(a, w));
        q[2] = ed_v3_add(q[1], ed_v3_scale(b, h));
        q[3] = ed_v3_add(c, ed_v3_scale(b, h));
        return ed_md_poly(m, "Rectangle", q, 4, 1, NULL, NULL);
    }
    n = 3 + (int)rnd(22);
    r = 0.5 + 0.5 * rnd(8);
    for (i = 0; i < n; i++) {
        x = r * cos(2.0 * ED_PI * i / n);
        y = r * sin(2.0 * ED_PI * i / n);
        q[i] = ed_v3_add(c, ed_v3_add(ed_v3_scale(a, x), ed_v3_scale(b, y)));
    }
    memset(&u, 0, sizeof u);
    u.c = c;
    u.n = ed_v3_cross(a, b);
    u.x = a;
    u.r = r;
    u.a = 2.0 * ED_PI;
    u.kind = ED_CU_CIRCLE;
    u.nseg = n;
    return ed_md_poly(m, "Circle", q, n, 1, &u, NULL);
}

/* the sets from the model down, as the file writes them */
static int used_sets(ed_model *m, int *order)
{
    char *seen = (char *)ed_calloc((size_t)m->nsets, 1);
    ed_eset *s;
    int no = 0, k, i, d;

    order[no++] = 0;
    seen[0] = 1;
    for (k = 0; k < no; k++) {
        s = order[k] == 0 ? &m->s : m->sets[order[k]];
        for (i = 1; i < ED_GN(s, ED_GI); i++) {
            if (!ed_g_alive(s, ED_GI, (ed_h)i))
                continue;
            d = (int)ED_GIP(s, i)->def;
            if (d > 0 && d < m->nsets && !seen[d]) {
                seen[d] = 1;
                order[no++] = d;
            }
        }
    }
    ed_free(seen);
    return no;
}

static int lcmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* every used set's dump, in that order, without the set numbers of the
   instances (the file renumbers them), the instances sorted again */
static void model_dump(ed_model *m, ed_sbuf *b)
{
    int *order = (int *)ed_malloc((size_t)m->nsets * sizeof(int));
    int no = used_sets(m, order), k, skip = 0, ni = 0, j;
    char **il = NULL, *p, *q;
    ed_sbuf t;

    for (k = 0; k < no; k++) {
        ed_sb_init(&t);
        ed_g_dump(order[k] == 0 ? &m->s : m->sets[order[k]], &t);
        ed_sb_printf(b, "set\n");
        for (p = t.s; *p != '\0'; p = q + 1) {
            q = strchr(p, '\n');
            *q = '\0';
            if (skip > 0) {
                il[ni++] = p + strcspn(p, " ");
                if (--skip == 0) {
                    qsort(il, (size_t)ni, sizeof(char *), lcmp);
                    for (j = 0; j < ni; j++)
                        ed_sb_printf(b, "%s\n", il[j]);
                    ed_free(il);
                }
                continue;
            }
            if (p[0] == 'i' && p[1] == ' ') {
                skip = atoi(p + 2);
                il = (char **)ed_malloc((size_t)(skip + 1) * sizeof(char *));
                ni = 0;
            }
            ed_sb_printf(b, "%s\n", p);
        }
        ed_sb_free(&t);
    }
    ed_free(order);
}

static int roundtrip(ed_model *m, char *msg, size_t n)
{
    static ed_model m2;
    static int init;
    ed_sbuf a, b, d1, d2;
    ed_etdinfo inf;
    int ok;

    if (!init) {
        ed_md_init(&m2);
        init = 1;
    }
    ed_sb_init(&a);
    ed_sb_init(&b);
    ed_sb_init(&d1);
    ed_sb_init(&d2);
    ed_etd_write(m, NULL, &a);
    ok = ed_etd_read(&m2, a.s, a.n, &inf);
    if (!ok) {
        ed_snprintf(msg, n, "line %d: %s", inf.line, inf.err);
    } else {
        ed_etd_write(&m2, NULL, &b);
        model_dump(m, &d1);
        model_dump(&m2, &d2);
        ok = strcmp(a.s, b.s) == 0 && strcmp(d1.s, d2.s) == 0;
        if (!ok) {
            const char *x = strcmp(a.s, b.s) ? a.s : d1.s;
            const char *y = strcmp(a.s, b.s) ? b.s : d2.s;
            size_t i, l;

            for (i = 0, l = 0; x[i] == y[i]; i++)
                if (x[i] == '\n')
                    l = i + 1;
            ed_snprintf(msg, n, "%s differs:\n  %.70s\n  %.70s",
                        x == a.s ? "the file saved again" : "the dump",
                        x + l, y + l);
        }
    }
    ed_sb_free(&a);
    ed_sb_free(&b);
    ed_sb_free(&d1);
    ed_sb_free(&d2);
    return ok;
}

int main(int argc, char **argv)
{
    ed_model m;
    ed_sbuf d0, d1, d;
    ed_gres r;
    ed_h h;
    stats st;
    char msg[256];
    long nops = 100000, epl = 60, i, opno = 0, seed = 1;
    int k, plane, rc, solids = 0, endep = 0;
    ed_v3 q4[4];

    if (getenv("EDFUZZ_TRACE") != NULL)
        trace = atol(getenv("EDFUZZ_TRACE"));
    for (k = 1; k < argc; k++) {
        if (strcmp(argv[k], "-s") == 0 && k + 1 < argc)
            seed = atol(argv[++k]);
        else if (strcmp(argv[k], "-n") == 0 && k + 1 < argc)
            nops = atol(argv[++k]);
        else if (strcmp(argv[k], "-e") == 0 && k + 1 < argc)
            epl = atol(argv[++k]);
        else if (strcmp(argv[k], "-v") == 0)
            verbose = 1;
        else if (strcmp(argv[k], "-S") == 0)
            solids = 1;
        else if (strcmp(argv[k], "-C") == 0)
            solid_ctrl = 1;
        else if (strcmp(argv[k], "-F") == 0)
            solid_fix = 1;
        else if (strcmp(argv[k], "-G") == 0)
            grips = 1;
        else {
            fprintf(stderr, "usage: edfuzz [-s seed] [-n ops] [-e ops] "
                    "[-S [-C] [-F]] [-G] [-v]\n");
            return 2;
        }
    }
    rs = (ed_u32)seed;
    memset(&st, 0, sizeof st);
    ed_md_init(&m);
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    ed_sb_init(&d);
    ed_g_dump(&m.s, &d0);

    while (opno < nops) {
        ed_md_new(&m);
        st.episodes++;
        if (solids) {                   /* an 8 mm box */
            q4[0] = ed_v3_make(0, 0, 0);
            q4[1] = ed_v3_make(8, 0, 0);
            q4[2] = ed_v3_make(8, 8, 0);
            q4[3] = ed_v3_make(0, 8, 0);
            ed_md_poly(&m, "Rectangle", q4, 4, 1, NULL, NULL);
            pick_live(&m.s, ED_GF, &h);
            ed_md_pushpull(&m, h, -8.0, 0, NULL, NULL);
            if (ed_g_count(&m.s, ED_GF) != 6 || misoriented(&m.s) != 0) {
                printf("edfuzz: the starting box is wrong\n");
                return 1;
            }
        }
        for (i = 0; i < epl && opno < nops; i++, opno++) {
            tracing = trace == opno + 1;
            if (tracing) {
                FILE *fp = fopen("edfuzz.etd", "w");

                ed_sb_clear(&d);
                printf("before op %ld (saved in edfuzz.etd):\n", opno + 1);
                raw(&m.s);
                ed_etd_write(&m, NULL, &d);
                if (fp != NULL) {
                    fputs(d.s, fp);
                    fclose(fp);
                }
                ed_sb_clear(&d);
            }
            if (solids) {
                if (solid_op(&m, &k) == ED_G_FAIL)
                    st.refused++;
                k += 100;
            } else if ((k = (int)rnd(100)) < 36) {
                plane = (int)rnd(10);
                plane = plane < 5 ? 0 : (plane < 6 ? 1 : (plane < 7 ? 2 :
                        (plane < 8 ? 3 : 4)));
                rc = ed_md_line(&m, point(&m.s, plane), point(&m.s, plane),
                                NULL, &r);
                st.lines++;
                if (rc == ED_G_FAIL)
                    st.refused++;
                else
                    st.faces += r.faces;
            } else if (k < 43) {
                plane = (int)rnd(5);
                if (shape(&m, plane) != ED_G_OK)
                    st.refused++;
                st.shapes++;
            } else if (k < 48) {
                if (xform(&m, 0) == ED_G_FAIL)
                    st.refused++;
                st.moves++;
            } else if (k < 51) {
                if (xform(&m, 1) == ED_G_FAIL)
                    st.refused++;
                st.copies++;
            } else if (k < 58) {
                if (pick_live(&m.s, ED_GF, &h)) {
                    int mo = misoriented(&m.s);

                    double w = 0.5 * ((int)rnd(17) - 8);
                    int ctrl = rnd(10) == 0;

                    if (grips)
                        grip_check(m.as, h, w, ctrl);
                    rc = ed_md_pushpull(&m, h, w, ctrl, NULL, NULL);
                    if (rc == ED_G_FAIL)
                        st.refused++;
                    else if (misoriented(&m.s) > mo) {
                        st.inside_out++;
                        if (verbose)
                            printf("op %ld: a push turned a face inside "
                                   "out\n", opno + 1);
                    }
                    st.pushes++;
                }
            } else if (k < 62) {
                if (group_op(&m) == ED_G_FAIL)
                    st.refused++;
                st.groups++;
            } else if (k < 72) {
                if (pick_live(&m.s, ED_GE, &h)) {
                    if (ed_md_erase(&m, &h, 1) != ED_G_OK)
                        st.refused++;
                    st.erases++;
                }
            } else if (k < 74) {
                /* the Solid Check: one issue, or all */
                ed_md_fix(&m, 0, rnd(3) == 0 ? -1 : (int)rnd(4));
                st.fixes++;
            } else if (k < 77) {
                if (pick_live(&m.s, ED_GF, &h)) {
                    ed_md_sel_clear(&m);
                    ed_md_sel_set(&m, 1, h, ED_SEL_ADD);
                    if (ed_md_erase_sel(&m) != ED_G_OK)
                        st.refused++;
                    st.kfaces++;
                }
            } else if (k < 90) {
                ed_md_undo(&m);
                st.undos++;
            } else {
                ed_md_redo(&m);
                st.redos++;
            }
            st.ops++;
            if (ed_g_count(&m.s, ED_GE) > st.maxe)
                st.maxe = ed_g_count(&m.s, ED_GE);
            for (plane = 0; plane < m.nsets; plane++)
                if (ed_g_validate(m.sets[plane], msg, sizeof msg))
                    break;
            /* now and then: does the check without the grid agree? */
            if (plane == m.nsets && st.ops % 5 == 0) {
                ed_g_nogrid = 1;
                for (plane = 0; plane < m.nsets; plane++)
                    if (ed_g_validate(m.sets[plane], msg, sizeof msg)) {
                        st.gridmiss++;
                        break;
                    }
                ed_g_nogrid = 0;
            }
            if (plane == m.nsets && solids && misoriented(&m.s) != 0) {
                ed_snprintf(msg, sizeof msg, "%d edge(s) join faces that "
                            "look opposite ways", misoriented(&m.s));
                plane = 0;
            }
            if (plane == m.nsets && solids && !solid_ctrl) {
                /* still a solid?  If not, can Fix All make it one? */
                ed_sreport sr;

                ed_sd_check(&m.s, &sr);
                if (!sr.solid) {
                    st.nonsolid++;
                    st.why[sr.n > 0 ? sr.is[0].kind : ED_SI_KINDS]++;
                    if (verbose)
                        printf("op %ld (kind %d): not a solid, %d issue(s), "
                               "the first of kind %d\n", opno + 1, k, sr.n,
                               sr.n > 0 ? sr.is[0].kind : -1);
                    ed_sd_free(&sr);
                    if (solid_fix) {
                        if (tracing) {
                            FILE *fp = fopen("edfuzz2.etd", "w");

                            printf("after (before Fix All; saved in "
                                   "edfuzz2.etd):\n");
                            raw(&m.s);
                            ed_sb_clear(&d);
                            ed_etd_write(&m, NULL, &d);
                            if (fp != NULL) {
                                fputs(d.s, fp);
                                fclose(fp);
                            }
                            ed_sb_clear(&d);
                        }
                        ed_md_fix(&m, 0, -1);
                        ed_sd_check(&m.s, &sr);
                        st.repaired += sr.solid;
                        if (verbose && !sr.solid)
                            printf("  Fix All left %d issue(s), the first "
                                   "of kind %d (%d entities)\n", sr.n,
                                   sr.n > 0 ? sr.is[0].kind : -1,
                                   sr.n > 0 ? sr.is[0].n : 0);
                    }
                    /* no solid: no solid's rules; the next episode */
                    endep = !sr.solid;
                    for (plane = 0; plane < m.nsets; plane++)
                        if (ed_g_validate(m.sets[plane], msg, sizeof msg))
                            break;
                    if (plane == m.nsets && sr.solid &&
                        misoriented(&m.s) != 0) {
                        ed_snprintf(msg, sizeof msg, "after Fix All, %d "
                                    "edge(s) join faces that look "
                                    "opposite ways", misoriented(&m.s));
                        plane = 0;
                    }
                }
                ed_sd_free(&sr);
            }
            if (plane < m.nsets) {
                if (tracing) {
                    ed_sb_clear(&d);
                    printf("after:\n");
                    raw(&m.s);
                }
                printf("edfuzz: FAIL seed %ld op %ld (kind %d) set %d: %s\n",
                       seed, opno + 1, k, plane, msg);
                printf("edfuzz: replay with -s %ld -n %ld\n", seed,
                       opno + 1);
                if (solids && !solid_ctrl)
                    solid_summary(&st);
                return 1;
            }
            if (verbose && m.err[0])
                printf("op %ld refused (kind %d): %s\n", opno + 1, k, m.err);
            m.err[0] = '\0';
            if (endep) {
                endep = 0;
                opno++;
                break;
            }
        }
        /* undo everything, then redo everything */
        ed_sb_clear(&d1);
        while (ed_md_redo(&m))
            ;
        ed_md_dump(&m, &d1);
        while (ed_md_undo(&m))
            ;
        ed_sb_clear(&d);
        ed_md_dump(&m, &d);
        if (m.un.dropped == 0 && strcmp(d.s, d0.s) != 0) {
            printf("edfuzz: FAIL seed %ld episode %ld: undo all is not "
                   "empty\n", seed, st.episodes);
            return 1;
        }
        st.capped += m.un.dropped > 0;
        while (ed_md_redo(&m))
            ;
        ed_sb_clear(&d);
        ed_md_dump(&m, &d);
        if (strcmp(d.s, d1.s) != 0 || ed_g_validate(&m.s, msg, sizeof msg)) {
            printf("edfuzz: FAIL seed %ld episode %ld: redo all differs\n",
                   seed, st.episodes);
            return 1;
        }
        /* save it, open it, save it again: the same file, the same
           model */
        if (!roundtrip(&m, msg, sizeof msg)) {
            printf("edfuzz: FAIL seed %ld episode %ld: save and open: %s\n",
                   seed, st.episodes, msg);
            return 1;
        }
    }
    printf("edfuzz: seed %ld: %ld ops in %ld episodes, 0 failures\n", seed,
           st.ops, st.episodes);
    printf("edfuzz: %ld lines (%ld faces made), %ld shapes, %ld pushes, "
           "%ld moves, %ld copies,\n        %ld group ops, %ld edge "
           "erases, %ld face erases, %ld fixes, %ld undos, %ld redos\n",
           st.lines, st.faces, st.shapes, st.pushes, st.moves, st.copies,
           st.groups, st.erases, st.kfaces, st.fixes, st.undos, st.redos);
    printf("edfuzz: %ld Follow Me tries (in the group ops); the "
           "validator's grid missed %ld\n", st_follow, st.gridmiss);
    printf("edfuzz: %ld refused (rolled back), up to %ld edges, "
           "%ld episodes hit the undo limit\n", st.refused, st.maxe,
           st.capped);
    printf("edfuzz: %ld pushes left a face inside out against a "
           "neighbor\n", st.inside_out);
    if (solids && !solid_ctrl)
        solid_summary(&st);
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_sb_free(&d);
    ed_md_free(&m);
    if (grips) {
        printf("edfuzz: %ld pushes moved on, to %ld distances, %ld wrong\n",
               st_grip, st_slide, st_gbad);
        if (st_gbad * 1000 > st_slide)  /* (a few in a heap of crossing
                                           faces: the tool's last push is
                                           always a full one) */
            return 1;
    }
    return 0;
}
