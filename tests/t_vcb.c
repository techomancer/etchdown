/* t_vcb.c - tests for the Measurements box parser and the registry. */
#include "ed_test.h"
#include "port/ed_port.h"
#include "doc/model.h"
#include "vcb/vcb.h"
#include "cmd/cmd.h"

static ed_vcb V;

static int P(const char *s)
{
    return ed_vcb_parse(s, ED_UNIT_MM, &V);
}

static double L(const char *s, int units)
{
    ed_vcb v;

    if (!ed_vcb_parse(s, units, &v) || v.n != 1 || v.v[0].kind != ED_VV_LEN)
        return -99999.0;
    return v.v[0].v;
}

static void t_parse(void)
{
    /* a variable, not in ED_CHECK: IRIX 5's cc crashes on a ' in a
       string in a macro argument of more than one line */
    static const char ftin[] = "<1',0,6\">";
    char buf[64];

    ED_CHECK_NEAR(L("25", ED_UNIT_MM), 25.0, 1e-12);
    ED_CHECK_NEAR(L("25mm", ED_UNIT_IN), 25.0, 1e-12);
    ED_CHECK_NEAR(L("2.5cm", ED_UNIT_MM), 25.0, 1e-12);
    ED_CHECK_NEAR(L("1.2m", ED_UNIT_MM), 1200.0, 1e-9);
    ED_CHECK_NEAR(L("1'6\"", ED_UNIT_MM), 457.2, 1e-9);  /* PLAN exit */
    ED_CHECK_NEAR(L("1' 6\"", ED_UNIT_MM), 457.2, 1e-9);
    ED_CHECK_NEAR(L("5'", ED_UNIT_MM), 1524.0, 1e-9);
    ED_CHECK_NEAR(L("5'6 1/2\"", ED_UNIT_MM), 66.5 * 25.4, 1e-9);
    ED_CHECK_NEAR(L("3/8\"", ED_UNIT_MM), 9.525, 1e-12);
    ED_CHECK_NEAR(L("1 1/2\"", ED_UNIT_MM), 38.1, 1e-12);
    ED_CHECK_NEAR(L("2in", ED_UNIT_MM), 50.8, 1e-12);
    ED_CHECK_NEAR(L("2", ED_UNIT_IN), 50.8, 1e-12);       /* model units */
    ED_CHECK_NEAR(L("1ft", ED_UNIT_MM), 304.8, 1e-12);
    ED_CHECK_NEAR(L("-10", ED_UNIT_MM), -10.0, 1e-12);
    ED_CHECK_NEAR(L(" 7.5 mm ", ED_UNIT_MM), 7.5, 1e-12);

    ED_CHECK(P("24s") && V.v[0].kind == ED_VV_SEGS && V.v[0].v == 24.0);
    ED_CHECK(P("12r") && V.v[0].kind == ED_VV_RADIUS && V.v[0].v == 12.0);
    ED_CHECK(P("5x") && V.v[0].kind == ED_VV_MULT && V.v[0].v == 5.0);
    ED_CHECK(P("x5") && V.v[0].kind == ED_VV_MULT);
    ED_CHECK(P("*5") && V.v[0].kind == ED_VV_MULT);
    ED_CHECK(P("/5") && V.v[0].kind == ED_VV_DIV && V.v[0].v == 5.0);
    ED_CHECK(P("5/") && V.v[0].kind == ED_VV_DIV);
    ED_CHECK(P("35deg") && V.v[0].kind == ED_VV_ANGLE);
    ED_CHECK(P("1:2") && V.v[0].kind == ED_VV_RATIO && V.v[0].v == 0.5);
    ED_CHECK(P("40,20") && V.n == 2 && V.v[1].v == 20.0);
    ED_CHECK(P("40,") && V.n == 2 && V.v[1].kind == ED_VV_NONE);
    ED_CHECK(P(",20") && V.n == 2 && V.v[0].kind == ED_VV_NONE);
    ED_CHECK(P("[10,20,30]") && V.kind == ED_VCB_ABS && V.n == 3 &&
             V.v[2].v == 30.0);
    ED_CHECK(P("<-30, 0, 0>") && V.kind == ED_VCB_REL &&
             V.v[0].v == -30.0);
    ED_CHECK(P(ftin) && fabs(V.v[0].v - 304.8) < 1e-9 &&
             fabs(V.v[2].v - 152.4) < 1e-9);
    ED_CHECK(!P(""));
    ED_CHECK(!P("abc"));
    ED_CHECK(!P("10 20"));
    ED_CHECK(!P("[1,2]"));
    ED_CHECK(!P("<1,2,3"));
    ED_CHECK(!P("10mmm"));

    ed_vcb_fmt(457.2, ED_UNIT_MM, 1, buf, sizeof buf);
    ED_CHECK_STR(buf, "457.2mm");
    ed_vcb_fmt(25.0, ED_UNIT_MM, 0, buf, sizeof buf);
    ED_CHECK_STR(buf, "25mm");
    ed_vcb_fmt(25.04, ED_UNIT_MM, 1, buf, sizeof buf);
    ED_CHECK_STR(buf, "~ 25.0mm");
    ed_vcb_fmt(457.2, ED_UNIT_FT, 0, buf, sizeof buf);
    ED_CHECK_STR(buf, "1' 6\"");
    ed_vcb_fmt(50.8, ED_UNIT_IN, 2, buf, sizeof buf);
    ED_CHECK_STR(buf, "2.00\"");
    ed_vcb_fmt(-1500.0, ED_UNIT_M, 1, buf, sizeof buf);
    ED_CHECK_STR(buf, "-1.5m");
}

static int ran, lastarg;

static void run(void *ctx, int arg)
{
    ED_UNUSED(ctx);
    ran++;
    lastarg = arg;
}

static int never(void *ctx, int arg)
{
    ED_UNUSED(ctx);
    ED_UNUSED(arg);
    return 0;
}

static void t_cmd(void)
{
    static const ed_cmd tab[] = {
        { "line", ED_CMD_RADIO, 'l', 1, run, NULL, NULL },
        { "eraser", ED_CMD_RADIO, 'e', 2, run, NULL, NULL },
        { "redo", ED_CMD_PUSH, 0, 3, run, never, NULL }
    };

    ed_cmd_register(tab, 3, NULL);
    ED_CHECK(ed_cmd_count() == 3);
    ED_CHECK(ed_cmd_find("eraser") == &tab[1]);
    ED_CHECK(ed_cmd_find("nope") == NULL);
    ED_CHECK(ed_cmd_key('L') == &tab[0] && ed_cmd_key('q') == NULL);
    ED_CHECK(ed_cmd_run(ed_cmd_key('e')) && ran == 1 && lastarg == 2);
    ED_CHECK(!ed_cmd_run(ed_cmd_find("redo")) && ran == 1);
    ed_cmd_register(NULL, 0, NULL);
}

void t_vcb(void)
{
    t_parse();
    t_cmd();
}
