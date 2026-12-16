/*
 * r_igl.c - the model layer drawn by IRIS GL (see r_ogl.h): the same
 * calls as r_ogl.c, for IRIX 4 and 5, where SGI's boards draw IRIS GL
 * in an X window (the "mixed model": GLXgetconfig, GLXlink), and for
 * IBM's GL 3.2 on AIX (winX(); 3D boards only: GTO, Gt4, GXT500,
 * GXT800, GXT1000, ...).  Built with ED_HAVE_IGL in place of
 * ED_HAVE_OGL.
 *
 * As r_ogl.c: the view and projection (glview.c) map the world to clip
 * space, y turned over; the faces, culled and colored as r_soft.c colors them,
 * go into the window's back buffer, which is never shown, and end()
 * reads it into the view's image.  IRIS GL has no polygon offset, so
 * the faces get the far part of the depth range and the lines and dots
 * the near part (lsetdepth): an edge is a little nearer than its faces.
 * It has no tessellator: a face with holes or not convex is cut into
 * triangles (ed_g_tri).
 *
 * Display lists as r_ogl.c's, in IRIS GL objects: the model's faces
 * and edges go into an object the second frame they come unchanged;
 * IRIS GL culls the sides turned away and lights the faces.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "render/r_ogl.h"

#ifdef ED_HAVE_IGL

#if defined(OC_AIX3) || defined(OC_AIX4)
#define IBM_GL                  /* IBM's GL 3.2: see link_win() */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#endif

#include "geom/gops.h"
#include "render/r_soft.h"
#include "render/glview.h"
/* last: gl.h has names (RED, Boolean, ...) ours must not meet */
#include <gl/gl.h>
#ifndef IBM_GL
#include <gl/glws.h>
#endif
#ifndef PATTERN_16
#define PATTERN_16 16           /* (IBM's gl.h: the size only) */
#endif

#define CHUNK  1024             /* edges between polls */
#define ZPART  4096             /* depth kept between lines and faces:
                                   this part of the depth range */
#define MAXV   255              /* corners of one polygon, at most */

enum { IDLE, BEGUN, DRAWING };
enum { PAT_DOTS = 1, PAT_CHECK = 2 };          /* defpattern() */
enum { LS_DOT = 1, LS_DASH = 2 };              /* deflinestyle() */
enum { MAT_PLAIN = 1, MAT_FADED = 2 };         /* lmdef() */
enum { L_FACES, L_EDGES, NLIST };              /* the objects */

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
    long             gid;       /* (IBM) the GL window */
    /* display lists (objects), as r_ogl.c's */
    Object           obj[NLIST];    /* 0: none */
    int              uselist;   /* 0 never, 1 a key seen twice, 2 at once */
    unsigned long    fkey, fsky, fseen, ekey, eseen;
    int              fstyle;
    int              flip;      /* L_FACES has its faces turned over */
};

static Matrix ident = {       /* (IBM's loadmatrix() takes no const) */
    { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }
};

#ifndef IBM_GL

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

/* GL for window g->win, of visual vis: NULL, or why not */
static const char *link_win(ed_ogl *g, Visual *vis)
{
    XWindowAttributes wa;
    GLXconfig *cf, *we;

    if (!XGetWindowAttributes(g->dpy, g->win, &wa) ||
        (cf = config(g->dpy, XScreenNumberOfScreen(wa.screen))) == NULL ||
        (VisualID)arg(cf, GLX_VISUAL) != XVisualIDFromVisual(vis) ||
        (we = entry(cf, GLX_WINDOW)) == NULL)
        return "IRIS GL does not draw in this visual";
    we->arg = (int)g->win;
    if (GLXlink(g->dpy, cf) < 0)
        return "IRIS GL could not draw in the viewport";
    if (GLXwinset(g->dpy, g->win) < 0) {
        GLXunlink(g->dpy, g->win);
        return "IRIS GL could not draw in the viewport";
    }
    return NULL;
}

#else /* IBM_GL */

/* winX() a window of visual vis (depth d) on screen scr, RGB and
   double buffered, in display dpy's server: 1 if it works.  Where the
   board draws no GL (a 2D board, or the X server lacks -x abx), IBM's
   libgl says "1345-072" and ends the process, and in a virtual frame
   buffer (X -vfb) winX() never returns: so a child process asks, for
   at most PROBE_SECS seconds.  Asked once for each visual. */
#define PROBE_SECS 10

