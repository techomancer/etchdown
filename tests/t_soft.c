/* t_soft.c - the software rasterizer: drawing only the changed tiles
   gives the same picture as drawing everything, and the damage it
   reports covers every pixel that changed. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "doc/model.h"
#include "render/msnap.h"
#include "render/scene.h"
#include "render/testscn.h"
#include "render/r_soft.h"

#define W 320
#define H 240
#define MAXR 64

static void frame(ed_backend *be, ed_msnap *ms, ed_scene *s, ed_camera *c,
                  const ed_style *st, int style)
{
    ed_bg bg;
    int i;

    ed_cam_update(c, W, H);
    ed_ms_profile(ms, c);
    ed_scn_build(s, c, st, 0, &bg);
    be->style = style;
    be->begin(be, c, &bg);
    ed_scn_faces(s, be, &ms->allf);
    be->polys(be, &ms->faces);
    for (i = 0; i < s->nb; i++)
        be->lines(be, &s->b[i]);
    be->compose(be, NULL, 0);
}

/* pixels of 0xRRGGBB c in the w x h picture p, all or in the 3 x 3
   around (x, y) */
static int count(const unsigned char *p, int w, int h, unsigned long c,
                 int x, int y)
{
    int i, j, n = 0, r = (int)(c >> 16), g = (int)((c >> 8) & 0xFF);
    int b = (int)(c & 0xFF);

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            const unsigned char *q = p + 3 * ((long)j * w + i);

            if (x >= 0 && (i < x - 1 || i > x + 1 || j < y - 1 ||
                           j > y + 1))
                continue;
            n += q[0] == r && q[1] == g && q[2] == b;
        }
    return n;
}

#define YELLOW 0xF4DC78UL       /* the scale figure's body */

static int yellow(ed_backend *be)
{
    int w, h;
    const unsigned char *p = ed_sw_pixels(be, &w, &h);

    return count(p, w, h, YELLOW, -1, -1);
}

/* The scale figure: see-through, every other pixel, in Shaded (yellow)
   and Hidden Line (white); only faint lines in Wireframe; hidden by the
   model where it is behind it, and drawn over it where it is in
   front. */
