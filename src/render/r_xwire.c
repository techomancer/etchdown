/*
 * r_xwire.c - Xlib wireframe backend.
 *
 * Wireframe: the Pixmap "model" holds the model layer (sky, ground,
 * edges), drawn with X requests.
 *
 * Hidden Line and Shaded: the software rasterizer (r_soft.c) draws the
 * model layer straight into an XImage in the display's pixel format (8,
 * 16 or 32 bits a pixel; else through XPutPixel), in shared memory
 * where the server has MIT-SHM.  That image is the model layer: no
 * Pixmap copy of it is kept.
 *
 * With PEX (ed_xw_use_pex): Hidden Line, Shaded and Monochrome are
 * drawn by the server's PEX in a hidden buffer of the window, which
 * compose() shows, with the overlays on it; X-ray and Back Edges stay
 * r_soft's.
 * With OpenGL (ed_xw_use_ogl), the same are drawn by OpenGL in the
 * window's back buffer, which compose() reads into the image.  With
 * PHIGS (ed_xw_use_phigs), by PHIGS in the window itself, where the
 * picture stays: reading a window back is slow on HP's boards (240 ms
 * for 800 x 560 on a VISUALIZE-FXE).  The overlays are drawn on it,
 * and PHIGS draws the frame again to take them away.
 *
 * The Pixmap "back" is made only when there are overlays, and holds
 * model layer + overlays.  The window shows one of the three (ON_*), so
 * an Expose is one copy and needs no redraw.
 *
 * Little is copied: only the rectangles that changed go to the window
 * (the rasterizer's tiles, the overlays' box before and now), so a
 * rubber band or a tooltip costs a small copy, not two of the whole
 * view, and a shaded frame goes from the shared image to the window in
 * one step.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#ifdef ED_HAVE_XSHM
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <X11/extensions/XShm.h>
#endif
#include "render/r_xwire.h"
#include "render/r_soft.h"
#include "render/r_pex.h"
#include "render/r_ogl.h"
#include "render/r_phigs.h"

#define CHUNK 512               /* segments per XDrawSegments + poll */
#define PGUARD 2000.0           /* polygons clip to the view + this */
#define GLYPH 4                 /* inference glyph radius, pixels */
#define MAXR 48                 /* rectangles of one update */

/* where pixels come from: nothing yet, the model Pixmap (Wireframe), the
   back Pixmap (with overlays), the rasterizer's image, the window itself
   (PHIGS, PEX, and OpenGL where it shows its frames: win_compose()) */
enum { ON_NONE, ON_MODEL, ON_BACK, ON_IMAGE, ON_WIN };

typedef struct {
    ed_backend       b;         /* first: the interface */
    Display         *dpy;
    Window           win;
    int              depth, w, h;
    Pixmap           model, back;
    int              show;      /* ON_*: what present() puts on the window */
    GC               gc;
    ed_xpal         *pal;
    const ed_camera *cam;
    const ed_bg     *bg;

    double          *pv;        /* per vertex: view x, y, depth */
    short           *ps;        /* per vertex: screen x, y */
    char            *in;        /* per vertex: in front and in the band */
    int              cap;
    XSegment         seg[CHUNK];

    unsigned long    g_pix;     /* GC state, to skip repeated requests */
    int              g_dash, g_width;

    Pixmap           dots;      /* selected-face stipple */
    XFontStruct     *font;      /* tooltips; NULL: none */
    double          *cl[2];     /* polygon clipping buffers, 3 per point */
    int              capcl;
    XPoint          *pt;
    int              cappt;

    ed_backend      *sw;        /* the rasterizer: Hidden Line, Shaded */
    int              raster;    /* this frame's model layer is sw's */
    int              pending;   /* ... and not yet in "model" */
    int              half;      /* ... drawn at half size (navigation) */
    ed_camera        hcam;      /* the camera for that */
    ed_bg            hbg;
    XImage          *img;       /* the view, in the display's format */
    int              direct;    /* sw draws straight into img */
    int              shm;       /* img is in shared memory */
    int              noshm;     /* do not try (again) */
#ifdef ED_HAVE_XSHM
    XShmSegmentInfo  si;
#endif

    /* what changed, so that little is copied */
    int              mchg;      /* the model layer since compose(): 1 all
                                   of it (X drawing), 2 sw's damage */
    int              back_ok;   /* "back" is model + the overlays in ovb */
    int              ovb[4], have_ovb;
    int              onwin;     /* ON_*: what the window shows */
    int              backsrc;   /* ON_*: the model layer under "back" */
    int              nopart;    /* always the whole view (a test) */
    int              full;      /* present(): the whole view */
    int              pr[4 * MAXR], npr;     /* else these rectangles */

    ed_pex          *px;        /* PEX, if it draws here (r_pex.h) */
    int              pexf;      /* this frame's model layer is PEX's */
    int              pend;      /* ... (or PHIGS's, OpenGL's) and not
                                   yet ended */
    int              winov;     /* overlays are drawn on the picture in
                                   the window (ON_WIN) */
    Drawable         mdst;      /* where begin() draws the sky */

    ed_ogl          *og;        /* OpenGL, if it draws here (r_ogl.h) */
    int              oglf;      /* this frame's model layer is OpenGL's */
    int              glimg;     /* the image holds OpenGL's picture */

    ed_phigs        *ph;        /* PHIGS, if it draws here (r_phigs.h) */
    int              phf;       /* this frame's model layer is PHIGS's */
} xwire;