static int gl_works(Display *dpy, int scr, Visual *vis, int d)
{
    static VisualID asked;
    static int works;
    XSetWindowAttributes wa;
    Display *c;
    Window w;
    pid_t pid, r = 0;
    long gid;
    int st = 0, fd, i;

    if (asked == XVisualIDFromVisual(vis))
        return works;
    asked = XVisualIDFromVisual(vis);
    works = 0;
    XSync(dpy, False);
    pid = fork();
    if (pid == 0) {
        fd = open("/dev/null", O_WRONLY);
        if (fd >= 0)
            dup2(fd, 2);
        c = XOpenDisplay(DisplayString(dpy));
        if (c == NULL)
            _exit(2);
        wa.colormap = XCreateColormap(c, RootWindow(c, scr), vis,
                                      AllocNone);
        wa.border_pixel = 0;
        wa.override_redirect = True;
        w = XCreateWindow(c, RootWindow(c, scr), 0, 0, 4, 4, 0, d,
                          InputOutput, vis, CWColormap | CWBorderPixel |
                          CWOverrideRedirect, &wa);
        XMapWindow(c, w);
        XSync(c, False);
        gid = winX(c, w);
        if (gid < 0)
            _exit(3);
        winset(gid);
        RGBmode();
        doublebuffer();
        gconfig();
        _exit(getgdesc(GD_BITS_NORM_DBL_RGB) > 0 &&
              getgdesc(GD_BITS_ZBUFFER) > 0 ? 0 : 4);
    }
    if (pid < 0)
        return 0;
    for (i = 0; i <= PROBE_SECS; i++) {
        if ((r = waitpid(pid, &st, WNOHANG)) == pid ||
            (r < 0 && errno != EINTR))
            break;
        if (i < PROBE_SECS)
            sleep(1);
    }
    if (r != pid) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
            ;
        return 0;
    }
    works = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    return works;
}

/* IBM's GL draws RGB in a window of a 24-bit TrueColor visual.  (The
   GXT1000 wants DirectColor: not done.)  No GL call in this process
   yet: gversion() before the first GL window dumps core on the GTO
   (IBM's README). */
VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    XVisualInfo tmpl, *vi;
    VisualID id = 0;
    int n = 0;

    ED_UNUSED(hard);
    tmpl.screen = scr;
    tmpl.class = TrueColor;
    tmpl.depth = 24;
    vi = XGetVisualInfo(dpy, VisualScreenMask | VisualClassMask |
                        VisualDepthMask, &tmpl, &n);
    if (vi != NULL) {
        if (n > 0 && gl_works(dpy, scr, vi[0].visual, vi[0].depth))
            id = vi[0].visualid;
        XFree((char *)vi);
    }
    return id;
}

/* IBM's libgl has no GLXlink(): IBM gives it only as the source of a
   sample widget, which does this.  winX() makes the X window a GL
   window; gconfig() makes it RGB and double buffered. */
static const char *link_win(ed_ogl *g, Visual *vis)
{
    XWindowAttributes wa;

    if (vis->class != TrueColor)
        return "IBM GL draws only in a TrueColor visual";
    if (!XGetWindowAttributes(g->dpy, g->win, &wa) ||
        !gl_works(g->dpy, XScreenNumberOfScreen(wa.screen), vis, wa.depth))
        return "IBM GL does not draw here (no 3D board?)";
    XSync(g->dpy, False);
    g->gid = winX(g->dpy, g->win);
    if (g->gid < 0)
        return "IBM GL could not draw in the viewport";
    winset(g->gid);
    RGBmode();
    doublebuffer();
    gconfig();
    if (getgdesc(GD_BITS_NORM_DBL_RGB) <= 0 ||
        getgdesc(GD_BITS_ZBUFFER) <= 0)
        return "IBM GL has no RGB back buffer and depth buffer here";
    return NULL;
}

#endif /* IBM_GL */

/* IRIS GL's light as r_soft.c's, in the eye's space (ed_sw_light), on
   the colors c3f() gives (lmcolor LMC_AD): the light model's ambient
   light, ED_SW_AMBIENT of the color, and one light, the rest of it */