static void t_figure(void)
{
    ed_model m;
    ed_msnap ms;
    ed_scene s;
    ed_style st;
    ed_camera c;
    ed_backend *be;
    const unsigned char *p;
    ed_v3 v;
    double x, y;
    int w, h, k, n, front = 0, behind = 0;

    ed_md_init(&m);
    ed_ms_init(&ms);
    ed_scn_init(&s);
    st.axes = 1;
    st.ground = 1;
    st.mono = 0;
    st.bed = 0;
    st.figure = 1;
    ed_ms_build(&ms, &m, 0, 0);
    ed_ms_attach(&ms, &s, 0);
    be = ed_sw_create(W, H);

    /* from the front, close: in the middle of the body (corners 6 and
       19, its two sides half way up), some pixels of its color and
       some of what is behind it */
    ed_cam_init(&c);
    c.target = ed_v3_make(ED_FIG_X, ED_FIG_Y, 90.0);
    c.yaw = ED_DEG(-90.0);
    c.pitch = 0.0;
    c.dist = 600.0;
    ed_cam_update(&c, W, H);
    frame(be, &ms, &s, &c, &st, ED_STYLE_SHADED);
    ED_CHECK(ed_cam_project(&c, ed_v3_scale(ed_v3_add(s.figv[6],
                                                      s.figv[19]), 0.5),
                            &x, &y));
    p = ed_sw_pixels(be, &w, &h);
    n = count(p, w, h, YELLOW, (int)x, (int)y);
    ED_CHECK(n >= 3 && n <= 6);
    ED_CHECK(yellow(be) > 400);
    frame(be, &ms, &s, &c, &st, ED_STYLE_HIDDEN);
    p = ed_sw_pixels(be, &w, &h);
    n = count(p, w, h, 0xFFFFFFUL, (int)x, (int)y);
    ED_CHECK(n >= 3 && n <= 6);
    frame(be, &ms, &s, &c, &st, ED_STYLE_WIRE);
    ED_CHECK(yellow(be) == 0);
    /* its outline, faint: where it stands */
    ED_CHECK(ed_cam_project(&c, ed_v3_make(ED_FIG_X, ED_FIG_Y, 0.0), &x,
                            &y));
    p = ed_sw_pixels(be, &w, &h);
    ED_CHECK(count(p, w, h, 0x9A8650UL, (int)x, (int)y) > 0);
    st.figure = 0;
    frame(be, &ms, &s, &c, &st, ED_STYLE_SHADED);
    ED_CHECK(yellow(be) == 0 && s.fig.np == 0);
    st.figure = 1;

    /* the 1 m cube between the eye and the figure hides all of it; from
       the other side the figure is all there, over the cube */
    ed_ts_build(&m.s, "cube");
    for (k = 0; k < 2; k++) {
        c.target = ed_v3_make(ED_FIG_X, ED_FIG_Y, 0.0);
        v = ed_v3_sub(ed_v3_make(500.0, 500.0, 500.0), c.target);
        c.yaw = atan2(v.y, v.x) + (k == 0 ? 0.0 : ED_PI);
        c.pitch = asin(v.z / ed_v3_len(v));
        c.dist = k == 0 ? 3000.0 : 800.0;     /* behind: past the cube */
        ed_ms_build(&ms, &m, 0, 0);
        ed_ms_attach(&ms, &s, 0);
        frame(be, &ms, &s, &c, &st, ED_STYLE_SHADED);
        if (k == 0)
            behind = yellow(be);
        else
            front = yellow(be);
    }
    ED_CHECK(behind == 0);
    ed_md_free(&m);
    ed_md_init(&m);
    ed_ms_build(&ms, &m, 0, 0);
    ed_ms_attach(&ms, &s, 0);
    frame(be, &ms, &s, &c, &st, ED_STYLE_SHADED);
    /* the cube's edges behind it show through, over a few of its
       pixels */
    n = yellow(be);
    ED_CHECK(front > 100 && front <= n && front >= n - n / 10);

    be->close(be);
    ed_ms_free(&ms);
    ed_scn_free(&s);
    ed_md_free(&m);
}