static void set_pen(xwire *x, unsigned long pix, int dash, int width)
{
    static char dot[2] = { 2, 3 }, lng[2] = { 10, 4 }, sht[2] = { 4, 4 };
    char *d;

    if (width <= 1)
        width = 0;              /* X "thin" lines: the fast path */
    if (pix != x->g_pix) {
        XSetForeground(x->dpy, x->gc, pix);
        x->g_pix = pix;
    }
    if (dash == x->g_dash && width == x->g_width)
        return;
    if (dash != ED_DASH_SOLID && dash != x->g_dash) {
        d = dash == ED_DASH_LONG ? lng : dash == ED_DASH_SHORT ? sht : dot;
        XSetDashes(x->dpy, x->gc, 0, d, 2);
    }
    XSetLineAttributes(x->dpy, x->gc, (unsigned int)width,
                       dash == ED_DASH_SOLID ? LineSolid : LineOnOffDash,
                       CapButt, JoinMiter);
    x->g_dash = dash;
    x->g_width = width;
}

static void free_maps(xwire *x)
{
    if (x->model != None)
        XFreePixmap(x->dpy, x->model);
    if (x->back != None)
        XFreePixmap(x->dpy, x->back);
    x->model = x->back = None;
    x->show = x->onwin = ON_NONE;
    x->back_ok = x->have_ovb = 0;
}

/* ---- the rasterizer's image ----------------------------------------- */

static void free_image(xwire *x)
{
    if (x->img == NULL)
        return;
#ifdef ED_HAVE_XSHM
    if (x->shm) {
        XShmDetach(x->dpy, &x->si);
        x->img->data = NULL;
        XDestroyImage(x->img);
        shmdt(x->si.shmaddr);
        x->img = NULL;
        x->shm = 0;
        return;
    }
#endif
    ed_free(x->img->data);
    x->img->data = NULL;
    XDestroyImage(x->img);
    x->img = NULL;
}

#ifdef ED_HAVE_XSHM
static int shm_failed;

static int shm_error(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    shm_failed = 1;
    return 0;
}

/* The image in memory the server shares: nothing is sent, the server
   reads it.  0 if the server cannot (no MIT-SHM, another machine). */
static int shm_image(xwire *x)
{
    XErrorHandler old;
    int major, minor;
    Bool pixmaps;

    if (x->noshm || !XShmQueryVersion(x->dpy, &major, &minor, &pixmaps))
        return 0;
    x->img = XShmCreateImage(x->dpy, x->pal->visual, (unsigned int)x->depth,
                             ZPixmap, NULL, &x->si, (unsigned int)x->w,
                             (unsigned int)x->h);
    if (x->img == NULL)
        return 0;
    x->si.shmid = shmget(IPC_PRIVATE, (size_t)x->img->bytes_per_line *
                         (size_t)x->img->height, IPC_CREAT | 0600);
    x->si.shmaddr = x->si.shmid < 0 ? (char *)-1 :
                    (char *)shmat(x->si.shmid, NULL, 0);
    if (x->si.shmaddr == (char *)-1) {
        if (x->si.shmid >= 0)
            shmctl(x->si.shmid, IPC_RMID, NULL);
        XDestroyImage(x->img);
        x->img = NULL;
        x->noshm = 1;
        return 0;
    }
    x->img->data = x->si.shmaddr;
    x->si.readOnly = False;
    XSync(x->dpy, False);
    shm_failed = 0;
    old = XSetErrorHandler(shm_error);
    XShmAttach(x->dpy, &x->si);
    XSync(x->dpy, False);
    XSetErrorHandler(old);
    /* gone when both sides let go of it, also after a crash */
    shmctl(x->si.shmid, IPC_RMID, NULL);
    if (shm_failed) {
        x->img->data = NULL;
        XDestroyImage(x->img);
        shmdt(x->si.shmaddr);
        x->img = NULL;
        x->noshm = 1;
        return 0;
    }
    x->shm = 1;
    return 1;
}
#endif

int ed_xw_shm(ed_backend *b)
{
    xwire *x = (xwire *)b;
#ifdef ED_HAVE_XSHM
    int major, minor;
    Bool pixmaps;

    if (x->img != NULL)
        return x->shm;
    return !x->noshm && XShmQueryVersion(x->dpy, &major, &minor, &pixmaps);
#else
    ED_UNUSED(x);
    return 0;
#endif
}

/* The image for a view of this size, and the rasterizer's format. */
static void make_image(xwire *x)
{
    int bits, host = ed_host_big_endian() ? MSBFirst : LSBFirst;

    if (x->img != NULL && x->img->width == x->w && x->img->height == x->h)
        return;
    free_image(x);
#ifdef ED_HAVE_XSHM
    /* shared memory holds the server's own byte order */
    if (shm_image(x) && x->img->bits_per_pixel > 8 &&
        ImageByteOrder(x->dpy) != host) {
        free_image(x);
        x->noshm = 1;
    }
#endif
    if (x->img == NULL) {
        x->img = XCreateImage(x->dpy, x->pal->visual, (unsigned int)x->depth,
                              ZPixmap, 0, NULL, (unsigned int)x->w,
                              (unsigned int)x->h, 32, 0);
        if (x->img == NULL)
            return;
        x->img->data = (char *)ed_malloc((size_t)x->img->bytes_per_line *
                                         (size_t)x->h);
    }
    bits = x->img->bits_per_pixel;
    x->direct = (bits == 8 || bits == 16 || bits == 32) &&
                getenv("ETCHDOWN_NODIRECT") == NULL;      /* (a test) */
    if (x->direct && !x->shm)
        x->img->byte_order = host;      /* we store whole pixels; Xlib
                                           swaps them if the server
                                           wants the other order */
    ed_sw_format(x->sw, x->direct ? bits / 8 : 4, ed_xc_paint, x->pal);
}