static void set_light(void)
{
    static float lm[] = {
        AMBIENT, 0.0f, 0.0f, 0.0f, LOCALVIEWER, 0.0f, TWOSIDE, 0.0f, LMNULL
    };
    static float lt[] = {
        LCOLOR, 0.0f, 0.0f, 0.0f, AMBIENT, 0.0f, 0.0f, 0.0f,
        POSITION, 0.0f, 0.0f, 1.0f, 0.0f, LMNULL
    };
    static float mt[] = {
        SPECULAR, 0.0f, 0.0f, 0.0f, EMISSION, 0.0f, 0.0f, 0.0f, LMNULL
    };
    double l[3];
    int i;

    ed_sw_light(l);
    l[2] = -l[2];       /* ed_gv_split()'s eye: z toward the eye */
    for (i = 1; i <= 3; i++) {
        lm[i] = (float)ED_SW_AMBIENT;
        lt[i] = (float)(1.0 - ED_SW_AMBIENT);
        lt[8 + i] = (float)l[i - 1];
    }
    lmdef(DEFLMODEL, 1, 0, lm);
    lmdef(DEFLIGHT, 1, 0, lt);
    lmdef(DEFMATERIAL, MAT_PLAIN, 0, mt);
    lmdef(DEFMATERIAL, MAT_FADED, 0, mt);
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    static unsigned short dots[16], check[16];
    char ver[64];
    const char *s;
    ed_ogl *g;
    int r;

    g = (ed_ogl *)ed_calloc(1, sizeof *g);
    g->dpy = dpy;
    g->win = win;
    if ((s = link_win(g, vis)) != NULL) {
        ed_strlcpy(why, s, n);
        ed_free(g);
        return NULL;
    }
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
    /* through void *: SGI's gl.h takes unsigned short *, IBM's short *
       (and in lrectread() unsigned long * and long *) */
    defpattern(PAT_DOTS, PATTERN_16, (void *)dots);
    defpattern(PAT_CHECK, PATTERN_16, (void *)check);
    deflinestyle(LS_DOT, 0xAAAA);
    deflinestyle(LS_DASH, 0xF0F0);
    lsrepeat(1);
    set_light();
    lmbind(LMODEL, 1);
    s = getenv("ETCHDOWN_GLLIST");      /* (a test: 0 never, 1 at once) */
    g->uselist = s == NULL ? 1 : strcmp(s, "0") == 0 ? 0 : 2;
    for (r = 0; g->uselist > 0 && r < NLIST; r++)
        g->obj[r] = genobj();
    memset(ver, 0, sizeof ver);
    gversion(ver);
#ifdef IBM_GL
    g->soft = 0;                /* IBM's GL draws only on 3D boards */
    ed_snprintf(g->name, sizeof g->name, "IBM GL (%.40s)", ver);
#else
    g->soft = !board_draws(ver);
    ed_snprintf(g->name, sizeof g->name, "IRIS GL (%.40s)", ver);
#endif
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

int ed_og_shows(const ed_ogl *g)
{
    ED_UNUSED(g);
    return 0;
}

void ed_og_close(ed_ogl *g)
{
    int i;

    if (g == NULL)
        return;
    for (i = 0; i < NLIST; i++)
        if (g->obj[i] != 0)
            delobj(g->obj[i]);
#ifndef IBM_GL
    GLXunlink(g->dpy, g->win);  /* (IBM's goes with the X window) */
#endif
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
    lrectread(0, 0, 0, 0, (void *)&p0);
    cpack(0xFFFFFFUL);
    clear();
    lrectread(0, 0, 0, 0, (void *)&p1);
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
    lrectread(0, 0, 0, 0, (void *)&q1);
    XSetForeground(g->dpy, gc, 0);
    XFillRectangle(g->dpy, g->win, gc, 0, wa.height - 1, 1, 1);
    XSync(g->dpy, False);
    lrectread(0, 0, 0, 0, (void *)&q0);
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
    double nz, fz, p[16], v[16];
    Matrix m;
    int i;

    g->among = ed_gv_range(g->cam, pb, &nz, &fz);
    /* the view in MVIEWING: lighting is done in the eye's space */
    ed_gv_split(g->cam, nz, fz, p, v);
    for (i = 0; i < 16; i++)
        m[i / 4][i % 4] = (float)p[i];
    mmode(MPROJECTION);
    /* through void *: IRIX 5's cc takes no cast to const Matrix */
    loadmatrix((void *)m);
    mmode(MVIEWING);
    for (i = 0; i < 16; i++)
        m[i / 4][i % 4] = (float)v[i];
    loadmatrix((void *)m);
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

/* The corners of a polygon of nl loops (from k0, indices from off0)
   in g->pt, with room in pc and tri.  Returns how many. */
static int points(ed_ogl *g, const ed_pbatch *pb, int k0, int nl,
                  int off0)
{
    int l, nidx = 0, i;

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
    for (i = 0; i < nidx; i++)
        g->pt[i] = pb->v[pb->idx[off0 + i]];
    return nidx;
}

/* Draw polygon p (loops from k0, indices from off0): in the current
   color, or (smooth) with a color at each corner from the normals vn. */
static void send_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    int nl = pb->nloop[p], nidx, nt, i, j, k;

    nidx = points(g, pb, k0, nl, off0);
    for (i = 0; smooth && i < nidx; i++)
        g->pc[i] = abgr(ed_gv_corner(g->cam, pb->vn + 3 * (off0 + i),
                                     back, cls, g->style, mr));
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

/* ---- display lists ------------------------------------------------ */

/* > 0: the n points p go counter-clockwise about wp */
static double turn(const ed_v3 *p, int n, const double *wp)
{
    double x = 0.0, y = 0.0, z = 0.0;
    int i;

    for (i = 0; i < n; i++) {
        const ed_v3 *a = &p[i], *b = &p[(i + 1) % n];

        x += (a->y - b->y) * (a->z + b->z);
        y += (a->z - b->z) * (a->x + b->x);
        z += (a->x - b->x) * (a->y + b->y);
    }
    return x * wp[0] + y * wp[1] + z * wp[2];
}

/* corner k of polygon p: (lit, smooth) its normal, turned on the back */
static void corner(ed_ogl *g, const ed_pbatch *pb, int off0, int k,
                   int smooth, int back)
{
    float nv[3];
    int i;

    if (smooth) {
        for (i = 0; i < 3; i++)
            nv[i] = (float)(back ? -pb->vn[3 * (off0 + k) + i]
                                 : pb->vn[3 * (off0 + k) + i]);
        n3f(nv);
    }
    vtx(&g->pt[k]);
}

/* 1: L_FACES gets its faces turned over, so that backface() culls the
   sides turned away (IBM's GL has no frontface()) */
static int flipped(const ed_ogl *g)
{
#ifdef IBM_GL
    return !ed_gv_ccw(g->cam);
#else
    ED_UNUSED(g);
    return 0;
#endif
}

/* the material a face's sides are lit in: plain, or faded (glowing
   ED_SW_FADE / 256 of the sky, the color c3f() gives cut to the rest) */
static void material(int faded)
{
    lmbind(MATERIAL, faded ? MAT_FADED : MAT_PLAIN);
    lmcolor(LMC_AD);
}

/* Make object L_FACES of pb in g->style: each side that may show,
   turned to that side, with its base color (Shaded, Monochrome: IRIS GL
   lights it) or its color (Hidden Line). */
static void build_faces(ed_ogl *g, const ed_pbatch *pb, unsigned long sky)
{
    static float em[] = { EMISSION, 0.0f, 0.0f, 0.0f, LMNULL };
    const unsigned long *mr;
    unsigned long rgb;
    double wp[4], pl[4];
    float f[3];
    int p, l, k = 0, off = 0, k0, off0, cls, side, smooth, i, j, nt;
    int nl, nidx, convex, rev, lit = g->style != ED_STYLE_HIDDEN, faded = 0;

    if (lit) {
        for (i = 0; i < 3; i++)
            em[i + 1] = (float)((sky >> (16 - 8 * i)) & 0xFFUL) / 255.0f *
                        (float)ED_SW_FADE / 256.0f;
        lmdef(DEFMATERIAL, MAT_FADED, 0, em);
    }
    g->flip = flipped(g);
    makeobj(g->obj[L_FACES]);
    if (lit)
        material(0);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        nl = pb->nloop[p];
        for (l = 0; l < nl; l++, k++)
            off += pb->llen[k];
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if ((cls & (ED_FC_CULLF | ED_FC_CULLB)) ==
            (ED_FC_CULLF | ED_FC_CULLB) ||
            !ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = lit && (cls & ED_FC_SMOOTH) && pb->vn != NULL;
        nidx = points(g, pb, k0, nl, off0);
        convex = nl == 1 && nidx <= MAXV &&
                 ed_gv_convex(pb->v, pb->idx + off0, nidx, wp);
        nt = 0;
        rev = 0;
        if (convex)
            rev = turn(g->pt, nidx, wp) < 0.0;
        else
            nt = ed_g_tri(g->pt, pb->llen + k0, nl,
                          ed_v3_make(wp[0], wp[1], wp[2]), g->tri);
        if (lit && ((cls & ED_FC_FADED) != 0) != faded) {
            faded = !faded;
            material(faded);
        }
        for (side = 0; side < 2; side++) {
            if (cls & (side ? ED_FC_CULLB : ED_FC_CULLF))
                continue;
            if (!lit) {
                cpack(abgr(ed_sw_face_rgb(pl, side, cls, g->style, mr)));
            } else {
                rgb = ed_sw_base(side, g->style, mr);
                for (i = 0; i < 3; i++)
                    f[i] = (float)((rgb >> (16 - 8 * i)) & 0xFFUL) /
                           255.0f * (faded ? (float)(256 - ED_SW_FADE) /
                                             256.0f : 1.0f);
                c3f(f);
                if (!smooth) {
                    for (i = 0; i < 3; i++)
                        f[i] = (float)(side ? -wp[i] : wp[i]);
                    n3f(f);
                }
            }
            if (convex) {
                /* forward when the loop turns the side's way */
                bgnpolygon();
                for (i = 0; i < nidx; i++)
                    corner(g, pb, off0,
                           (rev != side) != g->flip ? nidx - 1 - i : i,
                           smooth, side);
                endpolygon();
                continue;
            }
            for (i = 0; i < nt; i++) {
                bgnpolygon();
                for (j = 0; j < 3; j++)
                    corner(g, pb, off0,
                           g->tri[3 * i + ((side != g->flip) && j > 0
                                           ? 3 - j : j)],
                           smooth, side);
                endpolygon();
            }
        }
    }
    if (lit)
        material(0);
    closeobj();
}

/* the light, from the eye's upper left: bound with MVIEWING at I, it
   stays in the eye's space */
static void light(void)
{
    pushmatrix();
    loadmatrix(ident);
    lmbind(LIGHT0, 1);
    popmatrix();
}

/* Draw the model's faces pb from L_FACES, as r_ogl.c's list_faces().
   Returns 0 if not drawn. */
static int list_faces(ed_ogl *g, const ed_pbatch *pb)
{
    unsigned long sky = ed_sw_rgb(ED_COL_SKY);
    int lit = g->style != ED_STYLE_HIDDEN;

    if (g->obj[L_FACES] == 0 || pb->key == 0 || g->among)
        return 0;
    if (pb->key != g->fkey || g->style != g->fstyle || sky != g->fsky ||
        flipped(g) != g->flip) {
        g->fkey = 0;
        if (pb->key != g->fseen && g->uselist < 2) {
            g->fseen = pb->key;
            return 0;
        }
        build_faces(g, pb, sky);
        g->fkey = pb->key;
        g->fstyle = g->style;
        g->fsky = sky;
    }
    /* the window's y goes up: a side turned away goes the other way */
#ifdef IBM_GL
    backface(TRUE);             /* turned over in L_FACES if need be */
#else
    if (ed_gv_ccw(g->cam))
        backface(TRUE);
    else
        frontface(TRUE);
#endif
    shademodel(GOURAUD);
    if (lit)
        light();
    callobj(g->obj[L_FACES]);
    if (lit) {
        lmbind(MATERIAL, 0);
        lmcolor(LMC_COLOR);
    }
    shademodel(FLAT);
    backface(FALSE);
#ifndef IBM_GL
    frontface(FALSE);
#endif
    return 1;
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
    if (list_faces(g, pb))
        return;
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

/* the edges at .. at + n - 1 of lb */
static void send_edges(const ed_lbatch *lb, int at, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        bgnline();
        vtx(&lb->v[lb->e[2 * (at + i)]]);
        vtx(&lb->v[lb->e[2 * (at + i) + 1]]);
        endline();
    }
}

/* Draw lb from L_EDGES, as list_faces().  Returns 0 if not drawn. */
static int list_edges(ed_ogl *g, const ed_lbatch *lb)
{
    if (g->obj[L_EDGES] == 0 || lb->key == 0)
        return 0;
    if (lb->key != g->ekey) {
        g->ekey = 0;
        if (lb->key != g->eseen && g->uselist < 2) {
            g->eseen = lb->key;
            return 0;
        }
        makeobj(g->obj[L_EDGES]);
        send_edges(lb, 0, lb->ne);
        closeobj();
        g->ekey = lb->key;
    }
    callobj(g->obj[L_EDGES]);
    return 1;
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    int n, at, stop = 0;

    if (lb->ne <= 0)
        return 1;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return 1;
    lsetdepth(g->zmin, g->zmax - g->zoff);
    /* no depth written: of lines in one place (an edge on a line of the
       grid) the last one wins */
    zwritemask(0);
    cpack(abgr(ed_sw_rgb(lb->color)));
    setlinestyle(lb->dash == ED_DASH_SOLID ? 0
                 : lb->dash == ED_DASH_DOT ? LS_DOT : LS_DASH);
    linewidth((short)(lb->width > 1 ? lb->width : 1));
    at = list_edges(g, lb) ? lb->ne : 0;
    for (; at < lb->ne && !stop; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        send_edges(lb, at, n);
        stop = poll != NULL && poll(arg);
    }
    setlinestyle(0);
    linewidth(1);
    zwritemask(0xFFFFFFFFUL);
    return !stop;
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
    lrectread(0, 0, (Screencoord)(w - 1), (Screencoord)(h - 1),
              (void *)g->rb);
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