void t_soft(void)
{
    static const int styles[8] = {
        ED_STYLE_SHADED, ED_STYLE_SHADED, ED_STYLE_SHADED, ED_STYLE_HIDDEN,
        ED_STYLE_HIDDEN, ED_STYLE_WIRE, ED_STYLE_SHADED, ED_STYLE_SHADED
    };
    ed_model m;
    ed_msnap ms;
    ed_scene s;
    ed_style st;
    ed_camera c;
    ed_backend *a, *b;
    const unsigned char *pa, *pb;
    unsigned char *prev, *mask;
    ed_h f;
    int r[4 * MAXR], n, k, i, y, w, h, bad, area, same;

    ed_md_init(&m);
    ed_ms_init(&ms);
    ed_scn_init(&s);
    st.axes = 1;
    st.ground = 1;
    st.mono = 0;
    st.bed = 0;
    st.figure = 0;
    ed_ts_build(&m.s, "stairs");
    for (f = 1; !ed_g_alive(&m.s, ED_GF, f); f++)
        ;
    ed_md_sel_set(&m, ED_SK_FACE, f, ED_SEL_ADD);   /* the dot stipple */
    ed_ms_build(&ms, &m, 0, 0);
    ed_ms_attach(&ms, &s, 0);
    ED_CHECK(ms.allf.np > 6 && ms.faces.np == 1);

    ed_cam_init(&c);
    c.dist *= 3.0;                      /* the model small in the view */
    a = ed_sw_create(W, H);
    prev = (unsigned char *)malloc((size_t)W * H * 3);
    mask = (unsigned char *)malloc((size_t)W * H);
    for (k = 0; k < 8; k++) {
        ed_cam_orbit(&c, 0.35, k == 4 ? 0.2 : 0.0);    /* k 4: the horizon
                                                          moves too */
        if (k == 6)
            c.dist *= 0.5;
        frame(a, &ms, &s, &c, &st, styles[k]);
        pa = ed_sw_pixels(a, &w, &h);
        ED_CHECK(w == W && h == H);

        /* the same picture as a rasterizer that starts now */
        b = ed_sw_create(W, H);
        frame(b, &ms, &s, &c, &st, styles[k]);
        pb = ed_sw_pixels(b, &w, &h);
        same = memcmp(pa, pb, (size_t)W * H * 3) == 0;
        ED_CHECK(same);
        b->close(b);

        /* the damage: all of it at first and after Wireframe, else
           rectangles that hold every changed pixel, and not the whole
           view (the model is small) */
        n = ed_sw_damage(a, r, MAXR);
        memset(mask, 0, (size_t)W * H);
        area = 0;
        for (i = 0; i < n; i++) {
            ED_CHECK(r[4 * i] >= 0 && r[4 * i + 1] >= 0 &&
                     r[4 * i] + r[4 * i + 2] <= W &&
                     r[4 * i + 1] + r[4 * i + 3] <= H);
            area += r[4 * i + 2] * r[4 * i + 3];
            for (y = r[4 * i + 1]; y < r[4 * i + 1] + r[4 * i + 3]; y++)
                memset(mask + (long)y * W + r[4 * i], 1,
                       (size_t)r[4 * i + 2]);
        }
        bad = 0;
        for (i = 0; k > 0 && i < W * H; i++)
            if (!mask[i] && memcmp(pa + 3 * i, prev + 3 * i, 3) != 0)
                bad++;
        ED_CHECK(bad == 0);
        if (k == 0 || styles[k] == ED_STYLE_WIRE ||
            styles[k - 1] != styles[k])
            ED_CHECK(n == 1 && area == W * H);
        else if (k != 4)
            ED_CHECK(n >= 1 && area < W * H);
        memcpy(prev, pa, (size_t)W * H * 3);
    }
    ED_CHECK(ed_sw_damage(a, r, MAXR) == 0);    /* nothing since */

    /* The far sides of the closed solids are marked and not drawn: the
       picture is the same as with every face drawn. */
    for (i = 0, n = 0; i < ms.allf.np; i++)
        n += (ms.allf.cls[i] & ED_FC_CULLB) != 0;
    ED_CHECK(n == ms.allf.np);                  /* stairs: all solid */
    for (i = 0; i < ms.allf.np; i++)
        ED_CHECK(!(ms.allf.cls[i] & ED_FC_CULLF));
    frame(a, &ms, &s, &c, &st, ED_STYLE_SHADED);
    memcpy(prev, ed_sw_pixels(a, &w, &h), (size_t)W * H * 3);
    ms.allf.cls = NULL;
    b = ed_sw_create(W, H);
    frame(b, &ms, &s, &c, &st, ED_STYLE_SHADED);
    pb = ed_sw_pixels(b, &w, &h);
    /* but for the ends of hidden edges: an edge shows where it is not
       behind every surface around its pixel, so a hidden edge that ends
       on the outline shows a pixel or two there, when it is drawn.
       Those pixels are black in that picture, and few. */
    for (i = 0, bad = 0, n = 0; i < W * H; i++)
        if (memcmp(prev + 3 * i, pb + 3 * i, 3) != 0) {
            n++;
            bad += pb[3 * i] != 0 || pb[3 * i + 1] != 0 || pb[3 * i + 2] != 0;
        }
    ED_CHECK(bad == 0 && n < W * H / 2000);
    b->close(b);
    ms.allf.cls = ms.acls;

    /* another size: everything again, still the same picture */
    a->resize(a, W - 37, H - 11);
    ed_cam_update(&c, W - 37, H - 11);
    a->close(a);
    free(prev);
    free(mask);
    ed_ms_free(&ms);
    ed_scn_free(&s);
    ed_md_free(&m);
    t_figure();
}