static void add_rect(xwire *x, int rx, int ry, int rw, int rh)
{
    if (rx < 0) {
        rw += rx;
        rx = 0;
    }
    if (ry < 0) {
        rh += ry;
        ry = 0;
    }
    if (rx + rw > x->w)
        rw = x->w - rx;
    if (ry + rh > x->h)
        rh = x->h - ry;
    if (rw <= 0 || rh <= 0 || x->full)
        return;
    if (x->npr >= MAXR) {
        x->full = 1;
        return;
    }
    x->pr[4 * x->npr] = rx;
    x->pr[4 * x->npr + 1] = ry;
    x->pr[4 * x->npr + 2] = rw;
    x->pr[4 * x->npr + 3] = rh;
    x->npr++;
}

/* Rectangle r of the rasterizer's picture into the image: as it is
   (pixels the image can't hold directly), or twice the size (drawn at
   half size while the view moves).  r becomes the image's rectangle. */
static void to_image(xwire *x, const unsigned char *src, int stride, int *r)
{
    XImage *im = x->img;
    int z = x->half ? 2 : 1, bpp = x->direct ? im->bits_per_pixel / 8 : 0;
    int sx, sy, dx, dy, i, x1, y1;
    const unsigned char *q;
    char *d;
    unsigned long v;

    for (sy = r[1]; sy < r[1] + r[3]; sy++) {
        dy = sy * z;
        if (dy >= x->h)
            break;
        q = src + (long)sy * stride + (long)r[0] * (bpp ? bpp : 4);
        if (bpp) {
            d = im->data + (long)dy * im->bytes_per_line +
                (long)r[0] * z * bpp;
            for (sx = r[0]; sx < r[0] + r[2]; sx++, q += bpp)
                for (i = 0; i < z && sx * z + i < x->w; i++, d += bpp)
                    memcpy(d, q, (size_t)bpp);
        } else {
            for (sx = r[0]; sx < r[0] + r[2]; sx++, q += 4) {
                v = *(const ed_u32 *)(const void *)q;
                for (i = 0; i < z && sx * z + i < x->w; i++)
                    XPutPixel(im, sx * z + i, dy, v);
            }
        }
        if (z == 2 && dy + 1 < x->h) {  /* the row again */
            dx = r[0] * 2;
            x1 = (r[0] + r[2]) * 2 > x->w ? x->w : (r[0] + r[2]) * 2;
            if (bpp)
                memcpy(im->data + (long)(dy + 1) * im->bytes_per_line +
                       (long)dx * bpp,
                       im->data + (long)dy * im->bytes_per_line +
                       (long)dx * bpp, (size_t)(x1 - dx) * bpp);
            else
                for (i = dx; i < x1; i++)
                    XPutPixel(im, i, dy + 1, XGetPixel(im, i, dy));
        }
    }
    x1 = (r[0] + r[2]) * z > x->w ? x->w : (r[0] + r[2]) * z;
    y1 = (r[1] + r[3]) * z > x->h ? x->h : (r[1] + r[3]) * z;
    r[0] *= z;
    r[1] *= z;
    r[2] = x1 - r[0];
    r[3] = y1 - r[1];
}

/* What the rasterizer changed: into the image where it does not draw
   there itself, and its rectangles into pr. */
static void image_rects(xwire *x)
{
    const unsigned char *src;
    int r[4 * MAXR], n, i, stride, *q;

    if (x->img == NULL)
        return;
    n = ed_sw_damage(x->sw, r, MAXR);
    src = ed_sw_data(x->sw, &stride);
    for (i = 0, q = r; i < n; i++, q += 4) {
        if (x->half || !x->direct)
            to_image(x, src, stride, q);
        add_rect(x, q[0], q[1], q[2], q[3]);
    }
}

/* rectangle r from one of the ON_* to a drawable */
static void blit(xwire *x, int from, Drawable to, const int *r)
{
    if (r[2] <= 0 || r[3] <= 0)
        return;
    if (from == ON_IMAGE) {
        if (x->img == NULL)
            return;
#ifdef ED_HAVE_XSHM
        if (x->shm)
            XShmPutImage(x->dpy, to, x->gc, x->img, r[0], r[1], r[0], r[1],
                         (unsigned int)r[2], (unsigned int)r[3], False);
        else
#endif
            XPutImage(x->dpy, to, x->gc, x->img, r[0], r[1], r[0], r[1],
                      (unsigned int)r[2], (unsigned int)r[3]);
    } else if (from == ON_MODEL || from == ON_BACK) {
        XCopyArea(x->dpy, from == ON_BACK ? x->back : x->model, to, x->gc,
                  r[0], r[1], (unsigned int)r[2], (unsigned int)r[3], r[0],
                  r[1]);
    }
}

static void xw_resize(ed_backend *b, int w, int h)
{
    xwire *x = (xwire *)b;

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (x->model != None && w == x->w && h == x->h)
        return;
    free_maps(x);
    x->model = XCreatePixmap(x->dpy, x->win, (unsigned int)w,
                             (unsigned int)h, (unsigned int)x->depth);
    x->w = w;
    x->h = h;
}

static void fill(xwire *x, unsigned long pix, int y0, int y1)
{
    if (y0 < 0)
        y0 = 0;
    if (y1 > x->h)
        y1 = x->h;
    if (y1 <= y0)
        return;
    set_pen(x, pix, x->g_dash, x->g_width);
    XFillRectangle(x->dpy, x->mdst, x->gc, 0, y0, (unsigned int)x->w,
                   (unsigned int)(y1 - y0));
}

/* the sky and ground by OpenGL: the bands fill() makes, as RGB */
static void og_sky(xwire *x, const ed_bg *bg)
{
    int hrz, k, n = x->pal->nsky;
    unsigned long last = ed_sw_rgb(ED_COL_SKY);

    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                      : (int)bg->horizon;
    if (n == 0) {
        ed_og_band(x->og, 0, hrz, last);
    } else {
        for (k = 0; k < n; k++)
            ed_og_band(x->og, k == 0 ? 0 : hrz - (x->h * (n - k)) / n,
                       hrz - (x->h * (n - k - 1)) / n, ed_xc_sky_rgb(k));
        last = ed_xc_sky_rgb(n - 1);
    }
    ed_og_band(x->og, hrz < 0 ? 0 : hrz, x->h,
               bg->ground ? ed_sw_rgb(ED_COL_GROUND) : last);
}

