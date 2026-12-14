/*
 * r_igl.c - the model layer drawn by IRIS GL (see r_ogl.h): the same
 * calls as r_ogl.c, for IRIX 4 and 5, where SGI's boards draw IRIS GL
 * in an X window (the "mixed model": GLXgetconfig, GLXlink).  Built
 * with ED_HAVE_IGL in place of ED_HAVE_OGL.
 *
 * As r_ogl.c: one matrix (glview.c) maps the world to clip space, y
 * turned over; the faces, culled and colored as r_soft.c colors them,
 * go into the window's back buffer, which is never shown, and end()
 * reads it into the view's image.  IRIS GL has no polygon offset, so
 * the faces get the far part of the depth range and the lines and dots
 * the near part (lsetdepth): an edge is a little nearer than its faces.
 * It has no tessellator: a face with holes or not convex is cut into
 * triangles (ed_g_tri).
 */
#include <string.h>
#include "port/ed_port.h"
#include "render/r_ogl.h"

#ifdef ED_HAVE_IGL

#include "geom/gops.h"
#include "render/r_soft.h"
#include "render/glview.h"
/* last: gl.h has names (RED, Boolean, ...) ours must not meet */
#include <gl/gl.h>
#include <gl/glws.h>

#define CHUNK  1024             /* edges between polls */
#define ZPART  4096             /* depth kept between lines and faces:
                                   this part of the depth range */
#define MAXV   255              /* corners of one polygon, at most */

enum { IDLE, BEGUN, DRAWING };
enum { PAT_DOTS = 1, PAT_CHECK = 2 };          /* defpattern() */
enum { LS_DOT = 1, LS_DASH = 2 };              /* deflinestyle() */

struct ed_ogl {
    Display         *dpy;
    Window           win;
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is among the faces: no culling */
    int              soft;
    int              w, h;      /* the GL viewport */
    long             zmin, zmax, zoff;
    ed_v3           *pt;        /* one polygon's corners */
    unsigned long   *pc;        /* ... their colors (cpack) */
    int             *tri;       /* ... its triangles */
    int              cappt;
    unsigned long   *rb;        /* the view read back, ABGR */
    size_t           caprb;
    unsigned long    white;     /* the visual's white pixel */
    int              probed;    /* bs, bn are known */
    int              bs, bn;    /* the back buffer's bits in each
                                   byte read back */
    unsigned long    lut[3][256];   /* byte read back -> image bits */
    char             name[96];
};

static const Matrix ident = {
    { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }
};

/* The visual and colormap IRIS GL draws in on screen scr: RGB, double
   buffered, the deepest depth buffer.  Asked once (GLXgetconfig's
   array is the library's); NULL: none. */
static GLXconfig *config(Display *dpy, int scr)
{
    static GLXconfig *cf;
    static int asked;
    GLXconfig want[4];

    if (asked)
        return cf;
    asked = 1;
    want[0].buffer = GLX_NORMAL;
    want[0].mode = GLX_RGB;
    want[0].arg = TRUE;
    want[1].buffer = GLX_NORMAL;
    want[1].mode = GLX_DOUBLE;
    want[1].arg = TRUE;
    want[2].buffer = GLX_NORMAL;
    want[2].mode = GLX_ZSIZE;
    want[2].arg = GLX_NOCONFIG;
    want[3].buffer = 0;
    want[3].mode = 0;
    want[3].arg = 0;
    cf = GLXgetconfig(dpy, scr, want);
    return cf;
}

/* the normal planes' entry mode of cf, or NULL */
static GLXconfig *entry(GLXconfig *cf, int mode)
{
    for (; cf != NULL && cf->buffer != 0; cf++)
        if (cf->buffer == GLX_NORMAL && cf->mode == mode)
            return cf;
    return NULL;
}

static long arg(GLXconfig *cf, int mode)
{
    GLXconfig *e = entry(cf, mode);

    return e != NULL ? e->arg : 0;
}

/* 1: the board draws: not the Indy's XL (GL4DNP) nor the Indigo's
   Entry (GL4DLG), where the CPU does the depth buffer and the rest */