/* the same by PHIGS */
static void ph_sky(xwire *x, const ed_bg *bg)
{
    int hrz, k, n = x->pal->nsky;
    unsigned long last = ed_sw_rgb(ED_COL_SKY);

    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                      : (int)bg->horizon;
    if (n == 0) {
        ed_ph_band(x->ph, 0, hrz, last);
    } else {
        for (k = 0; k < n; k++)
            ed_ph_band(x->ph, k == 0 ? 0 : hrz - (x->h * (n - k)) / n,
                       hrz - (x->h * (n - k - 1)) / n, ed_xc_sky_rgb(k));
        last = ed_xc_sky_rgb(n - 1);
    }
    ed_ph_band(x->ph, hrz < 0 ? 0 : hrz, x->h,
               bg->ground ? ed_sw_rgb(ED_COL_GROUND) : last);
}

static void xw_begin(ed_backend *b, const ed_camera *c, const ed_bg *bg)
{
    xwire *x = (xwire *)b;
    const ed_xpal *p = x->pal;
    int hrz, k, n, y0, y1;

    x->cam = c;
    x->bg = bg;
    /* OpenGL or PEX draws faces where it can; X-ray and hidden edges
       are r_soft's alone */
    x->oglf = x->og != NULL && b->style != ED_STYLE_WIRE && !b->xray &&
              !b->backedges && !x->pal->mono;
    x->phf = !x->oglf && x->ph != NULL && b->style != ED_STYLE_WIRE &&
             !b->xray && !b->backedges && !x->pal->mono;
    x->pexf = !x->oglf && !x->phf && x->px != NULL &&
              b->style != ED_STYLE_WIRE && !b->xray && !b->backedges &&
              !x->pal->mono;
    x->raster = b->style != ED_STYLE_WIRE && !x->pexf && !x->oglf &&
                !x->phf;
    x->mchg = x->raster ? 2 : 1;
    x->mdst = x->model;
    if (x->oglf) {
        ed_og_begin(x->og, c, b->style);
        og_sky(x, bg);
        x->pend = 1;
        return;
    }
    if (x->phf) {
        ed_ph_begin(x->ph, c, b->style);
        ph_sky(x, bg);
        x->pend = 1;
        return;
    }
    if (x->pexf) {
        ed_px_begin(x->px, c, b->style);    /* first: it ends a frame
                                               that stopped early */
        x->mdst = ed_px_target(x->px);
        x->pend = 1;
    }
    if (x->raster) {
        if (x->sw == NULL)
            x->sw = ed_sw_create(x->w, x->h);
        make_image(x);
        ed_sw_options(x->sw, x->pal->mono, x->pal->nsky == 0);
        x->sw->style = b->style;
        x->sw->xray = b->xray;
        x->sw->backedges = b->backedges;
        x->half = b->lod > 0 || getenv("ETCHDOWN_HALF") != NULL; /* (a test) */
        if (x->half) {
            /* while the view moves and frames are slow: a quarter of
               the pixels, each shown as four */
            x->hcam = *c;
            ed_cam_update(&x->hcam, (x->w + 1) / 2, (x->h + 1) / 2);
            x->hbg = *bg;
            x->hbg.horizon = bg->horizon * 0.5;
            x->sw->resize(x->sw, x->hcam.w, x->hcam.h);
            ed_sw_target(x->sw, NULL, 0);
            x->sw->begin(x->sw, &x->hcam, &x->hbg);
        } else {
            x->sw->resize(x->sw, x->w, x->h);
            if (x->direct && x->img != NULL)
                ed_sw_target(x->sw, (unsigned char *)x->img->data,
                             x->img->bytes_per_line);
            else
                ed_sw_target(x->sw, NULL, 0);
            x->sw->begin(x->sw, c, bg);
        }
        x->pending = 1;
        return;
    }
    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                       : (int)bg->horizon;
    n = p->nsky;
    if (n == 0) {
        fill(x, p->pix[ED_COL_SKY], 0, hrz);
    } else {
        /* the gradient spans one view height above the horizon */
        for (k = 0; k < n; k++) {
            y0 = k == 0 ? 0 : hrz - (x->h * (n - k)) / n;
            y1 = hrz - (x->h * (n - k - 1)) / n;
            fill(x, p->sky[k], y0, y1);
        }
    }
    if (bg->ground)
        fill(x, p->pix[ED_COL_GROUND], hrz, x->h);
    else
        fill(x, n ? p->sky[n - 1] : p->pix[ED_COL_SKY], hrz, x->h);
}

static void grow(xwire *x, int nv)
{
    if (nv <= x->cap)
        return;
    ed_free(x->pv);
    ed_free(x->ps);
    ed_free(x->in);
    x->cap = nv + nv / 2 + 64;
    x->pv = (double *)ed_malloc(x->cap * 3 * sizeof(double));
    x->ps = (short *)ed_malloc(x->cap * 2 * sizeof(short));
    x->in = (char *)ed_malloc(x->cap);
}

static short px(double v)
{
    return (short)floor(v + 0.5);
}

/* ---- filled polygons ---------------------------------------------- */

static void clgrow(xwire *x, int n)
{
    if (n <= x->capcl)
        return;
    x->capcl = 2 * n + 16;
    ed_free(x->cl[0]);
    ed_free(x->cl[1]);
    x->cl[0] = (double *)ed_malloc((size_t)x->capcl * 3 * sizeof(double));
    x->cl[1] = (double *)ed_malloc((size_t)x->capcl * 3 * sizeof(double));
}