static int board_draws(const char *ver)
{
    return strncmp(ver, "GL4DNP", 6) != 0 && strncmp(ver, "GL4DLG", 6) != 0;
}

VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    GLXconfig *cf = config(dpy, scr);
    char ver[64];

    if (cf == NULL || !arg(cf, GLX_RGB) || !arg(cf, GLX_DOUBLE) ||
        arg(cf, GLX_ZSIZE) <= 0)
        return 0;
    if (hard) {
        memset(ver, 0, sizeof ver);
        gversion(ver);
        if (!board_draws(ver))
            return 0;
    }
    return (VisualID)arg(cf, GLX_VISUAL);
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    static unsigned short dots[16], check[16];
    XWindowAttributes wa;
    GLXconfig *cf, *we;
    char ver[64];
    ed_ogl *g;
    int r;

    if (!XGetWindowAttributes(dpy, win, &wa) ||
        (cf = config(dpy, XScreenNumberOfScreen(wa.screen))) == NULL ||
        (VisualID)arg(cf, GLX_VISUAL) != XVisualIDFromVisual(vis) ||
        (we = entry(cf, GLX_WINDOW)) == NULL) {
        ed_strlcpy(why, "IRIS GL does not draw in this visual", n);
        return NULL;
    }
    we->arg = (int)win;
    if (GLXlink(dpy, cf) < 0) {
        ed_strlcpy(why, "IRIS GL could not draw in the viewport", n);
        return NULL;
    }
    if (GLXwinset(dpy, win) < 0) {
        GLXunlink(dpy, win);
        ed_strlcpy(why, "IRIS GL could not draw in the viewport", n);
        return NULL;
    }
    g = (ed_ogl *)ed_calloc(1, sizeof *g);
    g->dpy = dpy;
    g->win = win;
    g->white = vis->red_mask | vis->green_mask | vis->blue_mask;
    mmode(MVIEWING);
    zbuffer(TRUE);
    zfunction(ZF_LEQUAL);
    subpixel(TRUE);
    shademodel(FLAT);
    backbuffer(TRUE);
    frontbuffer(FALSE);
    readsource(SRC_BACK);
    g->zmin = getgdesc(GD_ZMIN);
    g->zmax = getgdesc(GD_ZMAX);
    g->zoff = (g->zmax - g->zmin) / ZPART;
    if (g->zoff < 1)
        g->zoff = 1;
    /* as r_soft.c's: dots at (0,0) and (2,2) of each 4 x 4 cell
       (selected faces), and a checkerboard (see-through) */
    for (r = 0; r < 16; r++) {
        dots[r] = (unsigned short)((r & 3) == 0 ? 0x8888
                                   : (r & 3) == 2 ? 0x2222 : 0x0000);
        check[r] = (unsigned short)((r & 1) ? 0x5555 : 0xAAAA);
    }
    defpattern(PAT_DOTS, PATTERN_16, dots);
    defpattern(PAT_CHECK, PATTERN_16, check);
    deflinestyle(LS_DOT, 0xAAAA);
    deflinestyle(LS_DASH, 0xF0F0);
    lsrepeat(1);
    memset(ver, 0, sizeof ver);
    gversion(ver);
    g->soft = !board_draws(ver);
    ed_snprintf(g->name, sizeof g->name, "IRIS GL (%.40s)", ver);
    return g;
}

const char *ed_og_name(const ed_ogl *g)
{
    return g->name;
}

int ed_og_soft(const ed_ogl *g)
{
    return g->soft;
}

void ed_og_close(ed_ogl *g)
{
    if (g == NULL)
        return;
    GLXunlink(g->dpy, g->win);
    ed_free(g->pt);
    ed_free(g->pc);
    ed_free(g->tri);
    ed_free(g->rb);
    ed_free(g);
}

/* ---- the view ------------------------------------------------------ */

/* 0xRRGGBB as cpack() takes it: 0xBBGGRR */
static unsigned long abgr(unsigned long rgb)
{
    return ((rgb & 0xFFUL) << 16) | (rgb & 0xFF00UL) |
           ((rgb >> 16) & 0xFFUL);
}