/* Sutherland-Hodgman against "coordinate k (side * value) >= lim" for
   points of 3 doubles.  Returns the new count. */
static int clip1(const double *in, int n, double *out, int max, int k,
                 double side, double lim)
{
    const double *a, *b;
    double da, db, t;
    int i, m = 0, j;

    for (i = 0; i < n; i++) {
        a = in + 3 * i;
        b = in + 3 * ((i + 1) % n);
        da = side * a[k] - lim;
        db = side * b[k] - lim;
        if (m >= max - 1)
            break;
        if (da >= 0.0) {
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j];
            m++;
        }
        if ((da >= 0.0) != (db >= 0.0)) {
            t = da / (da - db);
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j] + t * (b[j] - a[j]);
            m++;
        }
    }
    return m;
}

static void ptgrow(xwire *x, int n)
{
    if (n <= x->cappt)
        return;
    x->cappt = 2 * n + 64;
    x->pt = (XPoint *)ed_realloc(x->pt, (size_t)x->cappt * sizeof(XPoint));
}

/* One loop: clip to the near plane, project, clip to the guard band,
   append to x->pt (closed: the first point again).  Returns points. */
static int loop_pts(xwire *x, const ed_pbatch *pb, const int *idx, int n,
                    int at)
{
    const ed_camera *c = x->cam;
    double *a, *b, *t, sx, sy;
    int i, m = n;

    clgrow(x, n * 8 + 32);
    a = x->cl[0];
    b = x->cl[1];
    for (i = 0; i < n; i++)
        ed_cam_to_view(c, pb->v[idx[i]], a + 3 * i);
    if (!c->ortho) {
        m = clip1(a, m, b, x->capcl, 2, 1.0, c->near_d);
        t = a;
        a = b;
        b = t;
    }
    for (i = 0; i < m; i++) {
        if (c->ortho) {
            sx = c->w * 0.5 + c->scale * a[3 * i];
            sy = c->h * 0.5 - c->scale * a[3 * i + 1];
        } else {
            sx = c->w * 0.5 + c->focal * a[3 * i] / a[3 * i + 2];
            sy = c->h * 0.5 - c->focal * a[3 * i + 1] / a[3 * i + 2];
        }
        a[3 * i] = sx;
        a[3 * i + 1] = sy;
    }
    m = clip1(a, m, b, x->capcl, 0, 1.0, -PGUARD);
    m = clip1(b, m, a, x->capcl, 0, -1.0, -(c->w + PGUARD));
    m = clip1(a, m, b, x->capcl, 1, 1.0, -PGUARD);
    m = clip1(b, m, a, x->capcl, 1, -1.0, -(c->h + PGUARD));
    if (m < 3)
        return 0;
    ptgrow(x, at + m + 2);
    for (i = 0; i < m; i++) {
        x->pt[at + i].x = px(a[3 * i]);
        x->pt[at + i].y = px(a[3 * i + 1]);
    }
    x->pt[at + m] = x->pt[at];
    return m + 1;
}

static void xw_faces(ed_backend *b, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;

    if (x->oglf)
        ed_og_faces(x->og, pb);
    else if (x->phf)
        ed_ph_faces(x->ph, pb);
    else if (x->pexf)
        ed_px_faces(x->px, pb);
    else if (x->raster)
        x->sw->faces(x->sw, pb);
}

static void xw_polys(ed_backend *b, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;
    int p, l, k = 0, off = 0, n, at;

    if (x->oglf) {
        ed_og_polys(x->og, pb);
        return;
    }
    if (x->phf) {
        ed_ph_polys(x->ph, pb);
        return;
    }
    if (x->pexf) {
        ed_px_polys(x->px, pb);
        return;
    }
    if (x->raster) {
        x->sw->polys(x->sw, pb);
        return;
    }
    if (pb == NULL || pb->np <= 0)
        return;
    set_pen(x, x->pal->pix[pb->color], ED_DASH_SOLID, 1);
    XSetStipple(x->dpy, x->gc, x->dots);
    XSetFillStyle(x->dpy, x->gc, FillStippled);
    for (p = 0; p < pb->np; p++) {
        /* every loop closed, then back to the very first point: with the
           even-odd rule the holes stay open and the bridges cancel */
        at = 0;
        for (l = 0; l < pb->nloop[p]; l++, k++) {
            n = pb->llen[k];
            at += loop_pts(x, pb, pb->idx + off, n, at);
            off += n;
        }
        if (at >= 4) {
            ptgrow(x, at + 1);
            x->pt[at] = x->pt[0];
            XFillPolygon(x->dpy, x->model, x->gc, x->pt, at + 1, Complex,
                         CoordModeOrigin);
        }
    }
    XSetFillStyle(x->dpy, x->gc, FillSolid);
}

static int flush(xwire *x, int n)
{
    if (n > 0)
        XDrawSegments(x->dpy, x->model, x->gc, x->seg, n);
    return !(x->b.interruptible && x->b.poll != NULL &&
             x->b.poll(x->b.poll_arg));
}