static int low_bit(unsigned long m, int *bits)
{
    int s = 0;

    *bits = 0;
    if (m == 0)
        return 0;
    while (!(m & 1UL)) {
        m >>= 1;
        s++;
    }
    while (m & 1UL) {
        m >>= 1;
        (*bits)++;
    }
    return s;
}

/* The bits of the back buffer's pixel (0, 0), as lrectread() gives
   it, that GL's drawing changes: clear it black, then white. */
static unsigned long gl_bits(void)
{
    unsigned long p0 = 0, p1 = 0;

    cpack(0x000000UL);
    clear();
    lrectread(0, 0, 0, 0, &p0);
    cpack(0xFFFFFFUL);
    clear();
    lrectread(0, 0, 0, 0, &p1);
    return (p0 ^ p1) & 0xFFFFFFUL;
}

/* ... and the bits that X's drawing there changes */
static unsigned long x_bits(ed_ogl *g)
{
    XWindowAttributes wa;
    unsigned long q0 = 0, q1 = 0;
    GC gc;

    if (!XGetWindowAttributes(g->dpy, g->win, &wa))
        return 0;
    gc = XCreateGC(g->dpy, g->win, 0, NULL);
    XSetForeground(g->dpy, gc, g->white);
    XFillRectangle(g->dpy, g->win, gc, 0, wa.height - 1, 1, 1);
    XSync(g->dpy, False);
    lrectread(0, 0, 0, 0, &q1);
    XSetForeground(g->dpy, gc, 0);
    XFillRectangle(g->dpy, g->win, gc, 0, wa.height - 1, 1, 1);
    XSync(g->dpy, False);
    lrectread(0, 0, 0, 0, &q0);
    XFreeGC(g->dpy, gc);
    return (q0 ^ q1) & 0xFFFFFFUL;
}

/* Two things boards differ in, seen at pixel (0, 0):
   - which planes X draws in.  Newport's X draws in the buffer shown;
     the Personal IRIS's GR1 X draws in the planes of the first back
     buffer.  If X draws in GL's back buffer, one swap shows those
     planes, and GL draws in the others.
   - where in a pixel read back the back buffer's red, green and blue
     are.  lrectread() gives 0xAABBGGRR, but where a buffer has fewer
     bits it may give the planes as they are: the GR1 gives each byte
     as two buffers of 4 bits.
   Not the same run of bits in the three bytes: the pixel is not ours
   (the window is covered there): next frame. */
static int even(unsigned long d, int *bs, int *bn)
{
    unsigned long m;

    *bs = low_bit(d & 0xFFUL, bn);
    m = ((1UL << *bn) - 1UL) << *bs;
    return *bn > 0 && d == (m | m << 8 | m << 16);
}

static void probe(ed_ogl *g)
{
    unsigned long d;

    d = gl_bits();
    if (!even(d, &g->bs, &g->bn))
        return;
    if ((d & x_bits(g)) != 0) {
        swapbuffers();
        if (!even(gl_bits(), &g->bs, &g->bn))
            return;
    }
    g->probed = 1;
}

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none). */
static void start(ed_ogl *g, const ed_pbatch *pb)
{
    double nz, fz, d[16];
    Matrix m;
    int i;

    g->among = ed_gv_range(g->cam, pb, &nz, &fz);
    ed_gv_matrix(g->cam, nz, fz, d);
    for (i = 0; i < 16; i++)
        m[i / 4][i % 4] = (float)d[i];
    mmode(MPROJECTION);
    /* through void *: IRIX 5's cc takes no cast to const Matrix */
    loadmatrix((void *)m);
    mmode(MVIEWING);
    loadmatrix(ident);
    zbuffer(TRUE);
    g->state = DRAWING;
}

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    g->cam = c;
    g->style = style;
    g->nfaces = 0;
    g->state = BEGUN;
    if (c->w != g->w || c->h != g->h) {
        viewport(0, (Screencoord)(c->w - 1), 0, (Screencoord)(c->h - 1));
        g->w = c->w;
        g->h = c->h;
    }
    /* the sky and ground: rows of the view, the top one first, each
       pixel's center on whole numbers */
    ortho2(-0.5f, (float)c->w - 0.5f, -0.5f, (float)c->h - 0.5f);
    loadmatrix(ident);
    zbuffer(FALSE);
    setpattern(0);
    if (!g->probed)
        probe(g);
    setlinestyle(0);
    zwritemask(0xFFFFFFFFUL);
    zclear();
}