static int xw_lines(ed_backend *b, const ed_lbatch *lb)
{
    xwire *x = (xwire *)b;
    const ed_camera *c = x->cam;
    double *v, sx, sy, o[4];
    double xmin = -ED_CAM_GUARD, ymin = -ED_CAM_GUARD;
    double xmax = c->w + ED_CAM_GUARD, ymax = c->h + ED_CAM_GUARD;
    int i, a, z, n = 0;

    if (x->oglf)
        return ed_og_lines(x->og, lb, b->interruptible ? b->poll : NULL,
                           b->poll_arg);
    if (x->phf)
        return ed_ph_lines(x->ph, lb, b->interruptible ? b->poll : NULL,
                           b->poll_arg);
    if (x->pexf)
        return ed_px_lines(x->px, lb, b->interruptible ? b->poll : NULL,
                           b->poll_arg);
    if (x->raster) {
        x->sw->lines(x->sw, lb);
        return !(b->interruptible && b->poll != NULL &&
                 b->poll(b->poll_arg));
    }
    if (lb->ne <= 0)
        return 1;
    set_pen(x, x->pal->pix[lb->color], lb->dash, lb->width);

    /* Transform each vertex once, however many edges use it
       (ARCHITECTURE 7.4). */
    grow(x, lb->nv);
    for (i = 0; i < lb->nv; i++) {
        v = x->pv + 3 * i;
        ed_cam_to_view(c, lb->v[i], v);
        x->in[i] = 0;
        if (c->ortho) {
            sx = c->w * 0.5 + c->scale * v[0];
            sy = c->h * 0.5 - c->scale * v[1];
        } else if (v[2] >= c->near_d) {
            sx = c->w * 0.5 + c->focal * v[0] / v[2];
            sy = c->h * 0.5 - c->focal * v[1] / v[2];
        } else {
            continue;
        }
        if (sx < xmin || sx > xmax || sy < ymin || sy > ymax)
            continue;
        x->in[i] = 1;
        x->ps[2 * i] = px(sx);
        x->ps[2 * i + 1] = px(sy);
    }

    for (i = 0; i < lb->ne; i++) {
        a = lb->e[2 * i];
        z = lb->e[2 * i + 1];
        if (x->in[a] && x->in[z]) {
            x->seg[n].x1 = x->ps[2 * a];
            x->seg[n].y1 = x->ps[2 * a + 1];
            x->seg[n].x2 = x->ps[2 * z];
            x->seg[n].y2 = x->ps[2 * z + 1];
        } else if (ed_cam_seg_view(c, x->pv + 3 * a, x->pv + 3 * z, o)) {
            x->seg[n].x1 = px(o[0]);
            x->seg[n].y1 = px(o[1]);
            x->seg[n].x2 = px(o[2]);
            x->seg[n].y2 = px(o[3]);
        } else {
            continue;
        }
        if (++n == CHUNK) {
            if (!flush(x, n))
                return 0;
            n = 0;
        }
    }
    return flush(x, n);
}