void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    if (g->state != BEGUN || y1 <= y0)
        return;
    cpack(abgr(rgb));
    rectf(-0.5f, (float)y0 - 0.5f, (float)g->cam->w - 0.5f,
          (float)y1 - 0.5f);
}

/* ---- faces --------------------------------------------------------- */

static void vtx(const ed_v3 *p)
{
    double d[3];

    d[0] = p->x;
    d[1] = p->y;
    d[2] = p->z;
    v3d(d);
}

/* Draw polygon p (loops from k0, indices from off0): in the current
   color, or (smooth) with a color at each corner from the normals vn. */
static void send_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    int nl = pb->nloop[p], l, nidx = 0, nt, i, j, k;

    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    if (nidx + 2 * nl > g->cappt) {
        g->cappt = nidx + 2 * nl + nidx / 2 + 64;
        ed_free(g->pt);
        ed_free(g->pc);
        ed_free(g->tri);
        g->pt = (ed_v3 *)ed_malloc((size_t)g->cappt * sizeof *g->pt);
        g->pc = (unsigned long *)ed_malloc((size_t)g->cappt *
                                           sizeof *g->pc);
        g->tri = (int *)ed_malloc((size_t)g->cappt * 3 * sizeof *g->tri);
    }
    for (i = 0; i < nidx; i++) {
        g->pt[i] = pb->v[pb->idx[off0 + i]];
        if (smooth)
            g->pc[i] = abgr(ed_gv_corner(g->cam, pb->vn + 3 * (off0 + i),
                                         back, cls, g->style, mr));
    }
    if (smooth)
        shademodel(GOURAUD);
    if (nl == 1 && nidx <= MAXV &&
        ed_gv_convex(pb->v, pb->idx + off0, nidx, wp)) {
        bgnpolygon();
        for (i = 0; i < nidx; i++) {
            if (smooth)
                cpack(g->pc[i]);
            vtx(&g->pt[i]);
        }
        endpolygon();
    } else {
        nt = ed_g_tri(g->pt, pb->llen + k0, nl,
                      ed_v3_make(wp[0], wp[1], wp[2]), g->tri);
        for (i = 0; i < nt; i++) {
            bgnpolygon();
            for (j = 0; j < 3; j++) {
                k = g->tri[3 * i + j];
                if (smooth)
                    cpack(g->pc[k]);
                vtx(&g->pt[k]);
            }
            endpolygon();
        }
    }
    if (smooth)
        shademodel(FLAT);
}

/* the scale figure (a later faces() of the frame): see-through, every
   other pixel, in the first batch's depth range, no depth written */
static void more_faces(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    setpattern(PAT_CHECK);
    zwritemask(0);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        cpack(abgr(g->style == ED_STYLE_HIDDEN || pb->rgb == NULL
                   ? 0xFFFFFFUL : pb->rgb[p]));
        send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    zwritemask(0xFFFFFFFFUL);
    setpattern(0);
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (g->state == BEGUN)
        start(g, pb);
    if (g->state != DRAWING)
        return;
    lsetdepth(g->zmin + g->zoff, g->zmax);
    if (g->nfaces++ > 0) {
        more_faces(g, pb);
        return;
    }
    c = g->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        back = ed_gv_back(c, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (ed_gv_culled(cls, back, g->among))
            continue;       /* the far side of a solid */
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (g->style == ED_STYLE_SHADED ||
                  g->style == ED_STYLE_MONO);
        if (!smooth)
            cpack(abgr(ed_sw_face_rgb(pl, back, cls, g->style, mr)));
        send_poly(g, pb, p, k0, off0, wp, smooth, mr, back, cls);
    }
}

/* Selected faces: dots in their color, on the faces. */
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0)
        return;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return;
    lsetdepth(g->zmin, g->zmax - g->zoff);
    setpattern(PAT_DOTS);
    cpack(abgr(ed_sw_rgb(pb->color)));
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    setpattern(0);
}

/* ---- lines --------------------------------------------------------- */

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    int i, n, at;

    if (lb->ne <= 0)
        return 1;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return 1;
    lsetdepth(g->zmin, g->zmax - g->zoff);
    cpack(abgr(ed_sw_rgb(lb->color)));
    setlinestyle(lb->dash == ED_DASH_SOLID ? 0
                 : lb->dash == ED_DASH_DOT ? LS_DOT : LS_DASH);
    linewidth((short)(lb->width > 1 ? lb->width : 1));
    for (at = 0; at < lb->ne; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        for (i = 0; i < n; i++) {
            bgnline();
            vtx(&lb->v[lb->e[2 * (at + i)]]);
            vtx(&lb->v[lb->e[2 * (at + i) + 1]]);
            endline();
        }
        if (poll != NULL && poll(arg)) {
            setlinestyle(0);
            linewidth(1);
            return 0;
        }
    }
    setlinestyle(0);
    linewidth(1);
    return 1;
}

/* ---- the picture --------------------------------------------------- */

void ed_og_end(ed_ogl *g, XImage *img)
{
    const unsigned long *s;
    const unsigned long *lr, *lg, *lb;
    unsigned long pix, v, m, top, c;
    size_t need;
    int w, h, x, y, i, b, xs, xn, bs, bn, bpp;
    char *row;

    if (g->state == IDLE)
        return;
    g->state = IDLE;
    w = g->cam->w < img->width ? g->cam->w : img->width;
    h = g->cam->h < img->height ? g->cam->h : img->height;
    if (w <= 0 || h <= 0)
        return;
    need = (size_t)w * (size_t)h;
    if (need > g->caprb) {
        ed_free(g->rb);
        g->rb = (unsigned long *)ed_malloc(need * sizeof *g->rb);
        g->caprb = need;
    }
    readsource(SRC_BACK);
    lrectread(0, 0, (Screencoord)(w - 1), (Screencoord)(h - 1), g->rb);
    /* each byte read back to its bits of the image's pixel */
    for (i = 0; i < 3; i++) {
        m = i == 0 ? img->red_mask : i == 1 ? img->green_mask
                                            : img->blue_mask;
        xs = low_bit(m, &xn);
        bs = g->probed ? g->bs : 0;
        bn = g->probed ? g->bn : 8;
        top = (1UL << bn) - 1UL;
        for (b = 0; b < 256; b++) {
            c = (((unsigned long)b >> bs) & top) * 255UL / top;
            c = xn <= 8 ? c >> (8 - xn) : c << (xn - 8);
            g->lut[i][b] = c << xs;
        }
    }
    lr = g->lut[0];
    lg = g->lut[1];
    lb = g->lut[2];
    bpp = img->bits_per_pixel;
    /* row 0 read back is the top row: ed_gv_matrix() turned y over */
    for (y = 0; y < h; y++) {
        s = g->rb + (size_t)y * (size_t)w;
        row = img->data + (long)y * img->bytes_per_line;
        for (x = 0; x < w; x++) {
            v = s[x];           /* 0xAABBGGRR */
            pix = lr[v & 0xFFUL] | lg[(v >> 8) & 0xFFUL] |
                  lb[(v >> 16) & 0xFFUL];
            /* r_xwire.c keeps the image in the host's byte order */
            if (bpp == 32)
                ((ed_u32 *)row)[x] = (ed_u32)pix;
            else if (bpp == 16)
                ((ed_u16 *)row)[x] = (ed_u16)pix;
            else
                XPutPixel(img, x, y, pix);
        }
    }
}

#else /* no IRIS GL: r_ogl.c has these calls */

extern int ed_og_none;

#endif