static void glyph(xwire *x, Drawable d, const ed_oitem *o)
{
    unsigned long fg = x->pal->pix[o->color], ink = x->pal->pix[ED_COL_EDGE];
    int r = GLYPH, cx = o->x0, cy = o->y0;
    XPoint p[5];

    switch (o->shape) {
    case ED_GL_SQUARE:
        set_pen(x, fg, ED_DASH_SOLID, 1);
        XFillRectangle(x->dpy, d, x->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        set_pen(x, ink, ED_DASH_SOLID, 1);
        XDrawRectangle(x->dpy, d, x->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        break;
    case ED_GL_DIAMOND:
        p[0].x = (short)cx;
        p[0].y = (short)(cy - r - 1);
        p[1].x = (short)(cx + r + 1);
        p[1].y = (short)cy;
        p[2].x = (short)cx;
        p[2].y = (short)(cy + r + 1);
        p[3].x = (short)(cx - r - 1);
        p[3].y = (short)cy;
        p[4] = p[0];
        set_pen(x, fg, ED_DASH_SOLID, 1);
        XFillPolygon(x->dpy, d, x->gc, p, 4, Convex, CoordModeOrigin);
        set_pen(x, ink, ED_DASH_SOLID, 1);
        XDrawLines(x->dpy, d, x->gc, p, 5, CoordModeOrigin);
        break;
    case ED_GL_CROSS:
        set_pen(x, fg, ED_DASH_SOLID, 2);
        XDrawLine(x->dpy, d, x->gc, cx - r, cy - r, cx + r, cy + r);
        XDrawLine(x->dpy, d, x->gc, cx - r, cy + r, cx + r, cy - r);
        break;
    default:
        set_pen(x, fg, ED_DASH_SOLID, 1);
        XFillArc(x->dpy, d, x->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        set_pen(x, ink, ED_DASH_SOLID, 1);
        XDrawArc(x->dpy, d, x->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        break;
    }
}

/* where a tooltip goes: its box */
static int text_box(const xwire *x, const ed_oitem *o, int *bx, int *by,
                    int *tw, int *th)
{
    if (x->font == NULL || o->text == NULL)
        return 0;
    *tw = XTextWidth(x->font, o->text, (int)strlen(o->text)) + 6;
    *th = x->font->ascent + x->font->descent + 4;
    *bx = o->x0;
    *by = o->y0;
    if (*bx + *tw > x->w)
        *bx = x->w - *tw - 1;       /* keep it on the screen */
    if (*by + *th > x->h)
        *by = x->h - *th - 1;
    return 1;
}

/* A tooltip: dark text in a pale box with a thin border (UX_SPEC 4.1). */
static void text(xwire *x, Drawable d, const ed_oitem *o)
{
    int tw, th, bx, by;

    if (!text_box(x, o, &bx, &by, &tw, &th))
        return;
    set_pen(x, x->pal->pix[ED_COL_TIP], ED_DASH_SOLID, 1);
    XFillRectangle(x->dpy, d, x->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    set_pen(x, x->pal->pix[ED_COL_EDGE], ED_DASH_SOLID, 1);
    XDrawRectangle(x->dpy, d, x->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    XDrawString(x->dpy, d, x->gc, bx + 3, by + 2 + x->font->ascent,
                o->text, (int)strlen(o->text));
}

/* the box around all the overlays, in r (x, y, w, h; w 0 if none) */
static void ov_box(const xwire *x, const ed_oitem *o, int n, int *r)
{
    int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    int i, a0, b0, a1, b1, pad, tw, th;

    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            a0 = o[i].x0 - GLYPH - 3;
            b0 = o[i].y0 - GLYPH - 3;
            a1 = o[i].x0 + GLYPH + 3;
            b1 = o[i].y0 + GLYPH + 3;
            break;
        case ED_OV_TEXT:
            if (!text_box(x, &o[i], &a0, &b0, &tw, &th))
                continue;
            a1 = a0 + tw + 1;
            b1 = b0 + th + 1;
            a0--;
            b0--;
            break;
        default:
            pad = o[i].width / 2 + 2;
            a0 = ED_MIN(o[i].x0, o[i].x1) - pad;
            b0 = ED_MIN(o[i].y0, o[i].y1) - pad;
            a1 = ED_MAX(o[i].x0, o[i].x1) + pad;
            b1 = ED_MAX(o[i].y0, o[i].y1) + pad;
            break;
        }
        x0 = ED_MIN(x0, a0);
        y0 = ED_MIN(y0, b0);
        x1 = ED_MAX(x1, a1);
        y1 = ED_MAX(y1, b1);
    }
    x0 = ED_MAX(x0, 0);
    y0 = ED_MAX(y0, 0);
    x1 = ED_MIN(x1, x->w - 1);
    y1 = ED_MIN(y1, x->h - 1);
    r[0] = x0;
    r[1] = y0;
    r[2] = x1 >= x0 && y1 >= y0 ? x1 - x0 + 1 : 0;
    r[3] = x1 >= x0 && y1 >= y0 ? y1 - y0 + 1 : 0;
}

/* the overlays o[0 .. n-1], drawn in d */
static void overlays(xwire *x, Drawable d, const ed_oitem *o, int n)
{
    int i, x0, y0, x1, y1;

    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            glyph(x, d, &o[i]);
            continue;
        case ED_OV_TEXT:
            text(x, d, &o[i]);
            continue;
        }
        set_pen(x, x->pal->pix[o[i].color], o[i].dash, o[i].width);
        x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
        y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
        x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
        y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
        if (o[i].kind == ED_OV_RECT)
            XDrawRectangle(x->dpy, d, x->gc, x0, y0,
                           (unsigned int)(x1 - x0), (unsigned int)(y1 - y0));
        else
            XDrawLine(x->dpy, d, x->gc, o[i].x0, o[i].y0, o[i].x1, o[i].y1);
    }
}

/* compose() when PHIGS, PEX or OpenGL (ed_og_shows) shows its frames
   in the window: show the new one, then the overlays on it.  To take
   old overlays away, PHIGS draws its frame again; the others need a
   new frame (see r_pex.h). */
static void win_compose(xwire *x, const ed_oitem *o, int n)
{
    if (x->pend) {
        if (x->phf) {
            ed_ph_end(x->ph);
        } else if (x->pexf) {
            ed_px_end(x->px);
            ed_px_show(x->px);
        } else {
            ed_og_end(x->og, NULL);
        }
    } else if (x->onwin == ON_WIN && x->phf) {
        if (x->winov)
            ed_ph_redraw(x->ph);
    } else if (x->onwin != ON_WIN || x->winov) {
        x->b.redo = 1;
        return;
    }
    x->pend = 0;
    x->mchg = 0;
    x->winov = n > 0;
    if (n > 0)
        overlays(x, x->win, o, n);
    x->onwin = x->show = ON_WIN;
    x->back_ok = x->have_ovb = 0;
    x->glimg = 0;
    x->npr = 0;
    x->full = 0;
}

static void xw_compose(ed_backend *b, const ed_oitem *o, int n)
{
    xwire *x = (xwire *)b;
    int i, nb[4], all[4], src;

    if (x->phf || x->pexf || (x->oglf && ed_og_shows(x->og))) {
        win_compose(x, o, n);
        return;
    }
    all[0] = all[1] = 0;
    all[2] = x->w;
    all[3] = x->h;
    x->npr = 0;
    x->full = x->mchg == 1 || x->nopart;
    if (x->oglf && x->pend) {
        /* OpenGL's picture into the image, all of it */
        if (x->sw == NULL)
            x->sw = ed_sw_create(x->w, x->h);   /* make_image() sets it */
        make_image(x);
        if (x->img != NULL)
            ed_og_end(x->og, x->img);
        x->pend = 0;
        x->full = 1;
        x->glimg = 1;
    }
    if (x->raster && x->pending) {
        image_rects(x);             /* what changed, into pr */
        x->pending = 0;
        x->glimg = 0;
    }
    x->mchg = 0;
    src = x->raster || x->oglf ? ON_IMAGE : ON_MODEL;   /* the model
                                                           layer */

    if (n <= 0) {
        /* the window may still show overlays: their box again */
        if (x->onwin != src) {
            if (x->onwin == ON_BACK && x->back_ok && x->backsrc == src &&
                x->have_ovb)
                add_rect(x, x->ovb[0], x->ovb[1], x->ovb[2], x->ovb[3]);
            else
                x->full = 1;
        }
        x->back_ok = x->have_ovb = 0;
        x->show = src;
        return;
    }
    if (x->back == None) {
        x->back = XCreatePixmap(x->dpy, x->win, (unsigned int)x->w,
                                (unsigned int)x->h, (unsigned int)x->depth);
        x->back_ok = 0;
    }
    ov_box(x, o, n, nb);
    if (!x->back_ok || x->full || x->backsrc != src) {
        blit(x, src, x->back, all);
        x->back_ok = 0;
    } else {
        /* only where the model changed and where the overlays were */
        for (i = 0; i < x->npr; i++)
            blit(x, src, x->back, x->pr + 4 * i);
        if (x->have_ovb)
            blit(x, src, x->back, x->ovb);
    }
    x->backsrc = src;
    overlays(x, x->back, o, n);
    if (x->onwin != ON_BACK || !x->back_ok) {
        x->full = 1;
    } else {
        if (x->have_ovb)
            add_rect(x, x->ovb[0], x->ovb[1], x->ovb[2], x->ovb[3]);
        add_rect(x, nb[0], nb[1], nb[2], nb[3]);
    }
    memcpy(x->ovb, nb, sizeof nb);
    x->have_ovb = 1;
    x->back_ok = 1;
    x->show = ON_BACK;
}

static void xw_present(ed_backend *b)
{
    xwire *x = (xwire *)b;
    int i, all[4];

    all[0] = all[1] = 0;
    all[2] = x->w;
    all[3] = x->h;
    if (x->show != ON_NONE) {
        if (x->full || x->onwin != x->show)
            blit(x, x->show, x->win, all);
        else
            for (i = 0; i < x->npr; i++)
                blit(x, x->show, x->win, x->pr + 4 * i);
        x->onwin = x->show;
    }
    x->npr = 0;
    x->full = 0;
    /* Wait for the server: never queue frames faster than it draws,
       which matters on slow framebuffers and remote displays. */
    XSync(x->dpy, False);
}

static void xw_expose(ed_backend *b, int ex, int ey, int ew, int eh)
{
    xwire *x = (xwire *)b;
    int r[4];

    r[0] = ex < 0 ? 0 : ex;
    r[1] = ey < 0 ? 0 : ey;
    r[2] = ex + ew > x->w ? x->w - r[0] : ex + ew - r[0];
    r[3] = ey + eh > x->h ? x->h - r[1] : ey + eh - r[1];
    blit(x, x->onwin, x->win, r);
    if (x->glimg && (x->onwin == ON_IMAGE ||
                     (x->onwin == ON_BACK && x->backsrc == ON_IMAGE)))
        b->stale = 1;       /* OpenGL drew nothing where it was covered */
    if (x->onwin == ON_WIN)
        b->stale = 1;       /* ... nor PHIGS nor PEX */
}

static void xw_close(ed_backend *b)
{
    xwire *x = (xwire *)b;

    free_maps(x);
    free_image(x);
    if (x->sw != NULL)
        x->sw->close(x->sw);
    ed_px_close(x->px);
    ed_og_close(x->og);
    ed_ph_close(x->ph);
    if (x->font != NULL)
        XFreeFont(x->dpy, x->font);
    XFreePixmap(x->dpy, x->dots);
    XFreeGC(x->dpy, x->gc);
    ed_free(x->cl[0]);
    ed_free(x->cl[1]);
    ed_free(x->pt);
    ed_free(x->pv);
    ed_free(x->ps);
    ed_free(x->in);
    ed_free(x);
}

int ed_xw_use_pex(ed_backend *b, char *why, size_t n)
{
    xwire *x = (xwire *)b;

    if (x->px == NULL)
        x->px = ed_px_open(x->dpy, x->win, x->pal->visual, why, n);
    return x->px != NULL;
}

const char *ed_xw_pex(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->px != NULL ? ed_px_name(x->px) : NULL;
}

int ed_xw_use_ogl(ed_backend *b, int hard, char *why, size_t n)
{
    xwire *x = (xwire *)b;

    if (x->og == NULL)
        x->og = ed_og_open(x->dpy, x->win, x->pal->visual, why, n);
    if (x->og != NULL && hard && ed_og_soft(x->og)) {
        ed_snprintf(why, n, "%s draws on the CPU", ed_og_name(x->og));
        ed_og_close(x->og);
        x->og = NULL;
    }
    return x->og != NULL;
}

const char *ed_xw_ogl(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->og != NULL ? ed_og_name(x->og) : NULL;
}

int ed_xw_use_phigs(ed_backend *b, char *why, size_t n)
{
    xwire *x = (xwire *)b;

    if (x->ph == NULL)
        x->ph = ed_ph_open(x->dpy, x->win, x->pal->visual, why, n);
    return x->ph != NULL;
}

const char *ed_xw_phigs(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->ph != NULL ? ed_ph_name(x->ph) : NULL;
}

ed_backend *ed_xw_create(Display *dpy, Window win, int depth,
                         ed_xpal *pal, int w, int h, const char *font)
{
    /* a sparse dot pattern, 4 x 4: selected faces (UX_SPEC 4.1) */
    static char dots[4] = { 0x01, 0x00, 0x04, 0x00 };
    xwire *x = (xwire *)ed_calloc(1, sizeof *x);

    x->b.name = "xwire";
    x->b.resize = xw_resize;
    x->b.begin = xw_begin;
    x->b.faces = xw_faces;
    x->b.polys = xw_polys;
    x->b.lines = xw_lines;
    x->b.compose = xw_compose;
    x->b.present = xw_present;
    x->b.expose = xw_expose;
    x->b.close = xw_close;

    x->dpy = dpy;
    x->win = win;
    x->depth = depth;
    x->pal = pal;
    x->model = x->back = None;
    x->show = x->onwin = ON_NONE;
    x->noshm = getenv("ETCHDOWN_NOSHM") != NULL;
    x->nopart = getenv("ETCHDOWN_FULLCOPY") != NULL;
    x->gc = XCreateGC(dpy, win, 0L, NULL);
    /* No GraphicsExpose/NoExpose events from our own XCopyArea. */
    XSetGraphicsExposures(dpy, x->gc, False);
    x->dots = XCreateBitmapFromData(dpy, win, dots, 4, 4);
    if (font != NULL)
        x->font = XLoadQueryFont(dpy, font);
    if (x->font == NULL)
        x->font = XLoadQueryFont(dpy, "fixed");
    if (x->font != NULL)
        XSetFont(dpy, x->gc, x->font->fid);
    x->g_pix = (unsigned long)-1;
    x->g_dash = -1;
    x->g_width = -1;
    set_pen(x, pal->pix[ED_COL_EDGE], ED_DASH_SOLID, 1);
    xw_resize(&x->b, w, h);
    return &x->b;
}
